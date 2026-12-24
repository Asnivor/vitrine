// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The other end of Epson's serial protocol, for a machine whose own program speaks it byte by byte (the PX-4): a disk unit
// that is called, takes a message's header and text, and sends its own. EpsonDrives carries the message out.
//
//   the machine  EOT P1 to from ENQ | SOH 0 to from function length sum | STX text ETX sum | EOT
//   the unit                      ACK                                  ACK               ACK   its header and text, EOT
//
// Written from F. J. Kraan's description of the protocol (electrickery.nl).

#pragma once

#include "cores/shared/epson_drives.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace vitrine::cores {

class EpsonDriveLine {
public:
  explicit EpsonDriveLine(EpsonDrives& drives);

  // A byte from the machine.
  void heard(std::uint8_t byte, std::int64_t now);
  // The next byte for the machine, if there is one yet.
  [[nodiscard]] std::optional<std::uint8_t> next(std::int64_t now);
  void reset();

  void sync_state(emu::StateArchive& archive);

private:
  enum class State : std::uint8_t { Idle, Header, Text, Turn, SentHeader, SentText };

  void start(State state);
  void send(std::uint8_t byte) { out_.push_back(byte); }
  void send_summed(const std::vector<std::uint8_t>& block);
  void send_header();
  void send_text();
  void take_header();
  void take_text();

  EpsonDrives& drives_;
  State state_ = State::Idle;
  std::vector<std::uint8_t> in_;     // the block that is coming
  std::vector<std::uint8_t> out_;    // what waits to be sent
  std::vector<std::uint8_t> text_;   // of the message, and then of the reply
  std::uint32_t sent_ = 0;           // of out_
  std::uint8_t caller_ = 0;
  std::uint8_t function_ = 0;
  std::uint8_t length_ = 0;
  std::int64_t ready_ = 0; // when what waits can go
};

} // namespace vitrine::cores
