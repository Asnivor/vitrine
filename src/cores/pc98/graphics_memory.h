// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) 1999-2025, NP2 developer team
// Derived from: Neko Project II kai @ 5939e0c6d5
//               mem/memvram.c, mem/memegc.c, io/egc.c and io/gdc_pset.c (what the GRCG and EGC do
//   with each access)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::cores::pc98 {

// The graphics memory, two banks of four 32 KB planes, behind the GRCG (which writes and compares four planes at once)
// and the EGC (which adds a bit shifter and raster operations). Planes go blue, red, green, intensity, as the CPU sees
// them.
class GraphicsMemory {
public:
  static constexpr int kPlanes = 4;
  static constexpr std::uint32_t kPlaneBytes = 0x8000;

  explicit GraphicsMemory(bool has_egc) : has_egc_(has_egc), bytes_(std::size_t{2} * kPlanes * kPlaneBytes) {}

  void reset();

  [[nodiscard]] std::uint8_t read8(int plane, std::uint32_t offset);
  [[nodiscard]] std::uint16_t read16(int plane, std::uint32_t offset);
  void write8(int plane, std::uint32_t offset, std::uint8_t value);
  void write16(int plane, std::uint32_t offset, std::uint16_t value);

  // Where the CPU can go straight to a plane, or null while the GRCG or EGC has it.
  [[nodiscard]] std::uint8_t* direct(int plane) { return grcg_enabled() ? nullptr : plane_data(access_bank_, plane); }

  // Port 7C, 7E and the EGC's 4A0 to 4AF.
  void write_grcg_mode(std::uint8_t value);
  void write_tile(std::uint8_t value);
  void enable_egc(bool on) { egc_enabled_ = on && has_egc_; }
  void write_egc8(int port, std::uint8_t value);
  void write_egc16(int port, std::uint16_t value);
  void select_access_bank(int bank) { access_bank_ = bank; }
  [[nodiscard]] int access_bank() const { return access_bank_; }
  [[nodiscard]] bool grcg_enabled() const { return (grcg_mode_ & 0x80) != 0; }

  // The graphics GDC's own accesses. Its dots go from bit 0 up, and the picture's from bit 7 down.
  [[nodiscard]] std::uint16_t gdc_read(std::uint32_t address) const;
  void gdc_modify(std::uint32_t address, std::uint16_t data, std::uint16_t mask, int operation);

  [[nodiscard]] const std::uint8_t* plane_data(int bank, int plane) const {
    return &bytes_[static_cast<std::size_t>(bank * kPlanes + plane) * kPlaneBytes];
  }
  [[nodiscard]] std::uint8_t* plane_data(int bank, int plane) {
    return &bytes_[static_cast<std::size_t>(bank * kPlanes + plane) * kPlaneBytes];
  }
  [[nodiscard]] std::vector<std::uint8_t>& bytes() { return bytes_; }

  void sync_state(emu::StateArchive& archive);

private:
  // The EGC works on a word of each plane.
  using Words = std::array<std::uint16_t, kPlanes>;

  // An access of the EGC: 16 bits, or the low or high 8.
  enum class Lane : std::uint8_t { Word, Low, High };

  [[nodiscard]] bool egc_active() const { return egc_enabled_ && grcg_enabled(); }
  [[nodiscard]] bool read_modify_write() const { return (grcg_mode_ & 0x40) != 0; }
  [[nodiscard]] bool plane_masked(int plane) const { return (grcg_mode_ >> plane & 1) != 0; }
  [[nodiscard]] std::uint16_t word_at(int plane, std::uint32_t offset) const;
  [[nodiscard]] Words words_at(std::uint32_t offset) const;
  void grcg_write(std::uint32_t offset, std::uint8_t value);
  [[nodiscard]] std::uint8_t grcg_compare(std::uint32_t offset) const;

  std::uint16_t egc_read(std::uint32_t offset, Lane lane);
  void egc_write(std::uint32_t offset, std::uint16_t value, Lane lane);
  void restart_shifter();
  void shift_in(const Words& words, Lane lane);
  void take_shifted(Lane lane);
  [[nodiscard]] Words colour_or_pattern() const;
  [[nodiscard]] static Words spread(int colour);

  bool has_egc_;
  std::vector<std::uint8_t> bytes_;
  int access_bank_ = 0;

  std::uint8_t grcg_mode_ = 0;
  std::array<std::uint8_t, kPlanes> tiles_{};
  int tile_at_ = 0;

  bool egc_enabled_ = false;
  std::array<std::uint16_t, 8> egc_registers_{};
  Words pattern_{};
  // The shifter: bits waiting for each plane in the order the blit goes, how many there are, and how far the blit has
  // got.
  std::array<std::uint64_t, kPlanes> waiting_{};
  int waiting_bits_ = 0;
  int source_skip_ = 0;
  int destination_skip_ = 0;
  int remaining_ = 0;
  Words source_{};
  std::uint16_t source_mask_ = 0xFFFF;
};

} // namespace vitrine::cores::pc98
