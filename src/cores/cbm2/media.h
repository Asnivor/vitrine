// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::cbm2 {

// A Commodore DOS disk image (D64, D80 or D82: the 2031/1541, 8050 and 8250 geometries).
struct Disk {
  struct File {
    std::array<std::uint8_t, 16> name;
    std::vector<std::uint8_t> bytes;
  };
  std::vector<File> files;
  std::vector<std::uint8_t> directory;
  std::vector<std::uint8_t> image;     // the image itself, as SAVE changes it
  std::vector<std::uint8_t> original;  // as it went in (a state from before a save brings it back)
  std::string ext;                     // its format ("d64", "d80", "d82")
  bool changed = false;                // a file has been saved to it since it went in
};

[[nodiscard]] Disk read_disk(std::span<const std::uint8_t> bytes, std::string_view name);
bool save_file(Disk& disk, std::span<const std::uint8_t> name, std::span<const std::uint8_t> data, bool replace);

// Device 8 with Commodore DOS file channels over IEEE-488, as the PET's drive: ATN commands, LISTEN and
// TALK with the DAV/NRFD/NDAC/EOI handshake, the status channel (15), the directory ("$") and PRG files,
// saving through channel 1 or a ",W" name. Bus levels are true when released (high).
class IeeeDrive {
public:
  struct Lines {
    bool atn = true, dav = true, nrfd = true, ndac = true, eoi = true;
    std::uint8_t data = 0xFF;
  };

  void mount(Disk* disk);
  void rebind(Disk* disk) { disk_ = disk; }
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
  void open_finished();
  void close_channel(std::uint8_t channel);
  [[nodiscard]] std::span<const std::uint8_t> transfer() const;

  Disk* disk_ = nullptr;
  Lines lines_;
  std::array<Channel, 16> channels_{};
  std::uint8_t channel_ = 0;
  bool listening_ = false, talking_ = false, opening_ = false;
  bool latched_ = false, sending_ = false, talk_started_ = false;
  std::uint32_t offset_ = 0;
  std::int32_t file_ = -1;   // -1: status channel, -2: directory, -3: no file
  bool file_missing_ = false, write_protect_error_ = false, exists_error_ = false, full_error_ = false;
  std::uint8_t write_channel_ = 0xFF;
  std::vector<std::uint8_t> write_name_;
  std::vector<std::uint8_t> write_data_;
  bool write_replace_ = false;
};

} // namespace vitrine::cores::cbm2
