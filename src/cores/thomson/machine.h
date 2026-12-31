// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/thomson/cassette.h"
#include "cores/thomson/disk.h"
#include "cores/thomson/key_link.h"
#include "devices/cpu/m6809/m6809.h"
#include "devices/io/mc6821/pia6821.h"
#include "devices/io/mc6846/mc6846.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/video/crt_monitor/crt_monitor.h"
#include "emu/core.h"

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace vitrine::cores::thomson {

enum class Model { To7, To770, Mo5, Mo5e, To8, To8d, To9, To9p, Mo6, Mo5nr, Pc128 };

// One E cycle per bus access. The 6809E takes E directly, the 6809 divides its 4 MHz input by four.
// Each access clocks one group of eight pixels and samples the PIA and timer interrupt lines.
// Wiring follows MAME thomson.cpp and thomson_m.cpp, raster timing follows to_video.cpp.
class Machine {
public:
  explicit Machine(Model model, bool extension);
  static constexpr int kFrameCycles = 20000;
  bool mo() const { return model_ == Model::Mo5 || model_ == Model::Mo5e || model_ >= Model::Mo6; }
  bool enhanced() const { return model_ >= Model::To8; }
  bool paged() const { return enhanced() && model_ != Model::To9; }
  static constexpr int kSoftware = 0x10000, kMonitor = 0x30000;
  std::span<std::uint8_t> installed_ram();
  void reset(bool power);
  bool serial() const { return model_ == Model::To9 || model_ == Model::To9p; }
  KeyLink link_;
  bool game_mouse_ = false;
  int motion_x_ = 0, motion_y_ = 0;
  DiskController disk_;
  using Tape = std::vector<devices::TapeBlock>;
  std::shared_ptr<const Tape> tape_;
  std::size_t block_ = 0;
  bool playing_ = true;
  bool motor() const { return !system_.ca2() && playing_ && tape_ && block_ < tape_->size(); }
  void seek(std::size_t block);
  void start_recording();
  void stop_recording();
  bool tape_recording() const { return tape_recording_; }
  const devices::TapeBlock& recorded_tape() const { return tape_record_; }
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
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, 10> keys_{};
  std::uint8_t directions_ = 0xff, buttons_ = 0xcc;
  int pen_x_ = 0, pen_y_ = 0;
  bool pen_button_ = false, input_read_ = false;
  std::span<const std::int16_t> audio_;
  std::function<void(std::uint16_t, bool)> step_hook_, mem_access_hook_;
  std::function<void(std::uint16_t, std::uint8_t)> io_write_hook_;

private:
  void clock_mouse();
  void clock_tape();
  int tape_pin() const;
  std::size_t pulse_ = 0;
  std::int64_t tape_time_ = 0, remaining_ = 0;
  bool tape_level_ = false;
  static constexpr std::size_t kMaxTapePeriods = 1'000'000;
  devices::TapeBlock tape_record_;
  std::int64_t tape_record_elapsed_ = 0;
  bool tape_recording_ = false, tape_record_level_ = false;
  void tick();
  void video(int cycle);
  int ram_offset(int address) const;
  std::uint8_t bus_read(int address, bool side_effects);
  std::uint8_t gate_read(int reg) const;
  void update_bank();
  int software_bank() const;
  int cart_page() const;
  void palette_update(int index);
  void enhanced_video(int line, int group, int index);
  // A few dots of a line from `dot` on into the monitor; the line's sync goes from one dot up to another.
  void show_group(std::span<const std::uint32_t> pixels, int dot, int sync, int sync_end, bool vsync);
  // The palette entries of a group's sixteen dots.
  std::array<std::uint8_t, 16> group_colours(int forme, int colour) const;
  std::array<std::uint8_t, 32> palette_bytes_{};
  std::array<std::uint32_t, 16> palette_{};
  std::uint8_t palette_address_ = 0, mode_ = 0, sys1_ = 0, sys2_ = 0, page_ = 0, cart_control_ = 0;
  int software_ = 0;
  bool pen_irq_ = false;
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
