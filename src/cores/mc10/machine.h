// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/mc10/model.h"
#include "devices/cpu/m6801/m6801.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/video/mc6847/mc6847.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace vitrine::cores::mc10 {

// What a machine is built with: fixed for its life (the sync settings, resolved).
struct Config {
  Model model = Model::Mc10;
  std::vector<std::uint8_t> rom;  // 8K BASIC at &E000-&FFFF
  int ram_kb = 4;                 // 4K internal, or 20K with the 16K RAM pack
  bool accelerate_loaders = true; // the ROM's tape routines run outside the CPU (docs/mc10.md)
};

class Machine;

// The 6803's bus: every call is one data access (no wait states); the machine advances by the cycles step()
// returns.
struct CpuLink {
  Machine* m = nullptr;
  std::uint8_t read(std::uint16_t a);
  void write(std::uint16_t a, std::uint8_t v);
  std::uint8_t port_in(int port);
  void port_out(int port, std::uint8_t value, std::uint8_t ddr);
  void instruction_start(std::uint16_t pc);
  void interrupt_taken(std::uint16_t vector);
  void io_write(std::uint16_t reg, std::uint8_t value);
};
using Cpu = devices::M6801<CpuLink>;

struct VdgLink {
  Machine* m = nullptr;
  void vdg_hs(bool level);
  void vdg_fs(bool level);
  void vdg_fetch(int nbytes, std::uint16_t* dest);
  void vdg_render_line(unsigned burst, const std::uint8_t* colours);
};
using Vdg = devices::Mc6847<VdgLink>;

class Machine final : public devices::TapeHost {
public:
  // The master clock: four times the 3.579545 MHz crystal (14.31818 MHz ticks), of which the 6803 takes 16 a
  // cycle (0.894886 MHz). The VDG takes 912 a line and 262 lines (238,944 ticks: 59.92 Hz); the Alice inserts
  // 50 blank lines for its 50 Hz (312 lines: 284,544 ticks: 50.32 Hz).
  static constexpr std::int64_t kTickHz = 14'318'180;
  static constexpr int kCpuTicks = 16;
  static constexpr int kLineTicks = devices::vdg::kLineDuration;      // 912
  static constexpr int kFrameLinesNtsc = 262;
  static constexpr int kFrameLinesPal = 312;
  static constexpr int kFrameTicksNtsc = kLineTicks * kFrameLinesNtsc;  // 238944
  static constexpr int kFrameTicksPal = kLineTicks * kFrameLinesPal;    // 284544
  // The picture kept: the visible part of the TV's 4:3 picture with the VDG's black border round the active area.
  static constexpr int kPictureWidth = 720;
  static constexpr int kPictureHeightNtsc = 240;
  static constexpr int kPictureHeightPal = 280;
  static constexpr int kPictureLeft = devices::vdg::kLeftBorderStart + 8;
  static constexpr int kPictureTopNtsc = 14;
  static constexpr int kPictureTopPal = 25;
  static constexpr int kCpuHz = 894'886;  // (the crystal / 4; the video chip's clock of 3.579545 MHz / 4)

  explicit Machine(Config config);
  ~Machine() override = default;
  Machine(const Machine&) = delete;
  Machine& operator=(const Machine&) = delete;

  [[nodiscard]] const Config& config() const { return config_; }
  [[nodiscard]] Model model() const { return config_.model; }
  [[nodiscard]] bool alice() const { return config_.model == Model::Alice; }
  [[nodiscard]] std::uint8_t latch() const { return latch_; }
  [[nodiscard]] int tick_hz() const { return static_cast<int>(kTickHz); }
  [[nodiscard]] int frame_ticks() const { return alice() ? kFrameTicksPal : kFrameTicksNtsc; }
  [[nodiscard]] int picture_height() const { return alice() ? kPictureHeightPal : kPictureHeightNtsc; }

  // ---- running ----
  void execute_frame(bool render);
  [[nodiscard]] std::int64_t ticks() const { return now_; }
  [[nodiscard]] int last_frame_ticks() const { return last_frame_ticks_; }
  std::span<const std::int16_t> end_audio_frame();
  void power_on();
  void reset_button();

  // ---- input, set before each frame ----
  void clear_keys();
  void set_key(int row, int column, bool down);
  bool input_read = false;  // the keyboard was read this frame (else a lag frame)

  // ---- media ----
  devices::TapeDeck deck;
  [[nodiscard]] bool tape_motor() const { return deck.playing(); }

  // ---- settings (cosmetic) ----
  void set_volume(int v);

  // ---- the picture ----
  [[nodiscard]] const std::vector<std::uint32_t>& picture() const { return picture_; }

  void sync_state(emu::StateArchive& ar);

  // ---- the bus (public for the links and tools) ----
  std::uint8_t read(std::uint16_t a);
  void write(std::uint16_t a, std::uint8_t v);
  std::uint8_t port_in(int port);
  void port_out(int port, std::uint8_t value, std::uint8_t ddr);
  [[nodiscard]] std::uint8_t peek(std::uint16_t a) const;
  void poke_ram(std::uint16_t a, std::uint8_t v);

