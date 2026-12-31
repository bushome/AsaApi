#include "Benchmark.h"
#include <ICommands.h>
#include <Logger/SharedLog.h>

#include <charconv>
#include <exception>
#include <memory>
#include <stdexcept>
#include <string>
#include <system_error>

namespace
{
	using namespace LogBenchModern;
	using AsaApi::Logging::SharedLogLevel;
	using AsaApi::Logging::WriteSharedLog;

	bool ReadCount(const TArray<FString>& parts, int index, int& value)
	{
		if (!parts.IsValidIndex(index))
			return true;

		const auto text = parts[index].ToString();
		const auto end = text.data() + text.size();
		const auto [stop, error] = std::from_chars(text.data(), end, value);
		return error == std::errc{} && stop == end;
	}

	std::string RunCommand(const FString& body)
	{
		int lines = kDefaultLines;
		int rounds = kDefaultRounds;
		TArray<FString> parts;
		body.ParseIntoArray(parts, L" ", true);
		if (parts.Num() > 3 || !ReadCount(parts, 1, lines) || !ReadCount(parts, 2, rounds))
			return "Usage: LogBenchModern.Run [lines 1-5000] [rounds 1-10], at most 10000 lines per path";

		return Run(lines, rounds);
	}

	void RconRun(RCONClientConnection* connection, RCONPacket* packet, UWorld*)
	{
		std::string result;
		try
		{
			result = RunCommand(packet->Body);
		}
		catch (const std::exception& error)
		{
			result = std::string("LogBenchModern failed: ") + error.what();
		}
		FString reply(result);
		connection->SendMessageW(packet->Id, 0, &reply);
	}

	// Own the RCON command without bringing the legacy logger into the module.
	class CommandRegistration
	{
	public:
		CommandRegistration() : command_(kCommand)
		{
			AsaApi::GetCommands().AddRconCommand(command_, &RconRun);
		}

		~CommandRegistration() noexcept
		{
			try
			{
				if (AsaApi::GetCommands().RemoveRconCommand(command_))
					return;
			}
			catch (...)
			{
				// Report teardown failures through the shared log below.
			}
			WriteSharedLog(SharedLogLevel::Error, kName, "could not remove LogBenchModern.Run");
		}

		CommandRegistration(const CommandRegistration&) = delete;
		CommandRegistration& operator=(const CommandRegistration&) = delete;

	private:
		FString command_;
	};

	std::unique_ptr<CommandRegistration> g_command;
}

extern "C" __declspec(dllexport) void Plugin_Init()
{
	using namespace LogBenchModern;
	if (!WriteSharedLog(SharedLogLevel::Info, kName, "Run LogBenchModern.Run [lines] [rounds] over RCON"))
		throw std::runtime_error("LogBenchModern could not write to the shared log");

	g_command = std::make_unique<CommandRegistration>();
}

extern "C" __declspec(dllexport) void Plugin_Unload()
{
	g_command.reset();
}
