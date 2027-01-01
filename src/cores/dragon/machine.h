// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2003-2026 Ciaran Anscomb
// Derived from: XRoar @ 0b5fe36a
//               src/dragon/dragon.c, dragon32.c, dragon64.c, dragonpro.c, src/vdg_pal.c, src/sound.c (the mux's
// measured levels) and src/dragondos.c (XRoar, a Dragon/Tandy CoCo emulator, GPL-3.0-or-later)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Vitrine's own machine around the
// ported chips: one clock of 14.218 MHz ticks, events run as the CPU's cycles pass, no delegates.

#pragma once

#include "cores/dragon/keyboard.h"
#include "devices/cpu/m6809/m6809.h"
#include "devices/io/mc6821/pia6821.h"
#include "devices/io/mos6551/mos6551.h"
#include "devices/logic/mc6883/mc6883.h"
#include "devices/printer/serial_printer/serial_printer.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/video/gime/gime.h"
#include "devices/video/mc6847/mc6847.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::cores::dragon {

// The Dragons (PAL), and the Tandy Color Computer 2 and 3 they were built from: the CoCo 2 NTSC, the CoCo 3 in its
// NTSC and PAL versions. Then the Dragon 64's relatives: Eurohard's Dragon 200 and 200-E (Spain), the Tano Dragon (the
// American, NTSC, Dragon 64) and the Dragon Professional (the "Alpha" prototype); and the CoCo 2's clones: Prologica's
// CP 400 and CP 400 Color II, Dynacom's MX-1600, LZ's Color 64 and Codimex's CD-6809 (Brazil), and the Micro-SEP 1600
// (Mexico).
enum class Model : int {
  Dragon32,
  Dragon64,
  CoCo,
  CoCo3,
  CoCo3PAL,
  Dragon200,
  Dragon200E,
  TanoDragon,
  DragonPro,
  CP400,
  CP400II,
  MX1600,
  LZColor64,
  CD6809,
  MicroSep,
};

[[nodiscard]] constexpr bool is_coco3(Model m) { return m == Model::CoCo3 || m == Model::CoCo3PAL; }
// A board after the Color Computer 1's and 2's: Tandy's own or a clone.
[[nodiscard]] constexpr bool is_coco_board(Model m) {
  switch (m) {
  case Model::CoCo:
  case Model::CP400:
  case Model::CP400II:
  case Model::MX1600:
  case Model::LZColor64:
  case Model::CD6809:
  case Model::MicroSep: return true;
  default: return false;
  }
}
// A board after the Dragon 64's: two BASICs that PIA1 PB2 picks from, 64K and the ACIA.
[[nodiscard]] constexpr bool is_dragon64_board(Model m) {
  return m == Model::Dragon64 || m == Model::Dragon200 || m == Model::Dragon200E || m == Model::TanoDragon;
}
// The machines whose VDG runs its own 262 lines at the NTSC rate; the other Dragons have the PAL circuit.
[[nodiscard]] constexpr bool is_60hz(Model m) {
  return is_coco_board(m) || m == Model::TanoDragon || m == Model::CoCo3;
}

// The cartridge port: a DOS cartridge (its ROM and a WD2797 or WD1793 with its drives), a plain ROM cartridge, or
// nothing. DragonDOS (and SuperDOS) has the FDC at &FF40 and its latch at &FF48; RS-DOS (Tandy's Disk BASIC) its
// latch at &FF40 and the FDC at &FF48, DRQ halting the CPU.
enum class CartKind : int { None, Rom, DragonDos, RsDos };

