#include <Logger/SharedLog.h>
#include <Windows.h>

#include <algorithm>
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
		CONSOLE_SCREEN_BUFFER_INFO info{};
		Require(GetConsoleScreenBufferInfo(buffer, &info), "Could not read the console buffer size");
		Require(SetConsoleScreenBufferSize(buffer, {(std::max)(info.dwSize.X, SHORT{200}),
			(std::max)(info.dwSize.Y, SHORT{256})}), "Could not resize the console buffer");
		Require(SetStdHandle(STD_OUTPUT_HANDLE, buffer), "Could not set console output");

		struct ExpectedLine { std::string text; WORD color; };
		std::vector<ExpectedLine> expected;
		for (int i = 0; i < 64; ++i)
		{
			const std::string line = "burst-line " + std::to_string(i) + " " + std::string(94, 'x');
			Require(WriteSharedLog(SharedLogLevel::Info, "SharedProbe", line), "Console burst write failed");
			expected.push_back({"[SharedProbe][info] " + line, FOREGROUND_GREEN});
		}
		Require(WriteSharedLog(SharedLogLevel::Warning, "SharedProbe", "warning-after-burst"), "Console warning write failed");
		expected.push_back({"[SharedProbe][warning] warning-after-burst", FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY});
		Require(WriteSharedLog(SharedLogLevel::Error, "SharedProbe", "error-first\r\nerror-continuation"), "Console multiline write failed");
		expected.push_back({"[SharedProbe][error] error-first", FOREGROUND_RED | FOREGROUND_INTENSITY});
		expected.push_back({"error-continuation", FOREGROUND_RED | FOREGROUND_INTENSITY});
		Require(WriteSharedLog(SharedLogLevel::Info, "SharedProbe", "screen-marker"), "Console marker write failed");
		expected.push_back({"[SharedProbe][info] screen-marker", FOREGROUND_GREEN});

		const auto read_row = [&](SHORT index)
		{
			char row[200];
			DWORD count;
			Require(ReadConsoleOutputCharacterA(buffer, row, sizeof(row), {0, index}, &count), "Could not read console output");
			return std::string(row, count);
		};

		const auto marker_row = static_cast<SHORT>(expected.size() - 1);
		for (int attempt = 0; attempt < 300 && read_row(marker_row).find(expected.back().text) == std::string::npos; ++attempt)
			Sleep(10);
		for (SHORT index = 0; index <= marker_row; ++index)
		{
			Require(read_row(index).find(expected[index].text) != std::string::npos, "Console line was missing or out of order");
			WORD attributes;
			DWORD count;
			Require(ReadConsoleOutputAttribute(buffer, &attributes, 1, {0, index}, &count) && count == 1,
				"Could not read console color");
			Require((attributes & 0x0f) == expected[index].color, "Console line used the wrong color");
		}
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
