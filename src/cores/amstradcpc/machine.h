// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// Technical information from "The Amstrad CPC CRTC Compendium" v1.11 by Longshot / Logon System
// (CC BY-NC-ND): facts only, cited by section (ACCC n.n); none of its text is reproduced.

#pragma once

#include "devices/cpu/z80/z80.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/logic/pal16l8/pal16l8.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/sp0256/sp0256_clocked.h"
#include "devices/sound/dac/dac8.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "cores/amstradcpc/aleste.h"
#include "cores/amstradcpc/kc_compact.h"
#include "cores/amstradcpc/loader_accel.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/video/crt_monitor/crt_monitor.h"
#include "devices/video/crtc6845/crtc6845.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::cpc {

// The models, in CPCHawk's order (its MachineType), which movies and settings use, then the clones: Robotron's and
// Patisonic's.
enum class Model : int { Cpc464, Cpc6128, Cpc464Plus, Cpc6128Plus, Gx4000, Cpc664, KcCompact, Aleste520 };
enum class LightGun : int { None, Trojan, Magnum, WestPhaser, GunStick };
enum class Speech : int { None, Ssa1, Dktronics };
// The KC compact has no Gate Array: TTL parts, a colour ROM and its CIO do the same work. Nor has the Aleste, whose TTL
// parts have a second, faster clock for its own screen modes.
enum class GateArrayType : int { Amstrad40007, Amstrad40008, Amstrad40010, Amstrad40489, KcCompactLogic, AlesteLogic };

[[nodiscard]] inline bool is_plus(Model m) { return m == Model::Cpc464Plus || m == Model::Cpc6128Plus || m == Model::Gx4000; }
[[nodiscard]] inline bool has_disk(Model m) {
  return m == Model::Cpc6128 || m == Model::Cpc6128Plus || m == Model::Cpc664 || m == Model::Aleste520;
}
[[nodiscard]] inline bool has_pal(Model m) { return m == Model::Cpc6128 || m == Model::Cpc6128Plus; }

// What a machine is built with: fixed for its life (the sync settings, resolved).
struct Config {
  Model model = Model::Cpc6128;
  int crtc_type = 1;            // 0-4, or 5 for 1-B
  bool visible_border = true;   // the CTM's visible window; false: the whole signal
  int ram_banks = 1;            // 64K banks of the 6128's upper RAM: 1, 4 (320K) or 8 (576K); the Aleste's 7 (512K)
  bool power_on_zeroed = false;
  bool second_drive = false;
  // a 3.5" 80-track double-sided drive fitted in place of the 3" (the aftermarket mod); a disc wider
  // than a 3" drive reaches goes in as a 3.5" whatever these say
  bool drive_a_35 = false, drive_b_35 = false;
  Speech speech = Speech::None;
  LightGun light_gun = LightGun::None;
  bool auto_tape = true;
  bool accelerate_loaders = true;  // loaders' edge waits cut short (loader_accel.h)
  bool printer = false;             // a printer on the Centronics port (never busy; its bytes to emu::Printer)
  bool turbo_tape = false;      // CPCHawk's Turbo tape load speed: several machine frames a frame while a tape plays
  int turbo_multiplier = 20;
  bool kc_disk_unit = false;    // the KC compact's floppy unit: a controller, two drives, 64K more RAM, ROM 7
  // firmware (16K each; empty where the model has none)
  std::vector<std::uint8_t> os_rom, basic_rom, amsdos_rom, m4_rom, sp0256_rom;
  std::vector<std::uint8_t> colour_rom;  // the KC compact's or the Aleste's
  std::vector<std::uint8_t> boot_rom;    // the Aleste's, in upper ROM position 3

  [[nodiscard]] bool kc_compact() const { return model == Model::KcCompact; }
  [[nodiscard]] bool aleste() const { return model == Model::Aleste520; }
  [[nodiscard]] bool disk_fitted() const { return has_disk(model) || (kc_compact() && kc_disk_unit); }
  // eight pages of RAM and the register that arranges them: the 6128's PAL, or the KC compact's floppy unit
  [[nodiscard]] bool ram_banking() const { return has_pal(model) || (kc_compact() && kc_disk_unit); }
};

