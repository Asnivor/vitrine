// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/bus/compis/hrg.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/upd7220/upd7220.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::cores::compis {

// The Compis's graphics boards: a uPD7220 with a bitmap of its own, which the CPU only reaches through the chip. HRG
// has 32K and shows 640 by 400 dots; UHRG has 128K and can show 1280 by 800.
class Video {
public:
  static constexpr int kFrameClocks = 153'600; // of the CPU, 50 Hz

  explicit Video(bool ultra);
  Video(const Video&) = delete;
  Video& operator=(const Video&) = delete;

  void reset();
  void clear();
  // Everything up to a time in the CPU's clocks since the start.
  void run_to(std::int64_t clock);
  [[nodiscard]] std::int64_t next_event() const { return next_line_; }

  // Ports 330h to 337h.
  [[nodiscard]] std::uint8_t read(int port);
  void write(int port, std::uint8_t value);

  void set_colour(std::uint32_t colour) { lit_ = colour; }
  [[nodiscard]] const std::vector<std::uint32_t>& picture() const { return picture_; }
  [[nodiscard]] int width() const { return width_; }
  [[nodiscard]] int height() const { return height_; }
  // For a debugger.
  [[nodiscard]] std::vector<std::uint8_t>& memory() { return memory_; }

  void sync_state(emu::StateArchive& archive);

private:
  struct Bus {
    Video& video;
    std::uint16_t gdc_read(std::uint32_t address) const;
    void gdc_modify(std::uint32_t address, std::uint16_t data, std::uint16_t mask, int operation);
  };
  using Gdc = devices::Upd7220<Bus>;

  static constexpr int kMostWidth = 1280;
  static constexpr int kMostHeight = 820;

  void begin_field();
  void draw_line(int row);
  [[nodiscard]] std::size_t offset(std::uint32_t address) const { return address * std::size_t{2} % memory_.size(); }

  std::vector<std::uint8_t> memory_;
  std::vector<std::uint32_t> picture_;
  Bus bus_{*this};
  Gdc gdc_{bus_};
  std::uint32_t lit_ = 0xFFFFFFFF;
  bool ultra_;
  bool fast_ = false; // UHRG: the chip has four times its clock
  std::uint8_t board_status_ = 0;
  std::int64_t clock_ = 0;
  std::int64_t gdc_clock_ = 0;
  std::int64_t gdc_part_ = 0; // the part of a clock of the chip that is left over
  std::int64_t field_start_ = 0;
  std::int64_t next_line_ = 0;
  int line_ = 0;    // the next one
  int lines_ = 425; // in this field, blank ones first
  int blank_lines_ = 25;
  int width_ = 640;
  int height_ = 400;
};

} // namespace vitrine::cores::compis
