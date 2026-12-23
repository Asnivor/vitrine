// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ibmpc/cga.h"
#include "cores/ibmpc/disks.h"
#include "cores/ibmpc/firmware.h"
#include "cores/ibmpc/game_port.h"
#include "cores/ibmpc/keyboard.h"
#include "cores/ibmpc/mda.h"
#include "cores/ibmpc/serial_mouse.h"
#include "cores/ibmpc/time.h"
#include "devices/cpu/x87/x87.h"
#include "devices/io/i8237/i8237.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/i8259/i8259.h"
#include "devices/io/ins8250/ins8250.h"
#include "devices/io/ppi8255/ppi8255.h"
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

struct BoardConfig {
  Model model = Model::kPc5150;
  std::uint32_t ram_bytes = 0;
  bool monochrome = false; // an MDA or Hercules instead of a CGA
  bool hercules = false;
  Cga::Output cga_output = Cga::Output::kRgb;
  std::array<Disks::DriveType, Disks::kFloppyDrives> drives{};
  bool fixed_disk = false; // a WD1002A-WX1
  bool coprocessor = false;
  bool mouse = false;
  int joysticks = 0;
};

// Everything on a PC's or XT's system board and in its slots but the processor: memory, the chips and the ports.
//
// Time is the master clock's (time.h) and belongs to the processor's side, which sets it before each call. The timer
// is clocked as an event of every twelfth dot; everything else says when it next has something to do. The interrupt
// lines are levels that the processor's side samples after an event or a port access.
class Board final : public emu::Printer {
public:
  static constexpr std::uint32_t kAddressSpace = 1U << 20;
  static constexpr int kPageBits = 12;

  Board(const BoardConfig& config, RomSet roms, emu::ControllerDefinition& controller);

  void reset(std::int64_t time);
  void clear_memory();
  // What is only for show: the monochrome display's colour, and whether a composite one finds the burst in 80 columns.
  void set_display(Mda::Phosphor phosphor, bool text_color);
  void update_input(const emu::InputFrame& input);

  // ---- time ----
  [[nodiscard]] std::int64_t next_event() const { return next_event_; }
  void run_events(std::int64_t time);

  // ---- the processor's lines ----
  [[nodiscard]] bool interrupt() const { return pic_.interrupt(); }
  [[nodiscard]] bool nmi() const { return (nmi_mask_ & 0x80) != 0 && x87_ && x87_->error(); }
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
  // What a display adapter adds to a memory cycle that starts now.
  [[nodiscard]] int video_wait(std::uint32_t address, std::int64_t cycle_start, std::int64_t cpu_ticks) const;

  std::uint8_t read_port(std::uint16_t port, std::int64_t time);
  void write_port(std::uint16_t port, std::uint8_t value, std::int64_t time);

  // ---- DMA, whose clock is the processor's ----
  [[nodiscard]] devices::I8237A<>& dma() { return dma_; }
  void after_dma_clock();
  std::uint8_t dma_memory_read(int channel, std::uint16_t address);
  void dma_memory_write(int channel, std::uint16_t address, std::uint8_t value);
  std::uint8_t dma_device_read(int channel);
  void dma_device_write(int channel, std::uint8_t value);
  void dma_verify(int channel);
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
  [[nodiscard]] std::uint32_t fields() const { return monochrome_ ? monochrome_->fields() : color_->fields(); }
  [[nodiscard]] emu::VideoView video() const { return monochrome_ ? monochrome_->video() : color_->video(); }
  [[nodiscard]] Rational refresh_rate() const;
  [[nodiscard]] std::span<const std::int16_t> samples() const { return samples_; }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }

  [[nodiscard]] Keyboard& keyboard() { return keyboard_; }
  [[nodiscard]] Disks& disks() { return disks_; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::span<std::uint8_t> video_memory() {
    return monochrome_ ? monochrome_->memory() : color_->memory();
  }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kPages = kAddressSpace >> kPageBits;

  [[nodiscard]] int switches() const;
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
  void attach_fixed_disks();
  void update_serial_lines();
  std::uint8_t read_parallel(int port) const;
  void write_parallel(int port, std::uint8_t value);
  void map_memory(const RomSet& roms);

  BoardConfig config_;
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> rom_; // C0000h to the top
  std::array<const std::uint8_t*, kPages> read_pages_{};
  std::array<std::uint8_t*, kPages> write_pages_{};

  std::int64_t now_ = 0;
  std::int64_t next_event_ = 0;
  std::int64_t timer_event_ = 0;
  std::int64_t timer_output_event_ = kNever; // a change of the timer's outputs reaches the other chips
  std::int64_t video_event_ = 0;
  std::int64_t serial_event_ = kNever;
  std::int64_t serial_clocks_ = 0; // the serial port has run to here, in its own clocks
  std::int64_t coprocessor_event_ = kNever;
  std::int64_t printer_event_ = kNever; // the end of the acknowledge pulse

  bool refresh_clock_ = false; // the timer's output 1 as the refresh flip-flop has it

  Keyboard keyboard_;
  std::optional<SerialMouse> mouse_;
  GamePort game_port_;
  Disks disks_;
  std::optional<devices::XtFixedDisk> fixed_disk_;
  std::optional<Cga> color_;
  std::optional<Mda> monochrome_;
  devices::I8237A<> dma_;
  devices::I8253 timer_;
  devices::I8259 pic_;
  devices::Ppi8255<Board> ppi_{*this};
  devices::Ins8250 serial_{devices::Ins8250::Model::k8250};
  std::optional<devices::X87> x87_;
  bool coprocessor_busy_ = false;

  std::array<std::uint8_t, 4> pages_{};
  std::uint8_t nmi_mask_ = 0;
  std::uint8_t port_b_ = 0;
  std::uint8_t scan_code_ = 0;
  std::uint8_t printer_data_ = 0;
  std::uint8_t printer_control_ = 0;
  std::vector<std::uint8_t> printed_;
  bool polled_ = false;

  std::int64_t timer_ticks_ = 0; // since the frame began, for the sound
  bool speaker_ = false;
  devices::StereoSynth synth_{8192};
  std::span<const std::int16_t> samples_;
};

} // namespace vitrine::cores::ibmpc