class Machine;

// The Z80's bus (devices/cpu/z80): the machine, called directly.
struct Link {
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
using Cpu = devices::Z80<Link>;

// ---- the Gate Array ----

// The Amstrad Gate Array (40007, 40008, 40010; the 40489 ASIC's Gate Array half). Clocked at 16 MHz, the
// pixel clock: it steps the CPU at 4 MHz (phases 0, 4, 8 and 12, holding /WAIT from 4 to the next 0),
// the CRTC at 1 MHz, fetches two video bytes a microsecond and puts out a pixel every clock. It keeps
// the interrupt counter (R52) and the sync it sends the monitor. The CRTC tells it of its sync edges
// (it is the CRTC's Listener).
class GateArray {
public:
  explicit GateArray(Machine& m, GateArrayType type);

  void clock();
  void reset();
  void sync_state(emu::StateArchive& ar);

  // OUT to &7Fxx (A15 low, A14 high)
  void write_port(std::uint16_t port, int value);
  // the Z80 acknowledges an interrupt
  void iorqa();
  void refresh_interrupt();
  void set_plus_pen_colour(int entry, std::uint32_t argb);
  // the KC compact's colour ROM: the hardware colour's byte, as it answers the ink's write
  void set_colour_rom(std::span<const std::uint8_t> rom);
  [[nodiscard]] std::uint32_t pen_argb(int pen) const { return pen_argb_[static_cast<std::size_t>(pen)]; }
  [[nodiscard]] int screen_mode() const { return screen_mode_; }

  // ---- the CRTC's Listener ----
  void crtc_hsync_on();
  void crtc_hsync_off();
  void crtc_vsync_on();
  void crtc_vsync_off() {
    last_ga_frame_clocks = ga_clock_counter;
    if (kc_logic()) {
      c_vsync_black_ = false;  // the KC compact blanks on the CRTC's own VSYNC
    }
  }
  void crtc_hsync_final_character();
  int crtc_split_address(int c4, int c9);
  [[nodiscard]] bool crtc_has_split() const;

  bool frame_end = false;
  int ga_clock_counter = 0;
  int last_ga_frame_clocks = 0;
  int interrupts_per_frame = 0;
  int interrupts_last_frame = 0;
  bool gate_array_unlocked = false;  // the ASIC's extra Gate Array function (RMR2) is open
  int last_frame_monitor_vsync_clocks = 0;

  // the Aleste: its extend port has been written
  void aleste_port_written();
  // Its logic runs on the 13.333 MHz crystal: the CPU at 3.333 MHz, the CRTC at 1.667 MHz.
  [[nodiscard]] bool high_resolution() const { return high_resolution_; }

private:
  void clock_high_resolution();
  void output_high_resolution();
  void scaled_pixel(std::uint32_t colour, bool vsync);
  void put_pixel(std::uint32_t colour, bool vsync);
  [[nodiscard]] int aleste_pen(std::uint8_t data, int pix) const;
  void set_penr(int v);
  void set_inkr(int v);
  void set_rmr(int v);
  void set_r52(int v);
  void set_v26(int v);
  void set_h06(int v);
  bool next_monitor_hsync();
  void check_pri();
  [[nodiscard]] int pri_line() const;
  [[nodiscard]] bool asic_hsync_late() const;
  [[nodiscard]] int mode_latch_start() const { return asic_hsync_late() ? 3 : 2; }
  void step_r52_in_final_character();
  void raise_r52_request();
  void hsync_off_counting();
  void step_cpu();
  [[nodiscard]] bool kc_logic() const { return type_ == GateArrayType::KcCompactLogic; }
  [[nodiscard]] bool aleste_logic() const { return type_ == GateArrayType::AlesteLogic; }
  void latch_kc_mode();
  void latch_video_byte(std::uint8_t data) {
    video_data_pntr_ = (video_data_pntr_ + 1) & 0x3F;
    video_data_buffer_[static_cast<std::size_t>(video_data_pntr_)] = data;
  }
  void output_byte(int first_pixel);
  [[nodiscard]] bool monitor_vsync() const;
  void refresh_pen_argb();

