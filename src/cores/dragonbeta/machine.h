// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) Nathan Woods (MAME's driver)
// Derived from: MAME @ db241df3f0
//               src/mame/trs/dgn_beta.cpp, dgn_beta_m.cpp and dgn_beta_v.cpp (BSD-3-Clause): the memory map,
// the page registers, the PIAs' wiring, the keyboard's shift registers and the text attributes.
// Modifications and the rest: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/cpu/m6809/m6809.h"
#include "devices/io/mc6821/pia6821.h"
#include "devices/io/mos6551/mos6551.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/floppy/controllers/fdc_host.h"
#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/video/crtc6845/crtc6845.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::cores::dragonbeta {

struct Config {
  int ram_kb = 256;
  bool printer = false;                     // one on the parallel port
  std::vector<std::uint8_t> boot_rom;       // 16K, at the top of the megabyte
  std::vector<std::uint8_t> character_rom;  // 8K: two sets of 256 characters, 16 bytes each
};

class Machine;

// One of the two processors' way to the bus they share: every call is one cycle.
struct CpuLink {
  Machine* machine = nullptr;
  int which = 0;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  void instruction_start(std::uint16_t pc);
  void interrupt_taken(std::uint16_t vector);
};
using Cpu = devices::M6809<CpuLink>;

struct CrtcListener {
  Machine* machine = nullptr;
  void crtc_hsync_on();
  void crtc_hsync_off() {}
  void crtc_vsync_on();
  void crtc_vsync_off();
  void crtc_hsync_final_character() {}
  int crtc_split_address(int, int) { return -1; }
  [[nodiscard]] bool crtc_has_split() const { return false; }
};
using Crtc = devices::Crtc6845<CrtcListener>;

// The Dragon Beta, or Dragon 128 (docs/dragonbeta.md).
class Machine final : devices::FdcHost {
public:
  // The dot clock: a processor's cycle is 7 of them (2 MHz), a character of the 6845's 16 or 8.
  static constexpr std::int64_t kTickHz = 14'000'000;
  static constexpr int kCpuTicks = 7;
  static constexpr int kLineTicks = 896;
  static constexpr int kFrameTicks = kLineTicks * 312;  // what the boot ROM and OS-9 set the 6845 to: 50.08 Hz

  // The picture kept: in dots across, and two rows a line, so that an interlaced screen's two fields have theirs.
  static constexpr int kPictureWidth = 704;
  static constexpr int kPictureHeight = 576;
  static constexpr int kPictureLeft = 144;  // dots from the start of the horizontal sync to the first one kept
  static constexpr int kPictureTop = 23;    // lines from the start of the vertical sync to the first one kept

  static constexpr int kDrives = 2;
  static constexpr int kKeyRows = 10;

  explicit Machine(Config config);
  ~Machine() override = default;
  Machine(const Machine&) = delete;
  Machine& operator=(const Machine&) = delete;

  [[nodiscard]] const Config& config() const { return config_; }

  // ---- running ----
  // One field: to the next vertical sync, at an instruction's end.
  void execute_frame(bool render);
  [[nodiscard]] std::int64_t ticks() const { return now_; }
  [[nodiscard]] int last_frame_ticks() const { return last_frame_ticks_; }
  [[nodiscard]] std::span<const std::int16_t> end_audio_frame();
  void power_on();
  void reset_button();

  // ---- input, set before each frame ----
  void clear_keys() { keys_.fill(0x7F); }
  void press_key(int row, int bit) {
    auto& keys = keys_[static_cast<std::size_t>(row)];
    keys = static_cast<std::uint8_t>(keys & ~(1 << bit));
  }
  bool input_read = false;  // the keyboard was looked at in this frame (else a lag frame)

  // ---- media ----
  void insert_disk(int drive, std::shared_ptr<devices::FluxDisk> disk);
  [[nodiscard]] const devices::FloppyDrive& drive(int number) const {
    return drives_[static_cast<std::size_t>(number)];
  }
  [[nodiscard]] bool disk_active() const { return fdc.busy(); }
  [[nodiscard]] int selected_drive() const { return fdc.selected_drive(); }

  // What was printed in the frame (emu::Printer; its room is set aside, and it is not state).
  std::vector<std::uint8_t> printed;
  static constexpr std::size_t kPrintedRoom = 4096;

  void set_volume(int volume);
  [[nodiscard]] const std::vector<std::uint32_t>& picture() const { return picture_; }

  void sync_state(emu::StateArchive& ar);

  // ---- the bus ----
  std::uint8_t cpu_read(int which, std::uint16_t address);
  void cpu_write(int which, std::uint16_t address, std::uint8_t value);
  void instruction_start(int which, std::uint16_t pc);
  void interrupt_taken(int which);
  // The processors' view of an address, without a read's side effects; and a write to it where it has RAM.
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const;
  void poke_ram(std::uint16_t address, std::uint8_t value);

