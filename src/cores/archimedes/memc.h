// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/arm/arm.h"

namespace vitrine::cores::archimedes {

// VL86C110 on the A310 and its relatives. The address bus alone programs the
// translator and DMA counters. Access times are measured in 8 MHz memory clocks.
// VLSI Acorn RISC Machine Family Data Manual (1990), chapter 4.
class Memc {
public:
  static constexpr std::uint32_t kPhysical = 0x02000000;
  static constexpr std::uint32_t kIo = 0x03000000;
  static constexpr std::uint32_t kVidc = 0x03400000;
  static constexpr std::uint32_t kRegisters = 0x03600000;
  static constexpr std::uint32_t kTranslator = 0x03800000;
  static constexpr std::uint32_t kAbort = 0xffffffff;
  static constexpr unsigned kVideoEnable = 1 << 10;
  static constexpr unsigned kSoundEnable = 1 << 11;
  static constexpr unsigned kOsMode = 1 << 12;

  explicit Memc(unsigned ram_bytes);
  void reset();
  bool overlay() const { return overlay_; }
  void select(std::uint32_t address);
  void program(std::uint32_t address);
  std::uint32_t translate(std::uint32_t address, bool user, bool write) const;
  unsigned clocks(devices::ArmCycle cycle, std::uint32_t address = 0, bool write = false);
  bool video_enabled() const { return (control_ & kVideoEnable) != 0; }
  bool sound_enabled() const { return (control_ & kSoundEnable) != 0; }
  bool sound_irq() const { return sound_irq_; }
  // a memory clock passing with the bus free (an ARM3 cache hit): queued DMA proceeds meanwhile
  void bus_free() {
    if (pending_ != 0) {
      --pending_;
    }
  }
  void begin_display();
  std::uint32_t video_dma();
  std::uint32_t cursor_dma();
  std::uint32_t sound_dma();
  void sync_state(emu::StateArchive& archive);

private:
  enum Register : unsigned { VideoInit, VideoStart, VideoEnd, CursorInit, SoundStart, SoundEnd, SoundPointer, Control };
  static constexpr unsigned kDmaMask = 0x7fff0;
  static constexpr unsigned kBurstClocks = 5;
  const unsigned fitted_;
  unsigned control_ = 0;
  bool overlay_ = true;
  bool low_seen_ = false;
  std::array<std::uint32_t, 128> cam_{};
  std::array<std::uint32_t, 8192> lookup_{};
  std::array<std::uint32_t, 6> buffers_{};
  std::uint32_t video_ = 0;
  std::uint32_t cursor_ = 0;
  std::uint32_t sound_ = 0;
  std::uint32_t sound_end_ = 0;
  bool sound_irq_ = true;
  unsigned pending_ = 0;
  bool internal_ = false;

  unsigned size_code() const { return (control_ >> 2) & 3; }
  unsigned logical(std::uint32_t address) const;
  unsigned physical(unsigned slot) const;
  std::uint32_t dram(std::uint32_t address) const;
  void rebuild();
  void swap_sound();
};

} // namespace vitrine::cores::archimedes
