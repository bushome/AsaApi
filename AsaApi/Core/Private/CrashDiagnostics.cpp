#include "CrashDiagnostics.h"
#include "ScopedHandle.h"

#include <array>
#include <atomic>
#include <bit>
#include <charconv>
#include <mutex>

namespace API::CrashDiagnostics
{
	namespace
	{
		using ReportCrashFn = int (*)(EXCEPTION_POINTERS*);
		ReportCrashFn ReportCrash_original = nullptr;

		struct HookRecord
		{
			uint64_t begin = 0;
			uint64_t end = 0;
			uint64_t module = 0;
			std::array<char, 64> owner{};
			std::array<char, 144> target{};
		};

		using HookWords = std::array<uint64_t, sizeof(HookRecord) / sizeof(uint64_t)>;

		// Written under track_mutex, read lock-free by the crash handler: an odd revision means a write is
		// in progress, a changed revision means the read raced one, and either way the slot is skipped.
		struct PublishedHook
		{
			std::atomic<uint64_t> revision{0};
			std::array<std::atomic<uint64_t>, std::tuple_size_v<HookWords>> words{};

			void Store(const HookRecord& record) noexcept
			{
				const auto values = std::bit_cast<HookWords>(record);
				revision.fetch_add(1);
				for (size_t i = 0; i < words.size(); ++i)
					words[i].store(values[i]);
				revision.fetch_add(1);
			}

			bool ReadMatching(uint64_t pc, HookRecord& match) const noexcept
			{
				const uint64_t before = revision.load();
				if ((before & 1) != 0)
					return false;

				HookWords values{};
				values[0] = words[0].load();
				values[1] = words[1].load();
				if (!values[0] || pc < values[0] || pc >= values[1])
					return false;

				for (size_t i = 2; i < values.size(); ++i)
					values[i] = words[i].load();
				if (revision.load() != before)
					return false;
				match = std::bit_cast<HookRecord>(values);
				return true;
			}
		};

		static_assert(std::atomic<uint64_t>::is_always_lock_free);
		constexpr size_t max_hook_records = 1024;
		constexpr size_t max_frames = 24;
		std::array<PublishedHook, max_hook_records> hook_records{};
		std::mutex track_mutex;
		std::atomic<bool> hook_table_full{false};
		std::atomic<HANDLE> output_file{INVALID_HANDLE_VALUE};
		std::atomic_flag writing = ATOMIC_FLAG_INIT;

		// Fixed buffer: the crash handler doesn't allocate
		std::array<char, 12 * 1024> output{};
		size_t output_size = 0;

		void Append(std::string_view text) noexcept
		{
			for (const char c : text)
			{
				if (output_size == output.size())
					break;
				output[output_size++] = c;
			}
		}

		void Label(std::string_view text, size_t limit) noexcept
		{
			for (size_t i = 0; i < text.size() && i < limit && output_size < output.size(); ++i)
			{
				const unsigned char c = text[i];
				output[output_size++] = c < 32 || c == 127 ? '?' : static_cast<char>(c);
			}
		}

		void Number(uint64_t value, int base = 10) noexcept
		{
			char buffer[32];
			const auto result = std::to_chars(buffer, buffer + sizeof buffer, value, base);
			Append({buffer, static_cast<size_t>(result.ptr - buffer)});
		}

		void Address(uint64_t address) noexcept
		{
			Append("0x");
			Number(address, 16);
		}

		template <size_t N>
		void SetLabel(std::array<char, N>& buffer, std::string_view text) noexcept
		{
			for (size_t i = 0; i + 1 < N && i < text.size(); ++i)
				buffer[i] = text[i];
		}

		// File name without folder or extension, e.g. ArkShop. Called when a hook is registered, not at crash time.
		void ModuleLabel(std::array<char, 64>& buffer, HMODULE module) noexcept
		{
			if (!module)
				return;

			char path[MAX_PATH]{};
			const DWORD length = GetModuleFileNameA(module, path, MAX_PATH);
			if (length == 0 || length >= MAX_PATH)
				return;

			std::string_view name(path, length);
			if (const auto slash = name.find_last_of("\\/"); slash != std::string_view::npos)
				name.remove_prefix(slash + 1);
			if (const auto dot = name.find('.'); dot != std::string_view::npos)
				name = name.substr(0, dot);
			SetLabel(buffer, name);
		}

