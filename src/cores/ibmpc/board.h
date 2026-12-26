// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ibmpc/amstrad_system.h"
#include "cores/ibmpc/amstrad_video.h"
#include "cores/ibmpc/cga.h"
#include "cores/ibmpc/disks.h"
#include "cores/ibmpc/firmware.h"
#include "cores/ibmpc/game_port.h"
#include "cores/ibmpc/iga.h"
#include "cores/ibmpc/jr_keyboard_line.h"
#include "cores/ibmpc/jr_video.h"
#include "cores/ibmpc/keyboard.h"
#include "cores/ibmpc/m24_system.h"
#include "cores/ibmpc/m24_video.h"
#include "cores/ibmpc/mda.h"
#include "cores/ibmpc/serial_mouse.h"
#include "cores/ibmpc/sound_cards.h"
#include "cores/ibmpc/time.h"
#include "devices/cpu/x87/x87.h"
#include "devices/io/i8237/i8237.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/i8259/i8259.h"
#include "devices/io/ins8250/ins8250.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/nvram/nmc93c46/nmc93c46.h"
#include "devices/sound/pssj/pssj_dac.h"
#include "devices/sound/sn76489/sn76489.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/hard_disk/xt_fixed_disk/xt_fixed_disk.h"
#include "emu/core.h"
#include "emu/services.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::cores::ibmpc {

// The XT's hard disk adapters. IBM's is Xebec's, with either of its two ROMs. Later Soviet machines have one like it,
// and the 1982 ROM's program with drives of their own in the BIOS.
enum class FixedDiskAdapter : std::uint8_t { kNone, kIbm1982, kIbm1985, kWesternDigital, kInBios };

struct BoardConfig {
  Model model = Model::kPc5150;
  std::uint32_t ram_bytes = 0;
  bool monochrome = false; // an MDA or Hercules instead of a CGA; the PCjr and Tandy have their own video
  bool hercules = false;
  Cga::Output cga_output = Cga::Output::kRgb;
  std::array<Disks::DriveType, Disks::kFloppyDrives> drives{};
  FixedDiskAdapter fixed_disk = FixedDiskAdapter::kNone;
  bool coprocessor = false;
  bool mouse = false;
  int joysticks = 0;
  bool digital_joystick = false; // the Amstrads', in the keyboard
  int clock_year = 1987;
  Iga::Monitor iga_monitor = Iga::Monitor::kEnhanced; // the PC1640's
  bool iga_emulating = false;
  bool start_from_rom = false; // the later Tandys: DeskMate and not a diskette
  SoundCards::Config sound;
};

[[nodiscard]] BoardConfig board_config(const emu::SettingsValues& settings);

// Everything on the system board and in the slots but the processor: memory, the chips and the ports. The PC and XT are
// the pattern. The Tandy 1000 has a chip of its own in place of the 8255, the PCjr's sound, and video that shows the
// top of its memory. The PCjr shows the bottom of it, has neither DMA nor a keyboard interface, and its diskette, sound
// and serial ports are at other addresses. The later Tandys have more in their chips: the ROM in pages, a converter for
// sound, and settings in an EEPROM; Tandy286Board adds what the two with an 80286 need.
//
// Time is the master clock's (time.h) and belongs to the processor's side, which sets it before each call. The timer
// is clocked as an event of every twelfth dot; everything else says when it next has something to do. The interrupt
// lines are levels that the processor's side samples after an event or a port access.
class Board : public emu::Printer, public emu::SaveRam {
public:
  static constexpr std::uint32_t kAddressSpace = 1U << 20;
  static constexpr int kPageBits = 12;

  Board(const BoardConfig& config, RomSet roms, emu::ControllerDefinition& controller);

  void reset(std::int64_t time);
  void clear_memory();
  // What is only for show: the monochrome display's colour, and whether a composite one finds the burst in 80 columns.
  void set_display(Mda::Phosphor phosphor, bool text_color);
  // How long a clock of the processor's lasts: a Tandy's programs can change it.
  [[nodiscard]] std::int64_t processor_ticks() const { return processor_ticks_; }
  // The machine starts afresh when a cartridge goes in or comes out.
  bool take_reset() { return disks_.take_cartridge_change(); }
  Board(const Board&) = delete;
  Board& operator=(const Board&) = delete;
  // The program has asked for a reset, which leaves the memory as it is.
  [[nodiscard]] bool reset_requested() const { return reset_requested_; }
  void update_input(const emu::InputFrame& input);

