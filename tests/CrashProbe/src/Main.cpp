// CrashProbe: crashes the server on request, to check logs/AsaApiCrashContext.log. Test servers only.
#include <API/ARK/Ark.h>
#include <Logger/Logger.h>

#include <atomic>

namespace
{
	constexpr auto crashCommand = "CrashProbe.Crash";
	constexpr auto hookTarget = "AGameState.DefaultTimer()";

	std::atomic<bool> crashInHook{false};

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
}

extern "C" __declspec(dllexport) void Plugin_Unload()
{
	AsaApi::GetCommands().RemoveRconCommand(crashCommand);
	AsaApi::GetHooks().DisableHook(hookTarget, &Hook_AGameState_DefaultTimer);
}
