// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Robbbert
// Derived from: MAME @ db241df3f0 src/mame/trs/meritum.cpp (the ports, the timer's clocks and what its outputs drive)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/trs80/meritum.h"

#include <algorithm>
#include <climits>
#include <span>

namespace vitrine::cores::trs80 {
namespace {

// Port C's handshake lines in mode 1, with A in and B out.
constexpr std::uint8_t kReadyToWrite = 0x01;  // INTR B
constexpr std::uint8_t kOutputEmpty = 0x02;   // OBF B, low while a byte waits
constexpr std::uint8_t kOutputEnable = 0x04;  // its interrupt's enable
constexpr std::uint8_t kByteWaiting = 0x08;   // INTR A
constexpr std::uint8_t kInputEnable = 0x10;
constexpr std::uint8_t kInputFull = 0x20;     // IBF A

// The counters' clocks, in dots of the 10 MHz crystal: 2 MHz, 1 MHz and the processor's own (here 0).
constexpr std::array<int, 3> kClockDots = {5, 10, 0};
constexpr int kSerialCounter = 0;
constexpr int kInterruptCounter = 1;
constexpr int kNmiCounter = 2;
// The monostable that makes the timer's interrupt a pulse. Its length wasn't found: 25 us, longer than any instruction.
constexpr int kInterruptDots = 250;

} // namespace

// ---- the 8255 ----

void MeritumPort::write_control(std::uint8_t value) {
  if ((value & 0x80) != 0) {
    control_ = value;
    configured_ = true;
    latch_ = 0;
    output_ = 0;
    input_full_ = false;
    output_full_ = false;
    return;
  }
  const auto bit = static_cast<std::uint8_t>(1 << ((value >> 1) & 7));
  latch_ = static_cast<std::uint8_t>((value & 1) != 0 ? latch_ | bit : latch_ & ~bit);
}

void MeritumPort::write_b(std::uint8_t value) {
  output_ = value;
  output_full_ = true;
}

std::uint8_t MeritumPort::read_a() {
  input_full_ = false;
  return input_;
}

std::uint8_t MeritumPort::read_c() const {
  if (!handshakes()) {
    constexpr std::uint8_t kLowerIn = 0x01;
    constexpr std::uint8_t kUpperIn = 0x08;
    const int inputs = ((control_ & kUpperIn) != 0 ? 0xF0 : 0) | ((control_ & kLowerIn) != 0 ? 0x0F : 0);
    return static_cast<std::uint8_t>(configured_ ? (latch_ & ~inputs) | inputs : 0xFF);
  }
  int lines = latch_ & (0xC0 | kOutputEnable | kInputEnable);
  if (!output_full_) {
    lines |= kOutputEmpty | ((latch_ & kOutputEnable) != 0 ? kReadyToWrite : 0);
  }
  if (input_full_) {
    lines |= kInputFull | ((latch_ & kInputEnable) != 0 ? kByteWaiting : 0);
  }
  return static_cast<std::uint8_t>(lines);
}

void MeritumPort::strobe(std::uint8_t value) {
  input_ = value;
  input_full_ = true;
}

std::uint8_t MeritumPort::acknowledge() {
  output_full_ = false;
  return output_;
}

void MeritumPort::sync_state(emu::StateArchive& archive) {
  archive.sync("control", control_);
  archive.sync("latch", latch_);
  archive.sync("input", input_);
  archive.sync("output", output_);
  archive.sync("configured", configured_);
  archive.sync("input_full", input_full_);
  archive.sync("output_full", output_full_);
}

// ---- the board ----

void Meritum::reset() {
  timer_.reset();
  serial_.reset();
  printer_port_.reset();
  disk_port_.reset();
  if (unit_) {
    unit_->reset();
  }
  pending_ = 0;
  quiet_ = 0;
  part_.fill(0);
  serial_clock_ = 0;
  interrupt_dots_ = 0;
  events_.interrupt(false);
  events_.non_maskable(false);
  timer_.gate(kSerialCounter, true);
  timer_.gate(kInterruptCounter, true);
  update_gate();
}

void Meritum::run(int cycles) {
  pending_ += static_cast<std::int64_t>(cycles) * dots_per_cycle_;
  if (interrupt_dots_ > 0) {
    interrupt_dots_ -= cycles * dots_per_cycle_;
    if (interrupt_dots_ <= 0) {
      events_.interrupt(false);
    }
  }
  if (pending_ > quiet_) {
    run_timer();
  }
  if (unit_) {
    unit_->run(cycles);
    run_ports();
  }
}

void Meritum::run_timer() {
  const std::int64_t dots = pending_;
  pending_ = 0;
  quiet_ = INT_MAX;
  for (int counter = 0; counter < kCounters; ++counter) {
    const auto at = static_cast<std::size_t>(counter);
    const int clock = kClockDots[at] != 0 ? kClockDots[at] : dots_per_cycle_;
    const std::int64_t total = part_[at] + dots;
    part_[at] = static_cast<std::int32_t>(total % clock);
    timer_clocks(counter, static_cast<int>(total / clock));
    const std::int64_t quiet = static_cast<std::int64_t>(timer_.quiet_clocks(counter)) * clock - part_[at];
    quiet_ = std::min(quiet_, std::max<std::int64_t>(quiet, 0));
  }
  serial_.run_to(serial_clock_);
  const int sent = serial_.take_sent();
  if (sent >= 0 && printer_) {
    events_.print(static_cast<std::uint8_t>(sent));
  }
}

void Meritum::timer_clocks(int counter, int clocks) {
  while (clocks > 0) {
    const int quiet = std::min(clocks, timer_.quiet_clocks(counter));
    if (quiet > 0) {
      timer_.skip(counter, quiet);
      clocks -= quiet;
      continue;
    }
    const bool before = timer_.output(counter);
    timer_.clock(counter);
    --clocks;
    const bool after = timer_.output(counter);
    if (before == after) {
      continue;
    }
    if (counter == kSerialCounter) {
      serial_clock_ += after ? 0 : 1;
    } else if (counter == kNmiCounter) {
      events_.non_maskable(after);
    } else if (after) {
      interrupt_dots_ = kInterruptDots;
      events_.interrupt(true);
    }
  }
}

// The NMI key lets the third counter run, and its end is the NMI: the key must be down for the 26 ms the ROM gives it.
void Meritum::update_gate() { timer_.gate(kNmiCounter, printer_port_.top_line() || nmi_key_); }

void Meritum::nmi_key(bool down) {
  if (down != nmi_key_) {
    run_timer();
    nmi_key_ = down;
    update_gate();
    quiet_ = 0;
  }
}

void Meritum::run_ports() {
  if (disk_port_.output_full()) {
    unit_->receive(disk_port_.acknowledge());
  }
  if (!disk_port_.input_full() && unit_->has_byte()) {
    disk_port_.strobe(unit_->take());
  }
}

std::uint8_t Meritum::read(std::uint8_t port) {
  constexpr std::uint8_t kNothing = 0xFF;
  switch (port) {
  case 0xF0:
    return unit_ ? disk_port_.read_a() : kNothing;
  case 0xF1:
    return unit_ ? disk_port_.read_b() : kNothing;
  case 0xF2:
    return unit_ ? disk_port_.read_c() : kNothing;
  case 0xF4:
    return printer_port_.read_a();
  case 0xF5:
    return printer_port_.read_b();
  case 0xF6: {
    // the Meritum I's printer says on bit 0 that it is ready
    const bool absent = !printer_ && !printer_port_.handshakes();
    return static_cast<std::uint8_t>(printer_port_.read_c() & (absent ? 0xFE : 0xFF));
  }
  case 0xF8:
  case 0xF9:
  case 0xFA:
    run_timer();
    return timer_.read(port & 3);
  case 0xFC:
    run_timer();
    return serial_.read_data();
  case 0xFD:
    run_timer();
    return serial_.status();
  default:
    return kNothing;
  }
}

void Meritum::write(std::uint8_t port, std::uint8_t value) {
  run_timer();
  switch (port) {
  case 0xF1:
    disk_port_.write_b(value);
    break;
  case 0xF2:
    disk_port_.write_c(value);
    break;
  case 0xF3:
    disk_port_.write_control(value);
    break;
  case 0xF5:
    printer_port_.write_b(value);
    if (printer_) {
      events_.print(printer_port_.acknowledge());
    }
    break;
  case 0xF6:
    printer_port_.write_c(value);
    update_gate();
    break;
  case 0xF7:
    printer_port_.write_control(value);
    update_gate();
    break;
  case 0xF8:
  case 0xF9:
  case 0xFA:
  case 0xFB: {
    const bool before = timer_.output(kNmiCounter);
    timer_.write(port & 3, value);
    if (timer_.output(kNmiCounter) != before) {
      events_.non_maskable(!before);
    }
    break;
  }
  case 0xFC:
    serial_.write_data(value);
    break;
  case 0xFD:
    serial_.write_control(value);
    break;
  default:
    break;
  }
  quiet_ = 0;
}

void Meritum::sync_state(emu::StateArchive& archive) {
  archive.section("meritum", 1, [&] {
    timer_.sync_state(archive);
    serial_.sync_state(archive);
    archive.section("printer_port", 1, [&] { printer_port_.sync_state(archive); });
    archive.section("disk_port", 1, [&] { disk_port_.sync_state(archive); });
    archive.sync("pending", pending_);
    archive.sync("quiet", quiet_);
    archive.sync_array("part", std::span(part_));
    archive.sync("serial_clock", serial_clock_);
    archive.sync("interrupt_dots", interrupt_dots_);
    archive.sync("nmi_key", nmi_key_);
    if (unit_) {
      unit_->sync_state(archive);
    }
  });
}

} // namespace vitrine::cores::trs80
