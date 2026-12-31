#pragma once

#include <string_view>

namespace AsaApi::Logging
{
	class Writer;
	enum class Destination { Console, File };

	Writer& GetWriter();
	void WriteLegacyLine(Writer& writer, Destination destination, int level, std::string_view line);
	void FlushLegacyFile(Writer& writer);
}
