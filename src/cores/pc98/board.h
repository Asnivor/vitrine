// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) 1999-2025, NP2 developer team
// copyright-holders: Angelo Salese, Carl
// Derived from: MAME @ db241df3f0
//               src/mame/nec/pc9801.cpp and Neko Project II kai io/ (the ports, and what is wired to what)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/pc98/clock.h"
#include "cores/pc98/disks.h"
#include "cores/pc98/firmware.h"
#include "cores/pc98/keyboard.h"
#include "cores/pc98/model.h"
#include "cores/pc98/mouse.h"
#include "cores/pc98/sound_boards.h"
#include "cores/pc98/video.h"
#include "devices/io/i8237/i8237.h"
#include "devices/io/i8251/i8251.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/i8259/i8259.h"
#include "devices/io/mpu401/mpu401.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/io/upd4990a/upd4990a.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace vitrine::cores::pc98 {

// The processor, as the board sees it. Nothing here is called once a cycle: the processors reach the board's memory and
// ports directly.
class ProcessorHost {
public:
  virtual ~ProcessorHost() = default;
  virtual void set_interrupt(bool level) = 0;
  // What is behind some addresses has changed.
  virtual void refresh_pages() = 0;
  // The bus is somebody else's for that long.
  virtual void stall(std::int64_t ticks) = 0;
};

// Everything in the machine but its processor. Time is in ticks (clock.h). The processor calls advance_to() as it goes,
// which runs whichever devices have something to do by then: each says when its next event is, and is otherwise caught
// up when the program touches it.
class Board {
public:
  struct Options {
    Machine machine;
    std::uint32_t ram_bytes = 0xA0000; // with what is above 1 MB
    SoundKind sound = SoundKind::k26K;
    Video::Scan scan = Video::Scan::k24kHz;
    bool gdc_5mhz = false;
    bool eight_colours = false; // DIP switch 1-8
    bool midi = false;          // an MPU-PC98
    std::string clock_start;
    bool rom_basic = false; // the BX2 goes to BASIC when it finds no disk
  };

  Board(const Options& options, RomSet roms, emu::ControllerDefinition& controller);

  void attach(ProcessorHost& processor) { processor_ = &processor; }
  // Everything but the RAM's contents. `power`: the RAM too, and the memory switches' unlocking.
  void power_on();
  void reset();

  // ---- time ----
  [[nodiscard]] std::int64_t now() const { return now_; }
  [[nodiscard]] std::int64_t next_event() const { return next_event_; }
  void advance_to(std::int64_t time) {
    now_ = time;
    if (time >= next_event_) {
      run_events();
    }
  }
  // The host's frame: it ends with the picture's, or when it has gone on for too long.
  void begin_frame(const emu::InputFrame& input);
  [[nodiscard]] bool frame_over() const { return frame_over_; }
  std::span<const std::int16_t> end_frame();
  bool take_polled();
  // By port F0 or the processor's own shutdown: it is reset alone, and address line 20 is held low, as its ROM expects.
  void reset_processor();
  bool take_processor_reset();

  // ---- memory ----
  // Direct pointers for plain RAM and ROM, by the 4 KB page; null for the rest.
  [[nodiscard]] const std::uint8_t* read_page(std::uint32_t address) const;
  [[nodiscard]] std::uint8_t* write_page(std::uint32_t address);
  std::uint8_t read8(std::uint32_t address) {
    address = decode(address);
    return address < 0xA0000 ? ram_[address] : read_high8(address);
  }
  std::uint16_t read16(std::uint32_t address) {
    const std::uint32_t target = decode(address);
    if (target < 0x9FFFF) {
      return static_cast<std::uint16_t>(ram_[target] | ram_[target + 1] << 8);
    }
    return read_high16(address);
  }
  void write8(std::uint32_t address, std::uint8_t value) {
    address = decode(address);
    if (address < 0xA0000) {
      ram_[address] = value;
    } else {
      write_high8(address, value);
    }
  }
  void write16(std::uint32_t address, std::uint16_t value) {
    const std::uint32_t target = decode(address);
    if (target < 0x9FFFF) {
      ram_[target] = static_cast<std::uint8_t>(value);
      ram_[target + 1] = static_cast<std::uint8_t>(value >> 8);
    } else {
      write_high16(address, value);
    }
  }
  // How long an access waits beyond the processor's own cycle.
  [[nodiscard]] std::int64_t memory_wait(std::uint32_t address) const;
  [[nodiscard]] std::int64_t port_wait(int port) const;
  // Without the effects of a real access.
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const;
  void poke(std::uint32_t address, std::uint8_t value);