  // ---- time ----
  [[nodiscard]] std::int64_t next_event() const { return next_event_; }
  void run_events(std::int64_t time);

  // ---- the processor's lines ----
  [[nodiscard]] bool interrupt() const { return pic_.interrupt(); }
  [[nodiscard]] bool nmi() const {
    return (nmi_mask_ & 0x80) != 0 && (keyboard_latch_ || coprocessor_failed_ || (x87_ && x87_->error()));
  }
  [[nodiscard]] bool coprocessor_busy() const { return coprocessor_busy_; }
  std::uint8_t acknowledge_interrupt() { return pic_.inta(); }
  void escape(std::uint8_t opcode, std::uint8_t modrm, std::uint32_t address, std::uint32_t instruction,
              std::int64_t time);

  // ---- memory: a page's bytes where they can be had directly, or else nothing ----
  [[nodiscard]] const std::uint8_t* read_page(std::uint32_t address) const { return read_pages_[address >> kPageBits]; }
  [[nodiscard]] std::uint8_t* write_page(std::uint32_t address) const { return write_pages_[address >> kPageBits]; }
  std::uint8_t read_memory(std::uint32_t address, std::int64_t time);
  void write_memory(std::uint32_t address, std::uint8_t value, std::int64_t time);
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const;
  void poke(std::uint32_t address, std::uint8_t value);
  // What a display adapter or a narrower bus adds to a memory cycle that starts now, in the processor's clocks.
  [[nodiscard]] int memory_wait(std::uint32_t address, std::int64_t cycle_start, bool word) const {
    return shared_pages_[address >> kPageBits] ? shared_wait(address, cycle_start, word) : memory_waits_;
  }
  [[nodiscard]] int port_wait(std::uint32_t port, bool write, bool word) const;
  // How long READY is low from the third clock of a DMA cycle.
  [[nodiscard]] int dma_waits() const { return dma_waits_; }

  std::uint8_t read_port(std::uint16_t port, std::int64_t time);
  void write_port(std::uint16_t port, std::uint8_t value, std::int64_t time);

  // ---- DMA, whose clock is the processor's ----
  [[nodiscard]] devices::I8237A<>& dma() { return dma_; }
  void after_dma_clock();
  std::uint8_t dma_memory_read(int channel, std::uint16_t address);
  void dma_memory_write(int channel, std::uint16_t address, std::uint8_t value);
  std::uint8_t dma_device_read(int channel);
  void dma_device_write(int channel, std::uint8_t value);
  void dma_device_verify(int channel);
  void dma_end(int channel);

  // ---- the 8255 ----
  void ppi_port_a_output(int) {}
  int ppi_port_a_input();
  int ppi_port_b_input() { return port_b_; }
  void ppi_port_b_output(int value);
  void ppi_port_c_output(int, bool, bool) {}
  int ppi_port_c_pins();

