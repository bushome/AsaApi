// CrashProbe: crashes the server on request, to check logs/AsaApiCrashContext.log. Test servers only.
#include <API/ARK/Ark.h>
#include <Logger/Logger.h>

#include <atomic>
#include <stdexcept>
#include <Requests.h>

namespace
{
	constexpr auto crashCommand = "CrashProbe.Crash";
	constexpr auto hookTarget = "AGameState.DefaultTimer()";

	std::atomic<bool> crashInHook{false};
	std::atomic<bool> throwInTimer{false};

	// Read through a volatile pointer so the compiler can't remove the write
	int* volatile nullTarget = nullptr;

	__declspec(noinline) void WriteThroughNull()
	{
		*nullTarget = 1;
	}

	DECLARE_HOOK(AGameState_DefaultTimer, void, AGameState*);

	// Passes through until "CrashProbe.Crash hook" arms it; the next DefaultTimer call (within a second) crashes here
	void Hook_AGameState_DefaultTimer(AGameState* state)
	{
		if (crashInHook.exchange(false))
			WriteThroughNull();

		AGameState_DefaultTimer_original(state);
	}

	void Reply(RCONClientConnection* connection, RCONPacket* packet, const wchar_t* text)
	{
		FString reply(text);
		connection->SendMessageW(packet->Id, 0, &reply);
	}

	void Throw(RCONClientConnection* connection, RCONPacket* packet, UWorld*)
	{
		TArray<FString> parts;
		packet->Body.ParseIntoArray(parts, L" ", true);
		if (parts.Num() == 2 && parts[1].Equals(L"standard"))
			throw std::runtime_error("CrashProbe requested standard exception");
		if (parts.Num() == 2 && parts[1].Equals(L"unknown"))
			throw 1;
		if (parts.Num() == 2 && parts[1].Equals(L"timer"))
		{
			throwInTimer = true;
			Reply(connection, packet, L"One-shot timer exception armed.");
			return;
		}
		Reply(connection, packet, L"Usage: CrashProbe.Throw standard|unknown|timer");
	}

	void CheckTimer()
	{
		if (throwInTimer.exchange(false))
			throw std::runtime_error("CrashProbe requested timer exception");
	}

	void Ping(RCONClientConnection* connection, RCONPacket* packet, UWorld*)
	{
		Reply(connection, packet, L"CrashProbe alive");
	}

	// Fixed loopback-only endpoint and bounded request count, for the test fixture.
	void Http(RCONClientConnection* connection, RCONPacket* packet, UWorld*)
	{
		TArray<FString> parts;
		packet->Body.ParseIntoArray(parts, L" ", true);
		const bool fail = parts.Num() == 2 && parts[1].Equals(L"fail");
		if (parts.Num() != 2 || (!fail && !parts[1].Equals(L"ok")))
		{
			Reply(connection, packet, L"Usage: CrashProbe.Http ok|fail");
			return;
		}
		const std::string url = fail ? "http://127.0.0.1:18765/fail" : "http://127.0.0.1:18765/ok";
		for (int i = 1; i <= 12; ++i)
		{
			if (!API::Requests::Get().CreateGetRequest(url, [i, fail](bool success, std::string result)
			{
				Log::GetLog()->info("CrashProbe HTTP {} {}/12 success={} result={}", fail ? "fail" : "ok", i, success, result);
			}, {}, 5, 5, 5))
				Log::GetLog()->error("CrashProbe HTTP dispatch failed {}/12", i);
		}
		Reply(connection, packet, L"12 requests submitted; check ArkApi.log.");
	}

	void Crash(RCONClientConnection* connection, RCONPacket* packet, UWorld*)
	{
		TArray<FString> parts;
		packet->Body.ParseIntoArray(parts, L" ", true);

		if (parts.Num() == 2 && parts[1].Equals(L"command"))
		{
			Log::GetLog()->warn("CrashProbe: crashing inside the RCON command now");
			Log::GetLog()->flush();
			WriteThroughNull();
		}

		if (parts.Num() == 2 && parts[1].Equals(L"hook"))
		{
			Log::GetLog()->warn("CrashProbe: crashing inside the {} hook within a second", hookTarget);
			Log::GetLog()->flush();
			crashInHook = true;
			FString reply(L"Crash armed: the server goes down within a second.");
			connection->SendMessageW(packet->Id, 0, &reply);
			return;
		}

		FString reply(L"Usage: CrashProbe.Crash command|hook");
		connection->SendMessageW(packet->Id, 0, &reply);
	}
}

extern "C" __declspec(dllexport) void Plugin_Init()
{
	Log::Get().Init("CrashProbe");
	AsaApi::GetHooks().SetHook(hookTarget, &Hook_AGameState_DefaultTimer, &AGameState_DefaultTimer_original);
	AsaApi::GetCommands().AddRconCommand(crashCommand, &Crash);
	AsaApi::GetCommands().AddRconCommand("CrashProbe.Throw", &Throw);
	AsaApi::GetCommands().AddRconCommand("CrashProbe.Ping", &Ping);
	AsaApi::GetCommands().AddRconCommand("CrashProbe.Http", &Http);
	AsaApi::GetCommands().AddOnTimerCallback("CrashProbe.ThrowTimer", &CheckTimer);
}

extern "C" __declspec(dllexport) void Plugin_Unload()
{
	throwInTimer = false;
	AsaApi::GetCommands().RemoveOnTimerCallback("CrashProbe.ThrowTimer");
	AsaApi::GetCommands().RemoveRconCommand("CrashProbe.Http");
	AsaApi::GetCommands().RemoveRconCommand("CrashProbe.Ping");
	AsaApi::GetCommands().RemoveRconCommand("CrashProbe.Throw");
	AsaApi::GetCommands().RemoveRconCommand(crashCommand);
	AsaApi::GetHooks().DisableHook(hookTarget, &Hook_AGameState_DefaultTimer);
}
