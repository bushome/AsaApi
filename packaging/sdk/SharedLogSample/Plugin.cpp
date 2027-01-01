#include <ICommands.h>
#include <Logger/SharedLog.h>
#include <fmt/format.h>

extern "C" __declspec(dllexport) void Plugin_Init()
{
	constexpr int fmt_major = FMT_VERSION / 10000;
	constexpr int fmt_minor = FMT_VERSION / 100 % 100;
	constexpr int fmt_patch = FMT_VERSION % 100;
	const auto message = fmt::format("Initialized with fmt {}.{}.{}", fmt_major, fmt_minor, fmt_patch);
	AsaApi::Logging::WriteSharedLog(AsaApi::Logging::SharedLogLevel::Info, "SharedLogSample", message);
}

extern "C" __declspec(dllexport) void Plugin_Unload()
{
}
