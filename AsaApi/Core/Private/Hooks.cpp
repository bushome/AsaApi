#include "Hooks.h"
#include <string>
#include <Logger/Logger.h>
#include "Offsets.h"
#include "IBaseApi.h"
#include "detours/detours.h"
#include <windows.h>
#include <tlhelp32.h>
#include <mutex>
#include <algorithm>
#include <cstdio>
#include <memory>
#include <vector>
#include <Tools.h>
#include "ApiConfig.h"
#include "CrashDiagnostics.h"
#include "ScopedHandle.h"

namespace
{

	enum class TransactionFailureKind
	{
		None,
		Snapshot,
		Enumeration,
		OpenThread,
		UpdateThread,
		Operation,
		Commit
	};

	using API::UniqueHandle;

	struct ThreadHandle
	{
		DWORD id;
		UniqueHandle handle;
	};

	struct TransactionContext
	{
		void Reset()
		{
			threads.clear();
			skipped_threads = 0;
			retried_threads = 0;
			attempts = 0;
			open_invalid_parameter_skips = 0;
			open_invalid_handle_skips = 0;
			open_access_denied_skips = 0;
			update_invalid_parameter_skips = 0;
			update_invalid_handle_skips = 0;
			update_access_denied_skips = 0;
			terminating_thread_skips = 0;
			failure_kind = TransactionFailureKind::None;
			failure_thread_id = 0;
			failure_error = NO_ERROR;
		}

		std::vector<ThreadHandle> threads;
		std::size_t skipped_threads = 0;
		std::size_t retried_threads = 0;
		std::size_t attempts = 0;
		std::size_t open_invalid_parameter_skips = 0;
		std::size_t open_invalid_handle_skips = 0;
		std::size_t open_access_denied_skips = 0;
		std::size_t update_invalid_parameter_skips = 0;
		std::size_t update_invalid_handle_skips = 0;
		std::size_t update_access_denied_skips = 0;
		std::size_t terminating_thread_skips = 0;
		TransactionFailureKind failure_kind = TransactionFailureKind::None;
		DWORD failure_thread_id = 0;
		LONG failure_error = NO_ERROR;
	};

	constexpr int kThreadUpdateRetryCount = 3;
	constexpr DWORD kThreadUpdateRetryDelayMs = 1;
	constexpr int kTransactionRetryCount = 4;
	constexpr DWORD kTransactionRetryDelayMs = 15;

	std::string DescribeTransactionFailure(const TransactionContext& transaction)
	{
		auto suffix = [&]() -> std::string
		{
			std::string details;
			if (transaction.attempts > 1)
				details += ", attempts=" + std::to_string(transaction.attempts);

			if (transaction.retried_threads != 0)
				details += ", retried threads=" + std::to_string(transaction.retried_threads);

			if (transaction.skipped_threads != 0)
				details += ", skipped threads=" + std::to_string(transaction.skipped_threads);

			if (transaction.open_invalid_parameter_skips != 0)
				details += ", open err=87=" + std::to_string(transaction.open_invalid_parameter_skips);

			if (transaction.open_invalid_handle_skips != 0)
				details += ", open invalid handle=" + std::to_string(transaction.open_invalid_handle_skips);

			if (transaction.open_access_denied_skips != 0)
				details += ", open err=5=" + std::to_string(transaction.open_access_denied_skips);

			if (transaction.update_invalid_parameter_skips != 0)
				details += ", update err=87=" + std::to_string(transaction.update_invalid_parameter_skips);

			if (transaction.update_invalid_handle_skips != 0)
				details += ", update invalid handle=" + std::to_string(transaction.update_invalid_handle_skips);

			if (transaction.update_access_denied_skips != 0)
				details += ", update err=5=" + std::to_string(transaction.update_access_denied_skips);

			if (transaction.terminating_thread_skips != 0)
				details += ", terminating threads=" + std::to_string(transaction.terminating_thread_skips);

			return details;
		};

		switch (transaction.failure_kind)
		{
			case TransactionFailureKind::None:
				return "transaction failed" + suffix();
			case TransactionFailureKind::Snapshot:
				return "thread snapshot failed (err=" + std::to_string(transaction.failure_error) + ')' + suffix();
			case TransactionFailureKind::Enumeration:
				return "thread enumeration failed (err=" + std::to_string(transaction.failure_error) + ')' + suffix();
			case TransactionFailureKind::OpenThread:
				return "OpenThread failed for thread " + std::to_string(transaction.failure_thread_id) +
					" (err=" + std::to_string(transaction.failure_error) + ')' + suffix();
			case TransactionFailureKind::UpdateThread:
				return "DetourUpdateThread failed for thread " + std::to_string(transaction.failure_thread_id) +
					" (err=" + std::to_string(transaction.failure_error) + ')' + suffix();
			case TransactionFailureKind::Operation:
				return "detour operation failed" + suffix();
			case TransactionFailureKind::Commit:
				return "transaction commit failed (err=" + std::to_string(transaction.failure_error) + ')' + suffix();
		}

		return "transaction failed" + suffix();
	}

