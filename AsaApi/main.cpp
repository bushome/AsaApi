#include "Logger/Logger.h"
#include "..\Private\IBaseApi.h"
#include "..\Private\Ark\ArkBaseApi.h"
#include "..\Private\ApiConfig.h"
#include "..\Private\ScopedHandle.h"

#include "Tools.h"
#include <filesystem>
#include <tlhelp32.h>
#include <json.hpp>

DWORD GetParentProcessId()
{
	const API::UniqueHandle snapshot = API::OwnHandle(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
	if (!snapshot)
		return 0;

	const DWORD process_id = GetCurrentProcessId();
	PROCESSENTRY32 entry{};
	entry.dwSize = sizeof(entry);

	for (BOOL found = Process32First(snapshot.get(), &entry); found; found = Process32Next(snapshot.get(), &entry))
	{
		if (entry.th32ProcessID == process_id)
			return entry.th32ParentProcessID;
	}

	return 0;
}

bool AttachToParent()
{
	// Runs before the logger exists; a config problem is reported once it does (see Init).
	return AsaApi::Config::Value(AsaApi::Config::Settings(), "AttachToParent", true);
}

void OpenConsole()
{
	DWORD parentProcessId = GetParentProcessId();
	bool attachToParent = AttachToParent();
	if (GetConsoleWindow())
		return;
	if (attachToParent && parentProcessId && AttachConsole(parentProcessId))
		return;
	AllocConsole();
	FILE* p_cout;
	freopen_s(&p_cout, "conout$", "w", stdout);
	SetConsoleOutputCP(CP_UTF8);
}

void DeleteOldLogFiles()
{
	const nlohmann::json& deleteOldLogs = AsaApi::Config::Object(AsaApi::Config::Settings(), "DeleteOldLogs");
	if (!AsaApi::Config::Value(deleteOldLogs, "Enable", false))
		return;

	const std::string folderPath = API::Tools::GetCurrentDir() + "\\logs";
	// MaxAge (hours) sits next to Enable under settings.DeleteOldLogs
	const int maxAgeInSeconds = AsaApi::Config::Value(deleteOldLogs, "MaxAge", 24) * 3600;

	std::error_code iterator_error;
	for (std::filesystem::directory_iterator iterator(folderPath, iterator_error), end;
		!iterator_error && iterator != end; iterator.increment(iterator_error)) {
		const auto& entry = *iterator;
		// The crash context log only grows when the server crashes, so it would usually be past MaxAge
		// by the time someone looks for it. It stays small; delete it by hand if wanted.
		if (entry.path().filename() == "AsaApiCrashContext.log")
			continue;

		std::error_code status_error;
		if (entry.is_regular_file(status_error)) {
			try
			{
				std::filesystem::file_time_type file_time = std::filesystem::last_write_time(entry);
				auto sctp = std::chrono::time_point_cast<std::chrono::system_clock::duration>(file_time - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now());
				std::time_t tt = std::chrono::system_clock::to_time_t(sctp);

				if (std::difftime(std::time(nullptr), tt) > maxAgeInSeconds) {
					std::filesystem::remove(entry.path());

					Log::GetLog()->info("Deleted log file: {}", entry.path().filename().string());
				}
			}
			catch (std::exception& error)
			{
				// Usually a file another server still has open; the others can still go
				Log::GetLog()->warn("Old log file not deleted: {}", error.what());
			}
		}
	}
}

void Init()
{
	namespace fs = std::filesystem;

	OpenConsole();

	const std::string current_dir = API::Tools::GetCurrentDir();

	if (!fs::exists(current_dir + "/logs"))
	{
		fs::create_directory(current_dir + "/logs");
	}

	Log::Get().Init("API");

	if (!AsaApi::Config::LoadProblem().empty())
	{
		if (AsaApi::Config::LoadFailed())
			Log::GetLog()->error(AsaApi::Config::LoadProblem());
		else
			Log::GetLog()->warn(AsaApi::Config::LoadProblem());
	}

	DeleteOldLogFiles();

	API::game_api = std::make_unique<API::ArkBaseApi>();
	API::game_api->Init();
}

extern "C" ARK_API void InitApi()
{
	Init();
}

BOOL APIENTRY DllMain(HMODULE, DWORD ul_reason_for_call, LPVOID)
{
	if (ul_reason_for_call == DLL_PROCESS_DETACH)
	{
		API::game_api.release();
	}

	return 1;
}