  // ---- the frame ----
  void begin_frame();
  void end_frame(std::int64_t time);
  [[nodiscard]] bool polled() const { return polled_; }
  [[nodiscard]] std::uint32_t fields() const {
    return amstrad_video_ ? amstrad_video_->fields()
           : iga_         ? iga_->fields()
           : m24_video_   ? m24_video_->fields()
           : jr_          ? jr_->fields()
           : monochrome_  ? monochrome_->fields()
                          : color_->fields();
  }
  [[nodiscard]] emu::VideoView video() const {
    return amstrad_video_ ? amstrad_video_->video()
           : iga_         ? iga_->video()
           : m24_video_   ? m24_video_->video()
           : jr_          ? jr_->video()
           : monochrome_  ? monochrome_->video()
                          : color_->video();
  }
  [[nodiscard]] Rational refresh_rate() const;
  [[nodiscard]] std::span<const std::int16_t> samples() const { return samples_; }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }

  [[nodiscard]] bool keeps_settings() const { return eeprom_.has_value() || amstrad_system_.has_value(); }
  [[nodiscard]] std::string save_ram_name() const override {
    return amstrad_system_                         ? "AmstradPC-clock"
           : config_.model == Model::kTandy1000Tl  ? "Tandy1000TL-eeprom"
           : config_.model == Model::kTandy1000Sl2 ? "Tandy1000SL-eeprom"
                                                   : "Tandy1000HX-eeprom";
  }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override;
  void load_save_ram(std::span<const std::uint8_t> data) override;

  [[nodiscard]] Keyboard& keyboard() { return keyboard_; }
  [[nodiscard]] Disks& disks() { return disks_; }
  [[nodiscard]] SoundCards& sound_cards() { return cards_; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::span<std::uint8_t> video_memory() {
    return amstrad_video_ ? amstrad_video_->memory()
           : iga_         ? iga_->memory()
           : m24_video_   ? m24_video_->memory()
           : jr_          ? std::span(ram_).subspan(video_base_)
           : monochrome_  ? monochrome_->memory()
                          : color_->memory();
  }

  void sync_state(emu::StateArchive& archive);

protected:
  static constexpr std::size_t kPages = kAddressSpace >> kPageBits;

  [[nodiscard]] bool pcjr() const { return config_.model == Model::kPcjr; }
  [[nodiscard]] bool tandy() const { return is_tandy(config_.model); }
  [[nodiscard]] bool later_tandy() const { return is_later_tandy(config_.model); }
  [[nodiscard]] int switches() const;
  [[nodiscard]] std::int64_t display_wait(std::uint32_t address, std::int64_t cycle_start) const;
  [[nodiscard]] bool has_memory_register() const { return is_es(config_.model) && config_.model != Model::kEs1840; }
  [[nodiscard]] bool has_characters_at(std::uint32_t address) const;
  [[nodiscard]] int shared_wait(std::uint32_t address, std::int64_t cycle_start, bool word) const;
  [[nodiscard]] std::uint32_t dma_address(int channel, std::uint16_t address) const {
    return static_cast<std::uint32_t>(pages_[static_cast<std::size_t>(channel)]) << 16 | address;
  }
  void run_timer();
  void run_video();
  void run_disks();
  void run_fixed_disk();
  void run_serial();
  void run_keyboard();
  void schedule();
  void pass_timer_outputs();
  void update_speaker();
  void update_fixed_disk_lines();
  void run_sound_cards();
  void update_shared_requests();
  void attach_fixed_disks();
  void update_serial_lines();
  std::uint8_t read_parallel(int port);
  void write_parallel(int port, std::uint8_t value);
  void map_memory();
  void map_cartridges();
  // Where in ram_ a byte is, with the PCjr's and the Tandy's ways of finding it; kNowhere if there is none.
  [[nodiscard]] std::size_t ram_place(std::uint32_t address) const;
  [[nodiscard]] std::array<std::uint16_t, devices::Nmc93c46::kWords> factory_settings() const;
  [[nodiscard]] std::size_t shared_place(std::uint32_t address) const;
  void run_tone(std::int64_t time);
  void run_amstrad_clock();
  [[nodiscard]] std::uint8_t read_amstrad_port(int port);
  void write_amstrad_port(int port, std::uint8_t value);
  void note_read(int port);
  void run_m24();
  [[nodiscard]] std::uint8_t read_m24_port(int port);
  void write_m24_port(int port, std::uint8_t value);
  void write_tandy_port(int port, std::uint8_t value);
  void write_jr_port_b(std::uint8_t value);
  [[nodiscard]] std::uint8_t read_tandy_port(int port);
  void set_tandy_speed(bool fast);
  void update_waits();
  // The later Tandys: ports whose address has all its sixteen bits, the converter, and the ROM's page.
  [[nodiscard]] std::uint8_t read_control_port(int port) const;
  void write_control_port(int port, std::uint8_t value);
  void run_converter();
  [[nodiscard]] bool planar_answers(int port) const;
  [[nodiscard]] const std::uint8_t* paged_rom(std::uint32_t address) const;
  [[nodiscard]] int jr_port_c();
  void write_jr_diskette(std::uint8_t value);

  BoardConfig config_;
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> rom_;         // C0000h to the top
  std::vector<std::uint8_t> system_roms_; // the same without cartridges, or all the pages of a later Tandy's
  std::size_t video_base_ = 0;            // where in ram_ the video of a PCjr or Tandy begins
  std::array<const std::uint8_t*, kPages> read_pages_{};
  std::array<std::uint8_t*, kPages> write_pages_{};
  std::array<bool, kPages> shared_pages_{}; // memory that the display uses too, and makes the processor wait for

  std::int64_t now_ = 0;
  std::int64_t next_event_ = 0;
  std::int64_t timer_event_ = 0;
  std::int64_t timer_period_ = kTimerTicks;  // not state
  std::int64_t timer_output_event_ = kNever; // a change of the timer's outputs reaches the other chips
  std::int64_t video_event_ = 0;
  std::int64_t serial_event_ = kNever;
  std::int64_t serial_clocks_ = 0; // the serial port has run to here, in its own clocks
  std::int64_t coprocessor_event_ = kNever;
  std::int64_t printer_event_ = kNever;        // the end of the acknowledge pulse
  std::int64_t keyboard_ready_event_ = kNever; // the end of a code on the PCjr's keyboard line
  std::int64_t watchdog_event_ = kNever;
  std::int64_t processor_ticks_ = kProcessor477;

  std::uint8_t memory_board_ = 0x0C; // the ES-1841's: read and written, with its banks in their places
  bool refresh_clock_ = false; // the timer's output 1 as the refresh flip-flop has it
  int dma_waits_ = 0;          // these two follow from the processor's speed
  int memory_waits_ = 0;

  Keyboard keyboard_;
  std::optional<SerialMouse> mouse_;
  GamePort game_port_;
  Disks disks_;
  std::optional<devices::XtFixedDisk> fixed_disk_;
  std::optional<Cga> color_;
  std::optional<Mda> monochrome_;
  std::optional<JrVideo> jr_;
  std::optional<AmstradVideo> amstrad_video_;
  std::optional<Iga> iga_;
  std::optional<M24Video> m24_video_;
  std::optional<M24System> m24_;
  std::optional<AmstradSystem> amstrad_system_;
  JrKeyboardLine jr_keyboard_;
  std::optional<devices::Sn76489> tone_;
  std::optional<devices::Nmc93c46> eeprom_;
  std::optional<devices::PssjDac> converter_;
  devices::I8237A<> dma_;
  devices::I8253 timer_;
  devices::I8259 pic_;
  devices::Ppi8255<Board> ppi_{*this};
  devices::Ins8250 serial_{devices::Ins8250::Model::k8250};
  std::optional<devices::X87> x87_;
  bool coprocessor_busy_ = false;
  bool coprocessor_failed_ = false; // the 80287's error, until a port is written

  std::array<std::uint8_t, 4> pages_{};
  std::uint8_t nmi_mask_ = 0;
  std::uint8_t port_b_ = 0;
  std::uint8_t scan_code_ = 0;
  bool keyboard_taken_ = true;    // the Amstrads: the last code has been read
  bool keyboard_latch_ = false;   // the PCjr: a code has begun
  bool watchdog_expired_ = false; // the PCjr's diskette timer
  std::uint8_t jr_diskette_ = 0;  // and its register
  bool option_ = true;            // the PC1640's printer port: one of two switches, or that this isn't a PC1512
  std::uint8_t tandy_port_c_ = 0;
  // Where its video memory is among the rest, and in bit 0 that it is off: A0h, or on the later ones FFE8h.
  std::uint8_t tandy_control_ = 0;
  std::uint8_t planar_control_ = 0xFF;              // 65h: which of the board's own chips answer
  std::array<std::uint8_t, 4> system_controls_{};   // FFE8h to FFEBh
  std::array<std::uint8_t, 2> processor_control_{}; // 68h and 69h of those with an 80286
  bool map_changed_ = false;
  std::uint8_t printer_data_ = 0;
  std::uint8_t printer_control_ = 0;
  bool printer_request_ = false;
  std::vector<std::uint8_t> printed_;
  bool polled_ = false;
  bool reset_requested_ = false;

  std::int64_t sound_start_ = 0; // when the frame's sound began
  std::int64_t tone_event_ = 0;  // the sound chip has run to here
  bool speaker_ = false;
  devices::StereoSynth synth_{8192};
  SoundCards cards_;
  std::span<const std::int16_t> samples_;
};

} // namespace vitrine::cores::ibmpc
