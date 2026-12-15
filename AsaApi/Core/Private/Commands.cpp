#include "Commands.h"

#include <intrin.h>

#include "IBaseApi.h"

#include <Logger/Logger.h>

namespace
{
	HMODULE ModuleFromAddress(void* address)
	{
		HMODULE h_module = nullptr;
		GetModuleHandleExA(
			GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
			static_cast<LPCSTR>(address),
			&h_module);

		return h_module;
	}

	std::string ModuleFileName(HMODULE h_module)
	{
		char path[MAX_PATH]{};
		if (!h_module || !GetModuleFileNameA(h_module, path, MAX_PATH))
			return "an unknown module";

		const std::string full(path);
		const auto slash = full.find_last_of("\\/");
		return slash != std::string::npos ? full.substr(slash + 1) : full;
	}
}

namespace AsaApi
{
	std::string Commands::ModuleLabel(HMODULE h_module)
	{
		if (!h_module)
			return {};

		std::string name = ModuleFileName(h_module);
		if (const auto dot = name.find('.'); dot != std::string::npos)
			name.resize(dot);
		return name;
	}

	void Commands::ReportCallbackException(const char* kind, const FString& name, HMODULE h_module, const char* what)
	{
		try
		{
			if (what)
				Log::GetLog()->error("{} '{}' from {} threw: {}", kind, name.ToString(), ModuleFileName(h_module), what);
			else
				Log::GetLog()->error("{} '{}' from {} threw an unknown exception", kind, name.ToString(), ModuleFileName(h_module));
		}
		catch (...)
		{
		}
	}

	void Commands::AddChatCommand(const FString& command,
		const std::function<void(AShooterPlayerController*, FString*, int, int)>&callback)
	{
		chat_commands_.push_back(std::make_shared<ChatCommand>(command, callback, ModuleFromAddress(_ReturnAddress())));
	}

	void Commands::AddConsoleCommand(const FString& command,
		const std::function<void(APlayerController*, FString*, bool)>& callback)
	{
		console_commands_.push_back(std::make_shared<ConsoleCommand>(command, callback, ModuleFromAddress(_ReturnAddress())));
	}

	void Commands::AddRconCommand(const FString& command, const std::function<void(RCONClientConnection*, RCONPacket*, UWorld*)>& callback)
	{
		rcon_commands_.push_back(std::make_shared<RconCommand>(command, callback, ModuleFromAddress(_ReturnAddress())));
	}

	void Commands::AddOnTickCallback(const FString& id, const std::function<void(float)>& callback)
	{
		on_tick_callbacks_.push_back(std::make_shared<OnTickCallback>(id, callback, ModuleFromAddress(_ReturnAddress())));
	}

	void Commands::AddOnTimerCallback(const FString& id, const std::function<void()>& callback)
	{
		on_timer_callbacks_.push_back(std::make_shared<OnTimerCallback>(id, callback, ModuleFromAddress(_ReturnAddress())));
	}

	void Commands::AddOnChatMessageCallback(const FString& id, const std::function<bool(AShooterPlayerController*, FString*, int, int, bool, bool)>& callback)
	{
		on_chat_message_callbacks_.push_back(std::make_shared<OnChatMessageCallback>(id, callback, ModuleFromAddress(_ReturnAddress())));
	}

	bool Commands::RemoveChatCommand(const FString& command)
	{
		return RemoveCommand<ChatCommand>(command, chat_commands_);
	}

	bool Commands::RemoveConsoleCommand(const FString& command)
	{
		return RemoveCommand<ConsoleCommand>(command, console_commands_);
	}

	bool Commands::RemoveRconCommand(const FString& command)
	{
		return RemoveCommand<RconCommand>(command, rcon_commands_);
	}

	bool Commands::RemoveOnTickCallback(const FString& id)
	{
		return RemoveCommand<OnTickCallback>(id, on_tick_callbacks_);
	}

	bool Commands::RemoveOnTimerCallback(const FString& id)
	{
		return RemoveCommand<OnTimerCallback>(id, on_timer_callbacks_);
	}

	bool Commands::RemoveOnChatMessageCallback(const FString& id)
	{
		return RemoveCommand<OnChatMessageCallback>(id, on_chat_message_callbacks_);
	}

	bool Commands::CheckChatCommands(AShooterPlayerController* shooter_player_controller, FString* message, int mode, int platform)
	{
		return CheckCommands<ChatCommand>("Chat command", *message, chat_commands_, shooter_player_controller, message, mode, platform);
	}

	bool Commands::CheckConsoleCommands(APlayerController* a_player_controller, FString* cmd, bool write_to_log)
	{
		return CheckCommands<ConsoleCommand>("Console command", *cmd, console_commands_, a_player_controller, cmd, write_to_log);
	}

	bool Commands::CheckRconCommands(RCONClientConnection* rcon_client_connection, RCONPacket* rcon_packet,
		UWorld* u_world)
	{
		return CheckCommands<RconCommand>("RCON command", rcon_packet->Body, rcon_commands_, rcon_client_connection, rcon_packet,
			u_world);
	}

	void Commands::CheckOnTickCallbacks(float delta_seconds)
	{
		const auto tmp_tick_callbacks = on_tick_callbacks_;
		for (const auto& data : tmp_tick_callbacks)
		{
			if (data && data->callback)
			{
				Guarded("Tick callback", *data, [&] { data->callback(delta_seconds); });
			}
		}
	}

	void Commands::CheckOnTimerCallbacks()
	{
		const auto tmp_timer_callbacks = on_timer_callbacks_;
		for (const auto& data : tmp_timer_callbacks)
		{
			if (data && data->callback)
			{
				Guarded("Timer callback", *data, [&] { data->callback(); });
			}
		}
	}

	bool Commands::CheckOnChatMessageCallbacks(
		AShooterPlayerController* player_controller,
		FString* message,
		int mode,
		int platform,
		bool spam_check,
		bool command_executed)
	{
		const auto tmp_chat_callbacks = on_chat_message_callbacks_;

		bool prevent_default = false;
		for (const auto& data : tmp_chat_callbacks)
		{
			if (data && data->callback)
			{
				Guarded("Chat message callback", *data, [&]
				{
					prevent_default |= data->callback(player_controller, message, mode, platform, spam_check, command_executed);
				});
			}
		}

		return prevent_default;
	}

	void Commands::RemoveAllCommandsFromModule(HMODULE h_module)
	{
		if (!h_module)
			return;

		RemoveCommandsFromModule(chat_commands_, h_module);
		RemoveCommandsFromModule(console_commands_, h_module);
		RemoveCommandsFromModule(rcon_commands_, h_module);
		RemoveCommandsFromModule(on_tick_callbacks_, h_module);
		RemoveCommandsFromModule(on_timer_callbacks_, h_module);
		RemoveCommandsFromModule(on_chat_message_callbacks_, h_module);
	}

	// Free function
	ICommands& GetCommands()
	{
		return *API::game_api->GetCommands();
	}
} // namespace AsaApi