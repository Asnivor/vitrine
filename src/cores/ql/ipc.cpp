// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ql/ipc.h"

namespace vitrine::cores::ql {
namespace {
constexpr int kRamBytes = 128;
constexpr std::uint8_t kSerialIn = 0x01;
constexpr std::uint8_t kLinkData = 0x80;
} // namespace

Ipc::Ipc(std::vector<std::uint8_t> rom, Zx8302& peripheral, const Keyboard& keyboard)
    : rom_(std::move(rom)), peripheral_(peripheral), keyboard_(keyboard), cpu_(Wiring{this}, rom_, kRamBytes) {}

void Ipc::reset() {
  phase_ = 0;
  cpu_.reset();
}

bool Ipc::run() {
  changed_ = false;
  while (phase_ >= 0) {
    phase_ -= cpu_.step() * kMachineCycle;
  }
  return changed_;
}

bool Ipc::serial_in() const { return receive_[0] && receive_[1]; }

std::uint8_t Ipc::Wiring::port_in(int port) {
  if (port == 1) {
    return 0xff;
  }
  // P2.6 isn't connected and reads high (measured: docs/ql.md §4).
  auto pins = static_cast<std::uint8_t>(~(kSerialIn | kLinkData));
  if (ipc->serial_in()) {
    pins |= kSerialIn;
  }
  if (ipc->peripheral_.link_output()) {
    pins |= kLinkData;
  }
  return pins;
}

void Ipc::Wiring::port_out(int port, std::uint8_t value) {
  if (port == 1) {
    ipc->port1_ = value;
    return;
  }
  ipc->port2_ = value;
  ipc->changed_ = true;
  ipc->peripheral_.set_link_input((value & kLinkData) != 0);
}

std::uint8_t Ipc::Wiring::bus_in() {
  ipc->polled_ = true;
  return ipc->keyboard_.scan(ipc->port1_);
}

void Ipc::Wiring::bus_out(std::uint8_t) { ipc->peripheral_.link_pulse(); }

void Ipc::sync_state(emu::StateArchive& archive) {
  archive.section("IPC", 1, [&] {
    cpu_.sync_state(archive);
    archive.sync("Port1", port1_);
    archive.sync("Port2", port2_);
    archive.sync("Receive1", receive_[0]);
    archive.sync("Receive2", receive_[1]);
    archive.sync("Polled", polled_);
    archive.sync("Phase", phase_);
  });
}

} // namespace vitrine::cores::ql
