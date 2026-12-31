#include <Logger/SharedLog.h>
#include <Windows.h>

#include <atomic>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace
{
	using AsaApi::Logging::SharedLogLevel;
	using AsaApi::Logging::WriteSharedLog;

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

	void VerifyConsole()
	{
		const HANDLE buffer = CreateConsoleScreenBuffer(GENERIC_READ | GENERIC_WRITE,
			FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, CONSOLE_TEXTMODE_BUFFER, nullptr);
		Require(buffer != INVALID_HANDLE_VALUE, "Could not allocate a console screen buffer");
		const std::unique_ptr<void, decltype(&CloseHandle)> screen(buffer, CloseHandle);
		Require(SetStdHandle(STD_OUTPUT_HANDLE, buffer), "Could not set console output");
		Require(WriteSharedLog(SharedLogLevel::Info, "SharedProbe", "screen-marker"), "Console probe write failed");

		for (int attempt = 0; attempt < 300; ++attempt)
		{
			char row[72];
			DWORD count;
			Require(ReadConsoleOutputCharacterA(buffer, row, sizeof(row), {0, 0}, &count), "Could not read console output");
			if (std::string_view(row, count).find("[SharedProbe][info] screen-marker") != std::string_view::npos)
			{
				WORD attributes;
				Require(ReadConsoleOutputAttribute(buffer, &attributes, 1, {0, 0}, &count) && count == 1,
					"Could not read console color");
				Require((attributes & 0x0f) == FOREGROUND_GREEN, "Shared info line did not use the info color");
				return;
			}
			Sleep(10);
		}
		throw std::runtime_error("Shared info line did not reach the console");
	}
}

int main(int argc, char** argv)
{
	try
	{
		if (argc == 2 && std::string_view(argv[1]) == "shared-console")
		{
			VerifyConsole();
			return 0;
		}

		Require(AsaApiLogMessage(6, "Plugin", 6, "invalid level", 13) == 0, "Invalid severity accepted");
		Require(AsaApiLogMessage(2, nullptr, 6, "invalid plugin", 14) == 0, "Null plugin name accepted");
		Require(AsaApiLogMessage(2, "", 0, "empty plugin", 12) == 0, "Empty plugin name accepted");
		Require(AsaApiLogMessage(2, "Plugin", 6, nullptr, 1) == 0, "Null text with length accepted");

		Require(WriteSharedLog(SharedLogLevel::Trace, "SharedProbe", "trace-before-info"), "Trace write failed");
		Require(WriteSharedLog(SharedLogLevel::Debug, "SharedProbe", "debug-before-info"), "Debug write failed");
		Require(WriteSharedLog(SharedLogLevel::Info, "SharedProbe", "info-with-{braces}"), "Info write failed");
		Require(LogContains("[SharedProbe][info] info-with-{braces}\r\n"), "Info was not flushed immediately");
		Require(LogContains("[SharedProbe][trace] trace-before-info\r\n"), "Earlier trace was not flushed");
		Require(WriteSharedLog(SharedLogLevel::Warning, "SharedProbe", "warning"), "Warning write failed");
		Require(WriteSharedLog(SharedLogLevel::Error, "SharedProbe", "error"), "Error write failed");
		Require(WriteSharedLog(SharedLogLevel::Critical, "SharedProbe", "critical"), "Critical write failed");

		const char raw_name[]{'U', 'T', 'F', '8'};
		const char raw_text[]{'a', '\0', '\xc3', '\xa9'};
		Require(AsaApiLogMessage(2, raw_name, sizeof(raw_name), raw_text, sizeof(raw_text)) == 1,
			"Length-delimited message failed");
		Require(AsaApiLogMessage(2, "SharedProbe", 11, nullptr, 0) == 1, "Empty message failed");
		Require(WriteSharedLog(SharedLogLevel::Info, "SharedProbe", std::string(40000, 'L')), "Long message failed");

		std::atomic_bool threads_ok{true};
		{
			std::vector<std::jthread> workers;
			for (int thread = 0; thread < 4; ++thread)
			{
				workers.emplace_back([thread, &threads_ok]
				{
					for (int line = 0; line < 125; ++line)
					{
						const std::string text = "thread " + std::to_string(thread) + " line " + std::to_string(line);
						if (!WriteSharedLog(SharedLogLevel::Info, "SharedProbe", text))
							threads_ok = false;
					}
				});
			}
		}
		Require(threads_ok, "Concurrent shared log write failed");
		Require(WriteSharedLog(SharedLogLevel::Debug, "SharedProbe", "normal-exit-flush"), "Exit marker write failed");
		return 0;
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << '\n';
		return 1;
	}
}
