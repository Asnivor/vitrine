// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::cores::nc100 {

// Another computer on the RS-232 port that sends a file by XMODEM (Ward Christensen's protocol: blocks of 128 bytes with
// their number and a checksum, or a CRC where the receiver asks for one with "C"), as the machine's "Receive a file"
// does. It starts whenever the receiver does.
class XmodemSender {
public:
  void insert(std::span<const std::uint8_t> file);
  void rewind();

  // A byte from the machine.
  void heard(std::uint8_t value);
  // The next byte for it. The caller spaces them.
  [[nodiscard]] std::optional<std::uint8_t> next();

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint32_t kBlock = 128;

  void send_block();

  std::vector<std::uint8_t> file_;
  std::uint32_t block_ = 0; // the one being sent, from 0
  bool started_ = false;
  bool crc_ = false;
  std::vector<std::uint8_t> packet_;
  std::uint32_t position_ = 0; // in it
};

} // namespace vitrine::cores::nc100
