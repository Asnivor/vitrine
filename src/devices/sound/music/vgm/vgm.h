// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices::vgm {

// VGM (Video Game Music) register logs, plain or gzipped (.vgz): timed writes to the sound chips a
// header names, at 44,100 samples a second. Written from the VGM specification (1.71: the AY-3-8910
// family since 1.51, the SAA 1099 since 1.71). The jukebox plays the chips Vitrine has: the SN76489
// (header &0C, its noise variant at &28-&2B; command &50), the AY (header &74, command &A0) and the SAA
// 1099 (header &C8, command &BD); writes to other chips are passed over, and a file with none of ours
// is refused.

constexpr int kSampleRate = 44'100;

enum class Chip : std::uint8_t { Ay, Saa, Sn };

struct File {
  std::uint32_t version = 0;  // BCD: &171 is 1.71
  std::vector<std::uint8_t> bytes;  // the file, unpacked
  std::size_t data_start = 0, data_end = 0;
  std::size_t loop_at = 0;  // 0: no loop
  std::uint32_t total_samples = 0, loop_samples = 0;
  std::uint32_t ay_clock = 0;   // 0: no AY
  std::uint8_t ay_type = 0;     // 0 AY-3-8910, 1 -8912, 2 -8913, &10 YM2149...
  std::uint32_t saa_clock = 0;  // 0: no SAA 1099
  std::uint32_t sn_clock = 0;   // 0: no SN76489
  // its noise register's taps and length, and the flags (bit 0: a period of 0 is 1024); before 1.10
  // the header has none, and the specification says to take Sega's (&0009, 16)
  std::uint16_t sn_feedback = 0x0009;
  std::uint8_t sn_width = 16;
  std::uint8_t sn_flags = 0;
  // the GD3 tag (English where it gives both)
  std::string title, game, system, author, date, ripper, notes;
};

// The file, gunzipped if need be: nullopt with `error` set if it isn't a VGM log of a chip played here.
[[nodiscard]] std::optional<File> parse(std::span<const std::uint8_t> bytes, std::string* error = nullptr);
// "Vgm " at the start, or a gzip stream (a .vgz: known by its name, then checked by parse).
[[nodiscard]] bool looks_like_vgm(std::span<const std::uint8_t> bytes);

// A register write, `at` samples into the span it was asked for.
struct Write {
  std::uint32_t at = 0;
  Chip chip = Chip::Ay;
  std::uint8_t reg = 0, value = 0;
};

// Plays a log a span at a time. Its position is its state; the file is fixed when it is made.
class Player {
public:
  explicit Player(std::shared_ptr<const File> file) : file_(std::move(file)), pos_(file_->data_start) {}
  // The writes of the next `samples` samples into `out` (cleared first; reserve it to keep this free
  // of allocation). After the end it loops, if the log has a loop point, else it is silent.
  void next(std::uint32_t samples, std::vector<Write>& out);
  [[nodiscard]] int loops() const { return loops_; }
  [[nodiscard]] bool ended() const { return ended_; }
  void sync_state(emu::StateArchive& ar);

private:
  std::shared_ptr<const File> file_;
  std::size_t pos_;
  std::uint32_t wait_ = 0;  // samples still to pass before the next command
  int loops_ = 0;
  bool ended_ = false;
};

// ---- writing ----

// The GD3 tag's English fields.
struct Tag {
  std::string title, game, system, author, date, ripper, notes;
};

// A log to write: the chips' clocks, the commands (writes and waits, without the end), the samples
// they last, and where the loop starts (an offset into `commands`), if it loops.
struct Build {
  std::uint32_t ay_clock = 0;
  std::uint8_t ay_type = 0;
  std::uint32_t saa_clock = 0;
  std::uint32_t sn_clock = 0;
  std::uint16_t sn_feedback = 0x0003;
  std::uint8_t sn_width = 15;
  std::uint8_t sn_flags = 1;
  std::vector<std::uint8_t> commands;
  std::uint32_t total_samples = 0;
  std::optional<std::size_t> loop_command;
  std::uint32_t loop_samples = 0;
  Tag tag;
};

// A VGM 1.71 file: a &100-byte header, the data ending &66, and the GD3 tag.
[[nodiscard]] std::vector<std::uint8_t> build(const Build& b);
// Commands: a wait of any length (as &61 waits of up to 65,535 samples, and the short forms), and a
// chip's register write (the SN76489 has no register: its byte is `value`).
void put_wait(std::vector<std::uint8_t>& out, std::uint64_t samples);
void put_write(std::vector<std::uint8_t>& out, Chip chip, std::uint8_t reg, std::uint8_t value);

} // namespace vitrine::devices::vgm
