// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ti99/cartridge.h"
#include "cores/ti99/cassette.h"
#include "cores/ti99/disk.h"
#include "devices/cpu/tms9900/tms9900.h"
#include "devices/sound/sn76489/sn76489.h"
#include "devices/sound/tms5220/tms5220.h"
#include "devices/video/tms9918/tms9918.h"
#include "emu/core.h"

namespace vitrine::cores::ti99 {

// The 4A motherboard, from TI's Console and PEB Technical Data and the
// Editor/Assembler manual. The CPU charges instruction clocks, the bus
// adds READY stalls. Time is in 3 MHz clocks from power-on.
class Console final : public emu::MemoryDomain {
public:
  static constexpr int kCpuHz = 3000000;
  explicit Console(const emu::CoreCreateParams& params);
  std::uint16_t read(std::uint16_t address, bool fetch);
  void write(std::uint16_t address, std::uint16_t value);
  bool cru_read(int bit);
  void cru_write(int bit, bool value);
  void external(int) {} // no external instruction decoder fitted

  std::string_view name() const override { return "System Bus"; }
  std::uint64_t size() const override { return 65536; }
  emu::Endian endian() const override { return emu::Endian::Big; }
  int word_size() const override { return 2; }
  std::uint8_t peek(std::uint64_t address) const override;
  void poke(std::uint64_t address, std::uint8_t value) override;

  void reset(bool power);
  bool instruction_ready();
  bool interrupt_taken_ = false;
  void sound_to(std::int64_t cycle);
  void sync_state(emu::StateArchive& archive);
  std::int64_t dots() const;

  devices::Tms9900<Console> cpu_{*this};
  Cartridge* cartridge_ = nullptr;
  Cassette tape_;
  std::unique_ptr<DiskCard> disk_;
  devices::Tms9918 video_;
  devices::StereoSynth synth_;
  std::int64_t cycles_ = 0, frame_base_ = 0, frame_end_ = 0;
  std::array<std::uint8_t, 256> scratchpad_{};
  std::array<std::uint8_t, 8> rows_{};
  bool alpha_lock_ = false, polled_ = false;
  std::function<void(std::uint64_t, bool)> access_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_hook_;

private:
  void wait(std::uint16_t address);
  void prefetch();
  void timer_to_now();
  bool interrupt_request() const;
  bool expanded(std::uint16_t address) const;
  bool ram_access(std::uint16_t address) const;
  bool expansion_;
  std::array<std::uint8_t, 8192> monitor_{};
  std::array<std::uint8_t, 32768> ram_{};
  std::array<std::uint8_t, 65536> grom_{};
  std::uint16_t grom_address_ = 0;
  std::uint8_t buffer_ = 0;
  bool second_write_ = false;
  std::uint16_t grom_select_ = 0;
  void grom_wait(int edges);

  devices::Sn76489 sound_;
  std::optional<devices::Tms5220> speech_;
  std::int64_t speech_clock_ = 0;
  int speech_level_ = 0;
  void speech_to(std::int64_t cycle);
  std::uint8_t speech_access(bool writing, std::uint8_t data);
  std::int64_t sound_tick_ = 0;
  std::uint16_t pins_ = 0, enabled_ = 0;
  bool clock_mode_ = false, timer_pending_ = false;
  std::uint16_t interval_ = 0, counter_ = 0, latch_ = 0;
  std::int64_t timer_tick_ = 0;
};

} // namespace vitrine::cores::ti99
