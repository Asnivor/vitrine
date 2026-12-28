// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/mame/act/victor9k_fdc.cpp and victor9k_fdc.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/victor9000/via_rest.h"
#include "devices/cpu/mcs48/mcs48.h"
#include "devices/io/via6522/via6522.h"
#include "devices/storage/floppy/formats/victor9000/victor_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace vitrine::cores::victor9000 {

// The Victor 9000's disk controller, a board of logic after Commodore's: a shift register and a ROM that turns bytes
// into GCR and back, three 6522s through which the processor works all of it, down to each phase of the stepping
// motors, and an 8048 that does nothing but keep the disks turning at the speed that each track wants.
class FloppyBoard {
public:
  struct Drive {
    std::shared_ptr<devices::VictorDisk> disk; // none: an open door
    bool motor = false;
    int track = 0;
    std::uint64_t steps = 0; // ever; not state
  };

  // `speed_program`: the 8048's. `code_table`: the GCR's ROM.
  FloppyBoard(std::span<const std::uint8_t> speed_program, std::span<const std::uint8_t> code_table);

  void reset();
  // A microsecond.
  void tick();

  // The three 6522s, by the select lines CS5, CS6 and CS7.
  [[nodiscard]] std::uint8_t read(int chip, int reg);
  void write(int chip, int reg, std::uint8_t value);
  [[nodiscard]] std::uint8_t peek(int chip, int reg) const { return vias_[static_cast<std::size_t>(chip)].peek(reg); }

  [[nodiscard]] bool interrupt() const;
  // A run of ones on the disk has gone on for long enough: this goes low.
  [[nodiscard]] bool sync_pin() const { return long_sync_pin_; }
  // A byte is ready, or wanted: the processor's TEST pin, which its WAIT instruction watches.
  [[nodiscard]] bool byte_ready() const { return byte_ready_; }
  [[nodiscard]] bool light(int drive) const;
  [[nodiscard]] bool turning() const { return drives_[0].motor || drives_[1].motor; }

  [[nodiscard]] std::array<Drive, 2>& drives() { return drives_; }
  [[nodiscard]] const std::array<Drive, 2>& drives() const { return drives_; }

  void sync_state(emu::StateArchive& archive);

private:
  // The 8048's pins.
  struct SpeedLink {
    FloppyBoard* board;
    [[nodiscard]] std::uint8_t port_in(int port) const { return board->speed_port_in(port); }
    void port_out(int port, std::uint8_t value) const { board->speed_port_out(port, value); }
    [[nodiscard]] static std::uint8_t bus_in() { return 0xFF; }
    void bus_out(std::uint8_t value) const { board->set_speed(value); }
    [[nodiscard]] bool t0() const { return board->spindles_[0].tachometer; }
    [[nodiscard]] bool t1() const { return board->spindles_[1].tachometer; }
    [[nodiscard]] static bool irq() { return false; }
  };

  struct Spindle {
    std::uint8_t level = 0;          // of the converter that sets its speed
    bool tachometer = false;
    std::int32_t tachometer_time = 0;
  };

  static constexpr std::size_t kMotors = 0;  // CS5: the motors' speeds and the steppers
  static constexpr std::size_t kLines = 1;   // CS6: the drives' lines
  static constexpr std::size_t kBytes = 2;   // CS7: the bytes

  [[nodiscard]] std::uint8_t speed_port_in(int port) const;
  void speed_port_out(int port, std::uint8_t value);
  void set_speed(std::uint8_t level);
  [[nodiscard]] static int turns(const Spindle& spindle); // a minute, times 100

  void run_spindle(std::size_t which);
  void run_disk();
  void clock_bit();
  void run_vias();
  void set_pins();
  void read_outputs();
  void step(std::size_t which, int phase);
  [[nodiscard]] std::uint8_t decoded() const;
  // An output's level, with the line pulled up where it is an input.
  [[nodiscard]] static std::uint8_t outputs(const devices::Via6522::Port& port) {
    return static_cast<std::uint8_t>(port.or_ | ~port.ddr);
  }

  std::array<std::uint8_t, 0x800> code_table_{};
  std::array<devices::Via6522, 3> vias_;
  std::array<ViaRest, 3> rests_;
  devices::Mcs48<SpeedLink> speed_;
  bool speed_held_ = true; // in reset
  int speed_wait_ = 0;     // microseconds left of its instruction
  std::uint8_t speed_port1_ = 0xFF;
  std::uint8_t speed_port2_ = 0xFF;

  std::array<Drive, 2> drives_;
  std::array<Spindle, 2> spindles_;
  std::array<std::uint8_t, 2> phases_{};
  std::size_t drive_ = 0;
  int side_ = 0;

  // The logic between the head and the bytes.
  std::int32_t bit_time_ = 0;
  std::array<std::uint32_t, 2> head_{}; // each disk's bit under it
  std::uint16_t read_shift_ = 0;
  std::uint16_t write_shift_ = 0;
  std::uint16_t code_address_ = 0;
  std::uint8_t code_ = 0;
  std::uint8_t bit_count_ = 0;
  std::uint8_t sync_bits_ = 0;
  std::uint8_t sync_bytes_ = 0;
  bool sync_pin_ = true;
  bool long_sync_pin_ = true;
  bool byte_pin_ = true;
  bool byte_ready_ = false;
};

} // namespace vitrine::cores::victor9000
