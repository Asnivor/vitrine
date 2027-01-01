// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/parallel_printer.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/video/crt_monitor/crt_monitor.h"
#include "devices/video/ef9345/ef9345.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace vitrine::cores::vg5000 {

enum class Model : std::uint8_t { Basic11, Basic10 };

struct Config {
  Model model = Model::Basic11;
  std::vector<std::uint8_t> rom;      // 16K: the BASIC and monitor ROM at &0000
  std::vector<std::uint8_t> charset;  // 8K: the EF9345 character generator
  int expansion_kb = 0;               // 0, 16 or 32: RAM at &8000
  bool accelerate_loaders = true;
  int volume = 75;
  int tape_volume = 0;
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
  void IRQACKCallback();
};
using Cpu = devices::Z80<CpuLink>;

// The Philips VG-5000: a Z80 at 4 MHz with one wait state on every M1 cycle (MAME's vg5k: its refresh callback
// consumes one T-state), 16K of BASIC and monitor ROM, the 16K system RAM at &4000, RAM expansion at &8000, the
// EF9345 video controller with its 16K video RAM on ports &8F and &CF, the keyboard on ports &80-&87, the
// joysticks on &07 and &08, the printer on &10 and &11 and the cassette and 1-bit sound on &AF.
class Machine final : public devices::TapeHost {
public:
  cores::ParallelPrinter printer; // what is sent to it goes to the host
  friend struct CpuLink;

  static constexpr int kCpuHz = 4'000'000;
  static constexpr int kFrameCycles = kCpuHz / 50;  // 80,000 T-states: an exact 50 Hz frame
  static constexpr int kScanlines = 300;
  static constexpr int kVisibleLines = 270;
  static constexpr int kIrqPeriodCycles = 80'000;  // MAME's 20 ms periodic interrupt
  static constexpr int kIrqHoldCycles = 400;       // 100 us

  explicit Machine(Config config);
  ~Machine() override = default;
  Machine(const Machine&) = delete;
  Machine& operator=(const Machine&) = delete;

  // ---- running ----
  void execute_frame(bool render);
  [[nodiscard]] std::int64_t now() const { return frame_base_ + cpu.TotalExecutedCycles; }
  [[nodiscard]] int last_frame_cycles() const { return last_frame_cycles_; }
  std::span<const std::int16_t> end_audio_frame();
  void power_on();
  void reset_machine();
  void set_reset_held(bool held) { reset_held_ = held; }
  void pulse_nmi();

  // ---- input ----
  void clear_keys();
  void set_key(int port, int bit, bool down);
  void set_joystick(int player, bool up, bool down, bool left, bool right, bool fire);
  bool input_read = false;  // the keyboard was scanned this frame
  [[nodiscard]] const std::vector<std::uint8_t>& ram() const { return ram_; }
  [[nodiscard]] std::vector<std::uint8_t>& ram() { return ram_; }
  [[nodiscard]] std::span<std::uint8_t> expansion() { return exp_ram_; }
  [[nodiscard]] std::span<const std::uint8_t> expansion() const { return exp_ram_; }
  [[nodiscard]] const std::vector<std::uint8_t>& rom() const { return config_.rom; }
  [[nodiscard]] const std::vector<std::uint8_t>& charset() const { return config_.charset; }

  // ---- media ----
  [[nodiscard]] devices::TapeDeck& deck() { return deck_; }
  [[nodiscard]] const devices::TapeDeck& deck() const { return deck_; }
  [[nodiscard]] bool tape_motor() const { return motor_; }

  // ---- settings (cosmetic) ----
  void set_volume(int volume);
  void set_tape_volume(int volume);

  // ---- the picture ----
  [[nodiscard]] const std::uint32_t* picture() const { return picture_.data(); }
  [[nodiscard]] int picture_width() const { return picture_width_; }
  [[nodiscard]] int picture_height() const { return picture_height_; }
  [[nodiscard]] int virtual_height() const { return monitor_.virtual_height(); }
  [[nodiscard]] devices::Ef9345& ef9345() { return ef9345_; }
  [[nodiscard]] const devices::Ef9345& ef9345() const { return ef9345_; }

  // ---- the bus (for the debugger's memory domains) ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t a) const;
  void poke_ram(std::uint16_t a, std::uint8_t v);

  void sync_state(emu::StateArchive& ar);

  // tools (not state): the port write hook and the RAM data-access hook
  std::function<void(std::uint16_t, bool)> mem_access_hook;
  std::function<void(std::uint16_t, std::uint8_t)> io_write_hook;

  // the chips
  CpuLink cpu_link;
  Cpu cpu;
  devices::StereoSynth synth;

private:
  [[nodiscard]] std::int64_t total_cycles() const override { return now(); }
  void run_events();
  void render_picture();

  [[nodiscard]] std::uint8_t read(std::uint16_t a) const;
  void write(std::uint16_t a, std::uint8_t v);
  [[nodiscard]] std::uint8_t in(std::uint16_t port);
  void out(std::uint16_t port, std::uint8_t v);
  [[nodiscard]] std::int64_t row_time(int row) const;
  void fill_power_on_ram();
  void reset_timers();
  void on_m1_fetch(std::uint16_t address);
  void feed_beeper(bool level) override;
  [[nodiscard]] std::uint8_t cassette_read();
  void update_sound_line(bool level);

  Config config_;
  devices::Ef9345 ef9345_;
  devices::OneBitBeeper beeper_{"VG5000"};
  devices::OneBitBeeper tape_beeper_{"VG5000 tape"};
  devices::TapeDeck deck_;
  devices::CrtMonitor monitor_;

  std::vector<std::uint8_t> ram_;      // 16K at &4000
  std::vector<std::uint8_t> exp_ram_;  // 0, 16K or 32K at &8000

  // time
  std::int64_t frame_base_ = 0;  // absolute CPU cycle at the current frame's start
  int last_frame_cycles_ = kFrameCycles;
  std::uint64_t frame_count_ = 0;
  bool render_ = true;
  bool reset_held_ = false;
  int next_row_ = 0;  // EF9345 scanline update 0..30 in the current frame

  // the interrupt timer (MAME's 20 ms periodic, held 100 us)
  std::int64_t irq_next_assert_ = kIrqPeriodCycles;
  std::int64_t irq_clear_at_ = 0;
  bool irq_active_ = false;

  // the input ports
  std::array<std::uint8_t, 8> key_rows_{};  // active-high pressed bits, bits set = pressed
  std::array<std::uint8_t, 2> joysticks_{{0xFF, 0xFF}};

  // the peripheral latches
  std::uint8_t ef9345_offset_ = 0;
  std::uint8_t printer_latch_ = 0;
  std::uint8_t printer_signal_ = 0;
  bool motor_ = false;
  bool accelerate_ = true;
  std::uint16_t exec_pc_ = 0;  // the instruction under way (the ROM tape polling loops' IN)

  // the picture handed out (the monitor's, with one row per scanline)
  std::vector<std::uint32_t> picture_;
  int picture_width_ = 0;
  int picture_height_ = 0;
};

} // namespace vitrine::cores::vg5000