// What a machine is built with: fixed for its life (the sync settings, resolved).
struct Config {
  Model model = Model::Dragon32;
  // 16K at &8000: BASIC (the Dragon 64's 32K-mode BASIC; the CoCo's Extended and Color BASIC); the CoCo 3's whole
  // 32K ROM, its MMU's blocks 56-63
  std::vector<std::uint8_t> rom0;
  // 16K: the Dragon 64's 64K-mode BASIC (PIA1 PB2 low picks it); the Professional's 8K boot ROM (PIA2 PA2 high)
  std::vector<std::uint8_t> rom1;
  std::vector<std::uint8_t> chargen;   // 4K: the Dragon 200-E's character generator, outside its VDG
  std::vector<std::uint8_t> upper_rom;  // 4K: the Micro-SEP's own, at &F000 over the cartridge's window
  int ram_kb = 32;                 // 32, 64, or the CoCo 3's 128 or 512
  CartKind cart = CartKind::None;
  std::vector<std::uint8_t> cart_rom;  // 8K or 16K at &C000
  bool cart_autorun = false;           // CART tied to Q (a ROM cartridge that starts itself)
  bool auto_tape = true;               // the deck follows the cassette motor relay
  bool accelerate_loaders = true;      // the ROM's BITIN and CBIN run outside the CPU, the tape moved on to match
  int drives = 2;                      // on a DOS cartridge
  bool printer = false;                // Centronics on Dragons, serial at 600 baud on CoCos, or the Dragon 64's ACIA
};

class Machine;

// The 6809's bus: every call one cycle, timed by the SAM.
struct CpuLink {
  Machine* m = nullptr;
  std::uint8_t read(std::uint16_t a);
  void write(std::uint16_t a, std::uint8_t v);
  void instruction_start(std::uint16_t pc);
  void interrupt_taken(std::uint16_t vector);
};
using Cpu = devices::M6809<CpuLink>;

// The VDG's host: the machine.
struct VdgLink {
  Machine* m = nullptr;
  void vdg_hs(bool level);
  void vdg_fs(bool level);
  void vdg_fetch(int nbytes, std::uint16_t* dest);
  void vdg_render_line(unsigned burst, const std::uint8_t* colours);
};
using Vdg = devices::Mc6847<VdgLink>;

class Machine final : devices::TapeHost, devices::FdcHost {
public:
  // The clock: the PAL Dragon's 14.218 MHz crystal, the NTSC CoCo's 14.31818 MHz (a CPU cycle is 16 ticks, 8 in
  // the fast modes).
  static constexpr std::int64_t kTickHz = 14'218'000;
  static constexpr std::int64_t kNtscTickHz = 14'318'180;
  // A frame: the VDG's 262 lines (the CoCo's), and on a Dragon the 50 lines the PAL circuit inserts, 912 ticks each.
  static constexpr int kLineTicks = 912;
  static constexpr int kFrameLines = 312;
  static constexpr int kFrameTicks = kLineTicks * kFrameLines;  // 284544: 49.97 Hz
  static constexpr int kNtscFrameTicks = kLineTicks * 262;      // 238944: 59.92 Hz
  // The CoCo 3's own crystals: 28.636363 MHz (NTSC) and 28.475 MHz (PAL), halved, and its 263- and 312-line frames
  static constexpr std::int64_t kCoco3TickHz = 14'318'180;
  static constexpr std::int64_t kCoco3PalTickHz = 14'237'500;
  static constexpr int kCoco3FrameLines = 263;
  static constexpr int kCoco3PalFrameLines = 312;
  [[nodiscard]] static std::int64_t tick_hz_of(Model m) {
    switch (m) {
    case Model::CoCo3: return kCoco3TickHz;
    case Model::CoCo3PAL: return kCoco3PalTickHz;
    default: return is_60hz(m) ? kNtscTickHz : kTickHz;
    }
  }
  [[nodiscard]] std::int64_t tick_hz() const { return tick_hz_of(config_.model); }
  [[nodiscard]] int frame_ticks() const {
    if (coco3()) {
      return kLineTicks * (config_.model == Model::CoCo3PAL ? kCoco3PalFrameLines : kCoco3FrameLines);
    }
    return pal_circuit() ? kFrameTicks : kNtscFrameTicks;
  }
  // The picture kept: the active area with its borders round it (as a PAL TV shows), in VDG half-pixels.
  static constexpr int kPictureWidth = 720;
  static constexpr int kPictureHeight = 280;
  static constexpr int kPictureLeft = devices::vdg::kLeftBorderStart + 8;  // the line's first sample kept
  // lines from the field's start (FS rising) to the first kept: the 25 the PAL circuit inserts there fall in the TV's
  // vertical blanking; from line 25 the top border's 38 lines, the 192 of the picture, the bottom border's 24 and the
  // 25 inserted (black) lines below it
  static constexpr int kPictureTop = 25;
  // the CoCo: 240 lines, the picture's 192 with 24 lines of border above and below
  static constexpr int kNtscPictureTop = 14;
  static constexpr int kNtscPictureHeight = 240;
  [[nodiscard]] int picture_height() const {
    return coco3() ? devices::Gime::kPictureHeight : pal_circuit() ? kPictureHeight : kNtscPictureHeight;
  }

