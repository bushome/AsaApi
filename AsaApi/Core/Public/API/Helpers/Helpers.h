#pragma once
#include <string>
#include "API/UE/Containers/UnrealString.h"
#include "API/ARK/Ark.h"

// Path of the DLL this is compiled into. It can't change while the DLL is loaded, so it is asked for once.
FORCEINLINE FString GetDllName()
{
	static const std::wstring path = []
	{
		HMODULE hModule = NULL;
		GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
			(LPCSTR)&AActor::StaticClass,
			&hModule);
		wchar_t moduleName[MAX_PATH]{};
		GetModuleFileNameW(hModule, moduleName, MAX_PATH);
		return std::wstring(moduleName);
	}();
	return FString(path.c_str());
}
