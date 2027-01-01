// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Paul Daniels, Erwin Jansen, Curt Coder
// Derived from: MAME @ db241df3f0 src/mame/philips/p2000t.cpp (the memory map, I/O ports, keyboard reads, video
//               wiring and interrupts), src/devices/machine/mdcr.cpp (the mini cassette) and
//               src/lib/formats/p2000t_cas.cpp (the .cas tape)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.

#pragma once

#include "cores/p2000t/cpm_board.h"
#include "cores/p2000t/disk_board.h"
#include "cores/p2000t/mdcr.h"
#include "cores/p2000t/printer.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/z80ctc/z80ctc.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/video/saa5050/saa5050.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::p2000t {

enum class Model : std::uint8_t { P2000T, P2000M };

struct Config {
  Model model = Model::P2000T;
  std::size_t ram_bytes = 16 * 1024;      // 16K, 32K, 48K, 64K, 80K or 102K
  std::vector<std::uint8_t> monitor_rom;  // 4K at &0000
  std::vector<std::uint8_t> basic_rom;    // 16K cartridge (the default cartridge)
  // The P2000M's 80-column character generator: its two ROMs, of 8 and 4 lines of each of 256 characters, one after the
  // other; or a copy of 2240 bytes, 10 lines of 224 characters.
  std::vector<std::uint8_t> charset_rom;
  bool disks = false; // the extension board with its two drives, and at least 48K
  std::optional<CpmBoard::Kind> cpm_board;
  bool accelerate_loaders = true;
  int volume = 75;
  int tape_volume = 0;
};

class Machine;

struct CpuLink {
  Machine* m = nullptr;
  std::uint8_t FetchMemory(std::uint16_t a);
  std::uint8_t ReadMemory(std::uint16_t a);
  void WriteMemory(std::uint16_t a, std::uint8_t v);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t v);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t a);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};
using Cpu = devices::Z80<CpuLink>;

// The Philips P2000T (teletext SAA5050 display, 40 columns; 80 with the width-80 latch) and P2000M
// (80-column monochrome character display with its attribute RAM). A 2.5 MHz Z80, 4K monitor ROM,
// 16K cartridge slot, 2K of video RAM (plus 2K of attributes on the M), 16K of base RAM plus 16K at
// &A000 and 8K banks at &E000 selected by port &94, a Z80 CTC whose channel 3 counts the 50 Hz
// vertical sync, the MDCR mini cassette, the keyboard matrix and the 1-bit speaker.
class Machine {
public:
  friend struct CpuLink;

  static constexpr int kCpuHz = 2'500'000;
  static constexpr int kFrameCycles = kCpuHz / 50;  // 50,000 T-states: an exact 50 Hz frame
  static constexpr int kTstatesPerTapeUnit = 1;     // (MDCR units are 1/35 MHz)
  static constexpr std::int64_t kUnitsPerCpuCycle = Mdcr::kUnitsPerCpuCycle;

  // The P2000T's picture: a 768 x 576 PAL frame with the 480 x 480 teletext display centred in black.
  static constexpr int kTPictureWidth = 768;
  static constexpr int kTPictureHeight = 576;
  static constexpr int kTActiveX = 144;
  static constexpr int kTActiveY = 48;
  static constexpr int kTActiveWidth = 480;
  static constexpr int kTActiveHeight = 480;
  // The P2000M's picture: MAME's 768 x 312 raster, with the 640 x 288 display at (48, 12).
  static constexpr int kMPictureWidth = 768;
  static constexpr int kMPictureHeight = 312;
  static constexpr int kMActiveX = 48;
  static constexpr int kMActiveY = 12;
  static constexpr int kMActiveWidth = 640;
  static constexpr int kMActiveHeight = 288;
  static constexpr std::size_t kMCharacterRoms = 256 * 12;

  explicit Machine(Config config);
  ~Machine() = default;
  Machine(const Machine&) = delete;
  Machine& operator=(const Machine&) = delete;

  // ---- running ----
  void execute_frame(bool render);
  [[nodiscard]] std::int64_t now() const { return frame_base_ + cpu.TotalExecutedCycles; }
  [[nodiscard]] std::int64_t now_tape_units() const { return now() * kUnitsPerCpuCycle; }
  [[nodiscard]] int last_frame_cycles() const { return last_frame_cycles_; }
  [[nodiscard]] std::span<const std::int16_t> end_audio_frame();
  void power_on();
  void reset_machine();
  void set_reset_held(bool held) { reset_held_ = held; }
  void pulse_nmi();

