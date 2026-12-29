// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#pragma once

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Hudson HuC6270 display controller. The console begins each scanline on VCE
// sync, then advances in whole dot clocks. The index line is separate from the
// colour encoder so that palette changes and a second VDC can be composed later.
class HuC6270 {
public:
  enum Register { Mawr, Marr, Vwr, Cr = 5, Rcr, Bxr, Byr, Mwr, Hsr, Hdr, Vpr, Vdr, Vcr, Dcr, Sour, Desr, Lenr, Dvssr };
  enum Status { Collision = 1, Overflow = 2, Raster = 4, SatEnd = 8, CopyEnd = 16, Vblank = 32, Busy = 64 };
  static constexpr int kMaxWidth = 1024;
  static constexpr int kSpriteSlots = 16;
  std::array<std::uint16_t, 32768> vram_{};
  // The other half of its reach, where a machine has 128K for it: 32768 words of the machine's own.
  std::span<std::uint16_t> upper_{};
  std::array<std::uint16_t, 256> satb_{};
  std::array<std::uint16_t, 32> registers_{};
  std::array<std::uint16_t, kMaxWidth> dots_{};
  std::uint8_t selected_ = 0, status_ = 0;
  std::uint16_t buffer_ = 0;
  int dot_ = 0, start_ = 0, width_ = 0, row_ = 0, first_ = 0, end_ = 0, scroll_ = 0, mode_ = 0;
  int raster_ = -1;
  int collision_dot_ = -1, sat_index_ = 256, dma_phase_ = 0;
  bool burst_ = true, active_ = false, queued_ = false, copying_ = false;

  bool irq() const { return status_ != 0; }
  bool dma() const { return copying_ || sat_index_ < 256; }
  bool accessible() const;
  bool needs_vram(int port, bool writing) const;
  std::uint8_t read(int port);
  void write(int port, std::uint8_t data);
  void begin_line(int line);
  void advance(int dots);
  // How many dots it can be left alone for: until it may ask for an interrupt or draws its line.
  int dots_to_event() const;

private:
  int increment() const;
  std::uint16_t load(int address) const;
  void store(int address, std::uint16_t value);
  void transfer(int dots);
  void display();
  void background();
  void sprites();
};
} // namespace vitrine::devices
