// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont, O. Galibert
// Derived from: MAME @ db241df3f0 src/mame/apple/macii.cpp (the SE/30's picture), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/bus/nubus/nubus.h"
#include "devices/video/mdc824/mdc824.h"
#include "devices/video/toby/toby.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::cores::mac2 {

// What a NuBus Macintosh shows its picture with: one of Apple's cards in slot $9, or the SE/30's own circuit, which the
// computer sees as a card in slot $E. The IIci's comes from its main memory, so the board draws it: here is its raster.
class Display {
public:
  enum class Kind : std::uint8_t { kToby, kMdc824, kSe30, kIici };

  Display(Kind kind, std::span<const std::uint8_t> rom, devices::Mdc824Card::Monitor monitor);

  [[nodiscard]] std::uint32_t slot() const { return kind_ == Kind::kIici ? kNoSlot : kind_ == Kind::kSe30 ? 0xeu : 0x9u; }
  [[nodiscard]] const devices::NubusRaster& raster() const;
  void reset();

  // Addresses are within the slot.
  [[nodiscard]] std::uint32_t read(std::uint32_t address, int bytes, const devices::NubusBeam& beam);
  void write(std::uint32_t address, std::uint32_t value, int bytes);
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const;

  void start_blanking();
  [[nodiscard]] bool interrupt() const;
  void draw(int row, std::span<std::uint32_t> pixels) const;

  // The SE/30's lines from VIA1: which of its two pictures is shown, and whether it interrupts.
  void set_main_picture(bool main) { main_picture_ = main; }
  void set_interrupts(bool on);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint32_t kNoSlot = 0x10;
  static constexpr std::uint32_t kSe30Memory = 0x10000;

  Kind kind_;
  bool small_monitor_ = false; // the IIci's
  std::optional<devices::TobyCard> toby_;
  std::optional<devices::Mdc824Card> mdc_;
  // the SE/30's
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> memory_;
  bool main_picture_ = true;
  bool interrupts_on_ = false;
  bool interrupt_ = false;
};

} // namespace vitrine::cores::mac2