  explicit Machine(Config config);
  ~Machine() override = default;
  Machine(const Machine&) = delete;
  Machine& operator=(const Machine&) = delete;

  [[nodiscard]] const Config& config() const { return config_; }
  [[nodiscard]] Model model() const { return config_.model; }
  [[nodiscard]] bool dragon64() const { return is_dragon64_board(config_.model); }
  [[nodiscard]] bool professional() const { return config_.model == Model::DragonPro; }
  [[nodiscard]] bool has_acia() const { return dragon64() || professional(); }
  [[nodiscard]] bool coco() const { return is_coco_board(config_.model); }
  [[nodiscard]] bool coco3() const { return is_coco3(config_.model); }
  // The circuit that adds 50 lines to the VDG's frame for a PAL television.
  [[nodiscard]] bool pal_circuit() const { return !coco3() && !is_60hz(config_.model); }
  [[nodiscard]] bool coco3_pal() const { return config_.model == Model::CoCo3PAL; }

  // ---- running ----
  // One frame: to the next field sync (FS rising), at an instruction boundary.
  void execute_frame(bool render);
  [[nodiscard]] std::int64_t ticks() const { return now_; }
  [[nodiscard]] int last_frame_ticks() const { return last_frame_ticks_; }
  std::span<const std::int16_t> end_audio_frame();
  // Power off and on: RAM to its power-on pattern, every chip reset.
  void power_on();
  // The reset button: the 6809, the SAM, the PIAs and the VDG reset; RAM kept (BASIC warm-starts).
  void reset_button();

  // ---- input, set before each frame ----
  void clear_keys();
  void set_key(int row, int column, bool down);
  // the joysticks: 0-255 each axis (128 centred), and the fire buttons
  std::array<std::array<std::uint8_t, 2>, 2> joystick{{{128, 128}, {128, 128}}};
  std::array<bool, 2> fire{};
  bool input_read = false;  // the keyboard was scanned this frame (else a lag frame)

  // ---- media ----
  devices::TapeDeck deck;
  [[nodiscard]] bool tape_motor() const { return motor_; }
  void insert_disk(int drive, std::shared_ptr<devices::FluxDisk> disk);
  [[nodiscard]] const devices::FloppyDrive& drive(int d) const { return drives_[static_cast<std::size_t>(d & 3)]; }
  // A disk controller: a DOS cartridge's, or the Professional's own.
  [[nodiscard]] bool has_dos() const { return dragondos() || rsdos() || professional(); }
  [[nodiscard]] bool dragondos() const { return config_.cart == CartKind::DragonDos; }
  [[nodiscard]] bool rsdos() const { return config_.cart == CartKind::RsDos; }
  [[nodiscard]] bool fdc_active() const { return has_dos() && (fdc.busy() || dos_motor_); }

  // the printer: the frame's printed bytes (emu::Printer; room reserved, output only, not state)
  std::vector<std::uint8_t> printed;
  static constexpr std::size_t kPrintedRoom = 32768;

  // ---- settings (cosmetic) ----
  void set_volume(int v);
  void set_palette(int which);  // 0 the Dragon 64's measured, 1 the data sheet's

  // ---- the picture ----
  [[nodiscard]] const std::vector<std::uint32_t>& picture() const { return coco3() ? gime.picture() : picture_; }
  // The same picture as the VDG's colour numbers (for a composite decode), and each colour's luma and colour
  // difference signals (Y 0-1, B-Y and R-Y), from the palette's voltages.
  [[nodiscard]] const std::vector<std::uint8_t>& picture_colours() const {
    return coco3() ? gime.colours() : colours_;
  }
  struct Ybr {
    float y = 0, b_y = 0, r_y = 0;
  };
  [[nodiscard]] Ybr ybr(int colour) const {
    if (coco3()) {
      const auto y = gime.ybr(colour);
      return {y.y, y.b_y, y.r_y};
    }
    return ybr_[static_cast<std::size_t>(colour & 15)];
  }

