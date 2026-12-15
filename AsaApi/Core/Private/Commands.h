#pragma once

#include <ICommands.h>

#include "CrashDiagnostics.h"

#include <algorithm>
#include <exception>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace AsaApi
{
	class Commands : public ICommands
	{
	public:
		Commands() = default;

		Commands(const Commands&) = delete;
		Commands(Commands&&) = delete;
		Commands& operator=(const Commands&) = delete;
		Commands& operator=(Commands&&) = delete;

		~Commands() override = default;

		void AddChatCommand(const FString& command, const std::function<void(AShooterPlayerController*, FString*, int, int)>&callback) override;
		void AddConsoleCommand(const FString& command, const std::function<void(APlayerController*, FString*, bool)>& callback) override;
		void AddRconCommand(const FString& command, const std::function<void(RCONClientConnection*, RCONPacket*, UWorld*)>& callback) override;

		void AddOnTickCallback(const FString& id, const std::function<void(float)>& callback) override;
		void AddOnTimerCallback(const FString& id, const std::function<void()>& callback) override;
		void AddOnChatMessageCallback(const FString& id, const std::function<bool(AShooterPlayerController*, FString*, int, int, bool, bool)>& callback) override;

		bool RemoveChatCommand(const FString& command) override;
		bool RemoveConsoleCommand(const FString& command) override;
		bool RemoveRconCommand(const FString& command) override;

		bool RemoveOnTickCallback(const FString& id) override;
		bool RemoveOnTimerCallback(const FString& id) override;
		bool RemoveOnChatMessageCallback(const FString& id) override;

		bool CheckChatCommands(AShooterPlayerController* shooter_player_controller, FString* message, int mode, int platform);
		bool CheckConsoleCommands(APlayerController* a_player_controller, FString* cmd, bool write_to_log);
		bool CheckRconCommands(RCONClientConnection* rcon_client_connection, RCONPacket* rcon_packet, UWorld* u_world);
		void CheckOnTickCallbacks(float delta_seconds);
		void CheckOnTimerCallbacks();
		bool CheckOnChatMessageCallbacks(AShooterPlayerController* player_controller, FString* message, int mode, int platform, bool spam_check, bool command_executed);

		void RemoveAllCommandsFromModule(HMODULE h_module);

	private:
		// Plugin file name without folder or extension, e.g. ArkShop; empty if unknown
		static std::string ModuleLabel(HMODULE h_module);

		template <typename T>
		struct Command
		{
			Command(FString command, std::function<T> callback, HMODULE h_module)
				: command(std::move(command)),
				callback(std::move(callback)),
				h_module(h_module),
				plugin(ModuleLabel(h_module)),
				label(this->command.ToString())
			{
			}

			FString command;
			std::function<T> callback;
			HMODULE h_module;
			// Worked out once here, so a crash report can name the plugin and command without doing any work
			std::string plugin;
			std::string label;
		};

		using ChatCommand = Command<void(AShooterPlayerController*, FString*, int, int)>;
		using ConsoleCommand = Command<void(APlayerController*, FString*, bool)>;
		using RconCommand = Command<void(RCONClientConnection*, RCONPacket*, UWorld*)>;

		using OnTickCallback = Command<void(float)>;
		using OnTimerCallback = Command<void()>;
		using OnChatMessageCallback = Command<bool(AShooterPlayerController*, FString*, int, int, bool, bool)>;

		template <typename T>
		bool RemoveCommand(const FString& command, std::vector<std::shared_ptr<T>>& commands)
		{
			auto iter = std::find_if(commands.begin(), commands.end(),
				[&command](const std::shared_ptr<T>& data) -> bool
				{
					return data->command == command;
				});

			if (iter != commands.end())
			{
				// drop the callback now, while the plugin that owns it is still loaded
				// (same reason as in `RemoveCommandsFromModule` below)
				(*iter)->callback = nullptr;
				commands.erase(iter);

				return true;
			}

			return false;
		}

		template <typename T>
		void RemoveCommandsFromModule(std::vector<std::shared_ptr<T>>& commands, HMODULE h_module)
		{
			for (const auto& data : commands)
			{
				// released here because a snapshot taken by a Check* loop can outlive FreeLibrary
				if (data && data->h_module == h_module)
					data->callback = nullptr;
			}

			commands.erase(std::remove_if(commands.begin(), commands.end(),
				[h_module](const std::shared_ptr<T>& data) -> bool
				{
					return !data || data->h_module == h_module;
				}), commands.end());
		}

		// Logs an exception thrown by a plugin's command or callback. kind names the callback type.
		static void ReportCallbackException(const char* kind, const FString& name, HMODULE h_module, const char* what);

		// Runs a plugin callback. An exception thrown out of it is logged instead of ending the server,
		// since the game calls these from its own code without a try/catch.
		template <typename T, typename F>
		static bool Guarded(const char* kind, const T& data, F&& call)
		{
			const API::CrashDiagnostics::Activity activity(kind, data.h_module, data.plugin, data.label);
			try
			{
				call();
				return true;
			}
			catch (const std::exception& error)
			{
				ReportCallbackException(kind, data.command, data.h_module, error.what());
			}
			catch (...)
			{
				ReportCallbackException(kind, data.command, data.h_module, nullptr);
			}
			return false;
		}

		template <typename T, typename... Args>
		bool CheckCommands(const char* kind, const FString& message, const std::vector<std::shared_ptr<T>>& commands, Args&&... args)
		{
			TArray<FString> parsed;
			message.ParseIntoArray(parsed, L" ", true);

			if (!parsed.IsValidIndex(0))
			{
				return false;
			}

			const FString command_text = parsed[0];
			const auto tmp_commands = commands;

			for (const auto& command : tmp_commands)
			{
				if (command && command->callback && command_text.Compare(command->command, ESearchCase::IgnoreCase) == 0)
				{
					// Handled either way: a command that threw still isn't passed on to the game
					Guarded(kind, *command, [&] { command->callback(std::forward<Args>(args)...); });

					return true;
				}
			}

			return false;
		}

		std::vector<std::shared_ptr<ChatCommand>> chat_commands_;
		std::vector<std::shared_ptr<ConsoleCommand>> console_commands_;
		std::vector<std::shared_ptr<RconCommand>> rcon_commands_;

		std::vector<std::shared_ptr<OnTickCallback>> on_tick_callbacks_;
		std::vector<std::shared_ptr<OnTimerCallback>> on_timer_callbacks_;
		std::vector<std::shared_ptr<OnChatMessageCallback>> on_chat_message_callbacks_;
	};
} // namespace AsaApi
