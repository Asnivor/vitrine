// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/cbm2/keyboard.h"
#include "cores/cbm2/media.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/io/cia6526/cia6526.h"
#include "devices/io/mos6525/tpi6525.h"
#include "devices/io/mos6551/mos6551.h"
#include "devices/sound/sid/sid.h"
#include "devices/video/crtc6845/crtc6845.h"
#include "devices/video/vic2/vic2.h"
#include "common/rational.h"
#include "emu/services.h"
#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::cbm2 {

// The Commodore CBM-II machines (B128/B256, CBM 610/620, the high-profile B128-80HP/CBM 710/720 and the
// P500). Each model fixes the video standard, the CRTC timing (LP 80-column or high-profile 80-column),
// the VIC-II on the P500, the RAM size and the ROM set.
struct Model {
  const char* id;
  const char* label;
  bool p500 = false;   // the P500's 40-column VIC-II board
  bool hp = false;     // the 80-column high-profile board (14 scanlines a character row, 50 Hz CRTC)
  bool ntsc = false;   // NTSC video standard (the strap TPI2 PC bit 6 reads on the low-profile boards)
  bool pal_vic = false;  // P500 PAL
  int ram_kb = 128;
};

inline constexpr std::array<Model, 9> kModels{{
    {"B128", "B128", false, false, true, false, 128},
    {"B256", "B256", false, false, true, false, 256},
    {"CBM610", "CBM 610", false, false, false, false, 128},
    {"CBM620", "CBM 620", false, false, false, false, 256},
    {"B128HP", "B128-80HP", false, true, true, false, 128},
    {"CBM710", "CBM 710", false, true, false, false, 128},
    {"CBM720", "CBM 720", false, true, false, false, 256},
    {"P500", "P500 (NTSC)", true, false, true, false, 128},
    {"P500P", "P500 (PAL)", true, false, false, true, 128},
}};

[[nodiscard]] const Model& find_model(std::string_view id);

// The ROM images the core loaded from the firmware manager.
struct Roms {
  std::vector<std::uint8_t> basic_lo; // 8K at $8000 (or the P500's $F8000)
  std::vector<std::uint8_t> basic_hi; // 8K at $A000 (or $FA000)
  std::vector<std::uint8_t> kernal;   // 8K at $E000 (or $FE000)
  std::vector<std::uint8_t> charom;   // 4K character generator
};

// The input latched for one frame. `key_columns[row]` has a bit set for each pressed column (0-5) of
// that matrix row; `joystick[n]` has bit 0 up, 1 down, 2 left, 3 right, 4 fire.
struct MachineInput {
  std::array<std::uint8_t, kRows> key_columns{};
  bool shift_lock = false;
  std::array<std::uint8_t, 2> joystick{};
};

struct CpuLink {
  class Machine* machine;
  std::uint8_t read20(std::uint32_t address);
  void write20(std::uint32_t address, std::uint8_t value);
};

// The CBM-II's board: a MOS 6509 at 2 MHz (the B series) or 1 MHz (the P500) with main RAM in banks, the
// 6525 TPIs, a 6526 CIA, a 6581 SID, a 6551 ACIA, the 6845 CRTC (the 80-column machines) or the VIC-II
// (the P500), and the IEEE-488 transceivers. Written from MAME's cbm2.cpp (BSD-3-Clause) and the ROMs'
// own initialisation code; see docs/cbm2.md.
class Machine {
public:
  using Crtc = devices::Crtc6845<Machine>;

  Machine(const Model& model, Roms roms, IeeeDrive* ieee);
  ~Machine();

  Machine(const Machine&) = delete;
  Machine& operator=(const Machine&) = delete;

  void power_on();
  void reset();
  void set_input(const MachineInput& input);
  void set_printer(bool enabled);
  [[nodiscard]] std::span<const std::uint8_t> printed() const { return printed_; }

  // One frame of `frame_cycles()` (B series) or one VIC-II frame (P500).
  emu::FrameResult run_frame(emu::RunFlags flags);

  [[nodiscard]] const Model& model() const { return model_; }
  [[nodiscard]] std::uint32_t cpu_hz() const { return cpu_hz_; }
  [[nodiscard]] std::uint64_t frame_cycles() const { return frame_cycles_; }
  [[nodiscard]] Rational refresh_rate() const;

