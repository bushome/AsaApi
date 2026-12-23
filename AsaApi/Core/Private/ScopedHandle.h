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

	// Holds a valid handle or nothing (nullptr)
	using UniqueHandle = std::unique_ptr<void, HandleCloser>;

	// For functions that return INVALID_HANDLE_VALUE on failure (CreateFile, CreateToolhelp32Snapshot)
	inline UniqueHandle OwnHandle(HANDLE handle) noexcept
	{
		return UniqueHandle(handle == INVALID_HANDLE_VALUE ? nullptr : handle);
	}

	struct LocalMemoryFreer
	{
		void operator()(void* memory) const noexcept { LocalFree(memory); }
	};

	// Memory the Windows API allocates with LocalAlloc, such as the CommandLineToArgvW result
	template <typename T>
	using UniqueLocalMemory = std::unique_ptr<T, LocalMemoryFreer>;
} // namespace API
