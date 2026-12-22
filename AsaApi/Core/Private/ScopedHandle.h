#pragma once

#include <memory>
#include <windows.h>

namespace API
{
	struct HandleCloser
	{
		using pointer = HANDLE;
		void operator()(HANDLE handle) const noexcept { CloseHandle(handle); }
	};

	// Holds a valid handle or nothing (nullptr). Functions that return INVALID_HANDLE_VALUE are checked before one is made
	using UniqueHandle = std::unique_ptr<void, HandleCloser>;
} // namespace API
