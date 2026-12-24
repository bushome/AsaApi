#pragma once

#include <string>

namespace API::UpdateCheck
{
	/**
	 * \brief Tells the owner when a newer release of this API is out: a line in the API log and, if set, a Discord
	 * message. Asks GitHub at startup and once a day. Only reads the release's name; downloads and replaces nothing.
	 * Off unless "UpdateCheck" is true in config.json. Call on the game thread, once the engine has started.
	 * \param installed Release label of this API
	 * \param repository GitHub repository of this API, as owner/name
	 */
	void Start(const std::string& installed, const std::string& repository);
} // namespace API::UpdateCheck