  Machine& m_;
  GateArrayType type_;
  std::array<std::uint32_t, 32> palette_{};  // the hardware colours
  std::uint8_t stopped_shift_ = 0;           // the KC compact's shift register in mode 3, which does not clock it

  std::array<int, 17> colour_registers_{};
  std::array<std::uint32_t, 17> pen_argb_{};
  std::array<std::uint32_t, 16> sprite_argb_{};
  int current_pen_ = 0;
  std::uint8_t penr_ = 0, inkr_ = 0, rmr_ = 0, screen_mode_ = 0;
  bool ga_vsync_ = false, ga_hsync_ = false, c_vsync_ = false, c_hsync_ = false;
  bool c_vsync_black_ = false, c_hsync_black_ = false;
  int r52_ = 0, v26_ = 0, h06_ = 0;
  int c_hsync_lead_ = 0, c_hsync_tail_ = 0;
  bool r52_request_ = false, pri_request_ = false, r52_wrap_pending_ = false, r52_stepped_this_pulse_ = false;
  int edge_delay_ = 0, late_final_character_ = 0, late_hsync_off_ = 0, asic_mode_tail_ = 0;
  int monitor_vsync_clocks_ = 0;
  int xtal_ = 0;
  std::array<std::uint8_t, 64> video_data_buffer_{};
  int video_data_pntr_ = 0;
  bool first_display_char_ = false, last_char_displayed_ = false;
  std::array<int, 32> pen_delay_{};
  int pen_delay_pos_ = 0;
  // the Aleste's: the mode its extend port asks for, the mode the clocks run in, its picture held black, the colours'
  // second set, and the part of a monitor pixel its faster pixels have filled so far
  bool high_resolution_wanted_ = false, high_resolution_ = false;
  bool blanked_ = false;
  bool second_colours_ = false;
  int scaled_fill_ = 0;
  std::uint32_t scaled_colour_ = 0;
};

using Crtc = devices::Crtc6845<GateArray>;

// ---- the Plus range's ASIC (AMS40489) ----

// Everything the 40489 added over a CPC, behind its lock: the 4096-colour palette, the programmable
// raster interrupt (with its IM 2 vector), the split screen, the hardware sprites, DMA sound and soft
// scroll. The analogue inputs read their idle values. Its CRTC half is CRTC type 3 and its PPI half the
// PPI's asic_quirks.
class Asic {
public:
  static constexpr int kPageBase = 0x4000, kPageSize = 0x4000;
  explicit Asic(Machine& m) : m_(m) { reset(); }

  void reset();
  void sync_state(emu::StateArchive& ar);

  void on_register_select_write(std::uint8_t value);
  void on_rmr2_written(std::uint8_t value);
  [[nodiscard]] std::uint8_t read_page(std::uint16_t addr);
  void write_page(std::uint16_t addr, std::uint8_t value);
  void write_cpc_ink(int pen, int hardware_colour);

  // ---- the Gate Array's and the CRTC's view ----
  [[nodiscard]] int pri() const { return page_[0x6800 - kPageBase]; }
  [[nodiscard]] int horizontal_soft_scroll() const { return page_[0x6804 - kPageBase] & 0x0F; }
  [[nodiscard]] bool border_extended() const { return (page_[0x6804 - kPageBase] & 0x80) != 0; }
  [[nodiscard]] bool sprites_active() const { return spr_enabled_ != 0; }
  [[nodiscard]] bool sprite_changes_pending() const { return pending_count_ != 0; }
  void apply_sprite_changes(int tick);
  [[nodiscard]] int sprite_pixel(int x, int line) const;
  void on_hsync_start();
  void latch_interrupt_vector(bool raster);
  void raster_acknowledged() { raster_acknowledged_ = 0x80; }
  void acknowledge_dma();
  [[nodiscard]] bool dma_interrupt_pending() const { return dma_interrupts_ != 0; }
  [[nodiscard]] std::uint8_t interrupt_vector() const { return latched_vector_; }
  int split_address_for(int c4, int c9);
  // DCSR as read back: the raster-acknowledged bit, the DMA interrupt requests, the channel enables
  [[nodiscard]] std::uint8_t dcsr() const {
    return static_cast<std::uint8_t>(raster_acknowledged_ | (dma_interrupts_ & 0x70) | dma_enables_);
  }

