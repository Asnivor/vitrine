// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"
#include "emu/state_archive.h"

#include <array>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::pet {

struct Program {
  std::string name;
  std::uint16_t address;
  std::vector<std::uint8_t> data;
};

[[nodiscard]] Program read_prg(std::span<const std::uint8_t> bytes, std::string name);
struct TapeImage {
  std::vector<devices::TapeBlock> blocks;
  // Start of each block, plus the end of the tape, in PET cycles.
  std::vector<std::uint64_t> starts;
};

[[nodiscard]] TapeImage read_tape(std::span<const std::uint8_t> bytes, std::string_view name, bool accelerated);
[[nodiscard]] std::vector<std::uint32_t> tape_program(std::string_view name, std::uint16_t address,
                                                      std::span<const std::uint8_t> data);

// The physical head advances only while PLAY and the motor line are active. All media and
// display metadata are prepared when the slot is mounted.
class Datasette {
public:
  void mount(const TapeImage* image) {
    rebind(image);
    seek(0);
  }
  void rebind(const TapeImage* image) { image_ = image; }
  void seek(std::uint32_t block);
  [[nodiscard]] bool clock();
  [[nodiscard]] bool level() const { return level_; }
  [[nodiscard]] bool loaded() const { return image_ != nullptr; }
  [[nodiscard]] std::uint32_t block() const { return block_; }
  [[nodiscard]] std::uint64_t elapsed() const { return elapsed_; }
  [[nodiscard]] std::uint64_t length() const { return image_ ? image_->starts.back() : 0; }
  [[nodiscard]] std::span<const devices::TapeBlock> blocks() const {
    return image_ ? std::span<const devices::TapeBlock>(image_->blocks) : std::span<const devices::TapeBlock>{};
  }
  void sync_state(emu::StateArchive& ar);

private:
  const TapeImage* image_ = nullptr;
  std::uint32_t block_ = 0, pulse_ = 0, remaining_ = 0;
  std::uint64_t elapsed_ = 0;
  bool level_ = true;
};

struct Disk {
  struct File {
    std::array<std::uint8_t, 16> name;
    std::vector<std::uint8_t> bytes;
  };
  std::vector<File> files;
  std::vector<std::uint8_t> directory;
};

[[nodiscard]] Disk read_disk(std::span<const std::uint8_t> bytes, std::string_view name);

// Device 8 with read-only Commodore DOS file channels. Bus levels are true when released.
class IeeeDrive {
public:
  struct Lines {
    bool atn = true, dav = true, nrfd = true, ndac = true, eoi = true;
    std::uint8_t data = 0xff;
  };

  void mount(const Disk* disk);
  void rebind(const Disk* disk) { disk_ = disk; }
  [[nodiscard]] const Lines& lines() const { return lines_; }
  [[nodiscard]] bool active() const { return disk_ && (listening_ || talking_ || !lines_.atn); }
  void tick(const Lines& host);
  void sync_state(emu::StateArchive& ar);

private:
  struct Channel {
    std::array<std::uint8_t, 32> name{};
    std::uint8_t length = 0;
  };

  void command(std::uint8_t byte);
  void start_talk();
  [[nodiscard]] std::span<const std::uint8_t> transfer() const;

  const Disk* disk_ = nullptr;
  Lines lines_;
  std::array<Channel, 16> channels_{};
  std::uint8_t channel_ = 0;
  bool listening_ = false, talking_ = false, opening_ = false;
  bool latched_ = false, sending_ = false;
  std::uint32_t offset_ = 0;
  std::int32_t file_ = -1; // -1: status channel, -2: directory, -3: no file
  bool file_missing_ = false, write_protect_error_ = false;
};

} // namespace vitrine::cores::pet