  // ---- ports ----
  std::uint8_t in8(int port);
  std::uint16_t in16(int port);
  void out8(int port, std::uint8_t value);
  void out16(int port, std::uint16_t value);

  // ---- interrupts and DMA ----
  std::uint8_t acknowledge_interrupt();
  [[nodiscard]] bool dma_active() const { return dma_.active(); }
  [[nodiscard]] bool dma_requests_bus() const { return dma_.hrq(); }
  void grant_dma(bool level) { dma_.set_hlda(level); }
  void clock_dma();

  std::uint8_t dma_memory_read(int channel, std::uint16_t address) { return read8(dma_address(channel, address)); }
  void dma_memory_write(int channel, std::uint16_t address, std::uint8_t value) {
    write8(dma_address(channel, address), value);
  }
  // The 80486DX's coprocessor has an error to report: interrupt 8.
  void coprocessor_error();

  std::uint8_t dma_device_read(int channel);
  void dma_device_write(int channel, std::uint8_t value);
  void dma_device_verify(int channel);
  void dma_end(int channel);

  // ---- parts the core shows to the host ----
  [[nodiscard]] Video& video() { return video_; }
  [[nodiscard]] const Video& video() const { return video_; }
  [[nodiscard]] Disks& disks() { return disks_; }
  [[nodiscard]] Keyboard& keyboard() { return keyboard_; }
  [[nodiscard]] std::vector<std::uint8_t>& ram() { return ram_; }
  [[nodiscard]] const Machine& machine() const { return options_.machine; }

  // Puts the switches where the start-up code of the later machines looks for them.
  void fill_battery_memory();
  [[nodiscard]] std::span<std::uint8_t> soft_switches() { return soft_switches_; }
  [[nodiscard]] std::span<const std::uint8_t> soft_switches() const { return soft_switches_; }
  // The MIDI interface, when one is fitted; its times are in ticks.
  [[nodiscard]] devices::Mpu401& midi() { return midi_; }

  void sync_state(emu::StateArchive& archive);

private:
  // The two 8255s of the main board. The printer's has nothing attached.
  struct SystemPorts {
    Board& board;
    void ppi_port_a_output(int) {}
    int ppi_port_a_input() const { return board.switches2_; }
    int ppi_port_b_input() const { return board.system_port_b(); }
    void ppi_port_c_output(int latch, bool lower_out, bool upper_out);
    int ppi_port_c_pins() const { return 0xFF; }
  };
  struct PrinterPorts {
    Board& board;
    void ppi_port_a_output(int) {}
    int ppi_port_a_input() const { return 0xFF; }
    int ppi_port_b_input() const { return board.printer_port_b(); }
    void ppi_port_c_output(int, bool, bool) {}
    int ppi_port_c_pins() const { return 0xFF; }
  };

  // Above F00000 the first megabyte's ROMs and video memory are seen again, which is where these processors start.
  [[nodiscard]] std::uint32_t decode(std::uint32_t address) const {
    address &= address_mask_;
    // The later processors reach 4 GB, and the top of the first 16 MB is still the same.
    const bool below_16mb = address_mask_ > 0xFFFFFF && address >= 0xFA0000 && address < 0x1000000;
    return address >= mirror_ || below_16mb ? address & 0xFFFFF : address;
  }
  [[nodiscard]] const std::uint8_t* rom_at(std::uint32_t address) const;
  std::uint8_t read_high8(std::uint32_t address);
  std::uint16_t read_high16(std::uint32_t address);
  void write_high8(std::uint32_t address, std::uint8_t value);
  void write_high16(std::uint32_t address, std::uint16_t value);
  static constexpr std::uint32_t kWindow = 0xB0000;
  static constexpr std::uint32_t kWindowBytes = 0x10000;
  [[nodiscard]] bool in_window(std::uint32_t address) const {
    return window_shown_ && address - kWindow < kWindowBytes;
  }
  // The PC-9821's 256-colour memory where all of it is seen at once, or null.
  [[nodiscard]] std::uint8_t* linear_graphics(std::uint32_t address) {
    const std::uint32_t block = address & 0xFFF80000;
    const bool there = options_.machine.pegc && (block == 0x00F00000 || block == 0xFFF00000) && video_.pegc().linear();
    return there ? video_.pegc().data() + (address & (Pegc::kBytes - 1)) : nullptr;
  }
  [[nodiscard]] const std::uint8_t* linear_graphics(std::uint32_t address) const {
    return const_cast<Board*>(this)->linear_graphics(address);
  }
  // The dots at A8000 and the registers at E0000, in 256-colour mode.
  std::uint16_t read_pegc(std::uint32_t address, bool word);
  void write_pegc(std::uint32_t address, std::uint16_t value, bool word);
  void set_a20(bool on);
  void set_default_soft_switches();
  void show_battery_memory();
  // Whether it is one of the later machines' own ports; and if so does it.
  bool read_late_port(int port, std::uint8_t& value);
  bool write_late_port(int port, std::uint8_t value);