  bool unlocked = false;
  bool page_mapped = false;
  int lower_rom_bank = 0;
  int lower_rom_slot = 0;
  bool ever_unlocked = false;  // diagnostics, not state

private:
  static constexpr int kSpriteCount = 16, kPendingMax = 32;
  void decode_sprite(int i, const std::uint8_t* attr);
  void decode_all_sprites();
  void queue_sprite(int i);
  void apply_soft_scroll();
  void catch_up_splt();
  void write_dma(int addr, std::uint8_t value);
  void execute(int i);
  void update_palette_entry(int entry);
  Machine& m_;
  std::array<std::uint8_t, kPageSize> page_{};
  // the unlock sequence
  int seq_pos_ = 0;
  std::uint8_t previous_write_ = 0;
  bool awaiting_acq_ = false;
  // sprites, decoded once per attribute write
  std::array<int, kSpriteCount> spr_x_{}, spr_y_{}, spr_x_shift_{}, spr_y_shift_{};
  int spr_enabled_ = 0;
  std::array<int, kPendingMax> pending_tick_{}, pending_sprite_{};
  std::array<std::uint8_t, kPendingMax * 5> pending_attr_{};
  int pending_count_ = 0;
  // the split
  int splt_ = 0, splt_written_ = 0;
  bool splt_pending_ = false;
  std::int64_t splt_due_ = 0;
  // DMA sound
  std::array<int, 3> dma_addr_{}, dma_prescale_{}, dma_prescale_count_{}, dma_pause_count_{}, dma_repeat_count_{},
      dma_loop_start_{}, dma_instruction_{};
  int dma_enables_ = 0, dma_paused_ = 0, dma_interrupts_ = 0, raster_acknowledged_ = 0;
  std::uint8_t latched_vector_ = 0x06;
};

// ---- the speech synthesiser (SSA-1 or Dk'tronics) on the expansion port ----

class SpeechUnit {
public:
  SpeechUnit(Speech type, std::vector<std::uint8_t> rom);
  [[nodiscard]] bool decodes(std::uint16_t port) const {
    return type_ == Speech::Ssa1 ? (port & 0x0411) == 0 : port == 0xFBFE;
  }
  // `cycle`: CPU cycles into the frame.
  bool write_port(std::uint16_t port, std::uint8_t value, int cycle, devices::StereoSynth& out);
  int read_port(std::uint16_t port, int cycle, devices::StereoSynth& out);
  void end_frame(int frame_cycles, devices::StereoSynth& out);
  void reset();
  void sync_state(emu::StateArchive& ar);

private:
  Speech type_;
  devices::Sp0256Clocked chip_;
};

// ---- the M4 Board ----
class M4Board;

// ---- the machine ----

class Machine final : devices::TapeHost {
public:
  explicit Machine(Config config);
  ~Machine() override;
  Machine(const Machine&) = delete;
  Machine& operator=(const Machine&) = delete;

  [[nodiscard]] const Config& config() const { return config_; }
  [[nodiscard]] Model model() const { return config_.model; }

  // ---- running ----
  // One emulated frame: until the CRTC's VSYNC (or the monitor's roll) once a frame's CPU time has run.
  void execute_frame(bool render);
  // CPU T-states the frame just run took, and its audio.
  [[nodiscard]] int last_frame_cycles() const { return last_frame_cycles_; }
  // A VGM log (emu::SoundChipLog): while on, the frame's PSG writes at their T-states (the CPU's and
  // the Plus ASIC's DMA). Room for them is set aside by the core when logging starts. Not state.
  bool chip_logging = false;
  std::vector<emu::SoundChipLog::Write> chip_log;
  // the printer: the frame's printed bytes (room reserved; output only, not state)
  std::vector<std::uint8_t> printed;
  static constexpr std::size_t kPrintedRoom = 32768;
  std::span<const std::int16_t> end_audio_frame();

  void hard_reset();
  void soft_reset();

