// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/thomson/cassette.h"
#include "cores/thomson/disk.h"
#include "devices/cpu/m6809/m6809.h"
#include "devices/io/mc6821/pia6821.h"
#include "devices/io/mc6846/mc6846.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/video/crt_monitor/crt_monitor.h"
#include "emu/core.h"

#include <array>
#include <functional>
#include <span>
#include <vector>

namespace vitrine::cores::thomson {

enum class Model { To7, To770, Mo5, Mo5e };

// One E cycle per bus access. The 6809E takes E directly, the 6809 divides its 4 MHz input by four.
// Each access clocks one group of eight pixels and samples the PIA and timer interrupt lines.
// Wiring follows MAME thomson.cpp and thomson_m.cpp, raster timing follows to_video.cpp.
class Machine {
public:
  explicit Machine(Model model, bool extension);
  static constexpr int kFrameCycles = 20000;
  bool mo() const { return model_ == Model::Mo5 || model_ == Model::Mo5e; }
  std::span<std::uint8_t> installed_ram();
  void reset(bool power);
  DiskController disk_;
  using Tape = std::vector<devices::TapeBlock>;
  std::shared_ptr<const Tape> tape_;
  std::size_t block_ = 0;
  bool playing_ = true;
  bool motor() const { return !system_.ca2() && playing_ && tape_ && block_ < tape_->size(); }
  void seek(std::size_t block);
  std::int64_t tape_position() const { return tape_time_; }
  void execute_frame(bool render);
  void sync_state(emu::StateArchive& archive);
  void cartridge(std::span<const std::uint8_t> bytes);

  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  void instruction_start(std::uint16_t pc);
  void interrupt_taken(std::uint16_t) { interrupt_pending_ = true; }
  std::uint8_t peek(std::uint16_t address);
  void poke_ram(std::uint16_t address, std::uint8_t value);
  std::int64_t ticks() const { return now_; }

  devices::M6809<Machine> cpu_{*this};
  devices::CrtMonitor monitor_;
  std::array<std::uint8_t, 0x20000> ram_{};
  std::array<std::uint8_t, 0x10000> rom_{};
  std::array<std::uint8_t, 8> keys_{};
  std::uint8_t directions_ = 0xff, buttons_ = 0xcc;
  int pen_x_ = 0, pen_y_ = 0;
  bool pen_button_ = false, input_read_ = false;
  std::span<const std::int16_t> audio_;
  std::function<void(std::uint16_t, bool)> step_hook_, mem_access_hook_;
  std::function<void(std::uint16_t, std::uint8_t)> io_write_hook_;

private:
  void clock_tape();
  int tape_pin() const;
  std::size_t pulse_ = 0;
  std::int64_t tape_time_ = 0, remaining_ = 0;
  bool tape_level_ = false;
  void tick();
  void video(int cycle);
  int ram_offset(int address) const;
  std::uint8_t bus_read(int address, bool side_effects);
  std::uint8_t gate_read(int reg) const;
  void update_bank();
  void sound();

  Model model_;
  bool extension_;
  devices::Pia6821 system_, game_;
  devices::Mc6846 timer_;
  devices::StereoSynth synth_;
  std::array<std::uint8_t, 0x10000> cart_{};
  std::uint8_t mo_bank_ = 0;
  int banks_ = 0, cart_bank_ = 0, ram_bank_ = 0, level_ = 0;
  std::int64_t now_ = 0, frame_start_ = 0;
  bool render_ = false, interrupt_pending_ = false, pen_enabled_ = false;
  int pen_count_ = 0;
};

} // namespace vitrine::cores::thomson
