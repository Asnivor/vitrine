// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/vtech/disk.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/video/mc6847/mc6847.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace vitrine::cores::vtech {

// The VTech range: the Laser 110 (monochrome), the Laser 200/VZ-200 and Laser 210, and the Laser 310/VZ-300.
enum class Model : int { Laser110, Laser200, Laser210, VZ200, Laser310 };

// The memory expansion modules in the 44-pin slot (MAME's memexp): none, the machine's 16K module, or the 64K
// module with its 16K banked window.
enum class MemExp : int { None, K16, K64 };

struct Config {
  Model model = Model::Laser200;
  std::vector<std::uint8_t> rom;  // 16K, at &0000
  MemExp memexp = MemExp::None;
  bool joystick = false;          // the JS 20 / X-7315 joystick interface at ports &20-&2F
  bool disk = false;              // the Laser DD 20 disk controller: its ROM at &4000 and ports &10-&13
  std::vector<std::uint8_t> disk_rom;  // 8K, patched as MAME's driver patches it
};

class Machine;

// The Z80's bus: a T-state at a time.
struct CpuLink {
  Machine* m = nullptr;
  std::uint8_t FetchMemory(std::uint16_t a);
  std::uint8_t ReadMemory(std::uint16_t a);
  void WriteMemory(std::uint16_t a, std::uint8_t v);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t v);
  std::uint8_t FetchDB() { return 0xFF; }  // (nothing drives the bus: IM 1)
  void OnExecFetch(std::uint16_t a);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<CpuLink>;

// The VDG's host: the machine.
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
  friend struct CpuLink;
  // The VDG's line is 912 quarters of its 14.318 MHz clock (228 CPU T-states); a field is 262 of them, and the
  // PAL circuit adds 50 blank lines to make the VZ's 312-line, 50 Hz picture (the VZ-300 manual's sync section,
  // which is the Dragon's circuit).
  static constexpr int kLineTicks = 912;
  static constexpr int kFieldLines = 262;
  static constexpr int kFrameLines = 312;
  static constexpr int kFrameTicks = kLineTicks * kFrameLines;  // 284,544
  static constexpr int kCpuCyclesPerFrame = kFrameTicks / 4;    // 71,136
  // The picture kept: the active area with the VDG's border round it, as a PAL TV shows it (the Dragon's frame).
  static constexpr int kPictureWidth = 720;
  static constexpr int kPictureHeight = 280;
  static constexpr int kPictureLeft = devices::vdg::kLeftBorderStart + 8;
  static constexpr int kPictureTop = 25;

  [[nodiscard]] static std::int64_t cpu_hz_of(Model model) {
    return model == Model::Laser310 ? 3'546'894 : 3'579'500;
  }

  explicit Machine(Config config);
  ~Machine() override = default;
  Machine(const Machine&) = delete;
  Machine& operator=(const Machine&) = delete;

  [[nodiscard]] const Config& config() const { return config_; }
  [[nodiscard]] Model model() const { return config_.model; }
  [[nodiscard]] std::int64_t cpu_hz() const { return cpu_hz_of(config_.model); }
  [[nodiscard]] std::int64_t tick_hz() const { return cpu_hz() * 4; }
  [[nodiscard]] bool monochrome() const { return config_.model == Model::Laser110; }

  // ---- running ----
  void execute_frame(bool render);
  [[nodiscard]] std::int64_t cycles() const { return now_; }
  [[nodiscard]] std::int64_t ticks() const { return vdg_time_; }
  [[nodiscard]] int last_frame_cycles() const { return last_frame_cycles_; }
  std::span<const std::int16_t> end_audio_frame();
  void power_on();
  void reset_button();

  // ---- input ----
  void clear_keys();
  void set_key(int row, int column, bool down);
  void set_joystick(int player, bool up, bool down, bool left, bool right, bool fire, bool fire2);
  bool input_read = false;  // the keyboard was scanned this frame

  // ---- media ----
  devices::TapeDeck deck;
  Disk disk;
  [[nodiscard]] bool tape_motor() const { return deck.playing(); }

  // ---- settings (cosmetic) ----
  void set_volume(int volume) { volume_ = volume; }

  // ---- the picture ----
  [[nodiscard]] const std::vector<std::uint32_t>& picture() const { return picture_; }
  [[nodiscard]] const std::vector<std::uint8_t>& picture_colours() const { return picture_colours_; }
  struct Ybr {
    float y = 0, b_y = 0, r_y = 0;
  };
  [[nodiscard]] Ybr ybr(int colour) const;

  [[nodiscard]] std::uint8_t latch_value() const { return latch_; }
  [[nodiscard]] std::uint8_t bank() const { return bank_; }

  // ---- memory, for the debugger's domains ----
  [[nodiscard]] std::span<std::uint8_t> base_ram() { return base_ram_; }
  [[nodiscard]] std::span<std::uint8_t> expansion_ram() { return exp_ram_; }
  [[nodiscard]] std::span<std::uint8_t> video_ram() { return vram_; }

  void sync_state(emu::StateArchive& ar);

  // ---- the bus ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t a) const;
  void poke_ram(std::uint16_t a, std::uint8_t v);

  // the chips
  CpuLink cpu_link;
  Cpu cpu;
  VdgLink vdg_link;
  Vdg vdg;
  devices::StereoSynth synth;
  std::uint64_t frame_count = 0;

  // tools (not state)
  std::function<void(std::uint16_t, bool)> step_hook;
  std::function<void(std::uint16_t, std::uint8_t)> io_write_hook;
  std::function<void(std::uint64_t, bool)> mem_access_hook;

  // ---- the VDG's callbacks ----
  void on_vdg_hs(bool level);
  void on_vdg_fs(bool level);
  void on_vdg_fetch(int nbytes, std::uint16_t* dest);
  void on_vdg_render_line(const std::uint8_t* colours);