  // ---- input, set before each frame ----
  static constexpr int kKeyLines = 11;  // (the last is the Aleste's)
  static constexpr int kCpcKeyLines = 10;
  std::array<bool, kKeyLines * 8> key_status{};  // the matrix: line * 8 + bit
  bool input_read = false;            // the keyboard was read this frame
  bool gun_trigger = false;
  void aim_light_gun(int x, int y, int max) { monitor.aim_light_gun(x, y, max); }

  // ---- media ----
  void insert_cartridge(std::array<std::vector<std::uint8_t>, 32> banks);  // all empty: an empty port
  void remove_cartridge();  // the classic models' own ROMs again
  [[nodiscard]] bool cartridge_inserted() const { return cartridge_inserted_; }
  // The cartridge's paging, for the cartridge panel: its banks (16K each) and bytes, the lower ROM's bank and the
  // 16K page it sits in (RMR2), the upper ROM's position (128-159: banks 0-31), and whether each is paged in.
  struct CartridgeView {
    int banks = 0;
    std::size_t bytes = 0;
    int lower_bank = 0, lower_slot = 0, upper_position = 0;
    bool lower_paged = false, upper_paged = false;
  };
  [[nodiscard]] CartridgeView cartridge_view() const {
    CartridgeView v;
    for (const auto& b : cartridge_) {
      if (!b.empty()) {
        ++v.banks;
        v.bytes += b.size();
      }
    }
    v.lower_bank = asic_ ? asic_->lower_rom_bank : 0;
    v.lower_slot = asic_ ? asic_->lower_rom_slot : 0;
    v.upper_position = upper_rom_position_;
    v.lower_paged = lower_rom_paged_;
    v.upper_paged = upper_rom_paged_;
    return v;
  }
  bool fit_expansion_rom(std::vector<std::uint8_t> bank, int& slot);  // a free upper ROM slot, 6 down to 1
  void attach_m4(std::function<std::vector<std::string>()> names,
                 std::function<std::shared_ptr<devices::FluxDisk>(int)> disk,
                 std::function<std::vector<std::uint8_t>(int)> image_bytes);
  [[nodiscard]] M4Board* m4() const { return m4_.get(); }
  // Returns whether the drive is a 3.5" one with this disc in.
  bool insert_disk(int drive, std::shared_ptr<devices::FluxDisk> disk);
  [[nodiscard]] bool drive_35(int drive) const { return drive == 0 ? config_.drive_a_35 : config_.drive_b_35; }
  [[nodiscard]] const devices::FloppyDrive* drive(int d) const { return d == 0 ? &drive_a_ : drive_b_.get(); }
  [[nodiscard]] bool fdc_active() const { return fdc_motor_ && fdc_.active(); }
  [[nodiscard]] bool has_drive_b() const { return drive_b_ != nullptr; }

  // a CPC .sna, after a reset
  struct Snapshot;
  void apply_snapshot(const Snapshot& s);

  // ---- the tape ----
  devices::TapeDeck deck{*this, 4'000'000.0 / 3'500'000.0};  // tape timings are 3.5 MHz T-states
  [[nodiscard]] bool tape_motor() const { return tape_motor_; }
  void tape_play();
  void tape_stop() { deck.stop(); }

  // ---- settings (display and sound only) ----
  void set_ay_volume(int v) { ay.set_volume(v); }
  void set_ay_pan(devices::Ay3891x::Pan p) { ay.set_pan(p); }
  void set_tape_volume(int v) { tape_beeper_.set_volume(v); }
  void set_printer_dac_volume(int v) { printer_dac_volume_ = v; }
  // Cheetah's Amdrum (0: not fitted)
  void set_amdrum_volume(int v) {
    amdrum_.set_volume(v);
    amdrum_fitted_ = v > 0;
  }

  void sync_state(emu::StateArchive& ar);

