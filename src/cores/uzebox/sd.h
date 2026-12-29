// SPDX-License-Identifier: MIT
// Copyright (c) 2008-2016 David Etherton, Eric Anderton, Alec Bourque (Uze), Filipe Rinaldi,
// Sandor Zsuga (Jubatian), Matt Pandina (Artcfox)
// Derived from: uzem @ ec485800f8 tools/uzem/avr8.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Uzebox talks to a byte-addressed SD card over the ATmega644 SPI port.
// The board drives select() from PD6 and exchanges one byte per SPI completion.

#pragma once

#include "devices/storage/hard_disk/disk_image.h"
#include "emu/state_archive.h"

#include <array>
#include <memory>

namespace vitrine::cores::uzebox {

// Standard-capacity SD as seen by the Uzebox kernel. One exchange per completed SPI byte,
// with the file and dirty sectors owned by ImageFileSlot.
class Card {
public:
  void insert(std::shared_ptr<devices::DiskImage> image);
  void select(bool on);
  std::uint8_t exchange(std::uint8_t value);
  void sync_state(emu::StateArchive& archive);

private:
  // SD Physical Layer, SPI mode. Six bytes per command and a fixed 512-byte
  // data block. Leave space for R1, token, check bytes and response delay.
  static constexpr int kCommandBytes = 6;
  static constexpr int kSectorBytes = 512;
  static constexpr int kResponseOverhead = 8;
  static constexpr int kWriteInactive = -1;
  static constexpr int kWaitingForToken = 0;

  void execute_command();
  void read_sector();
  void write_byte(std::uint8_t value);
  void sync_transfer(emu::StateArchive& archive);

  std::shared_ptr<devices::DiskImage> image_{};
  std::array<std::uint8_t, kCommandBytes> request_{};
  std::array<std::uint8_t, kSectorBytes> sector_{};
  std::array<std::uint8_t, kSectorBytes + kResponseOverhead> reply_{};
  int command_bytes_ = 0;
  int reply_position_ = 0;
  int reply_length_ = 0;
  int write_position_ = kWriteInactive;
  std::uint32_t sector_number_ = 0;
  bool selected_ = false;
  bool idle_ = true;
  bool reading_multiple_ = false;
  bool writing_multiple_ = false;
};

} // namespace vitrine::cores::uzebox
