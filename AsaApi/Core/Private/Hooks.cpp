#include "Hooks.h"
#include <string>
#include <Logger/Logger.h>
#include "Offsets.h"
#include "IBaseApi.h"
#include "detours/detours.h"
#include <windows.h>
#include <mutex>
#include <algorithm>
#include <cstdio>
#include <memory>
#include <vector>
#include <Tools.h>
#include "ApiConfig.h"
#include "CrashDiagnostics.h"

namespace
{
	// ERROR_ACCESS_DENIED is retried, as upstream does since 1.21
	constexpr int kAttachRetryCount = 3;
	constexpr DWORD kAttachRetryDelayMs = 15;

	// Aborts the pending Detours transaction unless it was committed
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
			const LONG error = DetourTransactionCommit();
			pending_ = error != NO_ERROR;
			return error;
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

		// Only the installing thread takes part. Suspending the other threads could deadlock with a plugin that
		// suspends threads itself, such as a profiler, or with a suspended thread that owned the heap lock
		const auto attach = [&]() -> LONG
			{
				LONG error = DetourTransactionBegin();
				if (error != NO_ERROR)
					return error;

				TransactionGuard transaction;

				error = DetourUpdateThread(GetCurrentThread());
				if (error != NO_ERROR)
					return error;

				LPVOID pointer = target.address;
				PDETOUR_TRAMPOLINE trampoline = nullptr;
				error = DetourAttachEx(&pointer, target.entry, &trampoline, nullptr, nullptr);
				if (error != NO_ERROR)
					return error;
				if (trampoline == nullptr)
					return ERROR_INVALID_FUNCTION;

				// The trampoline is usable before the commit; the hook's original must be set before the
				// engine can call into the entry stub
				target.trampoline = trampoline;
				SetThunkDestination(hook.thunk, trampoline);
				*hook.original = hook.thunk;

				return transaction.Commit();
			};

		LONG error = NO_ERROR;
		for (int attempt = 0; attempt < kAttachRetryCount; ++attempt)
		{
			if (attempt != 0)
				Sleep(kAttachRetryDelayMs);

			error = attach();
			if (error == NO_ERROR)
				return true;

			target.trampoline = nullptr;
			*hook.original = previous_original;

			if (error != ERROR_ACCESS_DENIED)
				break;
		}

		Log::GetLog()->error("[{}] Hook failed for {} (err={})", ModuleName(hook.owner), hook.name, error);
		return false;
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