  // ---- the bus (the CPU link, the Gate Array and the ASIC) ----
  std::uint8_t read_memory(std::uint16_t addr);
  void write_memory(std::uint16_t addr, std::uint8_t value);
  [[nodiscard]] std::uint8_t peek(std::uint16_t addr) const;  // without side effects (tools)
  std::uint8_t read_port(std::uint16_t port);
  void write_port(std::uint16_t port, std::uint8_t value);
  [[nodiscard]] std::uint8_t fetch_screen_memory(std::uint16_t addr) const { return ram_[addr]; }
  std::uint8_t push_bus() { return asic_ ? asic_->interrupt_vector() : 0xFF; }
  void apply_deferred_crtc_write(bool force = false);
  void light_sensed();
  void repage();
  void dma_write(int reg, int value);
  [[nodiscard]] int frame_cycle() const { return static_cast<int>(cpu.TotalExecutedCycles - frame_start_); }

  // ---- the PPI's Listener ----
  void ppi_port_a_output(int value) { psg_port_write(value); }
  int ppi_port_a_input() {
    return aleste_ && aleste_->clock_drives_port_a() ? aleste_->read_clock() : psg_port_read();
  }
  int ppi_port_b_input();
  void ppi_port_c_output(int latch, bool lower_out, bool upper_out);
  int ppi_port_c_pins() const { return 0x2F | (tape_motor_ ? 0x10 : 0); }

  // the chips (public: the Gate Array, the ASIC and tests reach them)
  Cpu cpu;
  // loader acceleration (loader_accel.h), and the count of the CPU's memory and port writes it checks
  LoaderAccel loader_accel;
  std::uint64_t bus_writes = 0;
  GateArray ga;
  Crtc crtc;
  devices::Ppi8255<Machine> ppi;
  devices::Pal16l8 pal;
  devices::Ay3891x ay;
  devices::CrtMonitor monitor;
  devices::StereoSynth synth;
  std::unique_ptr<Asic> asic_;
  std::unique_ptr<KcCompactInterrupts> kc_;  // the KC compact's CIO and what hangs on it
  std::unique_ptr<AlesteBoard> aleste_;
  bool render = true;
  std::uint8_t last_bus_read = 0;
  // RAM: 64K, then the 6128's second 64K, then a memory expansion's banks (RAM0-RAM7, then 4 pages a bank)
  std::vector<std::uint8_t> ram_;
  // what the monitor shows of the frame just run
  std::uint64_t frame_count = 0;

  // diagnostics for tests (not state)
  std::function<void(std::uint16_t, bool)> port_access_observer;
  std::function<void(std::uint16_t)> crtc_write_observer;  // each write the CRTC takes, as it takes it
  // tools (the jukebox's ripper): each OUT
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook;
  // Told of the CPU's data reads and writes (ExecHooks::set_ram_access_hook); not part of the state.
  std::function<void(std::uint64_t, bool)> mem_access_hook;

private:
  friend class GateArray;
  friend class Asic;
  friend class M4Board;

  // ---- TapeHost ----
  [[nodiscard]] std::int64_t total_cycles() const override { return cpu.TotalExecutedCycles; }
  void feed_beeper(bool level) override;

  void set_tape_motor(bool on);
  void tape_cycle();
  void skip_leading_silence();
  [[nodiscard]] bool tape_ear(std::int64_t cycle) { return tape_motor_ && deck.ear_bit(cycle); }
  void psg_set_function(int value) { psg_function_ = (value & 0xC0) >> 6; }
  int psg_port_read() { return psg_function_ == 1 && ay.selected_register() < 16 ? ay.read() : 0xFF; }
  void psg_port_write(int value);
  void log_psg(int reg, int value);  // a PSG write, for a VGM log
  std::uint8_t read_keyboard_line();
  void write_crtc_port(std::uint16_t port, std::uint8_t value);
  bool defer_crtc_write(std::uint16_t port, std::uint8_t value);
  void read_writes_the_crtc(std::uint16_t port, std::uint8_t bus);
  void magnum_port_write(std::uint16_t port, std::uint8_t value);
  void printer_write(std::uint8_t value);
  void kc_cio_write(std::uint16_t port, std::uint8_t value);
  void fdc_catch_up();
  void select_ram_bank();
  void repage_aleste();
  void overlay_roms(int lower_slot);
  [[nodiscard]] std::size_t aleste_address(std::uint16_t addr) const;
  void write_extend_port(std::uint8_t value);
  void refresh_paged_roms();
  void fill_power_on_ram();
  [[nodiscard]] const std::uint8_t* bank(int slot) const;

