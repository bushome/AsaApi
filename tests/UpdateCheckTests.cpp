// Stand-alone test for the update check's version and reply handling. Needs neither the game nor Windows:
//   cl /nologo /std:c++20 /EHsc /I..\AsaApi\Core\Private /I..\AsaApi\Core\Public UpdateCheckTests.cpp
//   g++ -std=c++20 -I../AsaApi/Core/Private -I../AsaApi/Core/Public UpdateCheckTests.cpp
#include <cstdio>

#include "UpdateCheckLogic.h"

using namespace API::UpdateCheck;

namespace
{
	int failures = 0;

	void Expect(bool ok, const char* what)
	{
		std::printf("%s  %s\n", ok ? "ok    " : "FAILED", what);
		failures += !ok;
	}

	bool Newer(const char* release, const char* installed)
	{
		return IsNewer(*ParseVersion(release), *ParseVersion(installed));
	}
}

int main()
{
	Expect(ToString(*ParseVersion("3.2")) == "3.2" && ToString(*ParseVersion("3.2.1")) == "3.2.1", "a label survives parsing");
	for (const char* bad : {"", "3", "3.", ".2", "3..2", "3.2.", "v3.2", "3.2 ", " 3.2", "3.2-rc1", "2.11-bb.2", "3.-2", "3.2\n@everyone",
	                        "3.12345678901", "1.2.3.4.5"})
		Expect(!ParseVersion(bad), (std::string("refused: '") + bad + "'").c_str());

	Expect(Newer("3.3", "3.2"), "a later version is newer");
	Expect(Newer("3.10", "3.9"), "3.10 is newer than 3.9");
	Expect(Newer("4.0", "3.9"), "a later major version is newer");
	Expect(Newer("3.2.1", "3.2"), "a patch release is newer");
	Expect(!Newer("3.2", "3.2") && !Newer("3.2.0", "3.2") && !Newer("3.2", "3.2.0"), "the same version is not newer");
	Expect(!Newer("3.1", "3.2") && !Newer("3.2", "3.2.1") && !Newer("2.11", "3.2"), "an earlier version is not newer");

	Expect(ToString(*ParseLatestRelease(R"({"id":1,"tag_name":"v3.3","draft":false,"body":"x"})")) == "3.3", "GitHub's reply is read");
	for (const char* bad : {"", "null", "[]", "{}", "<html>", R"({"tag_name":4})", R"({"tag_name":""})", R"({"tag_name":"3.3"})",
	                        R"({"tag_name":"vnext"})", R"({"tag_name":"v2.11-bb.2"})", R"({"tag_name":"v3.3")"})
		Expect(!ParseLatestRelease(bad), (std::string("refused reply: ") + bad).c_str());

	Expect(Notice(*ParseVersion("3.3"), "3.2", "bushome/AsaApi")
	       == "AsaApi 3.3 is available, this server runs 3.2 - https://github.com/bushome/AsaApi/releases/tag/v3.3", "the notice");
	Expect(DiscordMessage("a \"b\"") == R"({"content":"a \"b\""})", "the Discord message is valid JSON");

	std::printf("%d failed\n", failures);
	return failures != 0;
}
