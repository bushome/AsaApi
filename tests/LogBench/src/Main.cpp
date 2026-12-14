// LogBench (ASA): measures what one log line costs the thread that writes it, on the API's current spdlog 0.16.2.
// Test servers only. Not published; it exists to put numbers in the spdlog/fmt update discussion.
//
// LogBench.Run [lines] [rounds]  (RCON, or the admin console)
// Each round writes `lines` lines through six loggers, one after another, on the thread that ran the command
// (the game thread for RCON and console commands), and times every call:
//   null       formatting and logger overhead only (sink discards the line)
//   console    the API's console sink only
//   file       the API's log file sink only, no flush
//   file+flush the API's log file sink, flushed after every line (the plugin default policy)
//   plugin     the logger every plugin gets from Log::Get().Init(): console + file, flushed after every line
//   async      the same two sinks behind spdlog's async logger (0.16 has one): the time to queue the line
// The async logger is created before the first round and destroyed after the last; the time its destructor
// spends writing what is still queued is reported separately as "async teardown".

#include "API/ARK/Ark.h"
#include "Logger/spdlog/async_logger.h"
#include "Logger/spdlog/sinks/null_sink.h"

#include <algorithm>
#include <chrono>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace
{
	constexpr const char* kCmdRun = "LogBench.Run";
	constexpr int kDefaultLines = 500;
	constexpr int kDefaultRounds = 3;
	constexpr int kMaxLines = 5000;
	constexpr int kMaxRounds = 10;
	constexpr int kMaxTotalPerScenario = 10000;
	constexpr const char* kPattern = "%D %R [%n][%l] %v";

	bool g_running = false;

	double TicksToMicroseconds(LONGLONG ticks)
	{
		static const double per_tick = []
		{
			LARGE_INTEGER frequency;
			QueryPerformanceFrequency(&frequency);
			return 1e6 / static_cast<double>(frequency.QuadPart);
		}();
		return static_cast<double>(ticks) * per_tick;
	}

	LONGLONG Now()
	{
		LARGE_INTEGER counter;
		QueryPerformanceCounter(&counter);
		return counter.QuadPart;
	}

	struct Scenario
	{
		std::string name;
		std::shared_ptr<spdlog::logger> logger;
		std::vector<double> samples_us;   // one per line
		std::vector<double> round_ms;     // total per round
	};

	std::shared_ptr<spdlog::logger> MakeLogger(const std::string& name, std::vector<spdlog::sink_ptr> sinks, bool flush_each)
	{
		auto logger = std::make_shared<spdlog::logger>(name, sinks.begin(), sinks.end());
		logger->set_pattern(kPattern);
		logger->flush_on(flush_each ? spdlog::level::info : spdlog::level::off);
		return logger;
	}

	double Percentile(std::vector<double> sorted, double p)
	{
		if (sorted.empty())
			return 0.0;
		const size_t index = (std::min)(sorted.size() - 1, static_cast<size_t>(p * static_cast<double>(sorted.size() - 1) + 0.5));
		return sorted[index];
	}

	std::string Fixed(double value, int decimals)
	{
		std::ostringstream out;
		out.setf(std::ios::fixed);
		out.precision(decimals);
		out << value;
		return out.str();
	}

	void RunScenario(Scenario& scenario, int lines, int round)
	{
		scenario.samples_us.reserve(scenario.samples_us.size() + lines);
		const LONGLONG round_start = Now();
		for (int i = 0; i < lines; ++i)
		{
			const LONGLONG start = Now();
			scenario.logger->info("bench {} round {} line {} player {} value {:.2f} note {}", scenario.name, round, i,
				"SomePlayerName", 3.14159 * i, "the quick brown fox jumps over the lazy dog");
			scenario.samples_us.push_back(TicksToMicroseconds(Now() - start));
		}
		scenario.round_ms.push_back(TicksToMicroseconds(Now() - round_start) / 1000.0);
	}

	// The process console the API's console sink writes to: missing, hidden, minimized or visible.
	std::string ConsoleState()
	{
		const HWND window = GetConsoleWindow();
		if (window == nullptr)
			return "none";
		if (!IsWindowVisible(window))
			return "yes, hidden";
		return IsIconic(window) ? "yes, minimized" : "yes, visible";
	}

	std::string Report(const std::vector<Scenario>& scenarios, int lines, int rounds, double teardown_ms)
	{
		const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
		const DWORD out_type = (out != nullptr && out != INVALID_HANDLE_VALUE) ? GetFileType(out) : FILE_TYPE_UNKNOWN;
		const char* out_kind = out_type == FILE_TYPE_CHAR ? "console" : out_type == FILE_TYPE_DISK ? "file"
			: out_type == FILE_TYPE_PIPE ? "pipe" : "none/unknown";

		std::string text = "LogBench: " + std::to_string(lines) + " lines x " + std::to_string(rounds)
			+ " rounds per logger, timed on the calling thread. Console window: "
			+ ConsoleState() + ", stdout: " + out_kind + "\n";
		text += "logger      median us   p95 us    p99 us    max us    mean us   ms per " + std::to_string(lines) + " lines (each round)\n";
		for (const Scenario& s : scenarios)
		{
			std::vector<double> sorted = s.samples_us;
			std::sort(sorted.begin(), sorted.end());
			double sum = 0.0;
			for (double v : sorted)
				sum += v;
			const double mean = sorted.empty() ? 0.0 : sum / static_cast<double>(sorted.size());
			std::string per_round;
			for (double ms : s.round_ms)
				per_round += (per_round.empty() ? "" : " / ") + Fixed(ms, 1);

			std::string name = s.name;
			name.resize(11, ' ');
			auto col = [](double v) { std::string c = Fixed(v, 2); c.resize((std::max)(c.size(), size_t{ 10 }), ' '); return c; };
			text += name + " " + col(Percentile(sorted, 0.5)) + col(Percentile(sorted, 0.95)) + col(Percentile(sorted, 0.99))
				+ col(sorted.empty() ? 0.0 : sorted.back()) + col(mean) + per_round + "\n";
		}
		text += "async teardown (writing what was still queued, then joining its thread): " + Fixed(teardown_ms, 1) + " ms";
		return text;
	}

	std::string RunBench(const FString* command)
	{
		if (g_running)
			return "LogBench: already running";

		int lines = kDefaultLines;
		int rounds = kDefaultRounds;
		{
			TArray<FString> parts;
			command->ParseIntoArray(parts, L" ", true);
			try
			{
				if (parts.IsValidIndex(1))
					lines = std::stoi(parts[1].ToString());
				if (parts.IsValidIndex(2))
					rounds = std::stoi(parts[2].ToString());
			}
			catch (const std::exception&)
			{
				return "LogBench: usage LogBench.Run [lines 1-" + std::to_string(kMaxLines) + "] [rounds 1-" + std::to_string(kMaxRounds) + "]";
			}
		}
		if (lines < 1 || lines > kMaxLines || rounds < 1 || rounds > kMaxRounds || lines * rounds > kMaxTotalPerScenario)
			return "LogBench: lines 1-" + std::to_string(kMaxLines) + ", rounds 1-" + std::to_string(kMaxRounds)
				+ ", lines x rounds at most " + std::to_string(kMaxTotalPerScenario);

		g_running = true;
		std::string result;
		try
		{
			auto& api_sinks = GetLogSinks();   // [0] console, [1] rotating log file (AsaApi Logger.cpp)
			if (api_sinks.size() < 2)
				throw std::runtime_error("unexpected API sink count " + std::to_string(api_sinks.size()));

			std::vector<Scenario> scenarios;
			scenarios.push_back({ "null", MakeLogger("LogBench.null", { std::make_shared<spdlog::sinks::null_sink_mt>() }, true) });
			scenarios.push_back({ "console", MakeLogger("LogBench.console", { api_sinks[0] }, false) });
			scenarios.push_back({ "file", MakeLogger("LogBench.file", { api_sinks[1] }, false) });
			scenarios.push_back({ "file+flush", MakeLogger("LogBench.fileflush", { api_sinks[1] }, true) });
			scenarios.push_back({ "plugin", Log::GetLog() });

			auto async = std::make_shared<spdlog::async_logger>("LogBench.async", api_sinks.begin(), api_sinks.end(), 8192,
				spdlog::async_overflow_policy::block_retry, nullptr, std::chrono::milliseconds(1000));
			async->set_pattern(kPattern);
			async->flush_on(spdlog::level::off);
			scenarios.push_back({ "async", async });

			// Warm-up so the first timed line doesn't pay for first-use costs.
			for (int i = 0; i < 20; ++i)
				scenarios[0].logger->info("warm-up {}", i);

			for (int round = 1; round <= rounds; ++round)
				for (Scenario& s : scenarios)
					RunScenario(s, lines, round);

			// Release the async logger: its destructor writes what is still queued and joins the worker thread.
			scenarios.back().logger.reset();
			const LONGLONG teardown_start = Now();
			async.reset();
			const double teardown_ms = TicksToMicroseconds(Now() - teardown_start) / 1000.0;

			result = Report(scenarios, lines, rounds, teardown_ms);
		}
		catch (const std::exception& e)
		{
			result = std::string("LogBench failed: ") + e.what();
		}
		g_running = false;

		Log::GetLog()->info("\n{}", result);
		return result;
	}

	void RconRun(RCONClientConnection* connection, RCONPacket* packet, UWorld*)
	{
		FString reply(RunBench(&packet->Body));
		connection->SendMessageW(packet->Id, 0, &reply);
	}

	void ConsoleRun(APlayerController* controller, FString* command, bool)
	{
		auto* player = static_cast<AShooterPlayerController*>(controller);
		if (player == nullptr || !player->bIsAdmin()())
			return;
		const std::string result = RunBench(command);
		const size_t line_end = result.find('\n');
		const std::string first = result.substr(0, line_end);
		const std::wstring wide = AsaApi::Tools::Utf8Decode(first + " (full table in the log)");
		AsaApi::GetApiUtils().SendServerMessage(player, FColorList::Green, L"{}", wide.c_str());
	}
} // namespace

extern "C" __declspec(dllexport) void Plugin_Init()
{
	Log::Get().Init(PROJECT_NAME);
	Log::GetLog()->info("LogBench loaded: run {} [lines] [rounds] over RCON (test servers only)", kCmdRun);
	AsaApi::GetCommands().AddRconCommand(kCmdRun, &RconRun);
	AsaApi::GetCommands().AddConsoleCommand(kCmdRun, &ConsoleRun);
}

extern "C" __declspec(dllexport) void Plugin_Unload()
{
	AsaApi::GetCommands().RemoveRconCommand(kCmdRun);
	AsaApi::GetCommands().RemoveConsoleCommand(kCmdRun);
}
