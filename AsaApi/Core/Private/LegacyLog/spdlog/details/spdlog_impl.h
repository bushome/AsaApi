//
// Copyright(c) 2015 Gabi Melman.
// Distributed under the MIT License (http://opensource.org/licenses/MIT)
//

#pragma once

//
// Global registry functions
//
#include "../spdlog.h"
#include "../details/registry.h"
#include "../sinks/file_sinks.h"
#include "../sinks/stdout_sinks.h"
#ifdef ASAAPI_LEGACY_SPDLOG_ENABLE_SYSLOG
#include "../sinks/syslog_sink.h"
#endif

#ifdef _WIN32
#include "../sinks/wincolor_sink.h"
#else
#include "../sinks/ansicolor_sink.h"
#endif


#ifdef __ANDROID__
#include "../sinks/android_sink.h"
#endif

#include <chrono>
#include <functional>
#include <memory>
#include <string>

inline void asaapi_legacy_spdlog::register_logger(std::shared_ptr<logger> logger)
{
    return details::registry::instance().register_logger(logger);
}

inline std::shared_ptr<asaapi_legacy_spdlog::logger> asaapi_legacy_spdlog::get(const std::string& name)
{
    return details::registry::instance().get(name);
}

inline void asaapi_legacy_spdlog::drop(const std::string &name)
{
    details::registry::instance().drop(name);
}

// Create multi/single threaded simple file logger
inline std::shared_ptr<asaapi_legacy_spdlog::logger> asaapi_legacy_spdlog::basic_logger_mt(const std::string& logger_name, const filename_t& filename, bool truncate)
{
    return create<asaapi_legacy_spdlog::sinks::simple_file_sink_mt>(logger_name, filename, truncate);
}

inline std::shared_ptr<asaapi_legacy_spdlog::logger> asaapi_legacy_spdlog::basic_logger_st(const std::string& logger_name, const filename_t& filename, bool truncate)
{
    return create<asaapi_legacy_spdlog::sinks::simple_file_sink_st>(logger_name, filename, truncate);
}

// Create multi/single threaded rotating file logger
inline std::shared_ptr<asaapi_legacy_spdlog::logger> asaapi_legacy_spdlog::rotating_logger_mt(const std::string& logger_name, const filename_t& filename, size_t max_file_size, size_t max_files)
{
    return create<asaapi_legacy_spdlog::sinks::rotating_file_sink_mt>(logger_name, filename, max_file_size, max_files);
}

inline std::shared_ptr<asaapi_legacy_spdlog::logger> asaapi_legacy_spdlog::rotating_logger_st(const std::string& logger_name, const filename_t& filename, size_t max_file_size, size_t max_files)
{
    return create<asaapi_legacy_spdlog::sinks::rotating_file_sink_st>(logger_name, filename, max_file_size, max_files);
}

// Create file logger which creates new file at midnight):
inline std::shared_ptr<asaapi_legacy_spdlog::logger> asaapi_legacy_spdlog::daily_logger_mt(const std::string& logger_name, const filename_t& filename, int hour, int minute)
{
    return create<asaapi_legacy_spdlog::sinks::daily_file_sink_mt>(logger_name, filename, hour, minute);
}

inline std::shared_ptr<asaapi_legacy_spdlog::logger> asaapi_legacy_spdlog::daily_logger_st(const std::string& logger_name, const filename_t& filename, int hour, int minute)
{
    return create<asaapi_legacy_spdlog::sinks::daily_file_sink_st>(logger_name, filename, hour, minute);
}


//
// stdout/stderr loggers
//
inline std::shared_ptr<asaapi_legacy_spdlog::logger> asaapi_legacy_spdlog::stdout_logger_mt(const std::string& logger_name)
{
    return asaapi_legacy_spdlog::details::registry::instance().create(logger_name, asaapi_legacy_spdlog::sinks::stdout_sink_mt::instance());
}

inline std::shared_ptr<asaapi_legacy_spdlog::logger> asaapi_legacy_spdlog::stdout_logger_st(const std::string& logger_name)
{
    return asaapi_legacy_spdlog::details::registry::instance().create(logger_name, asaapi_legacy_spdlog::sinks::stdout_sink_st::instance());
}

inline std::shared_ptr<asaapi_legacy_spdlog::logger> asaapi_legacy_spdlog::stderr_logger_mt(const std::string& logger_name)
{
    return asaapi_legacy_spdlog::details::registry::instance().create(logger_name, asaapi_legacy_spdlog::sinks::stderr_sink_mt::instance());
}

