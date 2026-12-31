#include "Logger/Logger.h"

#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>

#include "ApiConfig.h"

namespace
{
	namespace legacy = asaapi_legacy_spdlog;
	using Level = legacy::level::level_enum;

	enum class Destination { Console, File };

	std::string LogPath()
	{
		std::string path = AsaApi::Config::Value(AsaApi::Config::Settings(), "StaticLogPath", "");
		if (!path.empty())
			return path;

		return legacy::sinks::default_daily_file_name_calculator::calc_filename(
			AsaApi::Tools::GetCurrentDir() + "/logs/ArkApi_" + std::to_string(GetCurrentProcessId()) + ".log");
	}

	class LogWriter
	{
	public:
		void StartConsoleWorker() noexcept
		{
			try
			{
				console_worker_ = std::jthread([this](std::stop_token stop) { DrainConsole(stop); });
			}
			catch (const std::exception&)
			{
				// Keep the synchronous console path if the worker could not be started.
			}
		}

		void Write(Destination destination, Level level, std::string_view line)
		{
			if (destination == Destination::File)
			{
				file_.write(line.data(), line.size());
				return;
			}

			if (!console_worker_.joinable())
			{
				WriteConsoleLine(level, line);
				return;
			}

			bool wake_worker;
			{
				std::lock_guard lock(queue_mutex_);
				if (queue_.size() >= MaxQueuedLines)
				{
					++dropped_;
					return;
				}
				wake_worker = queue_.empty();
				queue_.emplace_back(level, line);
			}
			// A parked worker only needs a wake when the queue goes from empty to nonempty.
			if (wake_worker)
				queue_ready_.notify_one();
		}

		void Flush(Destination destination)
		{
			// The console has nothing to flush. Queued lines are written by the worker.
			if (destination == Destination::File)
				file_.flush();
		}

	private:
		static constexpr size_t MaxQueuedLines = 50000;

		void WriteConsoleLine(Level level, std::string_view line)
		{
			console_.write(level, line.data(), line.size());
		}

		void DrainConsole(std::stop_token stop) noexcept
		{
			for (;;)
			{
				size_t dropped;
				{
					std::unique_lock lock(queue_mutex_);
					if (!queue_ready_.wait(lock, stop, [this] { return !queue_.empty(); }) || stop.stop_requested())
						return;
					batch_.swap(queue_);
					dropped = std::exchange(dropped_, 0);
				}

				try
				{
					for (const auto& [level, line] : batch_)
						WriteConsoleLine(level, line);
					if (dropped != 0)
						WriteConsoleLine(legacy::level::warn, "[AsaApi][warning] " + std::to_string(dropped)
							+ " console log lines were dropped because the console could not keep up; the log file has them all\n");
				}
				catch (...)
				{
					// Console failures must not end the worker.
				}
				batch_.clear();
			}
		}

		legacy::sinks::rotating_file_sink_mt file_{LogPath(), 1024 * 1024, 5};
		legacy::sinks::wincolor_stdout_sink_mt console_;
		std::mutex queue_mutex_;
		std::condition_variable_any queue_ready_;
		std::deque<std::pair<Level, std::string>> queue_;
		std::deque<std::pair<Level, std::string>> batch_;
		size_t dropped_ = 0;
		std::jthread console_worker_;
	};

	class LegacySink final : public legacy::sinks::sink
	{
	public:
		LegacySink(LogWriter& writer, Destination destination) : writer_(writer), destination_(destination) {}

		void log(const legacy::details::log_msg& msg) noexcept override
		{
			try
			{
				writer_.Write(destination_, msg.level, {msg.formatted.data(), msg.formatted.size()});
			}
			catch (...)
			{
				OutputDebugStringA("AsaApi: log sink write failed.\n");
			}
		}

		void flush() noexcept override
		{
			try
			{
				writer_.Flush(destination_);
			}
			catch (...)
			{
				OutputDebugStringA("AsaApi: log sink flush failed.\n");
			}
		}

	private:
		LogWriter& writer_;
		Destination destination_;
	};

	struct LogState
	{
		LogWriter writer;
		std::vector<legacy::sink_ptr> sinks{
			std::make_shared<LegacySink>(writer, Destination::Console),
			std::make_shared<LegacySink>(writer, Destination::File)
		};
	};
}

std::vector<asaapi_legacy_spdlog::sink_ptr>& APIENTRY GetLogSinks()
{
	static LogState* const state = []
	{
		auto state = std::make_unique<LogState>();
		const bool async_console = AsaApi::Config::Value(AsaApi::Config::Settings(), "AsyncConsoleLog", true);
		// Plugins hold the sinks and the worker can still have console work in flight. Keep the
		// DLL and writer alive for the process lifetime so detach cannot wait on either I/O path.
		HMODULE module = nullptr;
		if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
			reinterpret_cast<LPCWSTR>(&GetLogSinks), &module))
		{
			throw std::system_error(static_cast<int>(GetLastError()), std::system_category(), "Pin AsaApi logging module");
		}
		if (async_console)
			state->writer.StartConsoleWorker();
		return state.release();
	}();
	return state->sinks;
}
