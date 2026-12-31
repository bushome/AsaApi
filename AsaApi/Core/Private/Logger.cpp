#include "Logger/Logger.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <io.h>
#include <memory>
#include <mutex>
#include <share.h>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include <fmt/chrono.h>
#include <spdlog/details/os.h>
#include <spdlog/pattern_formatter.h>
#include <spdlog/sinks/base_sink.h>
#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/wincolor_sink.h>

#include "ApiConfig.h"
#include "Logger/LegacyLogBridge.h"
#include "Logger/SharedLog.h"

namespace AsaApi::Logging
{
	namespace
	{
		using Level = spdlog::level::level_enum;
		constexpr char LogPattern[] = "%D %R [%n][%l] %v";

		std::string LogPath()
		{
			std::string path = Config::Value(Config::Settings(), "StaticLogPath", "");
			if (!path.empty())
				return path;

			return fmt::format("{}/logs/ArkApi_{}_{:%Y-%m-%d_%H-%M}.log", Tools::GetCurrentDir(),
				GetCurrentProcessId(), spdlog::details::os::localtime());
		}

		class PreformattedConsole final : public spdlog::formatter
		{
		public:
			void format(const spdlog::details::log_msg& msg, spdlog::memory_buf_t& output) override
			{
				msg.color_range_start = output.size();
				output.append(msg.payload.begin(), msg.payload.end());
				msg.color_range_end = output.size();
			}

			std::unique_ptr<spdlog::formatter> clone() const override
			{
				return std::make_unique<PreformattedConsole>();
			}
		};

		// Use spdlog for file I/O and rotation names. A failed rename leaves the active log
		// intact so the next write can retry without losing its previous contents.
		class RotatingFile
		{
		public:
			explicit RotatingFile(const std::string& path)
			{
				for (size_t i = 0; i < paths_.size(); ++i)
					paths_[i] = spdlog::sinks::rotating_file_sink_mt::calc_filename(path, i);
				Open();
			}

			void Write(std::string_view line)
			{
				std::lock_guard lock(mutex_);
				if (!file_)
					Open();
				if (size_ + line.size() > 1024 * 1024)
					Rotate();
				if (!spdlog::details::os::fwrite_bytes(line.data(), line.size(), file_.get()))
				{
					const int error = errno;
					spdlog::throw_spdlog_ex("Failed writing log file " + paths_[0].string(), error);
				}
				size_ += line.size();
			}

			void Flush()
			{
				std::lock_guard lock(mutex_);
				if (file_)
					FlushOpenFile();
			}

		private:
			using File = std::unique_ptr<std::FILE, decltype(&std::fclose)>;

			static File TryOpen(const std::string& path, bool fresh)
			{
				// Only this writer can change the file while it has the stream open.
				File stream{_fsopen(path.c_str(), "wbx", _SH_DENYWR), std::fclose};
				if (stream || fresh)
					return stream;

				// Resume an existing log with one seek instead of a seek on every flush.
				stream.reset(_fsopen(path.c_str(), "r+b", _SH_DENYWR));
				if (stream && _fseeki64(stream.get(), 0, SEEK_END) == 0)
					return stream;

				// Preserve logging when the file is writable but update access is unavailable.
				stream.reset();
				return File{_fsopen(path.c_str(), "ab", _SH_DENYWR), std::fclose};
			}

			void Open(bool fresh = false)
			{
				const std::string path = paths_[0].string();
				const auto directory = spdlog::details::os::dir_name(path);
				int last_error = 0;
				for (int attempt = 0; attempt < 5; ++attempt)
				{
					spdlog::details::os::create_dir(directory);
					if (auto stream = TryOpen(path, fresh))
					{
						size_ = fresh ? 0 : spdlog::details::os::filesize(stream.get());
						file_ = std::move(stream);
						return;
					}
					last_error = errno;
					std::this_thread::sleep_for(std::chrono::milliseconds(10));
				}
				spdlog::throw_spdlog_ex("Failed opening log file " + path, last_error);
			}

