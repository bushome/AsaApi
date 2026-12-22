#pragma once

#include <IHooks.h>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#include <windows.h>

namespace API
{
	// Each hooked engine function is detoured once, to an entry stub owned by AsaApi, and stays detoured.
	// Every registered hook gets its own stub as its "original"; the stubs are chained newest to oldest,
	// ending at the engine's trampoline. Adding or removing a hook only repoints stubs, so the other hooks
	// on that function stay in place, no plugin's original changes, and no code a running call may still be
	// using is freed.
	class Hooks : public AsaApi::IHooks
	{
	public:
		Hooks();

		Hooks(const Hooks&) = delete;
		Hooks(Hooks&&) = delete;
		Hooks& operator=(const Hooks&) = delete;
		Hooks& operator=(Hooks&&) = delete;

		~Hooks() override = default;

		bool SetHookInternal(const std::string& func_name, LPVOID detour, LPVOID* original) override;

		bool DisableHook(const std::string& func_name, LPVOID detour) override;

		// Removes every hook whose detour lives in the given module (called when a plugin unloads)
		void DisableAllHooksFromModule(HMODULE hModule);

	private:
		// jmp qword ptr [rip+2]; int3; int3; dq destination
		struct Thunk
		{
			BYTE code[8];
			LPVOID destination;
		};

		struct Hook
		{
			std::string name;
			LPVOID detour;
			LPVOID* original;
			HMODULE owner;
			Thunk* thunk;
			int diagnosticSlot{-1}; // CrashDiagnostics index entry, -1 when not tracked
		};

		// Hooks run from the back (newest) to the front; the front one's stub leads to the engine trampoline
		struct Target
		{
			LPVOID address{nullptr};
			LPVOID trampoline{nullptr};
			Thunk* entry{nullptr};
			std::vector<std::shared_ptr<Hook>> hooks;
			std::vector<Thunk*> retired; // stubs of removed hooks, kept leading to hooks that still exist
		};

		bool SetHookInternalImpl(const std::string& func_name, LPVOID detour, LPVOID* original, HMODULE owner);
		Thunk* AllocateThunk(LPVOID destination);
		static void SetThunkDestination(Thunk* thunk, LPVOID destination);
		static void Relink(Target& target);
		static void RetireThunk(Target& target, const Hook& removed);
		bool AttachTarget(Target& target, Hook& hook);
		std::string ChainSnapshot(const Target& target) const;

		// Stubs are never freed: a call that started before a hook was removed may still pass through its stub
		std::unordered_map<LPVOID, Target> targets_;
		BYTE* thunk_page_{nullptr};
		size_t thunk_page_used_{0};

		std::mutex mutex_;
		bool extended_debug_ = false;
	};
} // namespace API
