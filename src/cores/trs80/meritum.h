// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/trs80/meritum_disk.h"
#include "devices/io/i8251/i8251.h"
#include "devices/io/i8253/i8253.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <utility>

namespace vitrine::cores::trs80 {

// An 8255 as the Meritums use theirs: port A in and B out, in mode 0 or with mode 1's handshakes on port C.
class MeritumPort {
public:
  void reset() { *this = {}; }

  void write_control(std::uint8_t value);
  void write_b(std::uint8_t value);
  std::uint8_t read_a();
  [[nodiscard]] std::uint8_t read_b() const { return output_; }
  [[nodiscard]] std::uint8_t read_c() const;
  void write_c(std::uint8_t value) { latch_ = value; }

  // The other end: a byte put on port A, and the byte on port B taken.
  [[nodiscard]] bool input_full() const { return input_full_; }
  void strobe(std::uint8_t value);
  [[nodiscard]] bool output_full() const { return output_full_; }
  std::uint8_t acknowledge();

  // Port C's bit 7, which is pulled up until the port is set up.
  [[nodiscard]] bool top_line() const { return !configured_ || (latch_ & 0x80) != 0; }

  // Whether both ports are in mode 1.
  [[nodiscard]] bool handshakes() const { return (control_ & 0x24) == 0x24; }

  void sync_state(emu::StateArchive& archive);

private:
  std::uint8_t control_ = 0;
  std::uint8_t latch_ = 0;
  std::uint8_t input_ = 0;
  std::uint8_t output_ = 0;
  bool configured_ = false;
  bool input_full_ = false;
  bool output_full_ = false;
};

// What the Meritum I and II have beside a Model I: an 8253 (the serial clock, a timer and the NMI key's delay), an 8251
// for a serial printer, an 8255 for a parallel one, and on the II another to its disk unit.
class Meritum {
public:
  struct Events {
    std::function<void(bool)> non_maskable;
    std::function<void(bool)> interrupt;
    std::function<void(std::uint8_t)> print;
  };
  // Time comes in cycles of the processor, each of `dots_per_cycle` of the 10 MHz crystal.
  Meritum(int dots_per_cycle, Events events) : dots_per_cycle_(dots_per_cycle), events_(std::move(events)) {}

  // The Meritum II's disk unit.
  void connect(std::unique_ptr<MeritumDiskUnit> unit) { unit_ = std::move(unit); }
  void set_printer(bool fitted) { printer_ = fitted; }
  [[nodiscard]] bool disk_busy() const { return unit_ != nullptr && unit_->busy(); }

  void reset();
  void run(int cycles);
  [[nodiscard]] std::uint8_t read(std::uint8_t port);
  void write(std::uint8_t port, std::uint8_t value);
  void nmi_key(bool down);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kCounters = 3;

  void run_timer();
  void timer_clocks(int counter, int clocks);
  void update_gate();
  void run_ports();

  int dots_per_cycle_;
  Events events_;
  devices::I8253 timer_;
  devices::I8251 serial_;
  MeritumPort printer_port_;
  MeritumPort disk_port_;
  std::unique_ptr<MeritumDiskUnit> unit_;
  bool printer_ = false;

  std::int64_t pending_ = 0;                // dots the timer hasn't been given yet
  std::int64_t quiet_ = 0;                  // and how many until it may do something
  std::array<std::int32_t, kCounters> part_{}; // of a clock, in dots
  std::int64_t serial_clock_ = 0;
  std::int32_t interrupt_dots_ = 0;         // left of the monostable's pulse
  bool nmi_key_ = false;
};

} // namespace vitrine::cores::trs80