private:
  void advance_video(int ticks);
  void pal_hs_fall(std::int64_t at);
  void run_events();
  void update_irq();

  void apply_latch(std::uint8_t value);
  void update_sound();
  void latch_write(std::uint8_t value);
  [[nodiscard]] std::uint8_t keyboard_read(std::uint16_t address);
  [[nodiscard]] std::uint8_t read(std::uint16_t a);
  void write(std::uint16_t a, std::uint8_t v);
  [[nodiscard]] std::uint8_t in(std::uint16_t port);
  void out(std::uint16_t port, std::uint8_t v);
  [[nodiscard]] bool base_ram_contains(std::uint16_t a) const;
  [[nodiscard]] bool exp_ram_contains(std::uint16_t a) const;
  void fill_power_on_ram();
  void reset_chips();
  void build_palette();
  [[nodiscard]] std::int64_t total_cycles() const override { return now_; }

  Config config_;
  std::array<std::uint8_t, 0x800> vram_{};
  std::vector<std::uint8_t> base_ram_;  // at &7800, 2K, 6K or 16K by the model
  std::vector<std::uint8_t> exp_ram_;   // the 16K module or the 64K module
  std::uint8_t bank_ = 1;               // the 64K module's banked window

  // time
  std::int64_t now_ = 0;          // CPU T-states since power-on
  std::int64_t vdg_time_ = 0;     // the VDG's ticks (quarters of 14.318 MHz)
  std::int64_t event_now_ = 0;    // the time of the event being run
  std::int64_t frame_start_ = 0;
  int last_frame_cycles_ = kCpuCyclesPerFrame;
  bool render_ = true;
  bool field_done_ = false;

  // the PAL circuit: lines counted from FS, the VDG stopped to insert 25 lines at two points
  int pal_scanline_ = 0;
  int pal_count_ = 0;
  std::int64_t pal_rise_at_ = devices::Mc6847<VdgLink>::kNever;
  std::int64_t pal_fall_at_ = devices::Mc6847<VdgLink>::kNever;

  // the input latch and the keyboard matrix
  std::uint8_t latch_ = 0;
  std::array<std::uint8_t, 8> rows_{};
  std::array<std::uint8_t, 2> joy_ports_{{0xFF, 0xFF}};
  std::array<std::uint8_t, 2> joy_arms_{{0xFF, 0xFF}};
  bool fs_level_ = true;
  // the VDG fetches 32 bytes a line; this many have gone in the line being drawn
  int fetch_count_ = 0;
  // the picture: lines since FS rose
  int out_line_ = 0;
  std::vector<std::uint32_t> picture_;
  std::vector<std::uint8_t> picture_colours_;
  std::array<std::uint32_t, 16> palette_{};
  int volume_ = 75;
  int sound_level_ = 0;
};

} // namespace vitrine::cores::vtech
