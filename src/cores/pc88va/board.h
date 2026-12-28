// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Angelo Salese
// Derived from: MAME @ db241df3f0 src/mame/nec/pc88va.cpp (the memory map, the ports, and what is wired to what)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/pc88va/clock.h"
#include "cores/pc88va/disks.h"
#include "cores/pc88va/firmware.h"
#include "cores/pc88va/graphics_memory.h"
#include "cores/pc88va/keyboard.h"
#include "cores/pc88va/sgp.h"
#include "cores/pc88va/sound.h"
#include "cores/pc88va/video.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/i8259/i8259.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/io/upd4990a/upd4990a.h"
#include "devices/io/upd71071/upd71071.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::pc88va {

// Everything in the machine but the processor's core: the timers, the interrupt and the DMA controllers that share the
// uPD9002's chip are here too, at the addresses that the program gives them. Time is in ticks (clock.h). The processor
// calls advance_to() at each clock, which runs whichever devices have something to do by then: each says when its next
// event is, and is otherwise caught up when the program touches it.
class Board {
public:
  static constexpr std::size_t kSwitchBytes = 0x20;

  struct Options {
    std::uint32_t ram_bytes = 0xA0000;
    bool high_scan = true; // the 24.8 kHz monitor
    bool mouse = false;
    int mode = 1; // the system mode switch, as port 150 gives it
    std::string clock_start;
  };

  Board(const Options& options, RomSet roms, emu::ControllerDefinition& controller);

  // The RAM's contents too.
  void power_on();
  void reset();

  // ---- time ----
  [[nodiscard]] std::int64_t now() const { return now_; }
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

  // ---- the bus ----
  std::uint8_t read8(std::uint32_t address) {
    address &= 0xFFFFF;
    return address < ram_.size() ? ram_[address] : read_high(address);
  }
  void write8(std::uint32_t address, std::uint8_t value) {
    address &= 0xFFFFF;
    if (address < ram_.size()) {
      ram_[address] = value;
    } else {
      write_high(address, value);
    }
  }
  std::uint8_t in8(int port);
  void out8(int port, std::uint8_t value);
  void out16(int port, std::uint16_t value);
  // The clocks that an access waits, with those that the DMA controller has taken since the last.
  int take_waits(std::uint32_t address);

  // Without the effects of a real access.
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const;
  void poke(std::uint32_t address, std::uint8_t value);

  [[nodiscard]] bool interrupt() const { return interrupt_level_; }
  std::uint8_t acknowledge_interrupt();

  // ---- parts the core shows to the host ----
  [[nodiscard]] const Video& video() const { return video_; }
  [[nodiscard]] Disks& disks() { return disks_; }
  [[nodiscard]] Keyboard& keyboard() { return keyboard_; }
  [[nodiscard]] std::vector<std::uint8_t>& ram() { return ram_; }
  [[nodiscard]] std::vector<std::uint8_t>& text() { return text_; }
  [[nodiscard]] std::span<std::uint8_t> graphics() { return graphics_.bytes(); }
  // The memory switches, which a battery keeps.
  [[nodiscard]] std::span<std::uint8_t> switches();
  [[nodiscard]] std::span<const std::uint8_t> switches() const;

  void sync_state(emu::StateArchive& archive);

private:
  // The 8255 at 1C8 to 1CF: the switches, and what goes with the serial line.
  struct SystemPorts {
    Board& board;
    void ppi_port_a_output(int) {}
    int ppi_port_a_input() const { return 0xFF; }
    int ppi_port_b_input() const { return board.options_.high_scan ? 0xFF : 0xF7; }
    void ppi_port_c_output(int, bool, bool) { board.update_beeper(); }
    int ppi_port_c_pins() const { return 0xFF; }
  };

  // Which of the processor's own devices answers at a port, and with which register; the registers that say where they
  // are and which of them are on are at FFF0 to FFFF.
  enum class OnChip : std::uint8_t { None, Dma, Interrupts, Timer, Serial };
  struct OnChipPort {
    OnChip device = OnChip::None;
    int reg = 0;
  };
  [[nodiscard]] OnChipPort on_chip(int port) const;

  [[nodiscard]] int window_bank() const { return memory_map_ >> 8 & 15; }
  std::uint8_t read_high(std::uint32_t address);
  void write_high(std::uint32_t address, std::uint8_t value);
  // Where a byte above the RAM is, or null: the graphics memory in its four planes is not plain memory.
  [[nodiscard]] const std::uint8_t* high_byte(std::uint32_t address) const;
  void write_memory_map(int value);

  void run_events();
  void schedule();
  void catch_up_timer();
  [[nodiscard]] std::int64_t timer_ticks() const;
  void update_beeper();
  void run_dma();
  void update_requests();
  void update_interrupt();
  std::uint8_t read_on_chip(OnChipPort port);
  void write_on_chip(OnChipPort port, std::uint8_t value);

  Options options_;
  RomSet roms_;
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> text_;
  std::vector<std::uint8_t> user_characters_; // and the memory switches

  std::int64_t now_ = 0;
  std::int64_t next_event_ = 0;
  std::int64_t timer_time_ = 0;
  std::int64_t timer_event_ = 0;
  std::int64_t interval_time_ = INT64_MAX; // of general timer 3
  std::int64_t frame_start_ = 0;
  std::uint32_t field_ = 0;
  bool frame_over_ = false;
  bool polled_ = false;
  int waits_ = 0; // taken by the DMA controller

  int memory_map_ = 0x4100;                  // port 152
  std::array<std::uint8_t, 16> placement_{}; // FFF0 to FFFF
  std::uint8_t misc_control_ = 0;            // port 32
  std::uint8_t strobes_ = 0;                 // port 40
  std::uint8_t calendar_pins_ = 0;           // port 10
  std::uint8_t interval_control_ = 0;        // port 1A8
  bool started_ = false;                     // port 190: the start-up code has been here since power-on
  bool switches_writable_ = false;
  bool interrupt_level_ = false;

  GraphicsMemory graphics_;
  Video video_;
  Sgp sgp_;
  Keyboard keyboard_;
  Sound sound_;
  Disks disks_;
  devices::I8259 master_pic_{true};
  devices::I8259 slave_pic_{false};
  devices::Upd71071 dma_;
  devices::I8253 timer_{devices::I8253::Part::k8254};
  devices::Upd4990a calendar_;
  SystemPorts system_ports_{*this};
  devices::Ppi8255<SystemPorts> system_ppi_{system_ports_};
};

} // namespace vitrine::cores::pc88va
