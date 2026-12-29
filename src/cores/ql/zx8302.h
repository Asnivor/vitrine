// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Curt Coder, Sylvain Glaize
// Derived from: MAME @ db241df3f0 src/mame/sinclair/zx8302.cpp and zx8302.h
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/storage/microdrive/microdrive.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::cores::ql {

// The ZX8302: the interrupt register, the seconds counter, the microdrives' data, the serial and network transmitter,
// the baud clock and the processor's end of the link to the 8049. The registers are in docs/ql.md §2.
class Zx8302 {
public:
  static constexpr int kClock = 7500000;

  // The pending bits of the interrupt register.
  static constexpr std::uint8_t kGapInterrupt = 0x01;
  static constexpr std::uint8_t kTransmitInterrupt = 0x04;
  static constexpr std::uint8_t kFrameInterrupt = 0x08;
  static constexpr std::uint8_t kExternalInterrupt = 0x10;

  devices::MicrodriveChain drives;

  void reset();
  // `address` as the chip sees it: A5, A1 and A0.
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const;
  std::uint8_t read(std::uint32_t address);
  void write(std::uint32_t address, std::uint8_t value);

  void advance(int cycles) {
    until_event_ -= cycles;
    elapsed_ += cycles;
    if (until_event_ <= 0) {
      run();
    }
  }

  // IPL1 is low while anything is pending.
  [[nodiscard]] bool interrupt() const { return pending_ != 0; }
  void raise(std::uint8_t interrupt) { pending_ |= interrupt; }

  // The 8049's side. COMCTL is its WR line: each pulse moves the link on by one bit.
  void link_pulse();
  void set_link_input(bool level) { link_from_ipc_ = level; }
  [[nodiscard]] bool link_output() const { return link_to_ipc_; }
  [[nodiscard]] bool baud_x4() const { return baud_x4_; }

  // The serial lines: both transmitters' data, high when idle, and whether the far ends are ready, which the status
  // register shows inverted.
  [[nodiscard]] bool transmit_line(int port) const { return line_[static_cast<std::size_t>(port)]; }
  void set_handshake(bool dtr1, bool cts2) {
    dtr1_ = dtr1;
    cts2_ = cts2;
  }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Link : std::uint8_t { Start, Data, Stop };
  enum class Sync : std::uint8_t { Idle, Search, Deliver };

  [[nodiscard]] int mode() const { return transmit_control_ & 0x18; }
  void run();
  void drive_bit();
  void baud_edge();
  void write_drive_control(std::uint8_t value);
  void acknowledge(std::uint8_t value);
  void transmit(std::uint8_t value);
  std::uint16_t take_pair();

  std::uint8_t pending_ = 0;
  std::uint8_t masks_ = 0;
  std::uint32_t seconds_ = 0;
  std::int32_t second_phase_ = 0;
  std::uint8_t transmit_control_ = 0;

  Link link_state_ = Link::Start;
  std::uint8_t link_command_ = 1;
  bool link_busy_ = false;
  bool link_to_ipc_ = true;
  bool link_from_ipc_ = true;
  bool link_read_ = true;

  std::array<std::uint8_t, 2> track_{};
  std::array<std::uint8_t, 2> shift_{};
  std::int32_t shifted_ = 0;
  Sync sync_ = Sync::Idle;
  bool gap_ = true;
  bool receive_ready_ = false;
  std::array<std::uint8_t, 2> pair_{};
  std::int32_t pair_bytes_ = 0;
  bool transmit_full_ = false;

  std::uint8_t transmit_data_ = 0;
  std::int32_t frame_ = 0; // the bits still to send, the next one lowest
  std::int32_t frame_bits_ = 0;
  std::array<bool, 2> line_{true, true};
  std::int32_t baud_phase_ = 0;
  std::int32_t baud_edges_ = 0;
  bool baud_x4_ = false;
  bool dtr1_ = false;
  bool cts2_ = false;

  std::int32_t elapsed_ = 0;
  std::int32_t until_event_ = 0;
  std::int32_t drive_phase_ = 0;
};

} // namespace vitrine::cores::ql
