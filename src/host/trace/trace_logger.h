// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <vector>

namespace vitrine::host {

// Writes a core's CPU trace to a text file while it exists (BizHawk's Trace Logger, to a file): the
// core's header, then a line per instruction, "<disassembly> <registers>", and interrupts as their
// own lines. Throws std::runtime_error if the core has no Tracer or the file cannot be written.
//
// Traces are large (a ZX Spectrum runs over 10,000 instructions a frame, about 1 MB of trace), so it
// is meant for short runs.
class TraceLogger {
public:
  TraceLogger(emu::Core& core, const std::filesystem::path& path);
  ~TraceLogger();
  TraceLogger(const TraceLogger&) = delete;
  TraceLogger& operator=(const TraceLogger&) = delete;

  [[nodiscard]] std::uint64_t lines() const { return lines_; }

private:
  emu::Tracer* tracer_;
  std::vector<char> buffer_;
  std::ofstream out_;
  std::uint64_t lines_ = 0;
};

} // namespace vitrine::host