	bool IsIgnorableThreadError(const DWORD error)
	{
		return error == ERROR_INVALID_PARAMETER || error == ERROR_INVALID_HANDLE;
	}

	bool TryOpenThreadForTransaction(const DWORD threadId, HANDLE& hThread, TransactionContext& transaction)
	{
		for (int attempt = 0; attempt < kThreadUpdateRetryCount; ++attempt)
		{
			hThread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_SET_CONTEXT |
				THREAD_QUERY_INFORMATION | THREAD_QUERY_LIMITED_INFORMATION,
				FALSE, threadId);
			if (hThread)
			{
				if (attempt != 0)
					++transaction.retried_threads;

				return true;
			}

			const DWORD openErr = GetLastError();
			if (IsIgnorableThreadError(openErr))
			{
				++transaction.skipped_threads;
				if (attempt != 0)
					++transaction.retried_threads;

				if (openErr == ERROR_INVALID_PARAMETER)
					++transaction.open_invalid_parameter_skips;
				else
					++transaction.open_invalid_handle_skips;

				return false;
			}

			if (openErr == ERROR_ACCESS_DENIED)
			{
				if (attempt + 1 < kThreadUpdateRetryCount)
				{
					Sleep(kThreadUpdateRetryDelayMs);
					continue;
				}

				++transaction.retried_threads;
				++transaction.skipped_threads;
				++transaction.open_access_denied_skips;
				return false;
			}

			transaction.failure_kind = TransactionFailureKind::OpenThread;
			transaction.failure_thread_id = threadId;
			transaction.failure_error = static_cast<LONG>(openErr);
			return false;
		}