  void run_events();
  void schedule();
  void catch_up_timer();
  void catch_up_serial();
  void update_beeper();
  // Before a command may change what the CD plays, or its position is asked for.
  void run_cd_audio();
  void update_requests();
  void update_dma_requests();
  void update_interrupt();

  // A transfer's address, with the page counted up behind it when port 29 lets it.
  std::uint32_t dma_address(int channel, std::uint16_t address);
  void write_dma_page(int port, std::uint8_t value);
  [[nodiscard]] int system_port_b() const;
  [[nodiscard]] int printer_port_b() const;
  [[nodiscard]] bool v30_running() const { return options_.machine.processor == Processor::V30; }

  Options options_;
  RomSet roms_;
  std::uint32_t address_mask_;
  std::uint32_t mirror_;
  std::int64_t timer_ticks_;
  std::uint8_t switches1_;
  std::uint8_t switches2_;
  std::vector<std::uint8_t> ram_;
  ProcessorHost* processor_ = nullptr;

  std::int64_t now_ = 0;
  std::int64_t next_event_ = 0;
  std::int64_t timer_time_ = 0;
  std::int64_t timer_event_ = 0;
  std::int64_t serial_event_ = INT64_MAX;
  std::int64_t frame_start_ = 0;
  std::uint32_t field_ = 0;
  bool frame_over_ = false;
  bool polled_ = false;
  bool processor_reset_ = false;
  bool a20_ = false;
  bool itf_shown_ = false;
  // 64 KB of the later machines' own at B0000, in place of the graphics when port 43F says so.
  std::vector<std::uint8_t> window_;
  bool window_shown_ = false;
  int overlay_ = -1; // which of the ROM's, if any
  std::array<std::uint8_t, 24> soft_switches_{};
  int soft_switch_bank_ = 0;
  // The PC-9821As's switches, a byte at a time through port 468 with an address that counts up.
  // 32 rows of 256: port 46C chooses the row, and port 468 goes along it. Seen from what the As's start-up code does.
  static constexpr std::size_t kSwitchRow = 256;
  std::array<std::uint8_t, 32 * kSwitchRow> hidden_switches_{};
  std::uint8_t hidden_switch_row_ = 0;
  std::uint8_t hidden_switch_column_ = 0;
  std::uint8_t dma_access_ = 0; // port 439; the start-up code takes 0 for a cold start
  bool nmi_enabled_ = false;
  bool interrupt_level_ = false;
  bool beeper_off_ = true;
  std::array<std::uint32_t, 4> dma_pages_{};
  std::array<std::uint8_t, 4> dma_banks_{}; // how far a page counts up: port 29

  CharacterGenerator characters_;
  Video video_;
  Keyboard keyboard_;
  Mouse mouse_;
  Sound sound_;
  Disks disks_;
  devices::I8259 master_pic_{true};
  devices::I8259 slave_pic_{false};
  devices::I8237A<> dma_;
  devices::I8253 timer_;
  devices::I8251 keyboard_link_;
  devices::I8251 serial_;
  devices::Upd4990a calendar_;
  devices::Mpu401 midi_{kTicksPerSecond};
  SystemPorts system_ports_{*this};
  PrinterPorts printer_ports_{*this};
  devices::Ppi8255<SystemPorts> system_ppi_{system_ports_};
  devices::Ppi8255<PrinterPorts> printer_ppi_{printer_ports_};
};

} // namespace vitrine::cores::pc98
