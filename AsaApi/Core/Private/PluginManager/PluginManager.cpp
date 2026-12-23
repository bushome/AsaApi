#include "PluginManager.h"

#include <array>
#include <filesystem>
#include <fstream>
#include <sstream>

#include <Logger/Logger.h>
#include "Tools.h"

#include "../IBaseApi.h"
#include "../Commands.h"
#include "../Hooks.h"
#include <Timer.h>
#include "../Ark/ApiUtils.h"
#include "EssentialPlugins.h"
#include "Requests.h"
#include "../ApiConfig.h"
#include "../CrashDiagnostics.h"

namespace
{
	// True if the calling thread will return into the module, e.g. one of the plugin's hooks passed on the call that
	// led here. Freeing the DLL then would crash the server as soon as that call returns.
	bool IsRunningOnThisThread(HMODULE module)
	{
		std::array<void*, 256> frames{};
		DWORD skip = 0;

		while (true)
		{
			const USHORT count = RtlCaptureStackBackTrace(skip, static_cast<DWORD>(frames.size()), frames.data(), nullptr);
			for (USHORT i = 0; i < count; ++i)
			{
				HMODULE owner = nullptr;
				if (GetModuleHandleExW(
						GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
						static_cast<LPCWSTR>(frames[i]), &owner)
					&& owner == module)
					return true;
			}

			if (count < frames.size())
				return false;

			skip += count;
		}
	}
}

namespace API
{
	PluginManager& PluginManager::Get()
	{
		static PluginManager instance;
		return instance;
	}

	void PluginManager::LoadAllPlugins()
	{
		namespace fs = std::filesystem;

		const std::string dir_path = Tools::GetCurrentDir() + "/" + game_api->GetApiName() + "/Plugins";

		EssentialPlugins::BeginWebhookReport();

		for (const auto& dir_name : fs::directory_iterator(dir_path))
		{
			const auto& path = dir_name.path();
			if (!is_directory(path))
			{
				continue;
			}

			const auto filename = path.filename().stem().generic_string();

			const std::string dir_file_path = Tools::GetCurrentDir() + "/" + game_api->GetApiName() + "/Plugins/" +
				filename;
			const std::string full_dll_path = dir_file_path + "/" + filename + ".dll";
			const std::string new_full_dll_path = dir_file_path + "/" + filename + ".dll.ArkApi";

			try
			{
				// Loads the new .dll.ArkApi if it exists on startup as well
				if (fs::exists(new_full_dll_path))
				{
					copy_file(new_full_dll_path, full_dll_path, fs::copy_options::overwrite_existing);
					fs::remove(new_full_dll_path);
				}

				if (EssentialPlugins::ShouldSkipQuarantined(full_dll_path))
					continue;

				std::stringstream stream;

				std::shared_ptr<Plugin>& plugin = LoadPlugin(filename);

				stream << "Loaded plugin " << (plugin->full_name.empty() ? plugin->name : plugin->full_name) << " V" <<
					plugin->version << " (" << plugin->description << ")";

				Log::GetLog()->info(stream.str());
			}
			catch (const std::exception& error)
			{
				Log::GetLog()->warn("({}) {}", __FUNCTION__, error.what());
			}
		}

		EssentialPlugins::SendWebhookReport();

		CheckPluginsDependencies();

		// Set auto plugins reloading
		const nlohmann::json& settings = AsaApi::Config::Settings();

		enable_plugin_reload_ = AsaApi::Config::Value(settings, "AutomaticPluginReloading", false);
		if (enable_plugin_reload_)
		{
			reload_sleep_seconds_ = AsaApi::Config::Value(settings, "AutomaticPluginReloadSeconds", 5);
			save_world_before_reload_ = AsaApi::Config::Value(settings, "SaveWorldBeforePluginReload", true);
		}

		Log::GetLog()->info("Loaded all plugins\n");
	}

