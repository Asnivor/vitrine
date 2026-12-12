// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// A debug build's failed assertion (the MSVC runtime's checks: a subscript out of range and the like) goes to stderr
// and ends the run, never a dialog on the desktop: the tests run unattended, often beside the user's own work. Done
// before main, as Catch2 supplies main.

#if defined(_MSC_VER) && defined(_DEBUG)
#include <crtdbg.h>
#include <cstdlib>
#include <initializer_list>

namespace {

const bool kReportsToStderr = [] {
  for (const int type : {_CRT_WARN, _CRT_ERROR, _CRT_ASSERT}) {
    _CrtSetReportMode(type, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
    _CrtSetReportFile(type, _CRTDBG_FILE_STDERR);
  }
  _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT); // (abort's own dialog too)
  return true;
}();

} // namespace
#endif
