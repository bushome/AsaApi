#pragma once

#include <cstdint>
#include <limits>
#include <string_view>

// The DLL copies the caller's UTF-8 bytes before returning. Lengths exclude any terminator.
// Returns 1 on file write success (including flush for Info and above), or 0 on invalid
// input or a write failure. Console delivery follows the API's AsyncConsoleLog setting.
#ifdef ASAAPI_EXPORTS
extern "C"
#else
extern "C" __declspec(dllimport)
#endif
std::uint32_t __cdecl AsaApiLogMessage(std::uint32_t level,
	const char* plugin_name, std::uint32_t plugin_name_length,
	const char* text, std::uint32_t text_length) noexcept;

namespace AsaApi::Logging
{
	enum class SharedLogLevel : std::uint32_t
	{
		Trace = 0,
		Debug = 1,
		Info = 2,
		Warning = 3,
		Error = 4,
		Critical = 5
	};

	inline bool WriteSharedLog(SharedLogLevel level, std::string_view plugin_name, std::string_view text) noexcept
	{
		constexpr auto max_length = (std::numeric_limits<std::uint32_t>::max)();
		if (plugin_name.size() > max_length || text.size() > max_length)
			return false;

		return AsaApiLogMessage(static_cast<std::uint32_t>(level),
			plugin_name.data(), static_cast<std::uint32_t>(plugin_name.size()),
			text.data(), static_cast<std::uint32_t>(text.size())) != 0;
	}
}
