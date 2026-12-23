// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/parallel_port.h"

namespace vitrine::cores::ibmpc {
namespace {

constexpr std::uint8_t kReady = 0xDF;
constexpr int kStrobe = 0x01;
constexpr int kInterruptEnable = 0x10;
constexpr std::int64_t kAcknowledgeTime = 10 * kMicrosecond;
constexpr std::size_t kMostPrinted = 8192;

} // namespace

ParallelPort::ParallelPort(std::uint8_t unused) : unused_(unused) { printed_.reserve(kMostPrinted); }

void ParallelPort::reset() {
  data_ = 0;
  control_ = 0;
  interrupt_ = false;
  event_ = kNever;
}

std::uint8_t ParallelPort::read(int port) const {
  switch (port) {
  case 0:
    return data_;
  case 1:
    return kReady;
  case 2:
    return control_ | unused_;
  default:
    return 0xFF;
  }
}

void ParallelPort::write(int port, std::uint8_t value, std::int64_t time) {
  if (port == 0) {
    data_ = value;
    return;
  }
  if (port != 2) {
    return;
  }
  const bool strobed = (value & kStrobe) != 0 && (control_ & kStrobe) == 0;
  control_ = value & 0x1F;
  if (strobed) {
    if (printed_.size() < kMostPrinted) {
      printed_.push_back(data_);
    }
    if ((value & kInterruptEnable) != 0) {
      interrupt_ = true;
      event_ = time + kAcknowledgeTime;
    }
  }
}

void ParallelPort::run_to(std::int64_t time) {
  if (event_ <= time) {
    event_ = kNever;
    interrupt_ = false;
  }
}

void ParallelPort::sync_state(emu::StateArchive& archive) {
  archive.sync("printer_event", event_);
  archive.sync("printer_interrupt", interrupt_);
  archive.sync("printer_data", data_);
  archive.sync("printer_control", control_);
}

} // namespace vitrine::cores::ibmpc
