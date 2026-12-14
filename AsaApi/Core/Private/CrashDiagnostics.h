#pragma once

#include <Windows.h>

#include <cstdint>
#include <filesystem>
#include <string_view>

// When the server crashes, appends what AsaApi knows about the crashing thread to logs/AsaApiCrashContext.log:
// the plugin callback or load step that was running, the exception, and a stack where frames that land in a
// plugin's hook detour are labelled with the plugin and the hooked function.
// Runs inside the engine's own crash handler (Global.ReportCrash) and then hands over to it unchanged.
namespace API::CrashDiagnostics
{
	// Marks what the current thread is doing for a crash report. The labels must stay alive for the scope.
	class Activity
	{
	public:
		Activity(std::string_view kind, HMODULE owner, std::string_view plugin = {},
		         std::string_view callback = {}, uint64_t id = 0) noexcept
			: kind(kind), owner(owner), plugin(plugin), callback(callback), id(id), previous(current_)
		{
			current_ = this;
		}

		~Activity() { current_ = previous; }
		Activity(const Activity&) = delete;
		Activity& operator=(const Activity&) = delete;

		static const Activity* Current() noexcept { return current_; }

		const std::string_view kind;
		const HMODULE owner;
		const std::string_view plugin;
		const std::string_view callback;
		const uint64_t id;
		const Activity* const previous;

	private:
		inline static thread_local const Activity* current_ = nullptr;
	};

	enum class Status
	{
		Enabled,
		Disabled,      // CrashDiagnostics is false in config.json
		MissingSymbol, // the offsets cache has no Global.ReportCrash
		OpenFailed,    // the log file could not be opened
		HookFailed     // the hook could not be installed
	};

	using InstallHook = bool (*)(LPVOID detour, LPVOID* original);

	// Kept free of other AsaApi code so the stand-alone test can build it on its own.
	Status Initialize(bool enabled, bool symbol_exists, const std::filesystem::path& log_file,
	                  InstallHook install) noexcept;

	// Both are no-ops while diagnostics are off. Callers serialise neither; the index has its own lock.
	int TrackDetour(LPVOID detour, HMODULE owner, std::string_view target) noexcept;
	void UntrackDetour(int slot) noexcept;
}
