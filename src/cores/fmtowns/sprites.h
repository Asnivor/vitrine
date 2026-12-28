// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright 2020 Soji Yamakawa (CaptainYS, http://www.ysflight.com)
// Derived from: Tsugaru @ 778cfd6898
//               src/towns/sprite/sprite.cpp and sprite.h (the registers, the drawing and its times)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::cores::fmtowns {

// The sprite engine. From each vertical sync it clears one of the two 256 x 256 pages of the second picture layer and
// draws up to 1,024 sprites of 16 x 16 dots into it, one at a time, while the CRTC shows the other. It reads the sprite
// memory as it goes, so a program that changes that too early sees it change half-way, as on the machine.
class Sprites {
public:
  static constexpr std::size_t kMemoryBytes = 0x20000;

  // `page` is the second layer's 256 KB of video memory; `memory` the 128 KB of sprite memory. `sprite_ns` is one
  // sprite's time.
  Sprites(std::span<std::uint8_t> pages, std::span<const std::uint8_t> memory, int sprite_ns)
      : pages_(pages), memory_(memory), sprite_ticks_(sprite_ns * std::int64_t{2}) {}

  void reset();
  void vertical_sync(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return next_event_; }
  void run_to(std::int64_t time);

  // Ports 450h and 452h.
  void write_address(std::uint8_t value) { address_ = value & 7; }
  [[nodiscard]] std::uint8_t read_address() const { return address_; }
  void write_data(std::uint8_t value);
  [[nodiscard]] std::uint8_t read_data() const;

  // Port 44Ch: busy, and the page being drawn.
  [[nodiscard]] bool busy() const { return next_event_ != INT64_MAX; }
  [[nodiscard]] int page() const { return page_; }
  // The offset in the layer of the page that shows.
  [[nodiscard]] std::uint32_t display_offset() const;

  void sync_state(emu::StateArchive& archive);

private:
  enum Register { kControl0, kControl1, kXOffset0, kXOffset1, kYOffset0, kYOffset1, kDisplayPage };

  [[nodiscard]] bool enabled() const { return (registers_[kControl1] & 0x80) != 0; } // SPEN
  [[nodiscard]] int pair(int low) const {
    return registers_[static_cast<std::size_t>(low)] | registers_[static_cast<std::size_t>(low) + 1] << 8;
  }
  [[nodiscard]] int word(std::uint32_t address) const { return memory_[address] | memory_[address + 1] << 8; }
  void clear_page();
  void draw(int index);

  std::span<std::uint8_t> pages_;
  std::span<const std::uint8_t> memory_;
  std::int64_t sprite_ticks_;
  std::array<std::uint8_t, 8> registers_{};
  std::uint8_t address_ = 0;
  int page_ = 0;
  int index_ = 0; // the sprite to be drawn next, or -1 before the page is clear
  std::int64_t next_event_ = INT64_MAX;
};

} // namespace vitrine::cores::fmtowns
