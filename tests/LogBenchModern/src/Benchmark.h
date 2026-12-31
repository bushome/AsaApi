#pragma once

#include <string>

namespace LogBenchModern
{
	inline constexpr char kName[] = "LogBenchModern";
	inline constexpr char kCommand[] = "LogBenchModern.Run";
	inline constexpr int kDefaultLines = 500;
	inline constexpr int kDefaultRounds = 3;
	inline constexpr int kMaxLines = 5000;
	inline constexpr int kMaxRounds = 10;
	inline constexpr int kMaxSamples = 10000;

	std::string Run(int lines, int rounds);
}
