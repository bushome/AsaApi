// Stand-alone test for when a refused plugin update is tried again. Needs neither the game nor Windows:
//   cl /nologo /std:c++20 /EHsc /I..\AsaApi\Core\Private\PluginManager ReloadRetryTests.cpp
//   g++ -std=c++20 -I../AsaApi/Core/Private/PluginManager ReloadRetryTests.cpp
#include <cstdio>

#include "ReloadRetry.h"

using namespace API;

namespace
{
	int failures = 0;

	void Expect(bool ok, const char* what)
	{
		std::printf("%s  %s\n", ok ? "ok    " : "FAILED", what);
		failures += !ok;
	}
}

int main()
{
	const ReloadFileState file{100, std::filesystem::file_time_type(std::chrono::seconds(1))};
	const ReloadFileState changed{100, std::filesystem::file_time_type(std::chrono::seconds(2))};
	ReloadRetry retry;

	Expect(retry.IsDue("A", file, 0), "a new update is tried at once");
	Expect(retry.Failed("A", file, 1000) == 60, "the first retry waits a minute");
	Expect(!retry.IsDue("A", file, 1059) && retry.IsDue("A", file, 1060), "not before, but then");
	Expect(retry.IsDue("B", file, 1000), "another plugin isn't held up");

	int total = 0;
	int delay = 0;
	for (const int expected : {120, 240, 480, 960, 1920, 3600, 3600, 3600})
		total += (delay = retry.Failed("A", file, 1000)) == expected;
	Expect(total == 8, "the wait doubles up to an hour");
	for (int i = 0; i < 100; ++i)
		delay = retry.Failed("A", file, 1000);
	Expect(delay == 3600, "and stays there");

	Expect(retry.IsDue("A", changed, 1001), "a changed file is tried at once");
	Expect(retry.Failed("A", changed, 1000) == 60, "and starts over");

	Expect(retry.FirstNotice("C", file) && !retry.FirstNotice("C", file), "the reason is logged once");
	Expect(retry.IsDue("C", file, 0), "a notice doesn't delay the update");
	Expect(retry.FirstNotice("C", changed), "and again for a changed file");
	retry.Forget("C");
	Expect(retry.FirstNotice("C", changed), "and after the file was removed and put back");

	std::printf("%d failed\n", failures);
	return failures != 0;
}