private:
  Config config_;

public:
  CpuLink cpu_link;
  Cpu cpu;
  VdgLink vdg_link;
  Vdg vdg;
  devices::StereoSynth synth;
  std::vector<std::uint8_t> ram;
  std::uint64_t frame_count = 0;

  // tools (not state)
  std::function<void(std::uint16_t, bool)> step_hook;
  std::function<void(std::uint16_t, std::uint8_t)> io_write_hook;
  std::function<void(std::uint64_t, bool)> mem_access_hook;

  // ---- callbacks ----
  void on_vdg_hs(bool level);
  void on_vdg_fs(bool level);
  void on_vdg_fetch(int nbytes, std::uint16_t* dest);
  void on_vdg_render_line(const std::uint8_t* colours);
  void on_instruction(std::uint16_t pc);
  void on_interrupt() { interrupt_pending_ = true; }

private:
  void advance(int ticks);
  void reschedule();
  void run_events_at(std::int64_t at);
  void line_chores();
  void pal_hs_fall(std::int64_t at);
  void reset_chips();
  void fill_power_on_ram();
  void latch_write(std::uint8_t v);
  void update_vdg_mode();
  void update_sound();
  void accelerate_tape(std::uint16_t pc);
  void tape_advance(std::int64_t ticks);
  std::uint8_t read_keyboard();
  std::uint8_t port2_read();
  void port2_write(std::uint8_t value);
  [[nodiscard]] std::int64_t total_cycles() const override { return now_; }

  std::int64_t now_ = 0;
  std::int64_t next_event_ = 0;
  std::int64_t frame_start_ = 0;
  int last_frame_ticks_ = kFrameTicksNtsc;
  bool field_done_ = false;
  bool render_ = true;

  // the keyboard's PB columns (bit r low: the key at that PA line is down)
  std::array<std::uint8_t, 8> columns_{};
  std::uint8_t keyboard_strobe_ = 0;
  std::uint8_t latch_ = 0;
  bool cassette_out_ = false;

  // the picture
  std::vector<std::uint32_t> picture_;
  std::array<std::uint32_t, 16> palette_{};
  int out_line_ = 0;
  std::uint32_t fetch_col_ = 0;

  // the Alice's PAL line insertion (like the Dragon's and VTech's)
  int pal_scanline_ = 0, pal_count_ = 0;
  std::int64_t pal_rise_at_ = Vdg::kNever, pal_fall_at_ = Vdg::kNever;

  // sound
  int sound_level_ = 0;
  int volume_ = 75;

  // loader acceleration
  bool tape_level_ = false;
  bool tape_gone_ = false;

  bool interrupt_pending_ = false;  // for step_hook (not state)
};

} // namespace vitrine::cores::mc10