inline std::shared_ptr<asaapi_legacy_spdlog::logger> asaapi_legacy_spdlog::stderr_logger_st(const std::string& logger_name)
{
    return asaapi_legacy_spdlog::details::registry::instance().create(logger_name, asaapi_legacy_spdlog::sinks::stderr_sink_st::instance());
}

//
// stdout/stderr color loggers
//
#ifdef _WIN32
inline std::shared_ptr<asaapi_legacy_spdlog::logger> asaapi_legacy_spdlog::stdout_color_mt(const std::string& logger_name)
{
    auto sink = std::make_shared<asaapi_legacy_spdlog::sinks::wincolor_stdout_sink_mt>();
    return asaapi_legacy_spdlog::details::registry::instance().create(logger_name, sink);
}

inline std::shared_ptr<asaapi_legacy_spdlog::logger> asaapi_legacy_spdlog::stdout_color_st(const std::string& logger_name)
{
    auto sink = std::make_shared<asaapi_legacy_spdlog::sinks::wincolor_stdout_sink_st>();
    return asaapi_legacy_spdlog::details::registry::instance().create(logger_name, sink);
}

inline std::shared_ptr<asaapi_legacy_spdlog::logger> asaapi_legacy_spdlog::stderr_color_mt(const std::string& logger_name)
{
    auto sink = std::make_shared<asaapi_legacy_spdlog::sinks::wincolor_stderr_sink_mt>();
    return asaapi_legacy_spdlog::details::registry::instance().create(logger_name, sink);
}


inline std::shared_ptr<asaapi_legacy_spdlog::logger> asaapi_legacy_spdlog::stderr_color_st(const std::string& logger_name)
{
    auto sink = std::make_shared<asaapi_legacy_spdlog::sinks::wincolor_stderr_sink_st>();
    return asaapi_legacy_spdlog::details::registry::instance().create(logger_name, sink);
}

#else //ansi terminal colors

inline std::shared_ptr<asaapi_legacy_spdlog::logger> asaapi_legacy_spdlog::stdout_color_mt(const std::string& logger_name)
{
    auto sink = std::make_shared<asaapi_legacy_spdlog::sinks::ansicolor_stdout_sink_mt>();
    return asaapi_legacy_spdlog::details::registry::instance().create(logger_name, sink);
}

inline std::shared_ptr<asaapi_legacy_spdlog::logger> asaapi_legacy_spdlog::stdout_color_st(const std::string& logger_name)
{
    auto sink = std::make_shared<asaapi_legacy_spdlog::sinks::ansicolor_stdout_sink_st>();
    return asaapi_legacy_spdlog::details::registry::instance().create(logger_name, sink);
}

inline std::shared_ptr<asaapi_legacy_spdlog::logger> asaapi_legacy_spdlog::stderr_color_mt(const std::string& logger_name)
{
    auto sink = std::make_shared<asaapi_legacy_spdlog::sinks::ansicolor_stderr_sink_mt>();
    return asaapi_legacy_spdlog::details::registry::instance().create(logger_name, sink);
}

inline std::shared_ptr<asaapi_legacy_spdlog::logger> asaapi_legacy_spdlog::stderr_color_st(const std::string& logger_name)
{
    auto sink = std::make_shared<asaapi_legacy_spdlog::sinks::ansicolor_stderr_sink_st>();
    return asaapi_legacy_spdlog::details::registry::instance().create(logger_name, sink);
}
#endif

#ifdef ASAAPI_LEGACY_SPDLOG_ENABLE_SYSLOG
// Create syslog logger
inline std::shared_ptr<asaapi_legacy_spdlog::logger> asaapi_legacy_spdlog::syslog_logger(const std::string& logger_name, const std::string& syslog_ident, int syslog_option, int syslog_facility)
{
    return create<asaapi_legacy_spdlog::sinks::syslog_sink>(logger_name, syslog_ident, syslog_option, syslog_facility);
}
#endif

#ifdef __ANDROID__
inline std::shared_ptr<asaapi_legacy_spdlog::logger> asaapi_legacy_spdlog::android_logger(const std::string& logger_name, const std::string& tag)
{
    return create<asaapi_legacy_spdlog::sinks::android_sink>(logger_name, tag);
}
#endif

