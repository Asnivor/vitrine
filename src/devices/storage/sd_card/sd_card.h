// SPDX-License-Identifier: BSD-2-Clause AND GPL-3.0-or-later
// Copyright (c) 2019 Michael Steil
// Copyright (c) 2020 Frank van den Hoef
// Derived from: the Commander X16 emulator (github.com/X16Community/x16-emulator) @ 15ebcbbf45,
//               src/sdcard.c, 2-clause BSD
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/hard_disk/disk_image.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <initializer_list>
#include <memory>

namespace vitrine::devices {

// An SD card (SDHC, numbered by blocks of 512 bytes) as it answers over SPI: a byte goes in for every one that comes
// out. The socket stays when no card is in it, and then reads FF.
class SdCard {
public:
  void insert(std::shared_ptr<DiskImage> image);
  [[nodiscard]] bool inserted() const { return image_ != nullptr; }

  void select(bool on);
  [[nodiscard]] std::uint8_t exchange(std::uint8_t value);

  // Not the image's contents, which are its own to save.
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kBlock = static_cast<int>(DiskImage::kSectorBytes);
  static constexpr int kTokenAndCrc = 3;

  void command();
  void answer(std::initializer_list<int> bytes);
  void answer_status() { answer({idle_ ? 0x01 : 0x00}); }
  void answer_capacity();
  void answer_identity();
  void answer_block();
  void write_block();

  std::shared_ptr<DiskImage> image_;
  bool selected_ = false;
  bool idle_ = true;
  bool ready_ = false;
  bool application_ = false; // the next command is an application's: CMD55 came before it
  bool streaming_ = false;   // blocks follow one another until CMD12
  int command_ = 0;
  std::uint32_t block_ = 0;

  std::array<std::uint8_t, kBlock + kTokenAndCrc> received_{};
  int received_count_ = 0;
  std::array<std::uint8_t, kBlock + kTokenAndCrc + 1> response_{};
  int response_count_ = 0;
  int response_at_ = 0;
};

} // namespace vitrine::devices