	std::shared_ptr<Plugin>& PluginManager::LoadPlugin(const std::string& plugin_name) noexcept(false)
	{
		namespace fs = std::filesystem;

		const std::string dir_path = Tools::GetCurrentDir() + "/" + game_api->GetApiName() + "/Plugins/" + plugin_name;
		const std::string full_dll_path = dir_path + "/" + plugin_name + ".dll";

		if (!fs::exists(full_dll_path))
		{
			throw std::runtime_error("Plugin " + plugin_name + " does not exist");
		}

		if (IsPluginLoaded(plugin_name))
		{
			throw std::runtime_error("Plugin " + plugin_name + " was already loaded");
		}

		// LoadLibrary would hand back the copy still in memory without running it again
		if (retained_plugins_.count(plugin_name) != 0)
		{
			throw std::runtime_error("Plugin " + plugin_name + " is still in memory from an earlier unload (an async timer "
				"callback hadn't finished). Restart the server to load it again.");
		}

		auto plugin_info = ReadPluginInfo(plugin_name);

		// Check version
		const auto required_version = static_cast<float>(plugin_info["MinApiVersion"]);
		if (required_version != .0f && game_api->GetVersion() < required_version)
		{
			throw std::runtime_error("Plugin " + plugin_name + " requires newer API version!");
		}

		// Built before the DLL is loaded: after Plugin_Init has run, a bad PluginInfo.json value or a failed allocation
		// would leave the plugin running but unknown to the API
		auto plugin = std::make_shared<Plugin>(nullptr, plugin_name, plugin_info["FullName"],
			plugin_info["Description"], plugin_info["Version"],
			plugin_info["MinApiVersion"],
			plugin_info["Dependencies"],
			plugin_info.value("PreventUnloading", false));
		loaded_plugins_.reserve(loaded_plugins_.size() + 1);

		if (!dll_search_initialized_)
		{
			SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS | LOAD_LIBRARY_SEARCH_USER_DIRS);
			dll_search_initialized_ = true;
		}

		{
			std::wstring wdir(dir_path.begin(), dir_path.end());
			DLL_DIRECTORY_COOKIE cookie = AddDllDirectory(wdir.c_str());
			if (cookie)
			{
				dll_dir_cookies_[plugin_name] = cookie;
			}
			else
			{
				Log::GetLog()->warn("AddDllDirectory failed for '{}' (error {})", dir_path, GetLastError());
			}
		}

		std::wstring wfull(full_dll_path.begin(), full_dll_path.end());
		HINSTANCE h_module = nullptr;
		{
			EssentialPlugins::LibraryLoadGuard library_guard;
			const CrashDiagnostics::Activity activity("DLL load", nullptr, plugin_name);
			h_module = LoadLibraryExW(wfull.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DEFAULT_DIRS | LOAD_LIBRARY_SEARCH_USER_DIRS);
		}
		if (h_module == nullptr)
		{
			const DWORD error_code = GetLastError();
			ReleaseDllDirectory(plugin_name);
			throw std::runtime_error(
				"Failed to load plugin - " + plugin_name + "\nError code: " + std::to_string(error_code));
		}

		plugin->h_module = h_module;

		// Calls Plugin_Init (if found) after loading DLL
		// Note: DllMain callbacks during LoadLibrary is load-locked so we cannot do things like WaitForMultipleObjects on threads
		// Note: the pointer type must keep C++ linkage, an extern "C" type would let /EHc assume it cannot throw and elide the catch below
		using pfnPluginInit = void(__fastcall*)();
		// Through void* to say the conversion from FARPROC is intended (C4191)
		const auto pfn_init = reinterpret_cast<pfnPluginInit>(reinterpret_cast<void*>(GetProcAddress(h_module, "Plugin_Init")));
		if (pfn_init != nullptr)
		{
			EssentialPlugins::PluginLoadGuard load_guard(plugin_name);

			bool init_threw = false;
			std::string init_error;

			try
			{
				const CrashDiagnostics::Activity activity("plugin init", h_module, plugin_name);
				pfn_init();
			}
			catch (const std::exception& error)
			{
				// error.what() can point into the plugin image, copy it before FreeLibrary
				init_threw = true;
				init_error = error.what();
			}
			catch (...)
			{
				init_threw = true;
			}

			const auto failure = load_guard.TakeFailure();
			if (init_threw || !failure.symbol.empty())
			{
				EvictFailedPlugin(h_module, plugin_name, full_dll_path);

				if (!failure.symbol.empty())
				{
					const std::string message = "Skipped plugin " + plugin_name + " - missing "
						+ EssentialPlugins::SymbolKindName(failure.kind) + " '" + failure.symbol + "' (not in EssentialPlugins)";
					EssentialPlugins::SendWebhookMessage(message);

					throw std::runtime_error(message);
				}

				if (!init_error.empty())
					throw std::runtime_error("Plugin " + plugin_name + " failed in Plugin_Init - " + init_error);

				throw std::runtime_error("Plugin " + plugin_name + " failed in Plugin_Init");
			}
		}