// Create and register a logger a single sink
inline std::shared_ptr<asaapi_legacy_spdlog::logger> asaapi_legacy_spdlog::create(const std::string& logger_name, const asaapi_legacy_spdlog::sink_ptr& sink)
{
    return details::registry::instance().create(logger_name, sink);
}

//Create logger with multiple sinks

inline std::shared_ptr<asaapi_legacy_spdlog::logger> asaapi_legacy_spdlog::create(const std::string& logger_name, asaapi_legacy_spdlog::sinks_init_list sinks)
{
    return details::registry::instance().create(logger_name, sinks);
}


template <typename Sink, typename... Args>
inline std::shared_ptr<asaapi_legacy_spdlog::logger> asaapi_legacy_spdlog::create(const std::string& logger_name, Args... args)
{
    sink_ptr sink = std::make_shared<Sink>(args...);
    return details::registry::instance().create(logger_name, { sink });
}


template<class It>
inline std::shared_ptr<asaapi_legacy_spdlog::logger> asaapi_legacy_spdlog::create(const std::string& logger_name, const It& sinks_begin, const It& sinks_end)
{
    return details::registry::instance().create(logger_name, sinks_begin, sinks_end);
}

// Create and register an async logger with a single sink
inline std::shared_ptr<asaapi_legacy_spdlog::logger> asaapi_legacy_spdlog::create_async(const std::string& logger_name, const sink_ptr& sink, size_t queue_size, const async_overflow_policy overflow_policy, const std::function<void()>& worker_warmup_cb, const std::chrono::milliseconds& flush_interval_ms, const std::function<void()>& worker_teardown_cb)
{
    return details::registry::instance().create_async(logger_name, queue_size, overflow_policy, worker_warmup_cb, flush_interval_ms, worker_teardown_cb, sink);
}

// Create and register an async logger with multiple sinks
inline std::shared_ptr<asaapi_legacy_spdlog::logger> asaapi_legacy_spdlog::create_async(const std::string& logger_name, sinks_init_list sinks, size_t queue_size, const async_overflow_policy overflow_policy, const std::function<void()>& worker_warmup_cb, const std::chrono::milliseconds& flush_interval_ms, const std::function<void()>& worker_teardown_cb )
{
    return details::registry::instance().create_async(logger_name, queue_size, overflow_policy, worker_warmup_cb, flush_interval_ms, worker_teardown_cb, sinks);
}

template<class It>
inline std::shared_ptr<asaapi_legacy_spdlog::logger> asaapi_legacy_spdlog::create_async(const std::string& logger_name, const It& sinks_begin, const It& sinks_end, size_t queue_size, const async_overflow_policy overflow_policy, const std::function<void()>& worker_warmup_cb, const std::chrono::milliseconds& flush_interval_ms, const std::function<void()>& worker_teardown_cb)
{
    return details::registry::instance().create_async(logger_name, queue_size, overflow_policy, worker_warmup_cb, flush_interval_ms, worker_teardown_cb, sinks_begin, sinks_end);
}

inline void asaapi_legacy_spdlog::set_formatter(asaapi_legacy_spdlog::formatter_ptr f)
{
    details::registry::instance().formatter(f);
}

inline void asaapi_legacy_spdlog::set_pattern(const std::string& format_string)
{
    return details::registry::instance().set_pattern(format_string);
}

inline void asaapi_legacy_spdlog::set_level(level::level_enum log_level)
{
    return details::registry::instance().set_level(log_level);
}

inline void asaapi_legacy_spdlog::set_error_handler(log_err_handler handler)
{
    return details::registry::instance().set_error_handler(handler);
}


inline void asaapi_legacy_spdlog::set_async_mode(size_t queue_size, const async_overflow_policy overflow_policy, const std::function<void()>& worker_warmup_cb, const std::chrono::milliseconds& flush_interval_ms, const std::function<void()>& worker_teardown_cb)
{
    details::registry::instance().set_async_mode(queue_size, overflow_policy, worker_warmup_cb, flush_interval_ms, worker_teardown_cb);
}

inline void asaapi_legacy_spdlog::set_sync_mode()
{
    details::registry::instance().set_sync_mode();
}

inline void asaapi_legacy_spdlog::apply_all(std::function<void(std::shared_ptr<logger>)> fun)
{
    details::registry::instance().apply_all(fun);
}

inline void asaapi_legacy_spdlog::drop_all()
{
    details::registry::instance().drop_all();
}
