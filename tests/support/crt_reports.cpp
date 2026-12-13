// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// A failure in the tests goes to stderr and ends the run, never a dialog on the desktop: the tests run unattended,
// often beside the user's own work. Done before main, as Catch2 supplies main.
// - A debug build's failed assertion (the MSVC runtime's checks: a subscript out of range and the like).
// - A crash (an access violation and the like): Windows Error Reporting's "Application Error" box is turned off,
//   and the fault is printed with its address before the process ends with a failing code.

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdio>
#endif

#if defined(_MSC_VER) && defined(_DEBUG)
#include <crtdbg.h>
#include <cstdlib>
#include <initializer_list>
#endif

namespace {

#if defined(_WIN32)
LONG WINAPI report_crash(EXCEPTION_POINTERS* info) {
  const auto* record = info->ExceptionRecord;
  std::fprintf(stderr, "vitrine_tests: crashed with exception 0x%08lX at %p", record->ExceptionCode,
               record->ExceptionAddress);
  if (record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record->NumberParameters >= 2) {
    std::fprintf(stderr, " (%s address 0x%llX)", record->ExceptionInformation[0] == 0 ? "reading" : "writing",
                 static_cast<unsigned long long>(record->ExceptionInformation[1]));
  }
  std::fprintf(stderr, "\n");
  std::fflush(stderr);
  TerminateProcess(GetCurrentProcess(), 3);
  return EXCEPTION_EXECUTE_HANDLER;
}
#endif

const bool kReportsToStderr = [] {
#if defined(_WIN32)
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
  SetUnhandledExceptionFilter(report_crash);
#endif
#if defined(_MSC_VER) && defined(_DEBUG)
  for (const int type : {_CRT_WARN, _CRT_ERROR, _CRT_ASSERT}) {
    _CrtSetReportMode(type, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
    _CrtSetReportFile(type, _CRTDBG_FILE_STDERR);
  }
  _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT); // (abort's own dialog too)
#endif
  return true;
}();

} // namespace
