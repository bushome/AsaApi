//
// Copyright(c) 2015 Gabi Melman.
// Distributed under the MIT License (http://opensource.org/licenses/MIT)
//

#pragma once

#if defined(__ANDROID__)

#include "sink.h"

#include <mutex>
#include <string>
#include <android/log.h>
#include <thread>
#include <chrono>

#if !defined(ASAAPI_LEGACY_SPDLOG_ANDROID_RETRIES)
#define ASAAPI_LEGACY_SPDLOG_ANDROID_RETRIES 2
#endif

namespace asaapi_legacy_spdlog
{
namespace sinks
{

/*
* Android sink (logging using __android_log_write)
* __android_log_write is thread-safe. No lock is needed.
*/
class android_sink : public sink
{
public:
    explicit android_sink(const std::string& tag = "spdlog", bool use_raw_msg = false): _tag(tag), _use_raw_msg(use_raw_msg) {}

    void log(const details::log_msg& msg) override
    {
        const android_LogPriority priority = convert_to_android(msg.level);
        const char *msg_output = (_use_raw_msg ? msg.raw.c_str() : msg.formatted.c_str());

        // See system/core/liblog/logger_write.c for explanation of return value
        int ret = __android_log_write(priority, _tag.c_str(), msg_output);
        int retry_count = 0;
        while ((ret == -11/*EAGAIN*/) && (retry_count < ASAAPI_LEGACY_SPDLOG_ANDROID_RETRIES))
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            ret = __android_log_write(priority, _tag.c_str(), msg_output);
            retry_count++;
        }

        if (ret < 0)
        {
            throw spdlog_ex("__android_log_write() failed", ret);
        }
    }

    void flush() override
    {
    }

private:
    static android_LogPriority convert_to_android(asaapi_legacy_spdlog::level::level_enum level)
    {
        switch(level)
        {
        case asaapi_legacy_spdlog::level::trace:
            return ANDROID_LOG_VERBOSE;
        case asaapi_legacy_spdlog::level::debug:
            return ANDROID_LOG_DEBUG;
        case asaapi_legacy_spdlog::level::info:
            return ANDROID_LOG_INFO;
        case asaapi_legacy_spdlog::level::warn:
            return ANDROID_LOG_WARN;
        case asaapi_legacy_spdlog::level::err:
            return ANDROID_LOG_ERROR;
        case asaapi_legacy_spdlog::level::critical:
            return ANDROID_LOG_FATAL;
        default:
            return ANDROID_LOG_DEFAULT;
        }
    }

    std::string _tag;
    bool _use_raw_msg;
};

}
}

#endif
