// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/trace/trace_logger.h"

#include <stdexcept>

namespace vitrine::host {

TraceLogger::TraceLogger(emu::Core& core, const std::filesystem::path& path)
    : tracer_(core.service<emu::Tracer>()), buffer_(1 << 20) {
  if (tracer_ == nullptr) {
    throw std::runtime_error("this machine has no CPU trace");
  }
  out_.rdbuf()->pubsetbuf(buffer_.data(), static_cast<std::streamsize>(buffer_.size()));
  out_.open(path, std::ios::binary);
  if (!out_) {
    throw std::runtime_error("could not write " + path.string());
  }
  out_ << tracer_->trace_header() << '\n';
  tracer_->set_trace_sink([this](const emu::TraceLine& line) {
    out_ << line.disassembly;
    if (!line.registers.empty()) {
      out_ << ' ' << line.registers;
    }
    out_ << '\n';
    ++lines_;
  });
}

TraceLogger::~TraceLogger() { tracer_->set_trace_sink({}); }

} // namespace vitrine::host
