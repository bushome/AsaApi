# AsaApi v3.3 logging compatibility probe

Use the public headers from the `v3.3` tag and `AsaApi.lib` and `ArkApi/AsaApi.dll` from the published [v3.3 release](https://github.com/bushome/AsaApi/releases/tag/v3.3). Here `V33_SDK` points to the extracted `AsaApi\Core\Public` directory, `V33_LIB` points to the original import library, and `FMT_INCLUDES` points to the current SDK's vcpkg include directory. Run from the repository root in a Visual Studio x64 developer command prompt.

```bat
cl /nologo /W3 /O2 /MD /EHsc /std:c++20 /permissive- /DUNICODE /D_UNICODE /D_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR /I"%V33_SDK%" /I"%V33_SDK%\API\UE" /I"%FMT_INCLUDES%" /Fo"x64\LegacyLoggingProbe.obj" /Fe"x64\LegacyLoggingProbe.exe" tests\LegacyLogging\LegacyLoggingProbe.cpp "%V33_LIB%"
python tests\LegacyLogging\compare_logs.py x64\LegacyLoggingProbe.exe "%V33_DLL%" "%CANDIDATE_DLL%"
```

The runner gives each invocation a fresh directory and uses the same probe executable for both DLLs. It compares file output after removing wall-clock prefixes and allowing different interleavings between threads. It checks the level labels, immediate and explicit flushes, long lines, per-thread order, exit flush, default filename and five 1 MB backups. The candidate also gets a forced rotation failure via a direct call to the original sink interface.

To also exercise the new text-only entry point, build the second probe with the current SDK and candidate import library. It uses `CANDIDATE_LIB` to link normally against the new export.

```bat
cl /nologo /W3 /O2 /MD /EHsc /std:c++20 /permissive- /I"AsaApi\Core\Public" /Fo"x64\SharedLoggingProbe.obj" /Fe"x64\SharedLoggingProbe.exe" tests\LegacyLogging\SharedLoggingProbe.cpp "%CANDIDATE_LIB%"
python tests\LegacyLogging\compare_logs.py x64\LegacyLoggingProbe.exe "%V33_DLL%" "%CANDIDATE_DLL%" --shared-probe x64\SharedLoggingProbe.exe
```

The shared logging probe uses the standalone public header and checks file output, all levels, length-delimited bytes, invalid inputs and concurrent calls. It checks the order and colors of a same-level burst, level changes and a multiline record in a hidden Windows console buffer in both console modes.

Queue saturation, server performance, and real plugin reload and shutdown require the server checklist.
