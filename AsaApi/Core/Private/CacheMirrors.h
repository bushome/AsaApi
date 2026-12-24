#pragma once

#include <cstddef>
#include <string>
#include <vector>

// Which address an offsets cache is fetched from. Kept free of other AsaApi code so the stand-alone test can build it.
namespace API::CacheMirrors
{
	enum class LocalCacheStatus
	{
		Current,     // the mirror has the cache that is already here
		Newer,       // the mirror at index has another one
		Unavailable  // no mirror that may replace the local cache has a file for this executable
	};

	struct LocalCacheCheck
	{
		LocalCacheStatus status;
		std::size_t index;        // into the list of addresses, for Newer
		std::string last_modified;
	};

	// Compares a good local cache with the mirrors, in order. Only the mirror it came from and the ones listed before that
	// one may replace it: while the preferred mirror is down, a cache from it stays instead of being swapped for another
	// mirror's. source is empty for a cache an older version stored.
	// get_last_modified(url, value) returns false if the mirror can't be reached or doesn't have the file.
	template <typename GetLastModified>
	LocalCacheCheck CheckLocalCache(const std::vector<std::string>& urls, const std::string& source,
	                                const std::string& local_last_modified, GetLastModified&& get_last_modified)
	{
		for (std::size_t i = 0; i < urls.size(); ++i)
		{
			std::string last_modified;
			if (get_last_modified(urls[i], last_modified))
			{
				return {last_modified == local_last_modified ? LocalCacheStatus::Current : LocalCacheStatus::Newer, i,
				        last_modified};
			}

			if (urls[i] == source)
				break;
		}

		return {LocalCacheStatus::Unavailable, 0, {}};
	}
}
