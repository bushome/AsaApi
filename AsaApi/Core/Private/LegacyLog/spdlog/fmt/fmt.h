//
// Copyright(c) 2016 Gabi Melman.
// Distributed under the MIT License (http://opensource.org/licenses/MIT)
//

#pragma once

//
// Include a bundled header-only copy of fmtlib or an external one.
// By default spdlog include its own copy.
//

#if !defined(ASAAPI_LEGACY_SPDLOG_FMT_EXTERNAL)

#ifndef ASAAPI_LEGACY_FMT_HEADER_ONLY
#define ASAAPI_LEGACY_FMT_HEADER_ONLY
#endif
#ifndef ASAAPI_LEGACY_FMT_USE_WINDOWS_H
#define ASAAPI_LEGACY_FMT_USE_WINDOWS_H 0
#endif
#include "bundled/format.h"
#if defined(ASAAPI_LEGACY_SPDLOG_FMT_PRINTF)
#include "bundled/printf.h"
#endif

#else //external fmtlib

#include <fmt/format.h>
#if defined(ASAAPI_LEGACY_SPDLOG_FMT_PRINTF)
#include <fmt/printf.h>
#endif

#endif