		return false;
	}

	bool TryUpdateThreadForTransaction(const DWORD threadId, HANDLE hThread, TransactionContext& transaction)
	{
		for (int attempt = 0; attempt < kThreadUpdateRetryCount; ++attempt)
		{
			const LONG updateErr = DetourUpdateThread(hThread);
			if (updateErr == NO_ERROR)
			{
				if (attempt != 0)
					++transaction.retried_threads;

				return true;
			}

			if (IsIgnorableThreadError(static_cast<DWORD>(updateErr)))
			{
				++transaction.skipped_threads;
				if (attempt != 0)
					++transaction.retried_threads;

				if (updateErr == ERROR_INVALID_PARAMETER)
					++transaction.update_invalid_parameter_skips;
				else
					++transaction.update_invalid_handle_skips;

				return false;
			}

			if (updateErr == ERROR_ACCESS_DENIED)
			{
				DWORD exitCode = STILL_ACTIVE;
				if (GetExitCodeThread(hThread, &exitCode) && exitCode != STILL_ACTIVE)
				{
					++transaction.skipped_threads;

					if (attempt != 0)
						++transaction.retried_threads;

					++transaction.terminating_thread_skips;

					return false;
				}

				if (attempt + 1 < kThreadUpdateRetryCount)
				{
					Sleep(kThreadUpdateRetryDelayMs);
					continue;
				}

				++transaction.retried_threads;
				++transaction.skipped_threads;
				++transaction.update_access_denied_skips;
				return false;
			}

			transaction.failure_kind = TransactionFailureKind::UpdateThread;
			transaction.failure_thread_id = threadId;
			transaction.failure_error = updateErr;
			return false;
		}

		return false;
	}

	bool ShouldRetryTransaction(const TransactionContext& transaction, const LONG operationError)
	{
		if (transaction.failure_kind == TransactionFailureKind::Operation)
			return operationError == ERROR_ACCESS_DENIED;

		if (transaction.failure_kind == TransactionFailureKind::Commit)
			return transaction.failure_error == ERROR_ACCESS_DENIED;

		return false;
	}

	// Opens every other thread of the process. Nothing is suspended yet, so allocating, waiting and logging are safe here
	bool OpenAllThreads(TransactionContext& transaction)
	{
		const DWORD selfId = GetCurrentThreadId();
		const HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
		if (hSnap == INVALID_HANDLE_VALUE)
		{
			transaction.failure_kind = TransactionFailureKind::Snapshot;
			transaction.failure_error = static_cast<LONG>(GetLastError());
			Log::GetLog()->error("CreateToolhelp32Snapshot failed (err={})", transaction.failure_error);
			return false;
		}

		const UniqueHandle snapshot(hSnap);

		THREADENTRY32 te{ sizeof(te) };
		if (!Thread32First(snapshot.get(), &te))
		{
			transaction.failure_kind = TransactionFailureKind::Enumeration;
			transaction.failure_error = static_cast<LONG>(GetLastError());
			Log::GetLog()->error("Thread32First failed (err={})", transaction.failure_error);
			return false;
		}

		do
		{
			if (te.th32OwnerProcessID != GetCurrentProcessId() || te.th32ThreadID == selfId)
				continue;

			HANDLE hThread = nullptr;
			if (!TryOpenThreadForTransaction(te.th32ThreadID, hThread, transaction))
			{
				if (transaction.failure_kind != TransactionFailureKind::None)
					return false;

				continue;
			}

			transaction.threads.push_back(ThreadHandle{ te.th32ThreadID, UniqueHandle(hThread) });
		} while (Thread32Next(snapshot.get(), &te));

		return true;
	}

	// Suspends the opened threads. From here until the transaction ends a suspended thread may own the heap or logger
	// lock, so our own code must not allocate or log (Detours itself still allocates a small record per thread)
	bool SuspendThreads(TransactionContext& transaction)
	{
		for (const auto& thread : transaction.threads)
		{
			if (!TryUpdateThreadForTransaction(thread.id, thread.handle.get(), transaction)
				&& transaction.failure_kind != TransactionFailureKind::None)
				return false;
		}

		return true;
	}

	// Aborts the pending Detours transaction, which also resumes its threads, unless it was committed
	class TransactionGuard
	{
	public:
		TransactionGuard() = default;
		TransactionGuard(const TransactionGuard&) = delete;
		TransactionGuard& operator=(const TransactionGuard&) = delete;

		~TransactionGuard()
		{
			if (pending_)
				DetourTransactionAbort();
		}

		LONG Commit()
		{
			const LONG err = DetourTransactionCommit();
			pending_ = err != NO_ERROR;
			return err;
		}

	private:
		bool pending_{true};
	};

	std::string ModuleName(HMODULE hModule)
	{
		if (!hModule)
			return "<unknown>";

		char path[MAX_PATH]{};
		if (!GetModuleFileNameA(hModule, path, MAX_PATH))
			return "<unknown>";

		const std::string full(path);
		const auto slash = full.find_last_of("\\/");
		std::string name = (slash != std::string::npos) ? full.substr(slash + 1) : full;

		const auto dot = name.rfind('.');
		if (dot != std::string::npos)
			name.erase(dot);

		return name;
	}

	bool RunTransaction(auto fn, TransactionContext& transaction, const bool* operationSucceeded = nullptr)
	{
		if (!OpenAllThreads(transaction))
			return false;

		if (DetourTransactionBegin() != NO_ERROR)
		{
			Log::GetLog()->error("DetourTransactionBegin failed");
			return false;
		}

		LONG err = NO_ERROR;
		{
			TransactionGuard guard;

			if (!SuspendThreads(transaction))
				return false;

			fn();

			if (operationSucceeded && !*operationSucceeded)
			{
				transaction.failure_kind = TransactionFailureKind::Operation;
				return false;
			}

			err = guard.Commit();
		}

		// Logged once the threads are running again
		if (err != NO_ERROR)
		{
			transaction.failure_kind = TransactionFailureKind::Commit;
			transaction.failure_error = err;
			Log::GetLog()->error("DetourTransactionCommit failed (err={})", err);
			return false;
		}

		return true;
	}
}

