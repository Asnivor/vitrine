// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <vector>

namespace vitrine::devices {

// A Commodore serial-bus printer (an MPS-801 or 1525's interface, device 4): a listener on the IEC bus that takes
// the bytes sent to it and hands them on, as the printer's input, without drawing a page.
//
// The bus protocol, as the listener plays it (the lines are open collector: "pulled" is low, asserted):
// - **ATN** pulled by the computer: every device pulls DATA ("present") and takes the bytes that follow as
//   commands: LISTEN (0x20 + device), UNLISTEN (0x3F), TALK (0x40 + device), UNTALK (0x5F), and after a LISTEN the
//   secondary address: DATA (0x60 + channel), CLOSE (0xE0 + channel) or OPEN (0xF0 + channel, a file name follows).
// - **A byte:** the talker holds CLK, then releases it (ready to send); the listener releases DATA (ready for
//   data). If CLK is not pulled again within 200 us the talker is signalling the last byte (EOI): the listener
//   pulls DATA for 60 us to acknowledge it. Then eight bits, least significant first, each valid on DATA while
//   CLK is released (released is 1); then the talker pulls CLK and the listener pulls DATA to accept the byte.
// - **ATN released:** a device addressed to listen keeps DATA pulled and takes data bytes; any other lets go of
//   the bus until the next ATN.
//
// The bytes after a LISTEN (the KERNAL sends no secondary address for a file opened without one) or a DATA
// (0x60 + channel) are printed: an OPEN's file name is not, nor are the commands. The
// channel (0 upper case and graphics, 7 lower case) is the printer's business; the bytes are passed on as sent.
// The timing is counted in ticks of the caller's clock, about a microsecond (the C64's cycle).
class CbmSerialPrinter {
public:
  explicit CbmSerialPrinter(int device = 4);

  void power_on();

  // One tick: the lines as the rest of the bus pulls them.
  void tick(bool atn, bool clk, bool data);

  [[nodiscard]] bool pulls_clk() const { return false; }
  [[nodiscard]] bool pulls_data() const { return pull_data_; }

  // The bytes printed since the last clear_printed() (output only: never part of the state).
  [[nodiscard]] const std::vector<std::uint8_t>& printed() const { return printed_; }
  void clear_printed() { printed_.clear(); }

  void sync_state(emu::StateArchive& ar);

  static constexpr std::size_t kPrintedRoom = 32768;

private:
  enum class Phase : std::uint8_t {
    Idle,      // not addressed: the bus is left alone until ATN
    Ready,     // DATA held: waiting for the talker's CLK to be pulled, then released
    Data,      // DATA released: waiting for CLK pulled (the bits begin), or 200 us without it (EOI)
    EoiAck,    // DATA pulled for 60 us to acknowledge EOI
    Bits,      // taking a bit each time CLK is released
    Accept,    // after the eighth bit: waiting for CLK pulled, then DATA pulled to accept the byte
  };

  void byte_done(std::uint8_t value);

  int device_;
  Phase phase_ = Phase::Idle;
  bool pull_data_ = false;
  bool atn_ = false;        // ATN as last seen
  bool clk_ = false;        // CLK as last seen
  bool seen_clk_ = false;   // Ready: CLK has been pulled since this byte began
  bool eoi_ = false;        // this byte is the last (EOI acknowledged)
  bool listening_ = false;  // addressed by LISTEN
  bool printing_ = false;   // data bytes are printed (not after OPEN or CLOSE)
  std::uint8_t shift_ = 0;
  std::uint8_t bits_ = 0;
  std::uint16_t timer_ = 0;
  std::vector<std::uint8_t> printed_;
};

} // namespace vitrine::devices
