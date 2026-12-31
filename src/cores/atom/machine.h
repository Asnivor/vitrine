// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Acorn Atom's machine: the 6502 at 1 MHz, the 8255, the MC6847 on its ports, the optional 6522,
// the 8271 of the Acorn disk pack and the cassette signal. The core around it (settings, media,
// services) is in atom.cpp.

#pragma once

#include "cores/shared/parallel_printer.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/io/via6522/via6522.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/floppy/controllers/i8271/i8271.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/video/mc6847/mc6847.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::cores::atom {

// What a machine is built with: fixed for its life (the sync settings, resolved).
struct Config {
  int ram_kb = 12;                  // 2, 5 or 12
  bool fp_rom = true;               // the floating-point ROM at 0xD000
  bool disk_pack = false;           // the Acorn disk pack: an 8271 and its DOS ROM
  bool colour_card = false;         // the Colour Card: the VDG's colours, not a black-and-white TV's greys
  bool accelerate_loaders = true;   // the kernel's tape byte routine run outside the CPU (docs/atom.md)
  std::vector<std::uint8_t> basic_kernel;  // 8K: BASIC at 0xC000 and the kernel at 0xF000
  std::vector<std::uint8_t> fp;
  std::vector<std::uint8_t> dos;
};

class Machine;

// The 6502's bus: one call per cycle; the machine advances its clock in cpu_tick().
struct CpuLink {
  Machine* m = nullptr;
  std::uint8_t read(std::uint16_t a);
  void write(std::uint16_t a, std::uint8_t v);
};
using Cpu = devices::M6502<CpuLink>;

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
  // The master clock is the VDG's own: 912 ticks a line (14.31818 MHz), 262 lines a field. The 6502
  // runs at 1 MHz, i.e. 14 or 15 of these ticks a cycle.
  static constexpr std::int64_t kMasterHz = 14'318'180;
  static constexpr std::int64_t kCpuHz = 1'000'000;
  static constexpr int kLineTicks = devices::vdg::kLineDuration;  // 912
  static constexpr int kFrameLines = devices::vdg::kFrameDuration;  // 262
  static constexpr int kFrameTicks = kLineTicks * kFrameLines;  // 238944: 59.92 Hz
  // The picture kept: every line of the field is drawn; the 240 lines a TV shows are kept, the
  // visible 720 half-pixels of the line.
  static constexpr int kPictureWidth = 720;
  static constexpr int kPictureHeight = 240;
  static constexpr int kPictureLeft = devices::vdg::kLeftBorderStart + 8;
  static constexpr int kPictureTop = 14;

  explicit Machine(Config config);
  ~Machine() override = default;
  Machine(const Machine&) = delete;
  Machine& operator=(const Machine&) = delete;

  [[nodiscard]] const Config& config() const { return config_; }
  [[nodiscard]] int ram_kb() const { return config_.ram_kb; }
  [[nodiscard]] bool has_disk() const { return config_.disk_pack; }
  [[nodiscard]] bool has_fp() const { return config_.fp_rom; }

  // ---- running ----
  void execute_frame(bool render);
  [[nodiscard]] std::int64_t ticks() const { return now_; }
  [[nodiscard]] int last_frame_ticks() const { return last_frame_ticks_; }
  [[nodiscard]] std::uint64_t accelerated_bytes() const { return accel_bytes_; }
  [[nodiscard]] std::uint64_t cpu_cycles() const { return cpu_cycles_; }
  std::span<const std::int16_t> end_audio_frame();
  void power_on();
  void reset_button();
  // BREAK: the 6502's reset line; the rest of the machine keeps going.
  void set_break(bool down);

  // ---- input, set before each frame ----
  void clear_keys();
  void set_key(int code, bool down);  // keyboard.h's codes
  bool input_read = false;            // the keyboard was scanned this frame (else a lag frame)

  // ---- media ----
  devices::TapeDeck deck;
  [[nodiscard]] bool tape_motor() const { return deck.playing(); }
  void insert_disk(int drive, std::shared_ptr<devices::FluxDisk> disk);
  [[nodiscard]] const devices::FloppyDrive& drive(int d) const { return drives_[static_cast<std::size_t>(d & 1)]; }
  [[nodiscard]] bool fdc_active() const { return config_.disk_pack && i8271.busy(); }

  // The .atm quickload format: name[16], start, run, size, data. Returns false if the header is bad.
  bool quick_load(std::span<const std::uint8_t> image);

  // ---- settings (cosmetic) ----
  void set_volume(int v);
  void set_colour_card(bool on);

  // ---- the picture ----
  [[nodiscard]] const std::vector<std::uint32_t>& picture() const { return picture_; }

  void sync_state(emu::StateArchive& ar);

  // ---- the bus (public for the links and tools) ----
  std::uint8_t read(std::uint16_t a);
  void write(std::uint16_t a, std::uint8_t v);
  [[nodiscard]] std::uint8_t peek(std::uint16_t a) const;
  void poke_ram(std::uint16_t a, std::uint8_t v);
  [[nodiscard]] std::uint8_t* ram_at(std::uint16_t a);
  [[nodiscard]] const std::uint8_t* ram_at(std::uint16_t a) const;

  // the chips
  CpuLink cpu_link;
  Cpu cpu;
  devices::Ppi8255<Machine> ppi;
  devices::Via6522 via;
  ParallelPrinter printer;
  VdgLink vdg_link;
  Vdg vdg;
  devices::I8271 i8271;
  devices::StereoSynth synth;
  std::uint64_t frame_count = 0;

  // tools (not state): each instruction's address as it begins, and whether it is an interrupt handler's
  // first; each write to the I/O area; the CPU's data reads and writes
  std::function<void(std::uint16_t, bool)> step_hook;
  std::function<void(std::uint16_t, std::uint8_t)> io_write_hook;
  std::function<void(std::uint64_t, bool)> mem_access_hook;

  // ---- the PPI's wiring (Ppi8255's Listener) ----
  void ppi_port_a_output(int value);
  [[nodiscard]] int ppi_port_a_input() const { return 0xFF; }
  int ppi_port_b_input();
  void ppi_port_c_output(int latch, bool lower_out, bool upper_out);
  int ppi_port_c_pins();

  // ---- the VDG's callbacks (VdgLink) ----
  void on_vdg_hs(bool level);
  void on_vdg_fs(bool level);
  void on_vdg_fetch(int nbytes, std::uint16_t* dest);
  void on_vdg_render_line(const std::uint8_t* colours);

