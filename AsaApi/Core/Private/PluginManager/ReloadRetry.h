#pragma once

// When a pending plugin update (<name>.dll.ArkApi) that couldn't be applied may be tried again. Needs neither the game
// nor Windows, so tests/ReloadRetryTests.cpp can run it alone.

#include <algorithm>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <string>
#include <unordered_map>

namespace API
{
	struct ReloadFileState
	{
		std::uintmax_t size{0};
		std::filesystem::file_time_type write_time;

		bool operator==(const ReloadFileState&) const = default;
	};

	class ReloadRetry
	{
	public:
		// Whether this update may be tried now. Always true for a file that hasn't failed before.
		bool IsDue(const std::string& plugin, const ReloadFileState& file, std::time_t now)
		{
			const auto iter = Find(plugin, file);
			return iter == entries_.end() || now >= iter->second.next_try;
		}

		// Called when an attempt failed. Returns the seconds until the next one: 1 minute, then twice as long each
		// time, up to an hour.
		int Failed(const std::string& plugin, const ReloadFileState& file, std::time_t now)
		{
			Find(plugin, file); // drops the count of an earlier file
			Entry& entry = entries_[plugin];
			entry.file = file;
			const int delay = (std::min)(first_delay << (std::min)(entry.failures, 6), longest_delay);
			++entry.failures;
			entry.next_try = now + delay;
			return delay;
		}

		// True the first time it is called for this update, so the reason it has to wait is logged once
		bool FirstNotice(const std::string& plugin, const ReloadFileState& file)
		{
			Find(plugin, file);
			Entry& entry = entries_[plugin];
			entry.file = file;
			const bool first = !entry.noticed;
			entry.noticed = true;
			return first;
		}

		void Forget(const std::string& plugin)
		{
			entries_.erase(plugin);
		}

	private:
		static constexpr int first_delay = 60;
		static constexpr int longest_delay = 60 * 60;

		struct Entry
		{
			ReloadFileState file;
			int failures{0};
			std::time_t next_try{0};
			bool noticed{false};
		};

		using Entries = std::unordered_map<std::string, Entry>;

		// The entry for exactly this file. A changed file is a new update and starts over.
		Entries::iterator Find(const std::string& plugin, const ReloadFileState& file)
		{
			const auto iter = entries_.find(plugin);
			if (iter == entries_.end() || iter->second.file == file)
				return iter;

			entries_.erase(iter);
			return entries_.end();
		}

		Entries entries_;
	};
} // namespace API