		EssentialPlugins::ClearCrashMarker(dir_path);

		return loaded_plugins_.emplace_back(std::move(plugin));
	}

	void PluginManager::UnloadPlugin(const std::string& plugin_name) noexcept(false)
	{
		namespace fs = std::filesystem;

		const auto iter = FindPlugin(plugin_name);
		if (iter == loaded_plugins_.end())
		{
			throw std::runtime_error("Plugin " + plugin_name + " is not loaded");
		}

		if ((*iter)->prevent_unloading)
		{
			throw std::runtime_error("unloading is disabled (PreventUnloading=true)");
		}

		const std::string dir_path = Tools::GetCurrentDir() + "/" + game_api->GetApiName() + "/Plugins/" + plugin_name;
		const std::string full_dll_path = dir_path + "/" + plugin_name + ".dll";

		if (!fs::exists(full_dll_path.c_str()))
		{
			throw std::runtime_error("Plugin " + plugin_name + " does not exist");
		}

		// Checked before Plugin_Unload, so a refused plugin keeps working
		if (IsRunningOnThisThread((*iter)->h_module))
		{
			throw std::runtime_error("Plugin " + plugin_name + " is handling the call that asked for the unload (one of its "
				"hooks is still running), so it can't be unloaded this way. Use the other of RCON or the in-game console, "
				"or restart the server.");
		}

		// Calls Plugin_Unload (if found) just before unloading DLL to let DLL gracefully clean up
		// Note: DllMain callbacks during FreeLibrary is load-locked so we cannot do things like WaitForMultipleObjects on threads
		using pfnPluginUnload = void(__fastcall*)();
		const auto pfn_unload = reinterpret_cast<pfnPluginUnload>(reinterpret_cast<void*>(GetProcAddress((*iter)->h_module, "Plugin_Unload")));
		if (pfn_unload != nullptr)
		{
			const CrashDiagnostics::Activity activity("plugin unload", (*iter)->h_module, plugin_name);
			pfn_unload();
		}

		CleanupModuleArtifacts((*iter)->h_module, full_dll_path);

		if (WaitForAsyncTimers(plugin_name, full_dll_path))
		{
			EssentialPlugins::LibraryLoadGuard library_guard;
			if (!FreeLibrary((*iter)->h_module))
			{
				throw std::runtime_error(
					"Failed to unload plugin - " + plugin_name + "\nError code: " + std::to_string(GetLastError()));
			}
		}

		ReleaseDllDirectory(plugin_name);

		loaded_plugins_.erase(remove(loaded_plugins_.begin(), loaded_plugins_.end(), *iter), loaded_plugins_.end());
		prevent_unload_warned_plugins_.erase(plugin_name);
	}

	void PluginManager::CleanupModuleArtifacts(HINSTANCE h_module, const std::string& full_dll_path)
	{
		// Cleans up all pending callbacks to prevent a server crash due to stale invocations after the plugin is unloaded.
		API::Requests::Get().UnregisterCallbacksForModule(h_module);

		const FString module_path = FString(full_dll_path).Replace(L"/", L"\\");
		API::Timer::Get().UnloadTimersFromModule(module_path);
		dynamic_cast<AsaApi::ApiUtils&>(*API::game_api->GetApiUtils()).RemoveMessagingManagerInternal(module_path);

		dynamic_cast<AsaApi::Commands&>(*API::game_api->GetCommands()).RemoveAllCommandsFromModule(h_module);

		// Remove all hooks registered by this plugin before freeing its memory,
		// so no live hook target points into the unloaded DLL image.
		dynamic_cast<API::Hooks&>(*API::game_api->GetHooks()).DisableAllHooksFromModule(h_module);
	}

	void PluginManager::EvictFailedPlugin(HINSTANCE h_module, const std::string& plugin_name, const std::string& full_dll_path)
	{
		CleanupModuleArtifacts(h_module, full_dll_path);

		if (WaitForAsyncTimers(plugin_name, full_dll_path))
		{
			EssentialPlugins::LibraryLoadGuard library_guard;
			if (!FreeLibrary(h_module))
				Log::GetLog()->warn("Failed to unload plugin - {}\nError code: {}", plugin_name, GetLastError());
		}

		ReleaseDllDirectory(plugin_name);
	}

	bool PluginManager::WaitForAsyncTimers(const std::string& plugin_name, const std::string& full_dll_path)
	{
		// UnloadTimersFromModule (in CleanupModuleArtifacts) has told the plugin's async timers to stop. A callback
		// that is running finishes first; freeing the DLL under it would crash the server, so wait a few seconds,
		// and if it still hasn't finished, leave the DLL in memory until the server restarts.
		constexpr auto async_timer_unload_wait = std::chrono::seconds(5);

		const FString module_path = FString(full_dll_path).Replace(L"/", L"\\");
		if (API::Timer::Get().WaitForAsyncTimers(module_path, async_timer_unload_wait))
			return true;

		Log::GetLog()->warn("Plugin {}: async timer callbacks did not drain during unload (wait limit {} seconds). The plugin "
			"is unloaded but its DLL stays in memory until the server restarts, so it can't be loaded or updated until then.",
			plugin_name, async_timer_unload_wait.count());
		retained_plugins_.insert(plugin_name);
		return false;
	}

	void PluginManager::ReleaseDllDirectory(const std::string& plugin_name)
	{
		const auto cookieIt = dll_dir_cookies_.find(plugin_name);
		if (cookieIt != dll_dir_cookies_.end())
		{
			RemoveDllDirectory(cookieIt->second);
			dll_dir_cookies_.erase(cookieIt);
		}
	}

	nlohmann::json PluginManager::ReadPluginInfo(const std::string& plugin_name)
	{
		nlohmann::json plugin_info_result({});
		nlohmann::json plugin_info({});

		const std::string dir_path = Tools::GetCurrentDir() + "/" + game_api->GetApiName() + "/Plugins/" + plugin_name;
		const std::string config_path = dir_path + "/PluginInfo.json";

		try
		{
			std::ifstream file{ config_path };
			if (file.is_open())
			{
				file >> plugin_info;
			}

			plugin_info_result["FullName"] = plugin_info.value("FullName", "");
			plugin_info_result["Description"] = plugin_info.value("Description", "No description");
			plugin_info_result["Version"] = plugin_info.value("Version", 1.00f);
			plugin_info_result["MinApiVersion"] = plugin_info.value("MinApiVersion", .0f);
			plugin_info_result["Dependencies"] = plugin_info.value("Dependencies", std::vector<std::string>{});
		}
		catch (const std::exception& error)
		{
			throw std::runtime_error("Plugin " + plugin_name + " was not loaded, its PluginInfo.json has a mistake: " + error.what());
		}

		// A mistake here never kept a plugin from loading
		const auto prevent_unloading = plugin_info.find("PreventUnloading");
		const bool has_value = prevent_unloading != plugin_info.end();
		if (has_value && !prevent_unloading->is_boolean())
		{
			Log::GetLog()->warn("PreventUnloading in PluginInfo.json of {} must be true or false. It is ignored", plugin_name);
		}
		plugin_info_result["PreventUnloading"] = has_value && prevent_unloading->is_boolean() && prevent_unloading->get<bool>();

		return plugin_info_result;
	}

	void PluginManager::CheckPluginsDependencies()
	{
		for (const auto& plugin : loaded_plugins_)
		{
			if (plugin->dependencies.empty())
			{
				continue;
			}

			for (const std::string& dependency : plugin->dependencies)
			{
				if (!IsPluginLoaded(dependency))
				{
					Log::GetLog()->error("'{}' is missing a required plugin dependency: '{}'. The plugin may not function correctly", plugin->name, dependency);
				}
			}
		}
	}

	std::vector<std::shared_ptr<Plugin>>::const_iterator PluginManager::FindPlugin(const std::string& plugin_name)
	{
		const auto iter = std::find_if(loaded_plugins_.begin(), loaded_plugins_.end(),
			[plugin_name](const std::shared_ptr<Plugin>& plugin) -> bool
			{
				return plugin->name == plugin_name;
			});

		return iter;
	}

	bool PluginManager::IsPluginLoaded(const std::string& plugin_name)
	{
		return FindPlugin(plugin_name) != loaded_plugins_.end();
	}

	void PluginManager::DetectPluginChangesTimerCallback()
	{
		auto& pluginManager = Get();

		const time_t now = time(nullptr);
		if (now < pluginManager.next_reload_check_
			|| !pluginManager.enable_plugin_reload_)
		{
			return;
		}

		pluginManager.next_reload_check_ = now + pluginManager.reload_sleep_seconds_;

		pluginManager.DetectPluginChanges();
	}

	void PluginManager::DetectPluginChanges()
	{
		namespace fs = std::filesystem;

		// Prevents saving world multiple times if multiple plugins are queued to be reloaded
		bool save_world = save_world_before_reload_;

		for (const auto& dir_name : fs::directory_iterator(
			Tools::GetCurrentDir() + "/" + game_api->GetApiName() + "/Plugins"))
		{
			const auto& path = dir_name.path();
			if (!is_directory(path))
			{
				continue;
			}

			const auto filename = path.filename().stem().generic_string();

			const std::string plugin_folder = path.generic_string() + "/";

			const std::string plugin_file_path = plugin_folder + filename + ".dll";
			const std::string new_plugin_file_path = plugin_folder + filename + ".dll.ArkApi";

			const auto plugin_iter = FindPlugin(filename);
			if (fs::exists(new_plugin_file_path) && plugin_iter != loaded_plugins_.end())
			{
				// Reads the loaded plugin's flag, not the pending .dll.ArkApi update
				if ((*plugin_iter)->prevent_unloading)
				{
					if (prevent_unload_warned_plugins_.insert(filename).second)
					{
						Log::GetLog()->warn(
							"Plugin '{}' has PreventUnloading=true. "
							"Update pending - restart the server to apply {}.dll.ArkApi.",
							filename, filename);
					}
					continue;
				}

				// Before the world save, which would otherwise repeat on every check
				if (IsRunningOnThisThread((*plugin_iter)->h_module))
				{
					if (prevent_unload_warned_plugins_.insert(filename).second)
					{
						Log::GetLog()->warn(
							"Plugin '{}' hooks the game function this check runs from, so it can't be reloaded automatically. "
							"Update pending - restart the server to apply {}.dll.ArkApi.",
							filename, filename);
					}
					continue;
				}

#ifndef ATLAS_GAME // not on ATLAS
				// Save the world in case the unload/load procedure causes crash
				if (save_world)
				{
					Log::GetLog()->info("Saving world before reloading plugins");
					AsaApi::GetApiUtils().GetShooterGameMode()->SaveWorld(true, true, false);
					Log::GetLog()->info("World saved.");

					save_world = false; // do not save again if multiple plugins are reloaded in this loop
				}
#endif
				try
				{
					UnloadPlugin(filename);
					if (retained_plugins_.contains(filename))
						continue; // Leave the update staged for the next startup.

					copy_file(new_plugin_file_path, plugin_file_path, fs::copy_options::overwrite_existing);
					fs::remove(new_plugin_file_path);

					LoadPlugin(filename);

					Log::GetLog()->info("Reloaded plugin - {}", filename);
				}
				catch (const std::exception& error)
				{
					Log::GetLog()->warn("({}) {}", __FUNCTION__, error.what());
					continue;
				}
			}
		}
	}

} // namespace API