private:
  // ---- time ----
  [[nodiscard]] std::int64_t master_at_cpu_cycle(std::uint64_t n) const {
    return static_cast<std::int64_t>((n * static_cast<std::uint64_t>(kMasterHz)) / static_cast<std::uint64_t>(kCpuHz));
  }
  void cpu_tick();
  void advance_to(std::int64_t target);
  void update_vdg_mode();
  void update_sound();
  bool accelerate_tape();
  void cassette_output();
  void fill_power_on_ram();
  void reset_chips();
  [[nodiscard]] int text_bytes() const;
  [[nodiscard]] int video_bytes() const;
  // ---- TapeHost ----
  [[nodiscard]] std::int64_t total_cycles() const override { return static_cast<std::int64_t>(cpu_cycles_); }

  Config config_;
  int text_kb_ = 5;
  int video_kb_ = 6;
  std::vector<std::uint8_t> lower_ram_;  // 0x0000-0x03FF
  std::vector<std::uint8_t> dos_ram_;    // 0x2000-0x27FF (the disk pack's)
  std::vector<std::uint8_t> text_ram_;   // 0x2800...
  std::vector<std::uint8_t> video_ram_;  // 0x8000...
  std::vector<std::uint8_t> basic_, kernel_;

  // time (master ticks) and the 2400 Hz reference clock
  std::int64_t now_ = 0;
  std::int64_t frame_start_ = 0;
  std::uint64_t cpu_cycles_ = 0;
  std::uint64_t accel_bytes_ = 0;  // bytes the accelerated loader has read (a counter for tests; not state)
  std::uint64_t frame_cpu_start_ = 0;
  int last_frame_ticks_ = kFrameTicks;
  bool field_done_ = false;
  bool render_ = true;
  std::int64_t hz_next_ = 0;
  bool hz2400_ = false;
  // The 2400 Hz reference toggles every half cycle: 14.318 MHz / 2403.846 Hz / 2 (MAME atom.cpp, cass_clock, a
  // clock device whose output is a square wave at 4 MHz / 16 / 13 / 8).
  static constexpr std::int64_t kHzPeriod = 2978;

  // the PPI's outputs and inputs
  std::uint8_t key_latch_ = 0;
  std::uint8_t port_a_out_ = 0;
  std::uint8_t pc_latch_ = 0;
  bool pc0_ = false, pc1_ = false;
  bool speaker_ = false;
  bool ctrl_ = false, shift_ = false, rept_ = false;
  bool fs_level_ = false;
  std::array<std::uint8_t, 10> key_columns_{};
  unsigned vdg_mode_ = 0xFFFFFFFFu;
  bool css_ = false;
  std::uint8_t printer_data_ = 0;
  bool printer_ca2_ = false;
  int printer_ack_ticks_ = 0;

  // the picture
  std::vector<std::uint32_t> picture_;
  std::array<std::uint32_t, devices::kVdgColours> palette_{};
  std::array<std::uint32_t, devices::kVdgColours> colour_palette_{};
  std::array<std::uint32_t, devices::kVdgColours> mono_palette_{};
  int out_line_ = 0;
  int fetch_line_ = -1;
  int fetch_col_ = 0;

  // sound
  int volume_ = 75;
  int sound_level_ = 0;

  // the disk pack's drives (5.25", 40 track single sided)
  std::array<devices::FloppyDrive, 2> drives_{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525),
                                              devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525)};

  bool interrupt_pending_ = false;  // for step_hook (not state)
  bool break_held_ = false;
};

} // namespace vitrine::cores::atom