			void FlushOpenFile()
			{
				if (std::fflush(file_.get()) != 0)
				{
					const int error = errno;
					spdlog::throw_spdlog_ex("Failed flushing log file " + paths_[0].string(), error);
				}
			}

			void Rotate()
			{
				FlushOpenFile();
				file_.reset();
				for (size_t i = paths_.size() - 1; i > 0; --i)
				{
					if (std::filesystem::is_regular_file(paths_[i - 1]))
						std::filesystem::rename(paths_[i - 1], paths_[i]);
				}
				// Append mode makes UCRT seek to EOF on each write. This file is new,
				// so write sequentially and fail safely if the path already exists.
				Open(true);
			}

			std::array<std::filesystem::path, 6> paths_;
			File file_{nullptr, std::fclose};
			std::mutex mutex_;
			size_t size_ = 0;
		};
	}

	class Writer
	{
	public:
		Writer()
		{
			DWORD mode;
			console_available_ = GetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), &mode) != 0;
			console_.set_formatter(std::make_unique<PreformattedConsole>());
			console_.set_color(spdlog::level::trace, FOREGROUND_GREEN | FOREGROUND_BLUE);
		}

		void StartConsoleWorker() noexcept
		{
			if (!console_available_)
				return;
			try
			{
				console_worker_ = std::jthread([this](std::stop_token stop) { DrainConsole(stop); });
			}
			catch (const std::exception&)
			{
				// Keep the synchronous console path if the worker could not be started.
			}
		}

		void WriteConsole(Level level, std::string_view line)
		{
			if (!console_available_)
				return;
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
			if (wake_worker)
				queue_ready_.notify_one();
		}

		void WriteFile(std::string_view line) { file_.Write(line); }
		void FlushFile() { file_.Flush(); }

		void WriteFormatted(Level level, const spdlog::memory_buf_t& line)
		{
			try
			{
				WriteConsole(level, {line.data(), line.size()});
			}
			catch (...)
			{
				OutputDebugStringA("AsaApi: console log write failed.\n");
			}
			WriteFile({line.data(), line.size()});
		}

		void WriteMessage(Level level, spdlog::string_view_t plugin_name, spdlog::string_view_t text)
		{
			const spdlog::details::log_msg msg(plugin_name, level, text);
			spdlog::memory_buf_t line;
			{
				std::lock_guard lock(formatter_mutex_);
				formatter_.format(msg, line);
			}
			WriteFormatted(level, line);
			if (level >= spdlog::level::info)
				FlushFile();
		}

	private:
		static constexpr size_t MaxQueuedLines = 50000;

		void WriteConsoleLine(Level level, std::string_view line)
		{
			spdlog::details::log_msg msg;
			msg.level = level;
			msg.payload = {line.data(), line.size()};
			console_.log(msg);
		}

		void WriteConsoleBatch()
		{
			if (batch_.size() == 1)
			{
				const auto& [level, line] = batch_.front();
				WriteConsoleLine(level, line);
				return;
			}

			// The Windows sink sets and restores the console color for each call.
			// Send adjacent plain records of the same level in bounded chunks.
			std::array<char, 4096> buffer;
			size_t used = 0;
			Level chunk_level = spdlog::level::info;
			const auto flush = [&]
			{
				if (used != 0)
				{
					WriteConsoleLine(chunk_level, {buffer.data(), used});
					used = 0;
				}
			};

			for (const auto& [level, line] : batch_)
			{
				const bool plain_line = line.size() <= buffer.size() && line.ends_with("\r\n")
					&& std::all_of(line.begin(), line.end() - 2, [](unsigned char ch) { return ch >= 0x20 && ch <= 0x7e; });
				if (!plain_line)
				{
					// Preserve per-record console handling for control sequences, encoded text and long lines.
					flush();
					WriteConsoleLine(level, line);
					continue;
				}
				if (level != chunk_level || line.size() > buffer.size() - used)
					flush();
				chunk_level = level;
				std::memcpy(buffer.data() + used, line.data(), line.size());
				used += line.size();
			}
			flush();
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
					WriteConsoleBatch();
					if (dropped != 0)
						WriteConsoleLine(spdlog::level::warn, fmt::format("[AsaApi][warning] {} console log lines "
							"were dropped because the console could not keep up; the log file has them all\n", dropped));
				}
				catch (...)
				{
					// Console failures must not end the worker.
				}
				batch_.clear();
			}
		}

		RotatingFile file_{LogPath()};
		std::mutex formatter_mutex_;
		spdlog::pattern_formatter formatter_{LogPattern};
		spdlog::sinks::wincolor_stdout_sink_mt console_;
		bool console_available_ = false;
		std::mutex queue_mutex_;
		std::condition_variable_any queue_ready_;
		// The worker swaps and clears whole batches. Retain the storage for the next burst.
		std::vector<std::pair<Level, std::string>> queue_;
		std::vector<std::pair<Level, std::string>> batch_;
		size_t dropped_ = 0;
		std::jthread console_worker_;
	};

	Writer& GetWriter()
	{
		static Writer* const writer = []
		{
			auto writer = std::make_unique<Writer>();
			const bool async_console = Config::Value(Config::Settings(), "AsyncConsoleLog", true);
			// Sinks and console work can outlive plugin unload. Keep the writer and DLL
			// for the process lifetime so loader detach never waits for logging I/O.
			HMODULE module = nullptr;
			if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
				reinterpret_cast<LPCWSTR>(&GetWriter), &module))
			{
				throw std::system_error(static_cast<int>(GetLastError()), std::system_category(), "Pin AsaApi logging module");
			}
			if (async_console)
				writer->StartConsoleWorker();
			return writer.release();
		}();
		return *writer;
	}

	void WriteLegacyLine(Writer& writer, Destination destination, int level, std::string_view line)
	{
		if (destination == Destination::File)
		{
			writer.WriteFile(line);
			return;
		}
		// The seven legacy levels are in this order. Keep the mapping independent of the new enum values.
		constexpr std::array levels{spdlog::level::trace, spdlog::level::debug, spdlog::level::info,
			spdlog::level::warn, spdlog::level::err, spdlog::level::critical, spdlog::level::off};
		const auto index = static_cast<size_t>(level);
		writer.WriteConsole(index < levels.size() ? levels[index] : spdlog::level::off, line);
	}

	void FlushLegacyFile(Writer& writer)
	{
		writer.FlushFile();
	}

	class CoreSink final : public spdlog::sinks::base_sink<std::mutex>
	{
	public:
		explicit CoreSink(Writer& writer) : writer_(writer) {}

	private:
		void sink_it_(const spdlog::details::log_msg& msg) override
		{
			spdlog::memory_buf_t line;
			formatter_->format(msg, line);
			writer_.WriteFormatted(msg.level, line);
		}

		void flush_() override { writer_.FlushFile(); }

		Writer& writer_;
	};
}

void Log::Init(const std::string& plugin_name)
{
	auto sink = std::make_shared<AsaApi::Logging::CoreSink>(AsaApi::Logging::GetWriter());
	logger_ = std::make_shared<spdlog::logger>(plugin_name, std::move(sink));
	logger_->set_pattern(AsaApi::Logging::LogPattern);
	logger_->flush_on(spdlog::level::info);
}

extern "C" std::uint32_t __cdecl AsaApiLogMessage(std::uint32_t level,
	const char* plugin_name, std::uint32_t plugin_name_length,
	const char* text, std::uint32_t text_length) noexcept
{
	constexpr std::array levels{spdlog::level::trace, spdlog::level::debug, spdlog::level::info,
		spdlog::level::warn, spdlog::level::err, spdlog::level::critical};
	if (level >= levels.size() || !plugin_name || plugin_name_length == 0 || (!text && text_length != 0))
		return 0;

	try
	{
		AsaApi::Logging::GetWriter().WriteMessage(levels[level], {plugin_name, plugin_name_length},
			{text ? text : "", text_length});
		return 1;
	}
	catch (...)
	{
		OutputDebugStringA("AsaApi: shared log write failed.\n");
		return 0;
	}
}
