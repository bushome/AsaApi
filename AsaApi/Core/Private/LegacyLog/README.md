# Legacy plugin logging ABI

`spdlog/` comes from the AsaApi v3.3 SDK. It contains spdlog 0.16.2 and its bundled fmt 4.1.0. The private namespaces and macro prefixes let this copy coexist with other versions. The private file and Windows console writers also accept a buffer and length so `Logger.cpp` can forward a formatted line without allocating a second message.

Keep `sinks::sink`, `details::log_msg`, their member types and the relevant build options layout-compatible with the v3.3 SDK. Already compiled plugins access those objects and the returned vector using the original MSVC layouts. `AsaApi.def` supplies their original `GetLogSinks` import. The name list in `Build/AsaApi-v3.3-exports.txt` came from `dumpbin /exports` on `ArkApi/AsaApi.dll` in the published [v3.3 release](https://github.com/bushome/AsaApi/releases/tag/v3.3).

## spdlog 0.16.2

Copyright (c) 2016 Gabi Melman.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.

## fmt 4.1.0

The bundled fmt license appears at the top of `spdlog/fmt/bundled/format.h`.
