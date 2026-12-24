// UnloadFailProbe: fails to load or unload on request, to check that the API copes. Test servers only. See README.md.
#include <API/ARK/Ark.h>
#include <Logger/Logger.h>
#include <Tools.h>

#include <fstream>
#include <stdexcept>
#include <string>

namespace
{
	std::string ModePath()
	{
		return AsaApi::Tools::GetCurrentDir() + "/ArkApi/Plugins/UnloadFailProbe/mode.txt";
	}

	std::string ReadMode()
	{
		std::string mode;
		std::ifstream(ModePath()) >> mode;
		return mode;
	}
}

extern "C" __declspec(dllexport) void Plugin_Init()
{
	Log::Get().Init("UnloadFailProbe");

	const std::string mode = ReadMode();
	Log::GetLog()->info("Plugin_Init, mode '{}'", mode);

	if (mode == "init")
	{
		// Once only, so the old version can be loaded again
		std::ofstream(ModePath(), std::ios::trunc) << "ok\n";
		throw std::runtime_error("UnloadFailProbe fails to load on purpose");
	}
}

extern "C" __declspec(dllexport) void Plugin_Unload()
{
	const std::string mode = ReadMode();
	Log::GetLog()->info("Plugin_Unload, mode '{}'", mode);

	if (mode == "unload")
		throw std::runtime_error("UnloadFailProbe fails to unload on purpose");
	if (mode == "unload-int")
		throw 42; // not a std::exception
}
