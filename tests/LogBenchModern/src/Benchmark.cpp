#include "Benchmark.h"
#include <Logger/SharedLog.h>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <fmt/format.h>
#include <fmt/ranges.h>
#include <spdlog/logger.h>
#include <spdlog/sinks/callback_sink.h>
#include <spdlog/sinks/null_sink.h>
#include <spdlog/version.h>

#include <algorithm>
#include <chrono>
#include <memory>
#include <numeric>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace
{
	using Clock = std::chrono::steady_clock;
	using AsaApi::Logging::SharedLogLevel;
	using AsaApi::Logging::WriteSharedLog;
	using LogBenchModern::kName;
	constexpr char kFormat[] = "bench compare round {} line {} player {} value {:.2f} note {}";
	constexpr char kPlayer[] = "SomePlayerName";
	constexpr char kNote[] = "the quick brown fox jumps over the lazy dog";

	struct Samples
	{
		const char* label;
		std::vector<double> calls_us;
		std::vector<double> rounds_ms;

		Samples(const char* label, int lines, int rounds) : label(label)
		{
			calls_us.reserve(lines * rounds);
			rounds_ms.reserve(rounds);
		}

		void EndRound(int lines)
		{
			const auto sum = std::accumulate(calls_us.end() - lines, calls_us.end(), 0.0);
			rounds_ms.push_back(sum / 1000.0);
		}
	};

	template <class Action>
	double TimeCall(Action&& action)
	{
		const auto start = Clock::now();
		action();
		return std::chrono::duration<double, std::micro>(Clock::now() - start).count();
	}

	void LogFormatted(spdlog::logger& logger, int round, int line)
	{
		logger.info(kFormat, round, line, kPlayer, 3.14159 * line, kNote);
	}

	void RequireAccepted(bool accepted)
	{
		if (!accepted)
			throw std::runtime_error("AsaApiLogMessage rejected a benchmark line");
	}

	const char* ConsoleState()
	{
		const auto window = GetConsoleWindow();
		if (!window)
			return "none";
		if (!IsWindowVisible(window))
			return "yes, hidden";
		return IsIconic(window) ? "yes, minimized" : "yes, visible";
	}

	const char* StdoutType()
	{
		const auto out = GetStdHandle(STD_OUTPUT_HANDLE);
		if (out && out != INVALID_HANDLE_VALUE)
		{
			switch (GetFileType(out))
			{
			case FILE_TYPE_CHAR: return "console";
			case FILE_TYPE_DISK: return "file";
			case FILE_TYPE_PIPE: return "pipe";
			}
		}
		return "none/unknown";
	}

	void AppendRow(std::string& report, Samples& samples)
	{
		auto& calls = samples.calls_us;
		std::sort(calls.begin(), calls.end());
		const auto percentile = [&](double fraction)
		{
			return calls[static_cast<size_t>(fraction * (calls.size() - 1) + 0.5)];
		};
		const auto mean = std::accumulate(calls.begin(), calls.end(), 0.0) / calls.size();
		report += fmt::format("{:<12}{:<10.2f}{:<10.2f}{:<10.2f}{:<10.2f}{:<10.2f}",
			samples.label, percentile(0.50), percentile(0.95), percentile(0.99), calls.back(), mean);
		report += fmt::format("{:.1f}\n", fmt::join(samples.rounds_ms, " / "));
	}
}

std::string LogBenchModern::Run(int lines, int rounds)
{
	if (lines < 1 || lines > kMaxLines || rounds < 1 || rounds > kMaxRounds || lines * rounds > kMaxSamples)
		throw std::invalid_argument("out of range: lines 1-5000, rounds 1-10, at most 10000 lines per path");

	spdlog::logger null_logger(kName, std::make_shared<spdlog::sinks::null_sink_st>());
	bool accepted = false;
	spdlog::logger direct_logger(kName, std::make_shared<spdlog::sinks::callback_sink_st>(
		[&accepted](const spdlog::details::log_msg& message)
		{
			accepted = WriteSharedLog(SharedLogLevel::Info, kName, {message.payload.data(), message.payload.size()});
		}));
	null_logger.set_level(spdlog::level::info);
	direct_logger.set_level(spdlog::level::info);

	for (int line = 0; line < 20; ++line)
	{
		LogFormatted(null_logger, 0, line);
		accepted = false;
		LogFormatted(direct_logger, 0, line);
		RequireAccepted(accepted);
		RequireAccepted(WriteSharedLog(SharedLogLevel::Info, kName, fmt::format(kFormat, 0, line, kPlayer, 3.14159 * line, kNote)));
	}

	Samples null{"null", lines, rounds};
	Samples direct{"direct", lines, rounds};
	Samples text{"text", lines, rounds};
	for (int round = 1; round <= rounds; ++round)
	{
		for (int line = 0; line < lines; ++line)
		{
			null.calls_us.push_back(TimeCall([&] { LogFormatted(null_logger, round, line); }));
			const auto payload = fmt::format(kFormat, round, line, kPlayer, 3.14159 * line, kNote);
			const auto time_direct = [&]
			{
				accepted = false;
				direct.calls_us.push_back(TimeCall([&] { LogFormatted(direct_logger, round, line); }));
				RequireAccepted(accepted);
			};
			const auto time_text = [&]
			{
				bool written = false;
				text.calls_us.push_back(TimeCall([&] { written = WriteSharedLog(SharedLogLevel::Info, kName, payload); }));
				RequireAccepted(written);
			};
			if ((round + line) % 2 == 0)
			{
				time_direct();
				time_text();
			}
			else
			{
				time_text();
				time_direct();
			}
		}
		null.EndRound(lines);
		direct.EndRound(lines);
		text.EndRound(lines);
	}

	auto report = fmt::format("LogBenchModern: {} lines x {} rounds per path, timed on the calling thread. "
		"Console window: {}, stdout: {}\nfmt {}.{}.{} / spdlog {}.{}.{}\n"
		"path        median us p95 us    p99 us    max us    mean us   ms per {} lines (each round)\n",
		lines, rounds, ConsoleState(), StdoutType(), FMT_VERSION / 10000, FMT_VERSION / 100 % 100, FMT_VERSION % 100,
		SPDLOG_VER_MAJOR, SPDLOG_VER_MINOR, SPDLOG_VER_PATCH, lines);
	AppendRow(report, null);
	AppendRow(report, direct);
	AppendRow(report, text);
	report += "null: modern spdlog with a discard sink. direct: modern spdlog to the shared log. "
		"text: preformatted bytes to the shared log. Shared writes use identical info lines and alternate order. "
		"Per-round totals sum timed calls.";
	return report;
}
