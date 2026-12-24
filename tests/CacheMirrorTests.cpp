// Stand-alone test for which address the offsets cache is fetched from. Needs neither the game nor Windows:
//   cl /nologo /std:c++20 /EHsc /I..\AsaApi\Core\Private CacheMirrorTests.cpp
//   g++ -std=c++20 -I../AsaApi/Core/Private CacheMirrorTests.cpp
#include <cstdio>
#include <map>

#include "CacheMirrors.h"

using namespace API::CacheMirrors;

namespace
{
	int failures = 0;

	void Expect(bool ok, const char* what)
	{
		std::printf("%s  %s\n", ok ? "ok    " : "FAILED", what);
		failures += !ok;
	}

	const std::vector<std::string> urls{"a/", "b/", "c/"};
	std::string asked;

	// files: the mirrors that answer and their Last-Modified value. The others are down or answer 404
	LocalCacheCheck Check(const std::string& source, const std::string& local, const std::map<std::string, std::string>& files)
	{
		asked.clear();
		return CheckLocalCache(urls, source, local, [&](const std::string& url, std::string& value)
		{
			asked += url[0];
			const auto file = files.find(url);
			if (file == files.end())
				return false;
			value = file->second;
			return true;
		});
	}
}

int main()
{
	using enum LocalCacheStatus;

	auto check = Check("a/", "1", {{"a/", "1"}, {"b/", "2"}});
	Expect(check.status == Current && asked == "a", "same file on the mirror it came from: nothing else is asked");

	check = Check("a/", "1", {{"a/", "3"}});
	Expect(check.status == Newer && check.index == 0 && check.last_modified == "3", "the mirror it came from has a new one");

	check = Check("a/", "1", {{"b/", "2"}, {"c/", "2"}});
	Expect(check.status == Unavailable && asked == "a", "the first mirror is down: its cache isn't swapped for another mirror's");

	check = Check("b/", "2", {{"a/", "1"}, {"b/", "2"}});
	Expect(check.status == Newer && check.index == 0, "a cache from the second mirror is replaced once the first one has the file");

	check = Check("b/", "2", {{"b/", "2"}});
	Expect(check.status == Current && asked == "ab", "and is current while the first one doesn't");

	check = Check("", "1", {{"b/", "1"}});
	Expect(check.status == Current && check.index == 1, "a cache stored by an older version is compared with the first mirror that answers");

	check = Check("", "1", {{"b/", "2"}});
	Expect(check.status == Newer && check.index == 1, "which may replace it");

	check = Check("gone/", "1", {{"c/", "2"}});
	Expect(check.status == Newer && check.index == 2, "a mirror that was taken off the list counts as unknown");

	check = Check("", "1", {});
	Expect(check.status == Unavailable && asked == "abc", "all mirrors down: each is asked once");

	std::printf(failures ? "%d FAILED\n" : "ALL OK\n", failures);
	return failures != 0;
}
