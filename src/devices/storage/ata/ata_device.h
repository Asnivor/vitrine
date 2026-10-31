// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// A hard disk or CompactFlash card's image (README.md): an HDF (RS-IDE: a header with the drive's IDENTIFY data, then
// the sectors) or a raw run of 512-byte sectors. The image itself is never changed: the machine's writes go to an
// overlay, preallocated so that no write allocates, and the overlay is what a state carries.
class AtaImage {
public:
  static constexpr std::size_t kSectorSize = 512;
  static constexpr std::size_t kOverlaySectors = 16384;  // 8 MB of written sectors per session

  // The image's bytes (an HDF or raw); nullopt, with a reason, if they are neither.
  static std::optional<AtaImage> open(std::vector<std::uint8_t> bytes, std::string* error = nullptr);

  [[nodiscard]] std::uint32_t sectors() const { return sectors_; }
  [[nodiscard]] std::uint16_t cylinders() const { return cylinders_; }
  [[nodiscard]] std::uint16_t heads() const { return heads_; }
  [[nodiscard]] std::uint16_t sectors_per_track() const { return sectors_per_track_; }
  // the 512-byte IDENTIFY DEVICE data (words little-endian, strings byte-swapped as ATA has them)
  [[nodiscard]] const std::array<std::uint8_t, kSectorSize>& identify() const { return identify_; }

  // A sector, from the overlay if the machine has written it. False past the end.
  bool read(std::uint32_t lba, std::span<std::uint8_t, kSectorSize> out) const;
  // False past the end, or when the overlay is full.
  bool write(std::uint32_t lba, std::span<const std::uint8_t, kSectorSize> in);

  [[nodiscard]] std::size_t written_sectors() const { return used_; }
  // The image with the machine's writes, in the image's own format (to save it back).
  [[nodiscard]] std::vector<std::uint8_t> contents() const;

  void sync_state(emu::StateArchive& ar);

private:
  AtaImage() = default;
  [[nodiscard]] int find(std::uint32_t lba) const;  // the overlay slot, or -1
  void clear_overlay();

  std::vector<std::uint8_t> bytes_;  // the image as given
  std::size_t data_offset_ = 0;      // where its sectors start (an HDF's header before)
  std::uint32_t sectors_ = 0;
  std::uint16_t cylinders_ = 0, heads_ = 0, sectors_per_track_ = 0;
  std::array<std::uint8_t, kSectorSize> identify_{};
  // the overlay: written sectors, an open-addressed table from LBA to slot
  std::vector<std::uint8_t> overlay_;
  std::vector<std::uint32_t> slot_lba_;
  std::vector<std::int32_t> table_;
  std::size_t used_ = 0;
};

// An ATA device on an 8-bit host interface (README.md): the command block (data, error/features, sector count,
// sector, cylinder low and high, device/head, status/command) and the control block (alternate status, device
// control), with the commands a DOS uses: read and write sectors (LBA and CHS, one or many), verify, IDENTIFY, set
// features (8-bit transfers on or off), diagnostics and the power commands. It answers at once (never busy).
class AtaDevice {
public:
  // The register lines: DA0-DA2, and the two chip selects (CS0 the command block, CS1 the control block).
  enum class Block { Command, Control };

  void attach(AtaImage* image) { image_ = image; reset(); }
  [[nodiscard]] bool attached() const { return image_ != nullptr; }
  void reset(bool soft = false);

  // A register read or write. In 16-bit transfer mode the data register moves two bytes a time; in 8-bit mode one.
  std::uint16_t read(Block block, int reg);
  void write(Block block, int reg, std::uint16_t value);

  void sync_state(emu::StateArchive& ar);

private:
  enum : std::uint8_t {
    kBusy = 0x80, kReady = 0x40, kSeekDone = 0x10, kDrq = 0x08, kError = 0x01,
    kAbort = 0x04, kUncorrectable = 0x40, kIdNotFound = 0x10,
    kLba = 0x40, kSrst = 0x04,
  };
  bool transfer(bool write);  // the sector the registers address, to or from the buffer
  void next_sector();
  [[nodiscard]] bool buffer_busy() const { return pos_ < buffer_.size(); }

  AtaImage* image_ = nullptr;
  std::uint8_t error_ = 1, features_ = 0, count_ = 1, sector_ = 1, cyl_lo_ = 0, cyl_hi_ = 0, device_ = 0;
  std::uint8_t status_ = kReady | kSeekDone, command_ = 0, control_ = 0;
  std::uint16_t data_ = 0;
  bool eight_bit_ = false, eight_bit_default_ = false;
  std::array<std::uint8_t, AtaImage::kSectorSize> buffer_{};
  std::size_t pos_ = AtaImage::kSectorSize;  // == size: no transfer under way
};

} // namespace vitrine::devices
