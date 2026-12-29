// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont
// Derived from: MAME @ db241df3f0 src/devices/machine/pseudovia.cpp, BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// What the Macintosh IIci's RBV chip and the LC's V8 have in place of the second VIA: its interrupts and a few ports,
// without timers or a shift register. See README.md.
class PseudoVia {
public:
  enum class Model : std::uint8_t { kRbv, kV8 };
  enum Register : int {
    kPortB = 0x00,
    kConfig = 0x01,
    kSlots = 0x02,
    kFlags = 0x03,
    kVideo = 0x10,
    kSlotEnable = 0x12,
    kEnable = 0x13,
  };
  // The slots' lines, and the video's own.
  static constexpr int kVideoLine = 0x40;

  explicit PseudoVia(Model model) : model_(model) { reset(); }
  void reset();

  // The register is the low five bits of the address.
  [[nodiscard]] std::uint8_t read(int reg) const;
  void write(int reg, std::uint8_t value);

  // The outputs.
  [[nodiscard]] std::uint8_t port_b() const { return port_b_; }
  [[nodiscard]] std::uint8_t config() const { return config_; }
  [[nodiscard]] std::uint8_t video() const { return video_; }
  // The monitor's sense lines, 0 to 7, which the video register reads back.
  void set_monitor(int sense) { monitor_ = static_cast<std::uint8_t>(sense); }

  // The interrupts' lines, true for asserted. `line` is a slot's bit in kSlots, or kVideoLine.
  void set_slot(int line, bool on);
  void set_sound(bool on);
  void set_scsi(bool interrupt, bool request);
  [[nodiscard]] bool irq() const { return pending() != 0; }

  void sync_state(emu::StateArchive& archive);

private:
  enum Flag : int { kScsiRequest = 0x01, kAnySlot = 0x02, kScsiInterrupt = 0x08, kSound = 0x10 };
  static constexpr int kFlagBits = 0x1b;

  [[nodiscard]] int flags() const;
  [[nodiscard]] int pending() const { return flags() & enable_ & kFlagBits; }
  static void set_or_clear(std::uint8_t& enables, std::uint8_t value);

  Model model_;
  std::uint8_t port_b_ = 0;
  std::uint8_t config_ = 0;
  std::uint8_t slots_ = 0x7f; // low for a request
  std::uint8_t latched_ = 0;
  std::uint8_t video_ = 0;
  std::uint8_t monitor_ = 0;
  std::uint8_t slot_enable_ = 0;
  std::uint8_t enable_ = 0;
  bool sound_line_ = false;
};

} // namespace vitrine::devices