namespace API
{
	Hooks::Hooks()
	{
		DetourSetRetainRegions(TRUE);

		extended_debug_ = AsaApi::Config::Value(AsaApi::Config::Settings(), "ExtendedDebug", false);
	}

	Hooks::Thunk* Hooks::AllocateThunk(LPVOID destination)
	{
		constexpr size_t page_size = 4096;

		if (thunk_page_ == nullptr || thunk_page_used_ + sizeof(Thunk) > page_size)
		{
			thunk_page_ = static_cast<BYTE*>(VirtualAlloc(nullptr, page_size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
			thunk_page_used_ = 0;

			if (thunk_page_ == nullptr)
				return nullptr;
		}

		auto* thunk = reinterpret_cast<Thunk*>(thunk_page_ + thunk_page_used_);
		thunk_page_used_ += sizeof(Thunk);

		constexpr BYTE code[8] = {0xFF, 0x25, 0x02, 0x00, 0x00, 0x00, 0xCC, 0xCC};
		memcpy(thunk->code, code, sizeof(code));
		thunk->destination = destination;

		FlushInstructionCache(GetCurrentProcess(), thunk, sizeof(Thunk));

		return thunk;
	}

	void Hooks::SetThunkDestination(Thunk* thunk, LPVOID destination)
	{
		InterlockedExchangePointer(&thunk->destination, destination);
	}

	void Hooks::Relink(Target& target)
	{
		// Oldest first: each hook's original leads to the hook registered before it
		LPVOID next = target.trampoline;
		for (const auto& hook : target.hooks)
		{
			SetThunkDestination(hook->thunk, next);
			next = hook->detour;
		}

		SetThunkDestination(target.entry, next);
	}

	void Hooks::RetireThunk(Target& target, const Hook& removed)
	{
		// The removed hook's stub stays usable: its plugin may still call its original. Stubs retired earlier that lead
		// to this detour now skip it, so none is left pointing into a plugin that is about to be freed
		LPVOID const next = removed.thunk->destination;
		for (Thunk* thunk : target.retired)
		{
			if (thunk->destination == removed.detour)
				SetThunkDestination(thunk, next);
		}

		target.retired.push_back(removed.thunk);
	}

	std::string Hooks::ChainSnapshot(const Target& target) const
	{
		if (target.hooks.empty())
			return "0 hooks: <empty>";

		// Newest first, the order they run in
		std::string chain = std::to_string(target.hooks.size()) + " hooks: ";
		for (auto iter = target.hooks.rbegin(); iter != target.hooks.rend(); ++iter)
		{
			char detour_address[24];
			std::snprintf(detour_address, sizeof(detour_address), "0x%llX",
				static_cast<unsigned long long>(reinterpret_cast<ULONG_PTR>((*iter)->detour)));
			if (iter != target.hooks.rbegin())
				chain += " -> ";
			chain += '[';
			chain += ModuleName((*iter)->owner);
			chain += '(';
			chain += detour_address;
			chain += ")]";
		}

		return chain;
	}

	bool Hooks::AttachTarget(Target& target, Hook& hook)
	{
		target.entry = AllocateThunk(hook.detour);
		if (target.entry == nullptr)
		{
			Log::GetLog()->error("[{}] Failed to allocate hook memory for {}", ModuleName(hook.owner), hook.name);
			return false;
		}

		LPVOID const previous_original = *hook.original;
		TransactionContext transaction;
		LONG attachErr = NO_ERROR;
		bool ok = false;

		for (int attempt = 0; attempt < kTransactionRetryCount; ++attempt)
		{
			transaction.Reset();
			transaction.attempts = static_cast<std::size_t>(attempt + 1);

			bool attachSucceeded = true;
			attachErr = NO_ERROR;
			LPVOID pointer = target.address;
			PDETOUR_TRAMPOLINE trampoline = nullptr;

			ok = RunTransaction([&]()
				{
					attachErr = DetourAttachEx(&pointer, target.entry, &trampoline, nullptr, nullptr);
					if (attachErr != NO_ERROR || trampoline == nullptr)
					{
						attachSucceeded = false;
						return;
					}

					// The trampoline is usable before the commit; the hook's original must be set before the
					// engine can call into the entry stub
					target.trampoline = trampoline;
					SetThunkDestination(hook.thunk, trampoline);
					*hook.original = hook.thunk;
				}, transaction, &attachSucceeded);

			if (ok)
				break;

			target.trampoline = nullptr;
			*hook.original = previous_original;

			if (attempt + 1 >= kTransactionRetryCount || !ShouldRetryTransaction(transaction, attachErr))
				break;

			Sleep(kTransactionRetryDelayMs);
		}

		if (!ok)
		{
			if (attachErr != NO_ERROR)
				Log::GetLog()->error("[{}] Hook failed for {} (DetourAttach err={}, {})", ModuleName(hook.owner), hook.name, attachErr, DescribeTransactionFailure(transaction));
			else
				Log::GetLog()->error("[{}] Hook failed for {} ({})", ModuleName(hook.owner), hook.name, DescribeTransactionFailure(transaction));
		}

		return ok;
	}

	bool Hooks::SetHookInternal(const std::string& func_name, LPVOID detour, LPVOID* original)
	{
		HMODULE hOwner = nullptr;
		GetModuleHandleExW(
			GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
			GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
			reinterpret_cast<LPCWSTR>(detour),
			&hOwner);

		return SetHookInternalImpl(func_name, detour, original, hOwner);
	}

	bool Hooks::SetHookInternalImpl(const std::string& func_name, LPVOID detour, LPVOID* original, HMODULE hOwner)
	{
		const LPVOID address = Offsets::Get().GetAddress(func_name);
		if (address == nullptr)
		{
			Log::GetLog()->error("[{}] {} does not exist", ModuleName(hOwner), func_name);
			return false;
		}

		if (detour == nullptr || original == nullptr)
		{
			Log::GetLog()->error("[{}] Invalid detour or original for {}", ModuleName(hOwner), func_name);
			return false;
		}

		std::lock_guard lock(mutex_);

		// An original slot belongs to one registration; registering the same hook twice is a no-op
		for (const auto& [registered_address, registered_target] : targets_)
		{
			for (const auto& existing : registered_target.hooks)
			{
				if (registered_address == address && existing->detour == detour && existing->original == original)
					return true;

				if (existing->original == original || (registered_address == address && existing->detour == detour))
				{
					Log::GetLog()->error("[{}] Conflicting hook registration for {} (already registered for {})",
						ModuleName(hOwner), func_name, existing->name);
					return false;
				}
			}
		}

		auto& target = targets_[address];
		for (const auto& existing : target.hooks)
		{
			if (existing->name != func_name)
			{
				Log::GetLog()->warn("{} has the same address as {}, the hooks share one chain", func_name, existing->name);
				break;
			}
		}

		auto hook = std::make_shared<Hook>(Hook{func_name, detour, original, hOwner, nullptr});
		target.hooks.reserve(target.hooks.size() + 1);
		hook->thunk = AllocateThunk(target.hooks.empty() ? target.trampoline : target.hooks.back()->detour);
		if (hook->thunk == nullptr)
		{
			Log::GetLog()->error("[{}] Failed to allocate hook memory for {}", ModuleName(hOwner), func_name);
			if (target.trampoline == nullptr)
				targets_.erase(address);
			return false;
		}

		if (target.trampoline == nullptr)
		{
			// First hook on this function: detour it once, to the entry stub
			target.address = address;
			if (!AttachTarget(target, *hook))
			{
				targets_.erase(address);
				return false;
			}
		}
		else
		{
			// The new hook runs first; its original is set before the entry stub points at it
			*original = hook->thunk;
		}

		target.hooks.push_back(hook);
		hook->diagnosticSlot = CrashDiagnostics::TrackDetour(detour, hOwner, func_name);
		Relink(target);

		if (extended_debug_)
			Log::GetLog()->info("[{}] Hook installed for {} | chain: {}", ModuleName(hOwner), func_name, ChainSnapshot(target));

		return true;
	}

	bool Hooks::DisableHook(const std::string& func_name, LPVOID detour)
	{
		std::lock_guard lock(mutex_);

		Target* target = nullptr;
		std::vector<std::shared_ptr<Hook>>::iterator iter;

		const auto find_in = [&](Target& candidate, bool match_name)
			{
				const auto found = std::find_if(candidate.hooks.begin(), candidate.hooks.end(),
					[&](const std::shared_ptr<Hook>& hook)
					{
						return hook->detour == detour && (!match_name || hook->name == func_name);
					});

				if (found != candidate.hooks.end())
				{
					target = &candidate;
					iter = found;
				}
			};

		if (Offsets::Get().HasOffset(func_name))
		{
			const auto target_iter = targets_.find(Offsets::Get().GetAddress(func_name));
			if (target_iter != targets_.end())
				find_in(target_iter->second, false);
		}

		if (target == nullptr)
		{
			for (auto& [address, candidate] : targets_)
			{
				find_in(candidate, true);
				if (target != nullptr)
					break;
			}
		}

		if (target == nullptr)
		{
			if (extended_debug_)
				Log::GetLog()->warn("DisableHook: no hook on {} with detour 0x{:X}", func_name, reinterpret_cast<ULONG_PTR>(detour));
			return false;
		}

		const HMODULE owner = (*iter)->owner;

		// Nothing is detached: the engine function stays detoured to the entry stub, and the removed hook's
		// stub keeps leading to the rest of the chain
		RetireThunk(*target, **iter);
		CrashDiagnostics::UntrackDetour((*iter)->diagnosticSlot);
		target->hooks.erase(iter);
		Relink(*target);

		if (extended_debug_)
			Log::GetLog()->info("[{}] Hook removed for {} | chain: {}", ModuleName(owner), func_name, ChainSnapshot(*target));

		return true;
	}

	void Hooks::DisableAllHooksFromModule(HMODULE hModule)
	{
		if (!hModule)
			return;

		std::lock_guard lock(mutex_);

		for (auto& [address, target] : targets_)
		{
			for (auto iter = target.hooks.begin(); iter != target.hooks.end();)
			{
				if ((*iter)->owner != hModule)
				{
					++iter;
					continue;
				}

				if (extended_debug_)
					Log::GetLog()->info("[{}] Auto-disabling hook for {} (module unloading)", ModuleName(hModule), (*iter)->name);

				// Relinked one at a time, so each stub is retired with a destination that is still in the chain
				RetireThunk(target, **iter);
				CrashDiagnostics::UntrackDetour((*iter)->diagnosticSlot);
				iter = target.hooks.erase(iter);
				Relink(target);
			}
		}
	}
} // namespace API

AsaApi::IHooks& AsaApi::GetHooks()
{
	return reinterpret_cast<IHooks&>(*API::game_api->GetHooks());
}