  // ---- video ----
  [[nodiscard]] const std::uint32_t* picture() const { return picture_.data(); }
  [[nodiscard]] int picture_width() const { return picture_w_; }
  [[nodiscard]] int picture_height() const { return picture_h_; }
  [[nodiscard]] int virtual_width() const { return virtual_w_; }
  [[nodiscard]] int virtual_height() const { return virtual_h_; }
  [[nodiscard]] int rows_per_line() const { return 1; }

  // ---- audio ----
  [[nodiscard]] std::span<const std::int16_t> audio() const { return audio_; }

  // ---- CPU and bus (for the core's debug services and its Link) ----
  [[nodiscard]] devices::M6502<CpuLink>& cpu() { return cpu_; }
  [[nodiscard]] const devices::M6502<CpuLink>& cpu() const { return cpu_; }
  std::uint8_t read20(std::uint32_t address);
  void write20(std::uint32_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t peek_cpu(std::uint16_t address) const;
  void poke_cpu(std::uint16_t address, std::uint8_t value);

  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::span<const std::uint8_t> ram() const { return ram_; }
  [[nodiscard]] std::span<std::uint8_t> video_ram() { return video_ram_; }
  [[nodiscard]] std::span<std::uint8_t> color_ram() { return color_ram_; }
  [[nodiscard]] const std::vector<std::uint8_t>& basic_rom() const { return basic_rom_; }
  [[nodiscard]] const std::vector<std::uint8_t>& char_rom() const { return char_rom_; }

  void set_ink_color(std::uint32_t color) { ink_ = color; }
  [[nodiscard]] bool polled() const { return polled_; }
  [[nodiscard]] std::uint64_t cycles() const { return cycles_; }
  [[nodiscard]] IeeeDrive* ieee() { return ieee_; }
  void mount_disk(Disk* disk);
  void rebind_disk(Disk* disk);
  void sync_ieee(emu::StateArchive& ar);
  [[nodiscard]] bool ieee_active() const { return ieee_ != nullptr && ieee_->active(); }

  // ---- hooks (debugging; not part of the state) ----
  using TraceSink = std::function<void(const emu::TraceLine&)>;
  using ExecHook = std::function<void(std::uint64_t)>;
  using StepHook = std::function<void(const emu::ExecHooks::Step&)>;
  using PortHook = std::function<void(std::uint64_t, std::uint8_t)>;
  using RamHook = std::function<void(std::uint64_t, bool)>;
  void set_trace_sink(TraceSink sink) { trace_sink_ = std::move(sink); }
  void set_exec_hook(ExecHook hook) { exec_hook_ = std::move(hook); }
  void set_step_hook(StepHook hook) { step_hook_ = std::move(hook); }
  void set_port_write_hook(PortHook hook) { port_hook_ = std::move(hook); }
  void set_ram_access_hook(RamHook hook) { ram_hook_ = std::move(hook); }
  [[nodiscard]] std::string disassemble_text(std::uint16_t address) const;

  void sync_state(emu::StateArchive& ar);

  // CRTC listener (the template calls these; the board has no split screen).
  void crtc_hsync_on() {}
  void crtc_hsync_off() {}
  void crtc_vsync_on() {}
  void crtc_vsync_off() {}
  void crtc_hsync_final_character() {}
  [[nodiscard]] bool crtc_has_split() const { return false; }
  [[nodiscard]] int crtc_split_address(int, int) const { return -1; }

private:
  static constexpr std::uint32_t kBlack = 0xFF000000;
  static constexpr std::uint32_t kGreen = 0xFF64EF80;

  void setup_devices();
  void set_callbacks();
  void reset_board_state();
  void update_ieee();
  void tod_tick();
  void clock_sid(std::uint64_t to);
  void draw_crtc_cell();
  void render_vic();
  void trace_instruction(std::uint16_t pc);

  // ---- memory decoding ----
  [[nodiscard]] std::uint8_t system_peek(std::uint16_t offset) const;
  [[nodiscard]] std::uint8_t system_read(std::uint16_t offset);
  void system_write(std::uint16_t offset, std::uint8_t value);
  [[nodiscard]] std::uint8_t p500_peek(std::uint32_t address) const;
  [[nodiscard]] std::uint8_t p500_read(std::uint32_t address);
  void p500_write(std::uint32_t address, std::uint8_t value);
  [[nodiscard]] bool p500_ram_mapped(std::uint32_t address) const;
  [[nodiscard]] std::uint8_t vic_video_read(std::uint16_t address, bool phi2);
  static std::uint8_t vic_read_thunk(void* context, std::uint16_t address, bool phi2);
  void step_cycle(bool render, bool& frame_done);

  // ---- device wiring ----
  [[nodiscard]] std::uint8_t tpi1_pa_r() const;
  [[nodiscard]] std::uint8_t tpi1_pb_r() const;
  void tpi1_pb_w(std::uint8_t data);
  [[nodiscard]] std::uint8_t tpi2_pc_r() const;
  void tpi2_pc_w(std::uint8_t data);
  [[nodiscard]] std::uint8_t read_keyboard() const;
  void tpi1_ca_w(bool level);
  void tpi1_cb_w(bool level);
  void update_memory_view();
  void latch_input(const MachineInput& input);

  Model model_;
  IeeeDrive* ieee_ = nullptr;

  std::uint32_t cpu_hz_ = 2'000'000;
  int tod_hz_ = 60;
  std::uint64_t frame_cycles_ = 0;  // B series: the CRTC frame; P500: the VIC's
  std::uint64_t max_frame_cycles_ = 0;
  bool p500_ = false;

  // memory
  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, 0x800> buffer_ram_{};
  std::array<std::uint8_t, 0x800> extbuf_ram_{};
  std::vector<std::uint8_t> basic_rom_;   // 16K
  std::array<std::uint8_t, 0x2000> kernal_rom_{};
  std::vector<std::uint8_t> char_rom_;    // 4K
  std::array<std::uint8_t, 0x800> video_ram_{};
  std::array<std::uint8_t, 0x400> color_ram_{};

  // CPU and chips
  CpuLink link_;
  devices::M6502<CpuLink> cpu_;
  devices::Tpi6525 tpi1_, tpi2_;
  devices::Cia6526 cia_;
  devices::Mos6551 acia_;
  std::unique_ptr<devices::Sid> sid_;
  std::unique_ptr<Crtc> crtc_;
  std::unique_ptr<devices::Vic2> vic_;
  std::array<std::uint32_t, 16> palette_{};
  int vic_window_x_ = 0, vic_window_w_ = 0, vic_visible_h_ = 0;

  // board state
  bool dramon_ = true;
  bool busen1_ = true;
  bool busy2_ = true;
  bool graphics_ = true;  // TPI1 CA: 1 selects the upper 2K character set
  // P500
  bool statvid_ = true;
  bool vicdotsel_ = true;
  int vicbnksel_ = 3;
  std::uint8_t cpu_data_ = 0;

  // keyboard/joystick input latched for the frame
  std::array<std::uint8_t, kRows> key_columns_{};
  bool shift_lock_ = false;
  std::array<std::uint8_t, 2> joystick_{};
  std::uint8_t tpi2_pa_ = 0xFF, tpi2_pb_ = 0xFF;
  bool polled_ = false;
  bool printer_enabled_ = true;

  // IEEE-488
  bool bus_ren_ = true, bus_atn_ = true, bus_dav_ = true, bus_eoi_ = true;
  bool bus_ndac_ = true, bus_nrfd_ = true;
  std::uint8_t bus_data_ = 0xFF;

  // timers and counters
  std::uint64_t cycles_ = 0;
  std::uint64_t tod_acc_ = 0;
  bool todclk_ = false;
  std::uint64_t refreshed_ = 0; // the cycle after the last one that the memory's refresh took
  std::uint64_t sid_cycles_ = 0;
  std::vector<std::int16_t> sid_audio_;
  std::vector<std::int16_t> audio_;
  std::vector<std::uint8_t> printed_;
  int sid_samples_ = 0;
  bool interrupt_entry_ = false;

  // video output
  std::vector<std::uint32_t> picture_;
  int picture_w_ = 0, picture_h_ = 0, virtual_w_ = 0, virtual_h_ = 0;
  int row_ma_ = 0;
  std::uint32_t ink_ = 0xFF64EF80;

  // hooks
  TraceSink trace_sink_;
  ExecHook exec_hook_;
  StepHook step_hook_;
  PortHook port_hook_;
  RamHook ram_hook_;
};

} // namespace vitrine::cores::cbm2
