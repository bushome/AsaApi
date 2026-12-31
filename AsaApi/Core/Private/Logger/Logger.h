#pragma once

// AsaApi's private include path selects this header for the core DLL. The public SDK
// still selects Core/Public/Logger/Logger.h and keeps the v3.3 plugin interface.
#include "API/Base.h"
#include <spdlog/logger.h>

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

	static std::shared_ptr<spdlog::logger>& GetLog()
	{
		return Get().logger_;
	}

	void Init(const std::string& plugin_name);

private:
	Log() = default;
	~Log() = default;

	std::shared_ptr<spdlog::logger> logger_;
};
