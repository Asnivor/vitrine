// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ibmpc/time.h"
#include "devices/video/crtc6845/crtc6845.h"
#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::ibmpc {

// The Monochrome Display and Printer Adapter, and the Hercules Graphics Card, which is one with 64 KB and a graphics
// mode of 720 by 348. A 6845 behind a crystal of 16.257 MHz; characters are 9 dots wide, a graphics word 16. Written
// from IBM's Technical Reference and Hercules' owner's manual.
class Mda {
public:
  enum class Phosphor : std::uint8_t { kGreen, kAmber, kWhite };

  static constexpr int kWidth = 736;
  static constexpr int kHeight = 358;

  // With the characters in memory of its own, as the ES-1840's has them: 16 rows of 9 dots each, a word to a row.
  static constexpr std::size_t kCharacterBytes = 0x2000;
  Mda(bool hercules, std::span<const std::uint8_t> font, bool character_memory = false);
  void set_phosphor(Phosphor phosphor);

  void reset();
  void run_to(std::int64_t time);

  // Ports 3B0h to 3BFh, by the low four bits, without the printer's at 3BCh to 3BEh.
  std::uint8_t read_port(int port);
  void write_port(int port, std::uint8_t value);
  [[nodiscard]] std::uint8_t peek_port(int port) const;

  // From B0000h; the Hercules answers at B8000h too once its second page is let in.
  [[nodiscard]] bool answers(std::uint32_t address) const {
    return address < 0xB8000 || (hercules_ && (configuration_ & 2) != 0);
  }
  [[nodiscard]] std::uint8_t read_memory(std::uint32_t address) const {
    return memory_[address & (memory_.size() - 1)];
  }
  void write_memory(std::uint32_t address, std::uint8_t value, std::int64_t time);
  [[nodiscard]] bool has_character_memory() const { return !characters_.empty(); }
  [[nodiscard]] std::uint8_t read_character(std::uint32_t address) const {
    return characters_[address & (kCharacterBytes - 1)];
  }
  void write_character(std::uint32_t address, std::uint8_t value, std::int64_t time);
  // How long the card holds the CPU for, in ticks, given the start of its bus cycle.
  [[nodiscard]] static std::int64_t wait_ticks(std::int64_t cycle_start);

  [[nodiscard]] std::uint32_t fields() const { return fields_; }
  [[nodiscard]] emu::VideoView video() const;
  std::span<std::uint8_t> memory() { return memory_; }

  void sync_state(emu::StateArchive& archive);

  // The CRTC's listener.
  void crtc_hsync_on() {}
  void crtc_hsync_off() {}
  void crtc_vsync_on() {}
  void crtc_vsync_off() {}
  void crtc_hsync_final_character() {}
  int crtc_split_address(int, int) { return -1; }
  bool crtc_has_split() const { return false; }

private:
  static constexpr int kLineDots = 1024;
  static constexpr int kLines = 420;

  [[nodiscard]] bool graphics() const { return hercules_ && (mode_ & 0x02) != 0; }
  void draw_character();
  void next_character();
  void end_line();
  void end_field();

  bool hercules_;
  std::array<std::uint32_t, 3> shades_{};
  std::vector<std::uint8_t> font_;
  std::vector<std::uint8_t> characters_; // instead of the font, where they are in memory
  std::vector<std::uint8_t> memory_;
  devices::Crtc6845<Mda> crtc_;
  std::uint8_t mode_ = 0;
  std::uint8_t configuration_ = 0;

  std::int64_t character_start_ = 0; // in dots
  int character_width_ = 9;
  int beam_x_ = 0;
  int beam_y_ = 0;
  bool hsync_ = false;
  bool vsync_ = false;
  bool lit_ = false; // the last dot drawn, which the status port shows
  std::uint32_t fields_ = 0;
  std::vector<std::uint8_t> screen_;
  std::vector<std::uint32_t> pixels_;
};

} // namespace vitrine::cores::ibmpc
