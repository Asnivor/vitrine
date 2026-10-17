// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/flux_disk.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores::cpc {

// The M4 Board (Duke, 2016): an SD card, WiFi and a ROM board on the expansion port. A microcontroller
// answers the commands its own sideways ROM sends, and that ROM hooks the cassette vectors so RUN",
// LOAD" and CAT reach the card instead of a drive.
//
// Modelled: the microcontroller's side for the ROM as it is (v2.0.6 studied), as far as the SD card and
// its disc images go - no network, no ROM board, no hack menu. The ROM has no stated licence and is not
// shipped (the M4ROM firmware).
//
// The protocol: the CPC writes a packet a byte at a time to &FExx - a size byte (not trusted), the
// command (&43xx, low byte first) and its arguments - then anything to &FCxx to run it. The answer goes
// into the M4's ROM, which lives in the card's RAM: at &E800 (offset &2800) a length byte, the command
// echoed, then the payload. The ROM's own persistent RAM is the 256 bytes at &F400 (C_CONFIG).
//
// The SD card holds the disc images in drive A's queue, under 8.3 names made from theirs. An image is a
// folder: |CD,"NAME.DSK" enters it, and inside, its files are read through the CP/M directory. The card
// starts inside the first image, so RUN" works as from a drive. Sector reads and writes go to the
// queue's FluxDisks, as a drive's would. Sources: the ROM's source (github.com/M4Duke/m4rom) and the
// developer notes (spinpoint.org/cpc/m4info.txt).
class M4Board {
public:
  static constexpr int kRomSize = 0x4000;

  struct SdCard {
    std::function<std::vector<std::string>()> names;                          // the disc images' names
    std::function<std::shared_ptr<devices::FluxDisk>(int)> disk;              // one as a disk
    std::function<std::vector<std::uint8_t>(int)> image;                      // one as its file
  };

  M4Board(std::vector<std::uint8_t>& rom, int slot, SdCard card) : rom_(rom), slot_(slot), card_(std::move(card)) {}

  [[nodiscard]] int slot() const { return slot_; }
  // An OUT, if it is the M4's (&FExx, &FCxx): true if it took it.
  bool write_port(std::uint16_t port, std::uint8_t value, std::uint64_t frame);
  // The card was used in the last few frames (the drive light).
  [[nodiscard]] bool active(std::uint64_t frame) const {
    return last_activity_frame_ >= 0 && frame - static_cast<std::uint64_t>(last_activity_frame_) <= 8;
  }
  // The name the card gives a disc image (what to type).
  [[nodiscard]] std::string sd_name(int disk) const;
  int highest_track_read = -1;  // diagnostics, not state

  void sync_state(emu::StateArchive& ar);

private:
  void execute(std::uint64_t frame);
  void respond(std::uint16_t cmd, const std::vector<std::uint8_t>& payload);
  void open(std::uint16_t cmd, const std::vector<std::uint8_t>& args);
  [[nodiscard]] std::vector<std::string> names() const;
  std::optional<std::vector<std::uint8_t>> read_file(std::string path);
  bool change_directory(const std::string& path);
  std::vector<std::uint8_t> list_directory(const std::string& pattern);
  int free_kilobytes();
  [[nodiscard]] int cwd() const;

  std::vector<std::uint8_t>& rom_;  // the machine's expansion ROM in the M4's slot
  int slot_;
  SdCard card_;
  std::vector<std::uint8_t> packet_;
  std::int64_t last_activity_frame_ = -1;  // not state (the light)
  std::int32_t cwd_ = 0;                   // the disc image the card is inside, or -1 at the root
  std::vector<std::uint8_t> file_;
  bool file_open_ = false;
  std::int32_t file_pos_ = 0, fd_ = 0;
  std::vector<std::uint8_t> dir_entries_;
  std::int32_t dir_pos_ = 0;
};

} // namespace vitrine::cores::cpc
