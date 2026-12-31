# AsaApi v3.3 logging compatibility probe

Use the public headers from the `v3.3` tag and `AsaApi.lib` and `ArkApi/AsaApi.dll` from the published [v3.3 release](https://github.com/bushome/AsaApi/releases/tag/v3.3). Here `V33_SDK` points to the extracted `AsaApi\Core\Public` directory, `V33_LIB` points to the original import library, and `FMT_INCLUDES` points to the current SDK's vcpkg include directory. Run from the repository root in a Visual Studio x64 developer command prompt.

```bat
cl /nologo /W3 /O2 /MD /EHsc /std:c++20 /permissive- /DUNICODE /D_UNICODE /D_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR /I"%V33_SDK%" /I"%V33_SDK%\API\UE" /I"%FMT_INCLUDES%" /Fo"x64\LegacyLoggingProbe.obj" /Fe"x64\LegacyLoggingProbe.exe" tests\LegacyLogging\LegacyLoggingProbe.cpp "%V33_LIB%"
python tests\LegacyLogging\compare_logs.py x64\LegacyLoggingProbe.exe "%V33_DLL%" "%CANDIDATE_DLL%"
```

The runner gives each invocation a fresh directory and uses the same probe executable for both DLLs. It compares file output after removing wall-clock prefixes and allowing different interleavings between threads. It checks the level labels, immediate and explicit flushes, long lines, per-thread order, exit flush, default filename and five 1 MB backups. The candidate also gets a forced rotation failure via a direct call to the original sink interface.

Console colors, queue saturation, performance, and real plugin reload and shutdown require the server checklist.
