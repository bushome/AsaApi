#pragma once

// The part of the update check that needs neither the game nor Windows, so tests/UpdateCheckTests.cpp can run it alone.

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "json.hpp"

namespace API::UpdateCheck
{
	// A release label such as 3.2 or 3.2.1, as its numbers
	using Version = std::vector<int>;

	// Accepts exactly two to four numbers with dots between them. Everything shown to the owner is built from the
	// result, so nothing else a reply contains can reach the log or Discord.
	inline std::optional<Version> ParseVersion(std::string_view text)
	{
		Version version;
		for (;;)
		{
			size_t length = 0;
			int value = 0;
			while (length < text.size() && text[length] >= '0' && text[length] <= '9')
			{
				if (length == 6)
					return std::nullopt;
				value = value * 10 + (text[length++] - '0');
			}
			if (length == 0 || version.size() == 4)
				return std::nullopt;

			version.push_back(value);
			text.remove_prefix(length);
			if (text.empty())
				break;
			if (text.front() != '.')
				return std::nullopt;
			text.remove_prefix(1);
		}

		if (version.size() < 2)
			return std::nullopt;

		return version;
	}

	// Reads the version from GitHub's description of the latest release
	inline std::optional<Version> ParseLatestRelease(const std::string& body)
	{
		const auto release = nlohmann::json::parse(body, nullptr, false);
		if (!release.is_object())
			return std::nullopt;

		const auto tag = release.find("tag_name");
		if (tag == release.end() || !tag->is_string())
			return std::nullopt;

		const auto& name = tag->get_ref<const std::string&>();
		if (name.empty() || name.front() != 'v')
			return std::nullopt;

		return ParseVersion(std::string_view(name).substr(1));
	}

	// 3.2 and 3.2.0 are the same version
	inline bool IsNewer(Version release, Version installed)
	{
		release.resize(4);
		installed.resize(4);
		return release > installed;
	}

	inline std::string ToString(const Version& version)
	{
		std::string text;
		for (const int part : version)
			text += (text.empty() ? "" : ".") + std::to_string(part);
		return text;
	}

	inline std::string Notice(const Version& release, const std::string& installed, const std::string& repository)
	{
		const std::string label = ToString(release);
		return "AsaApi " + label + " is available, this server runs " + installed + " - https://github.com/" + repository
			+ "/releases/tag/v" + label;
	}

	inline std::string DiscordMessage(const std::string& notice)
	{
		return nlohmann::json{{"content", notice}}.dump();
	}
} // namespace API::UpdateCheck
