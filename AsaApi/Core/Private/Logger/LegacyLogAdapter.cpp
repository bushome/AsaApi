#include "LegacyLogBridge.h"

// Use the SDK's actual ABI declarations. Include the bundled fmt declarations before
// spdlog enables FMT_HEADER_ONLY so this translation unit never includes format.cc.
// The private names avoid ODR collisions with the modern libraries in Logger.cpp.
#undef SPDLOG_FMT_EXTERNAL
#define FMT_USE_WINDOWS_H 0
#define spdlog asaapi_legacy_spdlog
#define fmt asaapi_legacy_fmt
#include "../../Public/Logger/spdlog/fmt/bundled/format.h"
#include "../../Public/Logger/spdlog/sinks/sink.h"
#undef fmt
#undef spdlog

namespace
{
	using namespace AsaApi::Logging;
	namespace legacy = asaapi_legacy_spdlog;

	class LegacySink final : public legacy::sinks::sink
	{
	public:
		LegacySink(Writer& writer, Destination destination) : writer_(writer), destination_(destination) {}

		void log(const legacy::details::log_msg& msg) noexcept override
		{
			try
			{
				WriteLegacyLine(writer_, destination_, msg.level, {msg.formatted.data(), msg.formatted.size()});
			}
			catch (...)
			{
				OutputDebugStringA("AsaApi: log sink write failed.\n");
			}
		}

		void flush() noexcept override
		{
			if (destination_ != Destination::File)
				return;

			try
			{
				FlushLegacyFile(writer_);
			}
			catch (...)
			{
				OutputDebugStringA("AsaApi: log sink flush failed.\n");
			}
		}

	private:
		Writer& writer_;
		Destination destination_;
	};
}

// AsaApi.def publishes this under the exact decorated name from v3.3.
std::vector<asaapi_legacy_spdlog::sink_ptr>& APIENTRY GetLogSinks()
{
	static auto* const sinks = []
	{
		auto& writer = AsaApi::Logging::GetWriter();
		auto sinks = std::make_unique<std::vector<asaapi_legacy_spdlog::sink_ptr>>();
		sinks->reserve(2);
		sinks->push_back(std::make_shared<LegacySink>(writer, AsaApi::Logging::Destination::Console));
		sinks->push_back(std::make_shared<LegacySink>(writer, AsaApi::Logging::Destination::File));
		// Plugins can hold these references through process shutdown.
		return sinks.release();
	}();
	return *sinks;
}
