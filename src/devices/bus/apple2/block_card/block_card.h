// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/bus/apple2/block_card/firmware.h"
#include "devices/storage/hard_disk/apple_blocks/block_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// A card for the Apple II's slot 7 with two hard disks, which ProDOS uses through the card's own firmware. See
// README.md.
class BlockCard {
public:
  static constexpr std::size_t kDisks = 2;

  // Null: no disk. Once there has been one, the card stays in its slot until the machine is reset without any.
  void set_disk(std::size_t index, AppleBlockDisk* disk);
  void reset();
  // Whether the card is seen in its slot. Without a disk it isn't, and the machine starts as it would without the card.
  [[nodiscard]] bool present() const { return present_; }

  [[nodiscard]] static std::uint8_t rom(std::uint8_t offset) { return kBlockCardFirmware[offset]; }
  [[nodiscard]] std::uint8_t peek_port(unsigned port) const;
  std::uint8_t read_port(unsigned port);
  void write_port(unsigned port, std::uint8_t value);

  // How many blocks have been read or written, for the light and the sound of the drive.
  [[nodiscard]] std::uint32_t accesses(std::size_t index) const { return accesses_[index]; }

  void sync_state(emu::StateArchive& ar);

private:
  static constexpr std::uint8_t kReadError = 0x27, kNoDisk = 0x28, kProtected = 0x2b; // ProDOS's numbers

  [[nodiscard]] AppleBlockDisk* disk() const { return disks_[drive_]; }
  [[nodiscard]] std::uint16_t size() const;
  void run(std::uint8_t command);
  void store();

  std::array<AppleBlockDisk*, kDisks> disks_{};
  std::array<std::uint32_t, kDisks> accesses_{};
  std::array<std::uint8_t, AppleBlockDisk::kBlock> data_{};
  std::uint16_t place_ = 0; // the next byte of the data
  std::uint16_t block_ = 0;
  std::uint8_t drive_ = 0;
  std::uint8_t result_ = 0;
  bool writing_ = false;
  bool present_ = false;
};

} // namespace vitrine::devices