  void sync_state(emu::StateArchive& ar);

  // ---- the bus (public for the links and tools) ----
  std::uint8_t cpu_cycle(bool rnw, std::uint16_t a, std::uint8_t d);
  [[nodiscard]] std::uint8_t peek(std::uint16_t a) const;  // the CPU's view, no side effects
  void poke_ram(std::uint16_t a, std::uint8_t v);           // into RAM where the CPU's view has RAM

  // the chips
  CpuLink cpu_link;
  Cpu cpu;
  devices::Mc6883 sam;
  devices::Pia6821 pia0, pia1;
  VdgLink vdg_link;
  Vdg vdg;
  devices::Mos6551 acia;  // the Dragon 64's serial port
  devices::Pia6821 pia2;  // the Professional's third PIA: its sound chip, the ROM select, the disk's DRQ and NMI
  devices::Ay3891x psg;   // the Professional's AY-3-8912, its port the disk drives' control lines
  devices::Wd1772 fdc;    // a DragonDOS cartridge's WD2797
  devices::Gime gime;  // the CoCo 3's SAM, VDG, MMU and palette (the SAM and VDG below are the other models')
  devices::StereoSynth synth;
  std::array<std::vector<std::uint8_t>, 2> ram;  // RAS0's bank and RAS1's (the CPU sees them through the SAM)
  std::uint64_t frame_count = 0;

  // tools (not state): each instruction's address and whether it is an interrupt handler's first
  std::function<void(std::uint16_t, bool)> step_hook;
  std::function<void(std::uint16_t, std::uint8_t)> io_write_hook;
  // Told of the CPU's data reads and writes (not opcode fetches or dead cycles; ExecHooks::set_ram_access_hook); not
  // state.
  std::function<void(std::uint64_t, bool)> mem_access_hook;

  // ---- the VDG's callbacks (VdgLink) and the CPU's (CpuLink) ----
  void on_vdg_hs(bool level);
  void on_vdg_fs(bool level);
  void on_vdg_fetch(int nbytes, std::uint16_t* dest);
  void on_vdg_render_line(const std::uint8_t* colours);
  void on_instruction(std::uint16_t pc);
  void on_interrupt() { interrupt_pending_ = true; }

private:
  // ---- time ----
  void advance(int ticks);
  void run_events_at(std::int64_t t);
  void reschedule();
  // ---- the PIAs' wiring ----
  void keyboard_update();
  void joystick_update();
  void pia0_changed();
  void pia1_changed();
  void update_vdg_mode();
  // ---- the CoCo 3 (machine.cpp) ----
  std::uint8_t cpu_cycle_coco3(bool rnw, std::uint16_t a, std::uint8_t d);
  std::uint8_t peek_coco3(std::uint16_t a) const;
  void run_gime_event(std::int64_t t);
  void update_sound();
  // ---- the Professional (machine.cpp) ----
  void pia2_changed();
  void psg_port_changed(bool force);
  [[nodiscard]] int psg_time() const { return static_cast<int>(now_ - frame_start_); }
  void set_motor(bool on);
  // ---- loader acceleration (machine.cpp; after XRoar's fast loading) ----
  void accelerate_tape(std::uint16_t pc);
  void tape_skip(int cpu_cycles) { tape_skip_ += cpu_cycles; }
  void tape_sync();  // the tape moved on by the cycles skipped; the level sampled
  void tape_sample();
  void tape_wait(bool level);  // until the input is at `level`
  void tape_wait_2p();
  bool tape_bitin();  // C as the ROM leaves it
  std::uint8_t tape_flags(std::uint8_t v1, std::uint8_t v2, bool add);
  std::int64_t tape_skip_ = 0;
  bool tape_level_ = false;
  bool tape_gone_ = false;  // the tape stopped part-way: the rest of the routine is left to the ROM's result
  void printer_strobe(bool level);
  // ---- the DOS cartridge ----
  void dos_latch(std::uint8_t v);
  void fdc_lines();
  void on_fdc_interrupt(bool on) override;
  void on_fdc_data_request(bool on) override;
  void dragon_hs(bool level);
  void line_chores();
  // ---- RAM through the SAM ----
  [[nodiscard]] std::uint8_t* ram_at(int bank, unsigned row, unsigned col);
  [[nodiscard]] const std::uint8_t* ram_at(int bank, unsigned row, unsigned col) const;
  void fill_power_on_ram();
  void reset_chips();
  // ---- TapeHost and FdcHost ----
  [[nodiscard]] std::int64_t total_cycles() const override { return now_; }

