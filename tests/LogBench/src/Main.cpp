// LogBench (ASA): measures what one log line costs the thread that writes it, on the API's current spdlog 0.16.2.
// Test servers only. Not published; it exists to put numbers in the spdlog/fmt update discussion.
//
// LogBench.Run [lines] [rounds]  (RCON, or the admin console)
// Each logger gets `lines` calls per round on the command thread (the game thread for RCON and console commands):
//   null       formatting and logger overhead only (sink discards the line)
//   console    the API's console sink only
//   file       the API's log file sink only, no flush
//   file+flush the API's log file sink, flushed after every line (the plugin default policy)
//   plugin     the logger every plugin gets from Log::Get().Init(): console + file, flushed after every line
//   async      the same two sinks behind spdlog's async logger (0.16 has one): the time to queue the line
// The async logger starts after all synchronous rounds. Its final drain and join are timed separately.
// LogBench.Run compare [lines] [rounds] alternates paired legacy and shared API writes.
// LogBench.Run filesplit [lines] [rounds] times the write and flush of each file sink call separately.
// LogBench.Run filepair [lines] [rounds] pairs those calls with the full logger using matching payloads.
// LogBench.Run filecontext compares the full file logger under three fixed 5000 x 2 workloads.

#include "API/ARK/Ark.h"
#include "Logger/SharedLog.h"
#include "Logger/spdlog/async_logger.h"
#include "Logger/spdlog/sinks/null_sink.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace
{
	constexpr const char* kCmdRun = "LogBench.Run";
	constexpr int kDefaultLines = 500;
	constexpr int kDefaultRounds = 3;
	constexpr int kMaxLines = 5000;
	constexpr int kMaxRounds = 10;
	constexpr int kMaxTotalPerScenario = 10000;
	constexpr int kFileContextLines = 5000;
	constexpr int kFileContextRounds = 2;
	constexpr const char* kPattern = "%D %R [%n][%l] %v";
	using WriteSharedMessage = decltype(&AsaApiLogMessage);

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

	double Percentile(const std::vector<double>& sorted, double p)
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

	void RunPairedRound(Scenario& legacy, Scenario& direct, WriteSharedMessage write_shared, int lines, int round)
	{
		const std::string& plugin_name = legacy.logger->name();
		constexpr auto level = static_cast<std::uint32_t>(AsaApi::Logging::SharedLogLevel::Info);
		LONGLONG legacy_ticks = 0;
		LONGLONG direct_ticks = 0;
		for (int line = 0; line < lines; ++line)
		{
			const std::string text = fmt::format("bench compare round {} line {} player {} value {:.2f} note {}",
				round, line, "SomePlayerName", 3.14159 * line, "the quick brown fox jumps over the lazy dog");
			const auto measure_legacy = [&]
			{
				const auto start = Now();
				legacy.logger->info(text);
				return Now() - start;
			};
			const auto measure_direct = [&]
			{
				const auto start = Now();
				const auto accepted = write_shared(level, plugin_name.data(), static_cast<std::uint32_t>(plugin_name.size()),
					text.data(), static_cast<std::uint32_t>(text.size()));
				const auto elapsed = Now() - start;
				if (!accepted)
					throw std::runtime_error("AsaApiLogMessage failed during the comparison");
				return elapsed;
			};
			LONGLONG legacy_sample;
			LONGLONG direct_sample;
			if ((line + round) % 2 == 0)
			{
				legacy_sample = measure_legacy();
				direct_sample = measure_direct();
			}
			else
			{
				direct_sample = measure_direct();
				legacy_sample = measure_legacy();
			}
			legacy_ticks += legacy_sample;
			direct_ticks += direct_sample;
			legacy.samples_us.push_back(TicksToMicroseconds(legacy_sample));
			direct.samples_us.push_back(TicksToMicroseconds(direct_sample));
		}
		legacy.round_ms.push_back(TicksToMicroseconds(legacy_ticks) / 1000.0);
		direct.round_ms.push_back(TicksToMicroseconds(direct_ticks) / 1000.0);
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

	std::string ConsoleDescription()
	{
		const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
		const DWORD out_type = (out != nullptr && out != INVALID_HANDLE_VALUE) ? GetFileType(out) : FILE_TYPE_UNKNOWN;
		const char* out_kind = out_type == FILE_TYPE_CHAR ? "console" : out_type == FILE_TYPE_DISK ? "file"
			: out_type == FILE_TYPE_PIPE ? "pipe" : "none/unknown";
		return "Console window: " + ConsoleState() + ", stdout: " + out_kind;
	}

	void AppendTimingTable(std::string& text, const std::vector<Scenario>& scenarios, int lines, const char* label)
	{
		std::string heading = label;
		heading.resize(12, ' ');
		text += heading + "median us   p95 us    p99 us    max us    mean us   ms per " + std::to_string(lines) + " lines (each round)\n";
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
	}

	std::string Report(const std::vector<Scenario>& scenarios, int lines, int rounds, std::optional<double> teardown_ms = std::nullopt)
	{
		const char* title = teardown_ms ? "LogBench: " : "LogBench compare: ";
		std::string text = title + std::to_string(lines) + " lines x " + std::to_string(rounds)
			+ " rounds per logger, timed on the calling thread. " + ConsoleDescription() + "\n";
		AppendTimingTable(text, scenarios, lines, "logger");
		if (teardown_ms)
			text += "async teardown (writing what was still queued, then joining its thread): " + Fixed(*teardown_ms, 1)
				+ " ms\nThe async workload starts after all synchronous rounds.";
		else
			text += "Identical preformatted info lines, alternating call order. Per-round totals sum the timed calls.";
		return text;
	}

	std::string CompareLogPaths(int lines, int rounds)
	{
		const HMODULE api = GetModuleHandleW(L"AsaApi.dll");
		const FARPROC entry = api ? GetProcAddress(api, "AsaApiLogMessage") : nullptr;
		if (!entry)
			return "LogBench compare: this AsaApi.dll has no AsaApiLogMessage export";
		const auto write_shared = reinterpret_cast<WriteSharedMessage>(reinterpret_cast<void*>(entry));

		std::vector<Scenario> scenarios{ {"legacy", Log::GetLog()}, {"direct", nullptr} };
		RunPairedRound(scenarios[0], scenarios[1], write_shared, 20, 0);
		for (auto& scenario : scenarios)
		{
			scenario.samples_us.clear();
			scenario.round_ms.clear();
			scenario.samples_us.reserve(static_cast<size_t>(lines) * rounds);
		}
		for (int round = 1; round <= rounds; ++round)
			RunPairedRound(scenarios[0], scenarios[1], write_shared, lines, round);
		return Report(scenarios, lines, rounds);
	}

	struct FileSample
	{
		int round = 0;
		int line = 0;
		LONGLONG write = -1;
		LONGLONG flush = -1;
		LONGLONG logger = -1;

		LONGLONG Total() const { return write + flush; }
	};

	std::string RunFileSplit(int lines, int rounds, bool pair_with_logger = false)
	{
		const auto& file = GetLogSinks().at(1);
		const auto run_id = Now();
		const std::string logger_name = "LogBench.filesplit";
		// Keep the file prefixes the same length and distinguish the two writes in rotated logs.
		const auto logger = pair_with_logger ? MakeLogger("LogBench.filewhole", {file}, true) : nullptr;
		constexpr char payload[] = "bench {} round {} line {} player {} value {:.2f} note {}";
		constexpr char player[] = "SomePlayerName";
		constexpr char note[] = "the quick brown fox jumps over the lazy dog";
		spdlog::pattern_formatter formatter(kPattern);
		const auto measure = [&](int round, int line)
		{
			const double value = 3.14159 * line;
			spdlog::details::log_msg msg(&logger_name, spdlog::level::info);
			msg.raw.write(payload, run_id, round, line, player, value, note);
			formatter.format(msg);
			const auto measure_logger = [&]
			{
				const auto start = Now();
				logger->info(payload, run_id, round, line, player, value, note);
				return Now() - start;
			};
			const bool logger_first = pair_with_logger && (round + line) % 2 == 0;
			auto logger_ticks = logger_first ? measure_logger() : -1;
			const auto start = Now();
			file->log(msg);
			const auto after_write = Now();
			file->flush();
			const auto end = Now();
			if (pair_with_logger && !logger_first)
				logger_ticks = measure_logger();
			return FileSample{round, line, after_write - start, end - after_write, logger_ticks};
		};

		for (int line = 0; line < 20; ++line)
			measure(0, line);

		std::vector<Scenario> rows{{"write", nullptr}, {"flush", nullptr}, {"total", nullptr}};
		if (pair_with_logger)
			rows.push_back({"logger", nullptr});
		for (auto& row : rows)
		{
			row.samples_us.reserve(static_cast<size_t>(lines) * rounds);
			row.round_ms.reserve(rounds);
		}
		FileSample slowest_write, slowest_flush, slowest_total, slowest_logger;
		for (int round = 1; round <= rounds; ++round)
		{
			std::array<LONGLONG, 4> round_ticks{};
			for (int line = 0; line < lines; ++line)
			{
				const auto sample = measure(round, line);
				const std::array ticks{sample.write, sample.flush, sample.Total(), sample.logger};
				for (size_t i = 0; i < rows.size(); ++i)
				{
					rows[i].samples_us.push_back(TicksToMicroseconds(ticks[i]));
					round_ticks[i] += ticks[i];
				}
				if (sample.write > slowest_write.write)
					slowest_write = sample;
				if (sample.flush > slowest_flush.flush)
					slowest_flush = sample;
				if (sample.Total() > slowest_total.Total())
					slowest_total = sample;
				if (sample.logger > slowest_logger.logger)
					slowest_logger = sample;
			}
			for (size_t i = 0; i < rows.size(); ++i)
				rows[i].round_ms.push_back(TicksToMicroseconds(round_ticks[i]) / 1000.0);
		}

		std::string text = fmt::format("LogBench {} run {}: {} lines x {} rounds, timed on the calling thread. {}\n",
			pair_with_logger ? "filepair" : "filesplit", run_id, lines, rounds, ConsoleDescription());
		AppendTimingTable(text, rows, lines, "phase");
		const auto append_slowest = [&](const char* label, const FileSample& sample)
		{
			text += fmt::format("Slowest {} at round {} line {}: write {:.2f} us, flush {:.2f} us\n",
				label, sample.round, sample.line, TicksToMicroseconds(sample.write), TicksToMicroseconds(sample.flush));
		};
		append_slowest("write", slowest_write);
		append_slowest("flush", slowest_flush);
		append_slowest("total", slowest_total);
		if (pair_with_logger)
		{
			text += fmt::format("Slowest logger at round {} line {}: {:.2f} us\n",
				slowest_logger.round, slowest_logger.line, TicksToMicroseconds(slowest_logger.logger));
			text += "Logger includes formatting and alternates with the split pair. Match [LogBench.filewhole] or "
				"[LogBench.filesplit] by run ID, round and line.";
		}
		else
			text += "Search [LogBench.filesplit] with the run ID, round and line. Write may rotate the log.";
		return text;
	}

	std::string RunStandardBench(int lines, int rounds)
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

		// Warm-up so the first timed line doesn't pay for first-use costs.
		for (int i = 0; i < 20; ++i)
			scenarios[0].logger->info("warm-up {}", i);

		for (int round = 1; round <= rounds; ++round)
			for (Scenario& s : scenarios)
				RunScenario(s, lines, round);

		// Its worker shares the file sink. Finish the synchronous measurements before starting it.
		auto async = std::make_shared<spdlog::async_logger>("LogBench.async", api_sinks.begin(), api_sinks.end(), 8192,
			spdlog::async_overflow_policy::block_retry, nullptr, std::chrono::milliseconds(1000));
		async->set_pattern(kPattern);
		async->flush_on(spdlog::level::off);
		auto& async_scenario = scenarios.emplace_back(Scenario{"async", std::move(async)});
		for (int round = 1; round <= rounds; ++round)
			RunScenario(async_scenario, lines, round);

		// Release the async logger: its destructor writes what is still queued and joins the worker thread.
		const LONGLONG teardown_start = Now();
		async_scenario.logger.reset();
		const double teardown_ms = TicksToMicroseconds(Now() - teardown_start) / 1000.0;
		return Report(scenarios, lines, rounds, teardown_ms);
	}

	std::string RunFileContext()
	{
		const auto& sinks = GetLogSinks();
		const auto run_id = Now();
		const auto logger = MakeLogger(fmt::format("LogBench.filecontext.{}", run_id), {sinks.at(1)}, true);
		Scenario buffered{"file", MakeLogger(fmt::format("LogBench.buffered.{}", run_id), {sinks.at(1)}, false)};
		Scenario console{"console", MakeLogger(fmt::format("LogBench.console.{}", run_id), {sinks.at(0)}, false)};

		Scenario warmup{"file+flush", logger};
		RunScenario(warmup, 20, 0);
		const auto measure = [&](const char* label, int first_round, Scenario* preceding)
		{
			Scenario measured{"file+flush", logger};
			for (int round = first_round; round < first_round + kFileContextRounds; ++round)
			{
				if (preceding)
					RunScenario(*preceding, kFileContextLines, round);
				RunScenario(measured, kFileContextLines, round);
			}
			measured.name = label;
			return measured;
		};

		std::vector<Scenario> rows;
		rows.reserve(3);
		rows.push_back(measure("alone", 1, nullptr));
		rows.push_back(measure("buffered", 3, &buffered));
		// The API can keep console output queued after a burst. Put it last.
		rows.push_back(measure("console", 5, &console));

		std::string text = fmt::format("LogBench filecontext run {}: {} lines x {} rounds per condition. {}\n",
			run_id, kFileContextLines, kFileContextRounds, ConsoleDescription());
		AppendTimingTable(text, rows, kFileContextLines, "condition");
		for (size_t i = 0; i < rows.size(); ++i)
		{
			const auto& samples = rows[i].samples_us;
			const auto middle = samples.begin() + kFileContextLines;
			std::vector<double> first(samples.begin(), middle), second(middle, samples.end());
			std::sort(first.begin(), first.end());
			std::sort(second.begin(), second.end());
			const auto slowest = std::max_element(samples.begin(), samples.end());
			const auto offset = slowest - samples.begin();
			const auto first_round = i * kFileContextRounds + 1;
			text += fmt::format("{} rounds {}/{} median: {:.2f} / {:.2f} us. Slowest at round {} line {}.\n",
				rows[i].name, first_round, first_round + 1, Percentile(first, .5), Percentile(second, .5),
				first_round + offset / kFileContextLines, offset % kFileContextLines);
		}
		text += "All rows time the full file+flush logger. Buffered and console bursts precede each round outside its timing.";
		return text;
	}

	std::string RunBench(const FString* command)
	{
		if (g_running)
			return "LogBench: already running";

		int lines = kDefaultLines;
		int rounds = kDefaultRounds;
		enum class Mode { Standard, Compare, FileSplit, FilePair, FileContext };
		Mode mode = Mode::Standard;
		{
			TArray<FString> parts;
			command->ParseIntoArray(parts, L" ", true);
			try
			{
				const auto option = parts.IsValidIndex(1) ? parts[1].ToString() : std::string{};
				if (option == "compare")
					mode = Mode::Compare;
				else if (option == "filesplit")
					mode = Mode::FileSplit;
				else if (option == "filepair")
					mode = Mode::FilePair;
				else if (option == "filecontext")
				{
					mode = Mode::FileContext;
					lines = kFileContextLines;
					rounds = kFileContextRounds;
				}
				const int first_value = mode == Mode::Standard ? 1 : 2;
				if (parts.IsValidIndex(first_value))
					lines = std::stoi(parts[first_value].ToString());
				if (parts.IsValidIndex(first_value + 1))
					rounds = std::stoi(parts[first_value + 1].ToString());
			}
			catch (const std::exception&)
			{
				return "LogBench: usage LogBench.Run [compare|filesplit|filepair] [lines 1-" + std::to_string(kMaxLines)
					+ "] [rounds 1-" + std::to_string(kMaxRounds) + "] or LogBench.Run filecontext";
			}
		}
		if (mode == Mode::FileContext && (lines != kFileContextLines || rounds != kFileContextRounds))
			return "LogBench: filecontext uses 5000 lines and 2 rounds per condition";
		if (lines < 1 || lines > kMaxLines || rounds < 1 || rounds > kMaxRounds || lines * rounds > kMaxTotalPerScenario)
			return "LogBench: lines 1-" + std::to_string(kMaxLines) + ", rounds 1-" + std::to_string(kMaxRounds)
				+ ", lines x rounds at most " + std::to_string(kMaxTotalPerScenario);

		g_running = true;
		std::string result;
		try
		{
			switch (mode)
			{
			case Mode::Standard: result = RunStandardBench(lines, rounds); break;
			case Mode::Compare: result = CompareLogPaths(lines, rounds); break;
			case Mode::FileSplit: result = RunFileSplit(lines, rounds); break;
			case Mode::FilePair: result = RunFileSplit(lines, rounds, true); break;
			case Mode::FileContext: result = RunFileContext(); break;
			}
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
	Log::GetLog()->info("LogBench loaded: run {} [compare|filesplit|filepair] [lines] [rounds] or {} filecontext over RCON (test servers only)",
		kCmdRun, kCmdRun);
	AsaApi::GetCommands().AddRconCommand(kCmdRun, &RconRun);
	AsaApi::GetCommands().AddConsoleCommand(kCmdRun, &ConsoleRun);
}

extern "C" __declspec(dllexport) void Plugin_Unload()
{
	AsaApi::GetCommands().RemoveRconCommand(kCmdRun);
	AsaApi::GetCommands().RemoveConsoleCommand(kCmdRun);
}