  // ---- the 6845's lines ----
  void on_hsync();
  void on_vsync(bool on);

  CpuLink main_link, dma_link;
  Cpu cpu;      // runs the system and its programs
  Cpu dma_cpu;  // moves the disk's bytes; the first one tells it to with its HALT and NMI
  devices::Pia6821 pia0, pia1, pia2;
  devices::Mos6551 acia;
  devices::Wd1772 fdc;  // a WD2797
  CrtcListener crtc_listener;
  Crtc crtc;
  devices::StereoSynth synth;
  std::vector<std::uint8_t> ram;

  // Tools, not state: the main processor's instructions (and whether each is an interrupt handler's first), both
  // processors' writes to the input and output registers, and the main one's data reads and writes.
  std::function<void(std::uint16_t, bool)> step_hook;
  std::function<void(std::uint16_t, std::uint8_t)> io_write_hook;
  std::function<void(std::uint64_t, bool)> mem_access_hook;

private:
  static constexpr int kPages = 16;
  static constexpr int kTasks = 16;

  // ---- time ----
  void begin_cycle(int which);
  void advance_to(std::int64_t time);
  void tick_crtc();
  void clock_fdc(int ticks);
  void fdc_catch_up();

  // ---- the registers at &FC00 to &FEFF ----
  std::uint8_t read_io(std::uint16_t address);
  void write_io(std::uint16_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t peek_io(std::uint16_t address) const;
  void reset_chips();
  void pia0_changed();
  void pia1_changed();
  void pia2_changed();
  void run_pia_events();
  void printer_strobe(bool level);
  void update_interrupts();

  // ---- memory ----
  void update_map();
  [[nodiscard]] const std::uint8_t* page_for_reading(std::uint8_t page) const;
  [[nodiscard]] int selected_task() const { return pia2.value_a() & 0x0F; }

  // ---- the keyboard ----
  void clock_row_shifter();
  void clock_key_shifter();
  [[nodiscard]] std::uint8_t selected_row() const;
  void update_keyboard_inputs();

  // ---- the picture ----
  void draw_character();
  void draw_text(std::uint8_t* dots, int count) const;
  void draw_graphics(std::uint8_t* dots, int count) const;
  void colour_picture();

  void on_fdc_interrupt(bool on) override;
  void on_fdc_data_request(bool on) override;

  Config config_;
  std::array<devices::FloppyDrive, kDrives> drives_;

  // time, in ticks since power-on: the machine's, and each processor's
  std::int64_t now_ = 0;
  std::array<std::int64_t, 2> cpu_time_{};
  std::int64_t frame_start_ = 0;
  std::int64_t character_at_ = 0;  // when the 6845's present character began
  int fetched_vma_ = 0;            // the address of the one before it
  bool half_line_ = false;         // the field began in the middle of a line
  int last_frame_ticks_ = kFrameTicks;
  bool field_done_ = false;
  bool render_ = true;
  int fdc_pending_ = 0;  // ticks not yet given to an idle controller

  // the page registers: 16 for each of 16 tasks, and what they come to
  std::array<std::uint8_t, kPages * kTasks> pages_{};
  std::array<const std::uint8_t*, kPages> read_page_{};
  std::array<std::uint8_t*, kPages> write_page_{};  // null: no RAM there

  // the keyboard: its keys (a row's bits are low when they are down), and the two shift registers that read it
  std::array<std::uint8_t, kKeyRows> keys_{};
  unsigned row_shifter_ = 0;
  std::uint8_t key_shifter_ = 0;
  bool key_bit_ = false;
  bool row_clock_ = false, key_clock_ = false;  // CB2 and PB4 as last seen

  // the printer: its strobe as last seen, and when it has taken the byte
  bool strobe_ = true;
  std::int64_t printer_ready_at_ = devices::Pia6821::kNever;

  bool dma_nmi_line_ = true;
  bool data_request_ = false;
  std::uint8_t disk_lines_ = 0;  // PIA1's drive and density as last given to the controller

  // the picture
  std::array<std::uint8_t, 4> colour_map_{};
  std::int64_t line_start_ = 0;  // when the horizontal sync began
  int line_ = 0;                 // lines since the vertical sync began
  bool interlaced_ = false;      // interlace sync and video: each field draws its own rows
  int flash_count_ = 0;
  bool flash_ = false;
  std::vector<std::uint8_t> colours_;
  std::vector<std::uint32_t> picture_;

  int volume_ = 75;
  bool beeper_ = false;
  int sound_level_ = 0;

  bool interrupt_pending_ = false;  // for step_hook (not state)
};

} // namespace vitrine::cores::dragonbeta