		void AppendActivities() noexcept
		{
			const auto* activity = Activity::Current();
			for (size_t i = 0; activity && i < 8; ++i, activity = activity->previous)
			{
				Append(i == 0 ? "Active " : "  nested in ");
				Label(activity->kind, 40);
				Append(" plugin=");
				Label(activity->plugin.empty() ? std::string_view{"unknown"} : activity->plugin, 96);
				if (activity->owner)
				{
					Append(" base=");
					Address(reinterpret_cast<uintptr_t>(activity->owner));
				}
				if (!activity->callback.empty())
				{
					Append(" callback=");
					Label(activity->callback, 128);
				}
				if (activity->id)
				{
					Append(" id=");
					Number(activity->id);
				}
				Append("\r\n");
			}
		}

		void AppendFrame(size_t depth, uint64_t pc, uint64_t lookup_pc, uint64_t image) noexcept
		{
			Append("  #");
			Number(depth);
			Append(" pc=");
			Address(pc);
			if (image && pc >= image)
			{
				Append(" image=");
				Address(image);
				Append(" rva=");
				Address(pc - image);
			}

			HookRecord hook;
			for (const auto& slot : hook_records)
			{
				if (!slot.ReadMatching(lookup_pc, hook))
					continue;

				Append(" registered detour plugin=");
				Label(hook.owner.front() ? hook.owner.data() : "unknown", hook.owner.size());
				Append(" target=");
				Label(hook.target.data(), hook.target.size());
				if (!image && hook.module && pc >= hook.module)
				{
					Append(" rva=");
					Address(pc - hook.module);
				}
				break;
			}
			Append("\r\n");
		}

		void AppendStack(const CONTEXT& exception_context) noexcept
		{
			CONTEXT frame = exception_context;
			ULONG_PTR low = 0;
			ULONG_PTR high = 0;
			GetCurrentThreadStackLimits(&low, &high);
			Append("Exception stack:\r\n");

			for (size_t depth = 0; depth < max_frames && frame.Rip; ++depth)
			{
				const uint64_t pc = frame.Rip;
				// A return address belongs to the call before it; unwind from the real one
				const uint64_t call_pc = depth == 0 ? pc : pc - 1;
				DWORD64 image = 0;
				const auto entry = RtlLookupFunctionEntry(pc, &image, nullptr);
				AppendFrame(depth, pc, call_pc, image);

				const uint64_t stack = frame.Rsp;
				if (stack < low || stack >= high || high - stack < sizeof(uint64_t) || stack % alignof(uint64_t) != 0)
					break;
				if (entry)
				{
					PVOID handler_data = nullptr;
					DWORD64 establisher = 0;
					RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, pc, entry, &frame, &handler_data, &establisher, nullptr);
				}
				else
				{
					frame.Rip = *reinterpret_cast<const uint64_t*>(stack);
					frame.Rsp += sizeof(uint64_t);
				}
				if (frame.Rsp <= stack || frame.Rsp > high)
					break;
			}
		}

		void Collect(EXCEPTION_POINTERS* exception) noexcept
		{
			SYSTEMTIME utc{};
			GetSystemTime(&utc);
			Append("\r\nAsaApi crash context UTC ");
			Number(utc.wYear);
			Append("-");
			Number(utc.wMonth);
			Append("-");
			Number(utc.wDay);
			Append(" ");
			Number(utc.wHour);
			Append(":");
			Number(utc.wMinute);
			Append(":");
			Number(utc.wSecond);
			Append(" pid=");
			Number(GetCurrentProcessId());
			Append(" tid=");
			Number(GetCurrentThreadId());
			Append("\r\n");
			AppendActivities();

			if (hook_table_full.load(std::memory_order_relaxed))
				Append("The detour index has reached capacity.\r\n");
			if (!exception)
				return;
			if (exception->ExceptionRecord)
			{
				Append("Exception code=");
				Address(exception->ExceptionRecord->ExceptionCode);
				Append(" address=");
				Address(reinterpret_cast<uintptr_t>(exception->ExceptionRecord->ExceptionAddress));
				Append("\r\n");
			}
			if (exception->ContextRecord && (exception->ContextRecord->ContextFlags & CONTEXT_CONTROL) == CONTEXT_CONTROL)
				AppendStack(*exception->ContextRecord);
		}

