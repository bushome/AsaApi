// HookChainProbe: three hooks on one engine function, added and removed on request, each counting its calls.
// Test servers only. See README.md.
#include <API/ARK/Ark.h>
#include <Logger/Logger.h>

#include <array>
#include <atomic>
#include <cstring>
#include <string>

namespace
{
	constexpr auto command = "HookChainProbe";
	constexpr auto target = "AGameState.DefaultTimer()"; // called about once a second on the game thread

	using DefaultTimerFn = void(__fastcall*)(AGameState*);

	struct Slot
	{
		const char* name;
		void* detour;
		DefaultTimerFn original = nullptr;
		bool installed = false;
		std::atomic<unsigned> calls{0};
		std::atomic<unsigned> returns{0};
	};

	void __fastcall HookA(AGameState* state);
	void __fastcall HookB(AGameState* state);
	void __fastcall HookC(AGameState* state);

	std::array<Slot, 3> slots{{{"A", reinterpret_cast<void*>(&HookA)}, {"B", reinterpret_cast<void*>(&HookB)},
		{"C", reinterpret_cast<void*>(&HookC)}}};

	// Each hook counts, then calls on down the chain; a broken chain shows up as a count that stops.
	// Counting the return as well keeps the hook on the call stack: with nothing after the call the compiler turns it
	// into a jump, and the check that refuses to unload a running plugin would have nothing to find
	void Run(Slot& slot, AGameState* state)
	{
		++slot.calls;
		slot.original(state);
		++slot.returns;
	}

	void __fastcall HookA(AGameState* state) { Run(slots[0], state); }
	void __fastcall HookB(AGameState* state) { Run(slots[1], state); }
	void __fastcall HookC(AGameState* state) { Run(slots[2], state); }

	bool Add(Slot& slot)
	{
		if (!slot.installed)
			slot.installed = AsaApi::GetHooks().SetHook(target, slot.detour, &slot.original);
		return slot.installed;
	}

	bool Remove(Slot& slot)
	{
		if (slot.installed && AsaApi::GetHooks().DisableHook(target, slot.detour))
			slot.installed = false;
		return !slot.installed;
	}

	std::string Status()
	{
		std::string text;
		for (auto& slot : slots)
		{
			text += slot.name;
			text += slot.installed ? " on, " : " off, ";
			text += std::to_string(slot.calls.exchange(0));
			text += " calls since last status. ";
		}
		return text;
	}

	Slot* Find(const FString& name)
	{
		const std::string text = name.ToString();
		for (auto& slot : slots)
			if (_stricmp(text.c_str(), slot.name) == 0)
				return &slot;
		return nullptr;
	}

	void Rcon(RCONClientConnection* connection, RCONPacket* packet, UWorld*)
	{
		TArray<FString> parts;
		packet->Body.ParseIntoArray(parts, L" ", true);

		std::string reply = "Usage: HookChainProbe status | add A|B|C | remove A|B|C";
		if (parts.Num() == 2 && parts[1].Equals(L"status", ESearchCase::IgnoreCase))
		{
			reply = Status();
		}
		else if (parts.Num() == 3)
		{
			Slot* slot = Find(parts[2]);
			const bool add = parts[1].Equals(L"add", ESearchCase::IgnoreCase);
			const bool remove = parts[1].Equals(L"remove", ESearchCase::IgnoreCase);
			if (slot && (add || remove))
			{
				const bool ok = add ? Add(*slot) : Remove(*slot);
				reply = std::string(add ? "add " : "remove ") + slot->name + (ok ? " ok. " : " FAILED. ") + Status();
			}
		}

		Log::GetLog()->info("HookChainProbe: {}", reply);
		FString text(std::wstring(reply.begin(), reply.end()).c_str());
		connection->SendMessageW(packet->Id, 0, &text);
	}
}

extern "C" __declspec(dllexport) void Plugin_Init()
{
	Log::Get().Init("HookChainProbe");
	for (auto& slot : slots)
		Add(slot);
	AsaApi::GetCommands().AddRconCommand(command, &Rcon);
	Log::GetLog()->info("HookChainProbe: {}", Status());
}

extern "C" __declspec(dllexport) void Plugin_Unload()
{
	AsaApi::GetCommands().RemoveRconCommand(command);
	// Hooks are left for AsaApi to remove at unload, so its module sweep is tested too
}
