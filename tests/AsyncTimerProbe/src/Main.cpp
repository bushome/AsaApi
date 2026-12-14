#include <Timer.h>
#include <Logger/Logger.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>

namespace
{
	using namespace std::chrono_literals;

	constexpr auto runCommand = "AsyncTimerProbe.Run";
	constexpr int tickIntervalSeconds = 60;
	constexpr int shortCallbackSeconds = 4;
	constexpr int longCallbackSeconds = 30;

	void LogTick()
	{
		Log::GetLog()->info("AsyncTimerProbe tick. Next tick in {} seconds.", tickIntervalSeconds);
	}

	bool StartTimedCallback(int seconds)
	{
		auto started = std::make_shared<std::promise<void>>();
		auto ready = started->get_future();

		API::Timer::Get().RecurringExecute(L"AsyncTimerProbe_Active", [seconds, started]
		{
			Log::GetLog()->info("AsyncTimerProbe {}-second async callback started.", seconds);
			started->set_value();
			std::this_thread::sleep_for(std::chrono::seconds(seconds));
			Log::GetLog()->info("AsyncTimerProbe {}-second async callback finished.", seconds);
		}, tickIntervalSeconds, 1, true);

		return ready.wait_for(2s) == std::future_status::ready;
	}

	int FailureCallbackDuration()
	{
		const auto dllPath = std::filesystem::path(*GetDllName());
		std::ifstream config(dllPath.parent_path() / "fail-init.txt");
		if (!config)
			return 0;

		std::string mode;
		config >> mode;
		if (mode == "short")
			return shortCallbackSeconds;
		if (mode == "timeout")
			return longCallbackSeconds;

		throw std::runtime_error("AsyncTimerProbe fail-init.txt must contain short or timeout.");
	}

	void RunProbe(RCONClientConnection* connection, RCONPacket* packet, UWorld*)
	{
		TArray<FString> parts;
		packet->Body.ParseIntoArray(parts, L" ", true);

		FString reply(L"Usage: AsyncTimerProbe.Run short|timeout|sync");
		if (parts.Num() == 2)
		{
			const auto& mode = parts[1];
			if (mode.Equals(L"sync"))
			{
				API::Timer::Get().RecurringExecute(L"AsyncTimerProbe_Sync", []
				{
					Log::GetLog()->info("AsyncTimerProbe synchronous tick.");
				}, 2, 3, false);
				reply = L"Started a synchronous timer for three ticks.";
			}
			else if (mode.Equals(L"short") || mode.Equals(L"timeout"))
			{
				const int seconds = mode.Equals(L"short") ? shortCallbackSeconds : longCallbackSeconds;
				reply = StartTimedCallback(seconds)
					? L"Async callback is running."
					: L"Async worker start was not observed. Check the probe log before unloading.";
			}
		}

		connection->SendMessageW(packet->Id, 0, &reply);
	}
}

extern "C" __declspec(dllexport) void Plugin_Init()
{
	Log::Get().Init("AsyncTimerProbe");

	if (const int seconds = FailureCallbackDuration(); seconds != 0)
	{
		if (!StartTimedCallback(seconds))
			throw std::runtime_error("AsyncTimerProbe did not observe the worker start.");
		throw std::runtime_error("AsyncTimerProbe intentional init failure after callback start.");
	}

	API::Timer::Get().RecurringExecute(L"AsyncTimerProbe_Idle", &LogTick, tickIntervalSeconds, -1, true);
	AsaApi::GetCommands().AddRconCommand(runCommand, &RunProbe);
}

extern "C" __declspec(dllexport) void Plugin_Unload()
{
	AsaApi::GetCommands().RemoveRconCommand(runCommand);
	// Leave timer cancellation to AsaApi so this tests automatic cleanup during unload.
	Log::GetLog()->info("AsyncTimerProbe unload requested.");
}