  // ---- input ----
  void clear_keys();
  void set_key(int row, int bit, bool down);
  bool input_read = false;  // the keyboard was polled this frame
  [[nodiscard]] bool keyboard_interrupt_enabled() const { return keyboard_int_enable_; }

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t a) const;
  void poke_ram(std::uint16_t a, std::uint8_t v);
  [[nodiscard]] std::vector<std::uint8_t>& ram() { return ram_; }
  [[nodiscard]] const std::vector<std::uint8_t>& ram() const { return ram_; }
  [[nodiscard]] std::span<std::uint8_t> vram() { return vram_; }
  [[nodiscard]] std::span<const std::uint8_t> vram() const { return vram_; }
  [[nodiscard]] std::span<std::uint8_t> attr() { return attr_; }
  [[nodiscard]] std::span<const std::uint8_t> attr() const { return attr_; }
  [[nodiscard]] const std::vector<std::uint8_t>& monitor_rom() const { return monitor_rom_; }
  [[nodiscard]] const std::vector<std::uint8_t>& charset_rom() const { return charset_rom_; }
  [[nodiscard]] const std::vector<std::uint8_t>& cartridge() const { return cart_; }
  void set_cartridge(std::vector<std::uint8_t> cart);
  [[nodiscard]] Model model() const { return config_.model; }
  [[nodiscard]] std::size_t ram_bytes() const { return ram_.size(); }

  // ---- media ----
  void load_tape(std::vector<devices::TapeBlock> blocks);
  void eject_tape();
  [[nodiscard]] DiskBoard* disk_board() { return disk_board_ ? &*disk_board_ : nullptr; }
  [[nodiscard]] const DiskBoard* disk_board() const { return disk_board_ ? &*disk_board_ : nullptr; }
  [[nodiscard]] CpmBoard* cpm_board() { return cpm_board_ ? &*cpm_board_ : nullptr; }
  [[nodiscard]] Mdcr& mdcr() { return mdcr_; }
  [[nodiscard]] const Mdcr& mdcr() const { return mdcr_; }

  // ---- settings (cosmetic) ----
  void set_volume(int volume);
  void set_tape_volume(int volume);

  // ---- the picture ----
  [[nodiscard]] const std::uint32_t* picture() const { return picture_.data(); }
  [[nodiscard]] int picture_width() const { return picture_width_; }
  [[nodiscard]] int picture_height() const { return picture_height_; }
  [[nodiscard]] int virtual_width() const { return virtual_width_; }
  [[nodiscard]] int virtual_height() const { return virtual_height_; }

  void sync_state(emu::StateArchive& ar);

  // tools (not state): the port write hook and the RAM data-access hook
  std::function<void(std::uint16_t, bool)> mem_access_hook;
  std::function<void(std::uint16_t, std::uint8_t)> io_write_hook;

  // the chips
  CpuLink cpu_link;
  Cpu cpu;

  LinePrinter printer{kCpuHz};

private:
  void run_events();
  [[nodiscard]] std::uint8_t read(std::uint16_t a) const;
  void write(std::uint16_t a, std::uint8_t v);
  [[nodiscard]] std::uint8_t in(std::uint16_t port);
  void out(std::uint16_t port, std::uint8_t v);
  [[nodiscard]] std::uint8_t keyboard_read(int offset) const;
  void vsync();
  void fill_power_on_ram();
  void reset_timers();
  void prime_audio_clock();
  void render_picture();
  void render_p2000t();
  void render_p2000m();
  [[nodiscard]] std::uint8_t cartridge_byte(std::size_t offset) const;
  [[nodiscard]] std::uint8_t video_byte(std::size_t offset) const;
  [[nodiscard]] std::uint8_t* extension_ram(std::size_t offset); // from A000: null where none is fitted
  [[nodiscard]] std::uint8_t vram_read_for_video(int row, int col) const;
  void update_sound_line(bool level);

  Config config_;
  std::vector<std::uint8_t> monitor_rom_;
  std::vector<std::uint8_t> cart_;
  std::vector<std::uint8_t> charset_rom_;
  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, 2048> vram_{};
  std::array<std::uint8_t, 2048> attr_{};

  devices::Z80Ctc ctc_;
  devices::OneBitBeeper beeper_{"P2000T"};
  devices::OneBitBeeper tape_beeper_{"P2000T tape"}; // for the ear alone: no part of the state
  devices::StereoSynth synth_;
  Mdcr mdcr_;
  std::optional<DiskBoard> disk_board_;
  std::optional<CpmBoard> cpm_board_;

  // time
  std::int64_t frame_base_ = 0;  // absolute CPU cycle at the current frame's start
  int last_frame_cycles_ = kFrameCycles;
  std::uint64_t frame_count_ = 0;
  bool render_ = true;
  bool reset_held_ = false;

  // the peripheral latches
  bool keyboard_int_enable_ = false;
  std::uint8_t scroll_ = 0;      // port &3x on the P2000T
  bool width80_ = false;         // port &0x bit 0 on the P2000T
  std::uint8_t disas_ = 0;       // port &7x on the P2000M
  std::uint8_t bank_ = 0;        // port &94
  std::uint8_t port_10_ = 0;     // the last value written to the printer/cassette port
  int volume_ = 75;

  // the keyboard matrix: bit set = pressed (active low on the bus)
  std::array<std::uint8_t, 10> key_rows_{};

  // the Z80 interrupt acknowledge vector
  std::uint8_t ack_vector_ = 0xFF;
  std::uint8_t last_fetch_ = 0;
  std::uint16_t exec_pc_ = 0;
  bool accelerate_ = true;

  // the picture handed out
  std::vector<std::uint32_t> picture_;
  int picture_width_ = 0;
  int picture_height_ = 0;
  int virtual_width_ = 0;
  int virtual_height_ = 0;
};

} // namespace vitrine::cores::p2000t
