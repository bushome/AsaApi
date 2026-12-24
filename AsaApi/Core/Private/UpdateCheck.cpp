#include "UpdateCheck.h"

#include <filesystem>
#include <fstream>
#include <memory>
#include <unordered_map>

#include <Logger/Logger.h>
#include <Requests.h>
#include <Timer.h>
#include <Tools.h>

#include "ApiConfig.h"
#include "UpdateCheckLogic.h"

namespace API::UpdateCheck
{
	namespace
	{
		constexpr int check_interval = 24 * 60 * 60;

		// Runs on the game thread only: timers and request callbacks are both called there
		class Checker : public std::enable_shared_from_this<Checker>
		{
		public:
			Checker(std::string installed, Version version, std::string repository, std::string webhook)
				: installed_(std::move(installed)),
				  version_(std::move(version)),
				  repository_(std::move(repository)),
				  webhook_(std::move(webhook)),
				  announced_(ReadAnnounced())
			{
			}

			void Check()
			{
				// GitHub refuses requests without a user agent
				const bool sent = Requests::Get().CreateGetRequest(
					"https://api.github.com/repos/" + repository_ + "/releases/latest",
					[self = shared_from_this()](bool success, const std::string& result)
					{
						self->OnReply(success, result);
					},
					{"User-Agent:AsaApi/" + installed_, "Accept:application/vnd.github+json"});

				if (!sent)
					Log::GetLog()->warn("Update check: the request couldn't be started, trying again in 24 hours");
			}

		private:
			void OnReply(bool success, const std::string& result)
			{
				if (!success)
				{
					Log::GetLog()->warn("Update check: the request to GitHub failed ({}), trying again in 24 hours",
					                    result.empty() ? "connection failed" : result);
					return;
				}

				const auto release = ParseLatestRelease(result);
				if (!release)
				{
					Log::GetLog()->warn("Update check: GitHub's answer has no usable version, trying again in 24 hours");
					return;
				}

				if (!IsNewer(*release, version_))
				{
					if (!logged_current_)
						Log::GetLog()->info("Update check: {} is the latest version", installed_);
					logged_current_ = true;
					return;
				}

				const std::string label = ToString(*release);
				const std::string notice = Notice(*release, installed_, repository_);

				if (logged_ != label)
					Log::GetLog()->warn(notice);
				logged_ = label;

				if (!webhook_.empty() && announced_ != label)
					Announce(label, notice);
			}

			void Announce(const std::string& label, const std::string& notice)
			{
				Requests::Get().CreatePostRequest(webhook_,
					[self = shared_from_this(), label](bool success, const std::string& result,
					                                   const std::unordered_map<std::string, std::string>&)
					{
						if (!success)
						{
							Log::GetLog()->warn("Update check: Discord didn't take the message ({}), trying again in 24 hours",
							                    result.empty() ? "connection failed" : result);
							return;
						}

						self->announced_ = label;
						WriteAnnounced(label);
					},
					DiscordMessage(notice), "application/json");
			}

			// Remembers which version Discord was told about, so a restart doesn't repeat the message
			static std::filesystem::path StatePath()
			{
				return std::filesystem::path(AsaApi::Tools::GetCurrentDir()) / "ArkApi" / "UpdateCheck.json";
			}

			static std::string ReadAnnounced()
			{
				std::ifstream file(StatePath());
				if (!file)
					return "";

				return AsaApi::Config::Value(nlohmann::json::parse(file, nullptr, false), "Announced", "");
			}

			static void WriteAnnounced(const std::string& label)
			{
				std::ofstream file(StatePath(), std::ios::trunc);
				file << nlohmann::json{{"Announced", label}}.dump(2) << '\n';
				file.close();
				if (!file)
					Log::GetLog()->warn("Update check: ArkApi/UpdateCheck.json can't be written, Discord will be told again after a restart");
			}

			const std::string installed_;
			const Version version_;
			const std::string repository_;
			const std::string webhook_;
			std::string announced_;
			std::string logged_;
			bool logged_current_{false};
		};

		void StartChecker(const std::string& installed, const std::string& repository)
		{
			const nlohmann::json& settings = AsaApi::Config::Settings();
			if (!AsaApi::Config::Value(settings, "UpdateCheck", false))
			{
				Log::GetLog()->info(
					"Update check is off. Set \"UpdateCheck\": true under settings in config.json to be told about new versions");
				return;
			}

			const auto version = ParseVersion(installed);
			if (!version)
			{
				Log::GetLog()->warn("Update check is off: {} is not a release version", installed);
				return;
			}

			std::string webhook = AsaApi::Config::Value(settings, "UpdateWebhook", "");
			if (!webhook.empty() && !webhook.starts_with("https://"))
			{
				Log::GetLog()->warn("Update check: UpdateWebhook is not an https:// address, so only the log is used");
				webhook.clear();
			}

			// The timer keeps the checker alive. It runs the first check as soon as the map is up, then one a day.
			const auto checker = std::make_shared<Checker>(installed, *version, repository, std::move(webhook));
			Timer::Get().RecurringExecute(FString(L"API.UpdateCheck"), [checker] { checker->Check(); }, check_interval, -1, false);
		}
	}

	void Start(const std::string& installed, const std::string& repository)
	{
		// Called while the engine starts, where nothing may escape
		try
		{
			StartChecker(installed, repository);
		}
		catch (const std::exception& error)
		{
			Log::GetLog()->error("The update check couldn't be started - {}", error.what());
		}
	}
} // namespace API::UpdateCheck