  Config config_;
  // the RAM's organisation (XRoar's RAM_ORG: row bits, column mask and shift)
  unsigned ram_row_mask_ = 0xFF, ram_col_mask_ = 0x7F, ram_col_shift_ = 8;

  // time: ticks since power-on, and the next event's
  std::int64_t now_ = 0;
  std::int64_t next_event_ = 0;
  std::int64_t frame_start_ = 0;
  int last_frame_ticks_ = kFrameTicks;
  bool field_done_ = false;
  bool render_ = true;

  // the PAL circuit: lines counted from FS, the VDG stopped at two points to insert 25 lines each
  int pal_scanline_ = 0, pal_count_ = 0;
  std::int64_t pal_rise_at_ = devices::Pia6821::kNever, pal_fall_at_ = devices::Pia6821::kNever;
  std::int64_t ack_clear_at_ = devices::Pia6821::kNever;  // the printer's ACK pulse ends
  void pal_hs_fall(std::int64_t at);

  // the bus
  std::uint8_t bus_ = 0xFF;  // what the data bus last carried (an unmapped read sees it)
  bool rom1_selected_ = false;  // the Dragon 64's 64K-mode BASIC (PIA1 PB2 low), the Professional's boot ROM
  // inputs
  Matrix matrix_{};
  // outputs derived from the PIAs (as last applied)
  unsigned vdg_mode_ = 0;
  bool motor_ = false;
  bool cart_line_ = false;  // CART (PIA1 CB1): an autorun cartridge's Q, the DOS's DRQ
  bool printer_strobe_ = true;
  std::unique_ptr<devices::SerialPrinter> serial_printer_;

  // sound: the multiplexer's state and the output's level (millivolts), in the synth's terms
  int sound_level_ = 0;  // the last level given to the synth
  int volume_ = 75;
  int tape_audio_ = 0;   // the tape's level into the mux, 0 or 1

  // the DOS cartridge
  std::array<devices::FloppyDrive, 4> drives_{
      devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525), devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525),
      devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525), devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525)};
  std::uint8_t dos_latch_ = 0;  // DragonDOS's or RS-DOS's latch, or the Professional's sound chip's port
  int psg_bus_ = -1;            // what PIA2 last did to the sound chip: BDIR and BC1, and a write's data
  bool psg_heard_ = false;      // the sound multiplexer's fourth input
  bool dos_motor_ = false, dos_nmi_enable_ = false;
  bool fdc_drq_ = false, fdc_intrq_ = false;
  int fdc_pending_ = 0;  // ticks not yet given to an idle FDC (it is clocked in batches while it waits)
  void fdc_catch_up() {
    if (fdc_pending_ > 0) {
      const int t = fdc_pending_;
      fdc_pending_ = 0;
      fdc.clock(t);
    }
  }
  bool rs_halt_enable_ = false, rs_density_ = false;  // RS-DOS's latch: HALT on DRQ, single density
  void rs_latch(std::uint8_t v);
  void rs_halt();

  // the picture
  std::vector<std::uint32_t> picture_;
  std::array<std::uint32_t, 16> palette_{};
  std::vector<std::uint8_t> colours_;
  std::array<Ybr, 16> ybr_{};
  int out_line_ = 0;  // lines since FS rose

  bool interrupt_pending_ = false;  // for step_hook (not state)
};

} // namespace vitrine::cores::dragon
