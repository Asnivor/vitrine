// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ql/keyboard.h"
#include "cores/ql/zx8302.h"
#include "devices/cpu/mcs48/mcs48.h"

#include <utility>
#include <vector>

namespace vitrine::cores::ql {

// The second processor, an Intel 8049 at 11 MHz running its own ROM: it scans the keyboard and the joysticks, plays
// sounds, receives serial data and can interrupt the 68008. Its ports are in docs/ql.md §5.
class Ipc {
public:
  static constexpr std::size_t kRomSize = 2048;

  Ipc(std::vector<std::uint8_t> rom, Zx8302& peripheral, const Keyboard& keyboard);

  void reset();

  // Runs for `cycles` of the 68008's clock. True if a port has changed something the machine must look at.
  bool advance(int cycles) {
    phase_ += cycles * kClockRatio;
    if (phase_ < 0) {
      return false;
    }
    return run();
  }

  [[nodiscard]] bool speaker() const { return (port2_ & 0x02) != 0; }
  // The interrupt level it asks of the 68008; its two lines are IPL0 with IPL2, and IPL1.
  [[nodiscard]] int interrupt_lines() const { return ((port2_ & 0x04) == 0 ? 5 : 0) | ((port2_ & 0x08) == 0 ? 2 : 0); }
  // It has read the keyboard since the last call.
  bool take_polled() { return std::exchange(polled_, false); }

  // The serial inputs' lines, high when idle.
  void set_receive_lines(bool ser1, bool ser2) { receive_ = {ser1, ser2}; }
  // The handshake it gives each serial port: low on P2.4 or P2.5 when the port is open and has room.
  [[nodiscard]] bool ready_to_receive(int port) const { return (port2_ & (0x10 << port)) == 0; }

  [[nodiscard]] std::uint16_t pc() const { return cpu_.pc(); }
  void sync_state(emu::StateArchive& archive);

private:
  // A machine cycle is 15 periods of 11 MHz: 225/22 of the 68008's cycles.
  static constexpr int kClockRatio = 22;
  static constexpr int kMachineCycle = 225;

  struct Wiring {
    Ipc* ipc;
    std::uint8_t port_in(int port);
    void port_out(int port, std::uint8_t value);
    std::uint8_t bus_in();
    void bus_out(std::uint8_t);
    bool t0() { return true; }
    bool t1() { return ipc->peripheral_.baud_x4(); }
    bool irq() { return !ipc->serial_in(); }
  };

  bool run();
  [[nodiscard]] bool serial_in() const;

  std::vector<std::uint8_t> rom_;
  Zx8302& peripheral_;
  const Keyboard& keyboard_;
  std::uint8_t port1_ = 0xff;
  std::uint8_t port2_ = 0xff;
  std::array<bool, 2> receive_{true, true};
  bool changed_ = false;
  bool polled_ = false;
  std::int32_t phase_ = 0;
  devices::Mcs48<Wiring> cpu_;
};

} // namespace vitrine::cores::ql
