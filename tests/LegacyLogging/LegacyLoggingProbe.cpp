// Compile against the v3.3 plugin SDK and import library. The same EXE loads either DLL.
#include <Logger/Logger.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <thread>

namespace
{
	void Require(bool condition, const char* message)
	{
		if (!condition)
			throw std::runtime_error(message);
	}

	bool LogContains(std::string_view text)
	{
		std::ifstream file("probe.log", std::ios::binary);
		const std::string content{std::istreambuf_iterator<char>(file), {}};
		return content.find(text) != std::string::npos;
	}

	void Basic(spdlog::logger& logger)
	{
		auto& sinks = GetLogSinks();
		Require(sinks.size() == 2, "Expected the console and file sinks");
		logger.trace("trace-before-info");
		logger.debug("debug-before-info");
		for (auto level : {spdlog::level::info, spdlog::level::warn, spdlog::level::err, spdlog::level::critical})
		{
			const std::string marker = std::string("auto-flush-") + spdlog::level::to_str(level);
			logger.log(level, marker);
			Require(LogContains(marker), "Log line was missing immediately after the info-or-higher call");
		}
		logger.log(spdlog::level::off, "off-before-manual-flush");
		logger.debug("debug-before-manual-flush");
		logger.flush();
		Require(LogContains("debug-before-manual-flush"), "Explicit flush did not write the debug line");

		sinks[1]->set_level(spdlog::level::warn);
		Require(sinks[1]->level() == spdlog::level::warn, "The original sink level accessors disagree");
		logger.info("filtered-from-file");
		logger.warn("file-warning-after-filter");
		sinks[1]->set_level(spdlog::level::trace);
		Require(!LogContains("filtered-from-file"), "The file sink level filter did not work");

		int format_errors = 0;
		const auto original_error_handler = logger.error_handler();
		logger.set_error_handler([&format_errors](const std::string&) { ++format_errors; });
		logger.info("malformed {", 1);
		Require(format_errors == 1, "Expected one legacy formatting error");
		logger.set_error_handler(original_error_handler);
		logger.info("long {}", std::string(40000, 'L'));

		std::vector<std::jthread> workers;
		for (int thread = 0; thread < 6; ++thread)
		{
			workers.emplace_back([thread, &logger]
			{
				for (int line = 0; line < 125; ++line)
					logger.info("thread {} line {}", thread, line);
			});
		}
		// Main writes this after the workers have joined and lets ordinary process exit flush it.
	}

	void Rotate(spdlog::logger& logger)
	{
		const std::string payload(32768, 'R');
		for (int line = 0; line < 225; ++line)
			logger.info("rotate {} {}", line, payload);
	}

	void RotationFailure(spdlog::logger& logger)
	{
		// A directory at the first backup path prevents the current log from being renamed.
		Require(std::filesystem::create_directory("probe.1.log"), "Could not block the rotation target");
		// A direct virtual call bypasses spdlog::logger's own catch block.
		spdlog::details::log_msg msg;
		msg.level = spdlog::level::info;
		msg.formatted << "direct write during a failed rotation\r\n";
		GetLogSinks()[1]->log(msg);
		GetLogSinks()[1]->flush();
		Require(std::filesystem::remove("probe.1.log"), "Could not unblock the rotation target");
		logger.info("file recovered after rotation failure");
		Require(LogContains("file recovered after rotation failure"), "The file sink did not recover");
	}
}

int main(int argc, char** argv)
{
	try
	{
		Require(argc == 2, "Expected one test mode");
		Log::Get().Init("LegacyLoggingProbe");
		auto& logger = *Log::GetLog();
		logger.set_level(spdlog::level::trace);
		const std::string_view mode = argv[1];
		if (mode == "basic")
		{
			Basic(logger);
			logger.debug("normal-exit-flush");
		}
		else if (mode == "rotate")
			Rotate(logger);
		else if (mode == "default-name")
			logger.info("default-name");
		else if (mode == "rotation-failure")
			RotationFailure(logger);
		else
			throw std::runtime_error("Unknown test mode");
		return 0;
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << '\n';
		return 1;
	}
}
