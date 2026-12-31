#pragma once

// AsaApi's private include path selects this header for the core DLL. The public SDK
// still selects Core/Public/Logger/Logger.h and keeps the v3.3 plugin interface.
#include "API/Base.h"
#include "../LegacyLog/spdlog/spdlog.h"

// AsaApi.def exports only the v3.3 spelling of this symbol.
std::vector<asaapi_legacy_spdlog::sink_ptr>& APIENTRY GetLogSinks();

class Log
{
public:
	Log(const Log&) = delete;
	Log(Log&&) = delete;
	Log& operator=(const Log&) = delete;
	Log& operator=(Log&&) = delete;

	static Log& Get()
	{
		static Log instance;
		return instance;
	}

	static std::shared_ptr<asaapi_legacy_spdlog::logger>& GetLog()
	{
		return Get().logger_;
	}

	void Init(const std::string& plugin_name)
	{
		auto& sinks = GetLogSinks();
		logger_ = std::make_shared<asaapi_legacy_spdlog::logger>(plugin_name, sinks.begin(), sinks.end());
		logger_->set_pattern("%D %R [%n][%l] %v");
		logger_->flush_on(asaapi_legacy_spdlog::level::info);
	}

private:
	Log() = default;
	~Log() = default;

	std::shared_ptr<asaapi_legacy_spdlog::logger> logger_;
};
