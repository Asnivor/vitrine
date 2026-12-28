// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Miodrag Milanovic
// Derived from: MAME @ db241df3f0 src/devices/bus/idpartner/gdp.cpp (the card's ports)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/cpm/mono_screen.h"
#include "devices/io/z80pio/z80pio.h"
#include "devices/video/ef9367/ef9367.h"
#include "devices/video/scn2674/scn2674.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>

namespace vitrine::cores::idpartner {

// The Partner's graphics card: an SCN2674 for text and an EF9367 for graphics, whose pictures are added to each other
// on the way to the monitor. The EF9367's sync leads, so both have lines of 64 microseconds and 312 of them.
class GraphicsCard {
public:
  static constexpr std::int64_t kCpuHz = 4'000'000;
  static constexpr std::int64_t kLineCycles = 256;
  static constexpr int kLines = devices::Ef9367::k50Hz.all;
  static constexpr std::size_t kFontBytes = 0x1000;

  // The text's characters, 256 of 16 lines, and the graphics chip's own.
  GraphicsCard(std::span<const std::uint8_t> font, std::span<const std::uint8_t> gdp_font);

  void reset();
  void set_phosphor(std::string_view name);
  [[nodiscard]] emu::VideoView view() const { return screen_.view(); }

  // Ports 20 to 3F.
  std::uint8_t read(int port, std::int64_t time);
  void write(int port, std::uint8_t value, std::int64_t time);

  // True when a frame ends.
  bool run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return next_event_; }
  [[nodiscard]] devices::Z80Pio& pio() { return pio_; }
  [[nodiscard]] const devices::Z80Pio& pio() const { return pio_; }

  [[nodiscard]] std::span<std::uint8_t> text_memory() { return text_; }
  [[nodiscard]] std::span<std::uint8_t> graphics_memory() { return dots_; }

  void sync_state(emu::StateArchive& archive);

  // ---- what the two chips ask (scn2674.h, ef9367.h) ----
  std::uint16_t avdc_read(std::uint16_t address);
  void avdc_write(std::uint16_t address, std::uint16_t value);
  void avdc_character(int column, int line, const devices::Scn2674Character& character);
  void gdp_plot(int x, int y, bool pen);
  void gdp_fill(bool pen);
  void gdp_access(int x, int y);

private:
  static constexpr int kWidth = 1080; // in dots of the 24 MHz clock
  static constexpr int kTextLines = 286;
  static constexpr int kHeight = kTextLines * 2;
  static constexpr std::size_t kPage = 1024 * 512 / 8;
  static constexpr std::size_t kTextBytes = 0x1000;
  static constexpr std::size_t kSoftFontBytes = 0x800;

  void draw_line(int line);
  void interrupts();
  [[nodiscard]] std::uint8_t port_a() const { return port_a_; }
  [[nodiscard]] std::uint8_t port_b() const { return port_b_; }
  [[nodiscard]] bool tall() const { return (port_a_ & 0x18) != 0; }
  [[nodiscard]] std::size_t place(int page, int x, int y) const;
  [[nodiscard]] int scrolled(int y) const;

  std::span<const std::uint8_t> font_;
  devices::Scn2674 avdc_;
  devices::Ef9367 gdp_;
  devices::Z80Pio pio_;
  cpm::MonoScreen screen_;
  std::array<std::uint32_t, 256> inks_{};
  std::array<std::uint8_t, kWidth + 64> text_line_{}; // brightnesses, with room for a last character that is too wide

  std::array<std::uint8_t, 2 * kTextBytes> text_{}; // the characters, then their attributes
  std::array<std::uint8_t, kSoftFontBytes> soft_font_{};
  std::array<std::uint8_t, 2 * kPage> dots_{};
  std::uint8_t port_a_ = 0;
  std::uint8_t port_b_ = 0;
  std::uint8_t scroll_ = 0;
  bool dot_read_ = false;
  bool avdc_interrupt_ = false;
  bool gdp_interrupt_ = false;
  bool line_ended_ = false;
  std::int32_t line_ = 0;
  std::int64_t line_at_ = 0; // when the present line started
  std::int64_t next_event_ = 0;
};

} // namespace vitrine::cores::idpartner