		void WriteReport(EXCEPTION_POINTERS* exception) noexcept
		{
			const HANDLE file = output_file.load();
			if (file == INVALID_HANDLE_VALUE || writing.test_and_set())
				return;

			output_size = 0;
			// Keep whatever was collected if the crash damaged the stack or the unwind data
			__try
			{
				Collect(exception);
			}
			__except (EXCEPTION_EXECUTE_HANDLER)
			{
				Append("\r\nCrash context collection stopped while reading damaged process state.\r\n");
			}
			DWORD written = 0;
			WriteFile(file, output.data(), static_cast<DWORD>(output_size), &written, nullptr);
			writing.clear();
		}

		int Hook_ReportCrash(EXCEPTION_POINTERS* exception)
		{
			WriteReport(exception);
			return ReportCrash_original(exception);
		}
	}

	Status Initialize(bool enabled, bool symbol_exists, const std::filesystem::path& log_file,
	                  InstallHook install) noexcept
	{
		if (output_file.load(std::memory_order_relaxed) != INVALID_HANDLE_VALUE)
			return Status::Enabled;
		if (!enabled)
			return Status::Disabled;
		if (!symbol_exists)
			return Status::MissingSymbol;

		std::error_code error;
		std::filesystem::create_directories(log_file.parent_path(), error);
		UniqueHandle file = OwnHandle(CreateFileW(log_file.c_str(), FILE_APPEND_DATA,
		                                          FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
		                                          nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
		if (!file)
			return Status::OpenFailed;

		// Open before the hook goes in, so a crash right after installing is reported
		output_file.store(file.get());
		bool installed = false;
		try
		{
			installed = install(reinterpret_cast<LPVOID>(&Hook_ReportCrash), reinterpret_cast<LPVOID*>(&ReportCrash_original));
		}
		catch (...)
		{
		}

		if (installed && ReportCrash_original)
		{
			// Stays open until the process ends: a crash can happen at any point, shutdown included
			file.release();
			return Status::Enabled;
		}

		output_file.store(INVALID_HANDLE_VALUE);
		return Status::HookFailed;
	}

	int TrackDetour(LPVOID detour, HMODULE owner, std::string_view target) noexcept
	{
		if (output_file.load(std::memory_order_relaxed) == INVALID_HANDLE_VALUE)
			return -1;

		HookRecord record;
		const auto pc = reinterpret_cast<uintptr_t>(detour);
		record.begin = pc;
		record.end = pc + 1; // a leaf function has no unwind entry, so only its first byte is known
		record.module = reinterpret_cast<uintptr_t>(owner);
		DWORD64 image = 0;
		if (const auto function = RtlLookupFunctionEntry(pc, &image, nullptr))
		{
			record.begin = image + function->BeginAddress;
			record.end = image + function->EndAddress;
		}
		ModuleLabel(record.owner, owner);
		SetLabel(record.target, target);

		try
		{
			std::lock_guard lock(track_mutex);
			for (size_t i = 0; i < hook_records.size(); ++i)
			{
				if (hook_records[i].words[0].load(std::memory_order_relaxed) != 0)
					continue;
				hook_records[i].Store(record);
				return static_cast<int>(i);
			}
		}
		catch (...)
		{
			// Best effort: never get in the way of a hook being registered
			return -1;
		}
		hook_table_full.store(true, std::memory_order_relaxed);
		return -1;
	}

	void UntrackDetour(int slot) noexcept
	{
		if (slot < 0 || static_cast<size_t>(slot) >= hook_records.size())
			return;

		try
		{
			std::lock_guard lock(track_mutex);
			hook_records[slot].Store(HookRecord{});
		}
		catch (...)
		{
		}
	}
}
