#include "Logger/Logger.h"

#include <deque>
#include <memory>
#include <mutex>
#include <string_view>
#include <system_error>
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
		LogWriter() : file_(LogPath(), 1024 * 1024, 5)
		{
			if (AsaApi::Config::Value(AsaApi::Config::Settings(), "AsyncConsoleLog", true))
				console_work_.reset(CreateThreadpoolWork(DrainConsole, this, nullptr));
		}

		void Write(Destination destination, Level level, std::string_view line)
		{
			if (destination == Destination::File)
			{
				file_.write(line.data(), line.size());
				return;
			}

			// A disabled queue or a failed work allocation keeps the console synchronous.
			if (!console_work_)
			{
				WriteConsoleLine(level, line);
				return;
			}

			std::lock_guard lock(queue_mutex_);
			if (queue_.size() >= MaxQueuedLines)
			{
				++dropped_;
				return;
			}
			queue_.emplace_back(level, line);
			if (!scheduled_)
			{
				scheduled_ = true;
				SubmitThreadpoolWork(console_work_.get());
			}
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

		static void CALLBACK DrainConsole(PTP_CALLBACK_INSTANCE, void* context, PTP_WORK) noexcept
		{
			static_cast<LogWriter*>(context)->DrainConsole();
		}

		void DrainConsole() noexcept
		{
			for (;;)
			{
				size_t dropped;
				{
					std::lock_guard lock(queue_mutex_);
					if (queue_.empty())
					{
						scheduled_ = false;
						return;
					}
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
					// Console failures must not escape a Windows thread-pool callback.
				}
				batch_.clear();
			}
		}

		legacy::sinks::rotating_file_sink_mt file_;
		legacy::sinks::wincolor_stdout_sink_mt console_;
		std::mutex queue_mutex_;
		std::deque<std::pair<Level, std::string>> queue_;
		std::deque<std::pair<Level, std::string>> batch_;
		size_t dropped_ = 0;
		bool scheduled_ = false;
		std::unique_ptr<TP_WORK, decltype(&CloseThreadpoolWork)> console_work_{nullptr, CloseThreadpoolWork};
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
		// Plugins hold the sinks and the pool can still have console work in flight. Keep the
		// DLL and writer alive for the process lifetime so detach cannot wait on either I/O path.
		HMODULE module = nullptr;
		if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
			reinterpret_cast<LPCWSTR>(&GetLogSinks), &module))
		{
			throw std::system_error(static_cast<int>(GetLastError()), std::system_category(), "Pin AsaApi logging module");
		}
		return state.release();
	}();
	return state->sinks;
}
