// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/upd7220/upd7220.h"
#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::rainbow {

// Digital's graphics option (PC1XX-BA): a uPD7220 that draws in four planes of 384 by 240 or two of 800 by 240. The
// chip gives only the places: what is written there comes from a buffer of 16 bytes or a pattern, by way of a colour
// for each of its ones and noughts. 16 colours of 4096, and a brightness for a monochrome monitor (Programmer's Guide,
// 1984).
class Graphics {
public:
  enum class Monitor : std::uint8_t {
    Monochrome, // shows the card's fourth output
    Colour,     // its green gun is lit by the fourth output, which it shares with the text
    Both,       // a colour monitor with all three guns on the card, beside the text's
  };

  explicit Graphics(bool coarse);

  void power_on();
  void run_to(std::int64_t clock);
  // Ports 50h to 57h.
  [[nodiscard]] std::uint8_t read(int port);
  void write(int port, std::uint8_t value);
  [[nodiscard]] bool interrupt() const { return interrupt_; }

  void set_monitor(Monitor monitor, int red, int green, int blue);
  // Its red, green and blue outputs are on.
  [[nodiscard]] bool shown() const { return (mode_ & kShown) != 0; }
  [[nodiscard]] emu::VideoView view() const;
  // For a debugger: the planes, one after the other.
  [[nodiscard]] std::span<std::uint8_t> memory() {
    return {reinterpret_cast<std::uint8_t*>(memory_.data()), memory_.size() * sizeof(std::uint16_t)};
  }

  void sync_state(emu::StateArchive& archive);

private:
  struct Bus {
    Graphics& card;
    [[nodiscard]] std::uint16_t gdc_read(std::uint32_t address) const { return card.read_word(address); }
    void gdc_modify(std::uint32_t address, std::uint16_t data, std::uint16_t mask, int operation) {
      card.write_word(address, data, mask, operation);
    }
  };
  using Gdc = devices::Upd7220<Bus>;

  static constexpr int kPlanes = 4;
  static constexpr std::size_t kPlaneWords = 0x4000;
  static constexpr int kWidth = 800;
  static constexpr int kHeight = 240;
  static constexpr std::size_t kLines = 256;

  // The mode register.
  static constexpr int kFine = 0x01;
  static constexpr int kVector = 0x02;
  static constexpr int kWrites = 0x10;
  static constexpr int kScrollKept = 0x20;
  static constexpr int kInterrupts = 0x40;
  static constexpr int kShown = 0x80;

  void reset();
  void write_selected(std::uint8_t value);
  [[nodiscard]] std::uint16_t read_word(std::uint32_t address) const;
  void write_word(std::uint32_t address, std::uint16_t data, std::uint16_t mask, int operation);
  [[nodiscard]] std::uint16_t take_word();
  [[nodiscard]] bool take_pattern_bit();
  // Where a word that the chip names lies in a plane.
  [[nodiscard]] std::size_t place(std::uint32_t address) const {
    constexpr std::uint32_t kInLine = 0x3F;
    const std::size_t line = scroll_[address >> 6 & (kLines - 1)];
    return ((line << 6) | (address & kInLine)) & (kPlaneWords - 1) & ((mode_ & kFine) != 0 ? 0x3FFFU : 0x1FFFU);
  }
  void begin_field();
  void begin_line();
  void draw_line(int row);
  void set_colours();
  [[nodiscard]] std::uint8_t status() const;

  Bus bus_{*this};
  Gdc gdc_{bus_};
  bool coarse_; // the first machine passes on only two of the monochrome output's four bits
  std::vector<std::uint16_t> memory_;
  std::vector<std::uint32_t> picture_;

  std::uint8_t selected_ = 0; // by port 53h, a bit for each
  std::uint8_t mode_ = 0;
  std::uint8_t planes_ = 0; // which are kept (a bit each), and how the new goes with the old
  std::uint8_t colours_ = 0xF0;
  std::uint16_t kept_bits_ = 0;
  std::array<std::uint8_t, 16> buffer_{};
  std::uint8_t buffer_at_ = 0;
  std::array<std::uint8_t, kLines> scroll_{};
  std::uint8_t scroll_at_ = 0;
  std::array<std::uint8_t, 32> levels_{}; // 16 of red and green, then 16 of brightness and blue; 0 is the most
  std::uint8_t levels_at_ = 0;
  std::uint8_t pattern_ = 0xFF;
  std::uint8_t repeats_ = 1;
  std::uint8_t repeated_ = 0;

  bool interrupt_ = false;
  std::int64_t clock_ = 0;     // of the 8088
  std::int64_t gdc_clock_ = 0; // of the chip
  std::int64_t part_ = 0;      // what is left over between them
  std::int64_t next_line_ = 0; // in the chip's
  int line_ = 0;
  bool shown_fine_ = false; // the field now drawn

  Monitor monitor_ = Monitor::Monochrome;
  std::array<int, 3> phosphor_{255, 255, 255};
  std::array<std::uint32_t, 16> pens_{};
};

} // namespace vitrine::cores::rainbow