  Config config_;
  // ROMs
  std::array<std::uint8_t, 0x4000> lower_rom_{}, rom0_{}, rom7_{};
  bool rom7_fitted_ = false;
  std::array<std::vector<std::uint8_t>, 16> expansion_roms_;
  std::array<std::vector<std::uint8_t>, 32> cartridge_;
  bool cartridge_inserted_ = false;
  const std::uint8_t* paged_lower_rom_ = nullptr;
  const std::uint8_t* paged_upper_rom_ = nullptr;
  bool upper_rom_paged_ = true, lower_rom_paged_ = true;
  int upper_rom_position_ = 0;
  // the 64K bank the MMR selects for RAM4-7 (page index into ram_)
  std::array<int, 4> x_pages_{4, 5, 6, 7};
  // the CPU's view: a 16K page per section (nullptr: the ASIC page, or an Aleste's video page read in its high
  // resolution's order)
  std::array<const std::uint8_t*, 4> read_{};
  std::array<std::uint8_t*, 4> write_{};

  // the sound sources besides the AY
  devices::OneBitBeeper tape_beeper_{"tape"};
  int printer_dac_volume_ = 0;
  std::uint8_t printer_port_ = 0x7F;  // the port's last byte (bit 7 the strobe)
  int printer_level_ = 0;
  devices::Dac8 amdrum_{"amdrum"};
  bool amdrum_fitted_ = false;
  std::unique_ptr<SpeechUnit> speech_;
  int psg_function_ = 0;

  // the keyboard
  int keyboard_line_ = 0;

  // the tape
  bool tape_motor_ = false;
  std::int64_t coast_until_ = -1;

  // the disks: one uPD765, drive A on units 0 and 2, drive B (an FD-1) on 1 and 3
  devices::Upd765 fdc_;
  devices::FloppyDrive drive_a_{devices::FloppyDriveProfile::kEme150};
  std::unique_ptr<devices::FloppyDrive> drive_b_;
  bool fdc_motor_ = false;
  std::int64_t fdc_last_cycle_ = 0;
  int fdc_fraction_ = 0;  // the Aleste's: fifths of a controller cycle left over

  std::unique_ptr<M4Board> m4_;

  // a CRTC write held back for its microsecond (CRTC 3 and 4: ACCC 4.4.3)
  bool crtc_write_pending_ = false;
  std::uint16_t crtc_write_port_ = 0;
  std::uint8_t crtc_write_value_ = 0;
  std::int64_t crtc_write_due_ = 0;

  bool magnum_d7_ = false;

  std::int64_t frame_start_ = 0;
  int last_frame_cycles_ = 79872;
};

// A CPC .sna snapshot (versions 1-3; v3's MEMn chunks unpacked).
struct Machine::Snapshot {
  int version = 0;
  std::uint8_t a = 0, f = 0, b = 0, c = 0, d = 0, e = 0, h = 0, l = 0, r = 0, i = 0;
  bool iff1 = false, iff2 = false;
  std::uint16_t ix = 0, iy = 0, sp = 0, pc = 0;
  int interrupt_mode = 0;
  std::uint16_t af2 = 0, bc2 = 0, de2 = 0, hl2 = 0;
  std::uint8_t selected_pen = 0;
  std::array<std::uint8_t, 17> inks{};
  std::uint8_t rmr = 0, ram_config = 0, rom_select = 0;
  std::uint8_t crtc_selected = 0;
  std::array<std::uint8_t, 18> crtc_registers{};
  std::uint8_t ppi_a = 0, ppi_b = 0, ppi_c = 0, ppi_control = 0;
  std::uint8_t psg_selected = 0;
  std::array<std::uint8_t, 16> psg_registers{};
  std::vector<std::vector<std::uint8_t>> pages;  // 64K each
};

[[nodiscard]] bool is_sna(std::span<const std::uint8_t> data);
// Throws std::runtime_error on a malformed file.
[[nodiscard]] Machine::Snapshot read_sna(std::span<const std::uint8_t> data);

} // namespace vitrine::cores::cpc
