// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/devices/bus/epson_qx/video/qx_gdc_cards.cpp (BSD-3-Clause, copyright-holders Mariusz Wojcieszek,
//               Angelo Salese, Brian Johnson)

#pragma once

#include "common/rational.h"
#include "devices/video/upd7220/upd7220.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::qx10 {

// The QX-10's video card: a uPD7220 with memory of its own, that the CPU reaches only through it. The monochrome card
// (Q10GMS) mixes text and graphics in 128K; the colour card (Q10CMS) has three planes of 128K.
class GraphicsCard {
public:
  static constexpr int kWidth = 640;
  static constexpr int kHeight = 400;
  static constexpr std::size_t kFontSize = 0x1000;
  static constexpr std::size_t kPlaneWords = 0x10000;

  enum class Kind { kMonochrome, kColour };

  GraphicsCard(Kind kind, std::vector<std::uint8_t> font);

  void reset();
  // The ports 2C, 2D and 38 to 3B. Times are the CPU's cycles.
  [[nodiscard]] std::uint8_t read(int port, std::int64_t time);
  void write(int port, std::uint8_t value, std::int64_t time);

  // Up to `time`; true when a picture has been finished.
  bool run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_line_at() const { return next_line_at_; }

  // kWidth by kHeight, without a border.
  [[nodiscard]] std::span<const std::uint32_t> pixels() const { return pixels_; }
  [[nodiscard]] Rational refresh_rate() const;
  // The monochrome monitor's phosphor.
  void set_phosphor(std::uint32_t normal, std::uint32_t bright);

  [[nodiscard]] std::span<std::uint8_t> memory();
  void sync_state(emu::StateArchive& archive);

  // The uPD7220's memory.
  [[nodiscard]] std::uint16_t gdc_read(std::uint32_t address) const;
  void gdc_modify(std::uint32_t address, std::uint16_t data, std::uint16_t mask, int operation);

private:
  using Gdc = devices::Upd7220<GraphicsCard>;

  [[nodiscard]] std::int64_t gdc_clock(std::int64_t time) const;
  [[nodiscard]] std::uint8_t status(std::int64_t time) const;
  void start_line();
  void start_field();
  void measure();
  void draw_line(int y);
  void draw_text(std::span<std::uint32_t> out, const Gdc::Line& line) const;
  void draw_image(std::span<std::uint32_t> out, const Gdc::Line& line) const;

  Kind kind_;
  std::vector<std::uint8_t> font_;
  std::vector<std::uint16_t> memory_;
  std::vector<std::uint32_t> pixels_;
  Gdc gdc_;

  std::uint8_t zoom_ = 0;
  std::uint8_t bank_ = 1;
  int plane_ = 0;

  // The raster.
  int dots_per_line_;
  int lines_;
  int line_ = 0;
  std::int64_t line_at_ = 0;
  std::int64_t next_line_at_ = 0;
  std::int64_t line_fraction_ = 0;
  bool frame_done_ = false;

  Gdc::Line shown_;
  int repeats_ = 0; // of the line shown, still to come

  std::uint32_t fields_ = 0;
  int cursor_fields_ = 0;
  bool cursor_phase_ = false;

  std::array<std::uint32_t, 3> ink_{}; // blank, normal and bright
};

} // namespace vitrine::cores::qx10
