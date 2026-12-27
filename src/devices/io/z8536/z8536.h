// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace vitrine::devices {

// Zilog's Z8536 CIO (counter/timer and parallel I/O unit; the East German U82536): three ports (A and B of eight
// bits, C of four) and three 16-bit down counters, behind four addresses. Written from Zilog's data sheet ("Z8536 CIO
// Counter/Timer and Parallel I/O Unit"), to which the comments refer.
//
// Modelled: the control port's state machine and all its registers, the ports in bit mode (direction, polarity, open
// drain, the 1's catchers), and the counter/timers with their external lines, gates, triggers and three output shapes,
// and their interrupt bits; for ports A and B as bit ports, pattern matching (AND, OR and OR with the bit's number in
// the vector) with the port's own interrupt bits, and the interrupt acknowledge cycle's vector (the ABC 1600 has both).
// Not modelled: the handshake modes and the counters' links to one another. An interrupt under service does not hold
// back the others.
//
// The machine tells the chip of its pins with set_pins() as they change, and of its clock with tick() while
// clocked_counters() says that a counter runs from it.
class Z8536 {
public:
  enum class Port : std::size_t { A, B, C };
  // The A1 and A0 pins (table 3).
  enum class Address : int { DataC, DataB, DataA, Control };

  Z8536() { power_on(); }

  // The chip has no reset pin of its own: it powers on in the reset state, and a machine may force that state by
  // pulling RD and WR low together.
  void power_on() {
    pins_ = {0xFF, 0xFF, 0x0F};
    enter_reset();
  }

  [[nodiscard]] std::uint8_t read(Address address) {
    switch (address) {
    case Address::DataA: return port_data(Port::A);
    case Address::DataB: return port_data(Port::B);
    case Address::DataC: return port_data(Port::C);
    case Address::Control: break;
    }
    // a control read always leaves state 0, and does not move the pointer
    expects_data_ = false;
    return in_reset() ? 0x01 : read_register(pointer_);
  }

  void write(Address address, std::uint8_t value) {
    switch (address) {
    case Address::DataA: write_port(Port::A, value); return;
    case Address::DataB: write_port(Port::B, value); return;
    case Address::DataC: write_port(Port::C, value); return;
    case Address::Control: break;
    }
    if (in_reset()) {
      // only the reset bit can be reached, and without the pointer
      if ((value & kReset) == 0) {
        registers_[kMasterInterrupt] = 0;
      }
      return;
    }
    if (!expects_data_) {
      pointer_ = value & 0x3F;
      expects_data_ = true;
      return;
    }
    expects_data_ = false;
    write_register(pointer_, value);
  }

  // The levels on a port's pins from outside (all high where nothing drives them).
  void set_pins(Port port, std::uint8_t levels) {
    auto& pins = pins_[index(port)];
    if (pins == levels) {
      return;
    }
    const std::uint8_t before = pins;
    pins = levels;
    if (!port_enabled(port)) {
      return;
    }
    catch_ones(port);
    if (port != Port::C) {
      match_pattern(port, before, levels);
    }
    if (port == Port::B) {
      counter_pins_changed(0, before, levels, 4);
      counter_pins_changed(1, before, levels, 0);
    } else if (port == Port::C) {
      counter_pins_changed(2, before, levels, 0);
    }
  }

  // The levels on a port's pins: the chip's where it drives them, the outside's elsewhere.
  [[nodiscard]] std::uint8_t pins(Port port) const {
    const std::uint8_t outside = pins_[index(port)];
    if (!port_enabled(port)) {
      return outside;
    }
    std::uint8_t driven = static_cast<std::uint8_t>(~direction(port));
    std::uint8_t level = static_cast<std::uint8_t>(output_[index(port)] ^ polarity(port));
    const auto counter_output_pin = [&](std::size_t counter, int bit) {
      if ((mode(counter) & kOutputEnable) == 0) {
        return;
      }
      const auto mask = static_cast<std::uint8_t>(1U << bit);
      const bool high = counters_[counter].output != ((polarity(port) & mask) != 0);
      level = static_cast<std::uint8_t>(high ? level | mask : level & ~mask);
    };
    if (port == Port::B) {
      counter_output_pin(0, 4);
      counter_output_pin(1, 0);
    } else if (port == Port::C) {
      counter_output_pin(2, 0);
    }
    // an open drain output does not drive its high level
    driven = static_cast<std::uint8_t>(driven & ~(special(port) & level));
    const std::uint8_t width = port == Port::C ? 0x0F : 0xFF;
    return static_cast<std::uint8_t>(((level & driven) | (outside & ~driven)) & width);
  }

  // Whether a counter counts the chip's own clock: tick() does nothing otherwise.
  [[nodiscard]] bool clocked_counters() const {
    for (std::size_t counter = 0; counter < counters_.size(); ++counter) {
      if ((mode(counter) & kExternalCount) == 0 && running(counter)) {
        return true;
      }
    }
    return false;
  }

  // One cycle of PCLK. A counter in the timer mode counts half of it.
  void tick() {
    half_clock_ = !half_clock_;
    if (half_clock_) {
      return;
    }
    for (std::size_t counter = 0; counter < counters_.size(); ++counter) {
      if ((mode(counter) & kExternalCount) == 0) {
        count_edge(counter);
      }
    }
  }

  // A counter's output (0-2 for counter/timers 1-3), before the pin's polarity.
  [[nodiscard]] bool counter_output(std::size_t counter) const { return counters_[counter].output; }
  [[nodiscard]] std::uint16_t current_count(std::size_t counter) const { return counters_[counter].count; }

  // The INT pin, active: an enabled source is pending and not yet under service.
  [[nodiscard]] bool interrupt() const {
    if ((registers_[kMasterInterrupt] & kMasterInterruptEnable) == 0) {
      return false;
    }
    for (const auto& c : counters_) {
      if (c.interrupt_enabled && c.interrupt_pending && !c.under_service) {
        return true;
      }
    }
    for (const auto& p : port_interrupts_) {
      if (p.enabled && p.pending && !p.under_service) {
        return true;
      }
    }
    return false;
  }

  // The interrupt acknowledge cycle: the source with the highest rank that asks (counter/timer 3, port A,
  // counter/timer 2, port B, counter/timer 1) is under service from now on, and its vector is given, with what
  // happened in it if the master interrupt control register says so. Nothing when no source asks or the chip is told
  // to give no vector.
  [[nodiscard]] std::optional<std::uint8_t> acknowledge() {
    if (!interrupt()) {
      return std::nullopt;
    }
    std::uint8_t vector = 0;
    const auto counter_asks = [this](std::size_t counter) {
      const auto& c = counters_[counter];
      return c.interrupt_enabled && c.interrupt_pending && !c.under_service;
    };
    const auto port_asks = [this](Port port) {
      const auto& p = port_interrupts_[index(port)];
      return p.enabled && p.pending && !p.under_service;
    };
    const auto take_counter = [&](std::size_t counter) {
      auto& c = counters_[counter];
      c.under_service = true;
      vector = registers_[kCounterVector];
      if ((registers_[kMasterInterrupt] & kCounterVectorStatus) != 0) { // 0 for the third, 2 the second, 4 the first
        const auto which = static_cast<std::uint8_t>(c.interrupt_error ? 6 : (2 - counter) * 2);
        vector = static_cast<std::uint8_t>((vector & ~0x06) | which);
      }
    };
    const auto take_port = [&](Port port) {
      auto& p = port_interrupts_[index(port)];
      p.under_service = true;
      vector = registers_[port == Port::A ? kVectorA : kVectorB];
      const std::uint8_t status_bit = port == Port::A ? kVectorStatusA : kVectorStatusB;
      if ((registers_[kMasterInterrupt] & status_bit) != 0) {
        // the bit's number where the port's mode puts it into the vector, else that a pattern matched
        const auto what = static_cast<std::uint8_t>(pattern_mode(port) == kOrWithNumber ? p.bit << 1 : 0x02);
        vector = static_cast<std::uint8_t>((vector & ~0x0E) | what);
      }
    };
    if (counter_asks(2)) {
      take_counter(2);
    } else if (port_asks(Port::A)) {
      take_port(Port::A);
    } else if (counter_asks(1)) {
      take_counter(1);
    } else if (port_asks(Port::B)) {
      take_port(Port::B);
    } else {
      take_counter(0);
    }
    if ((registers_[kMasterInterrupt] & kNoVector) != 0) {
      return std::nullopt;
    }
    return vector;
  }

  void sync_state(emu::StateArchive& ar) {
    ar.section("z8536", 2, [&] {
      for (auto& p : port_interrupts_) {
        ar.sync("port_pending", p.pending);
        ar.sync("port_under_service", p.under_service);
        ar.sync("port_enabled", p.enabled);
        ar.sync("port_error", p.error);
        ar.sync("port_bit", p.bit);
      }
      ar.sync_array("registers", std::span(registers_));
      ar.sync_array("pins", std::span(pins_));
      ar.sync_array("output", std::span(output_));
      ar.sync_array("caught", std::span(caught_));
      ar.sync("pointer", pointer_);
      ar.sync("expects_data", expects_data_);
      ar.sync("half_clock", half_clock_);
      for (auto& c : counters_) {
        ar.sync("count", c.count);
        ar.sync("latched_count", c.latched_count);
        ar.sync("latched", c.latched);
        ar.sync("in_progress", c.in_progress);
        ar.sync("load_pending", c.load_pending);
        ar.sync("output_level", c.output);
        ar.sync("second_half", c.second_half);
        ar.sync("software_gate", c.software_gate);
        ar.sync("interrupt_pending", c.interrupt_pending);
        ar.sync("under_service", c.under_service);
        ar.sync("interrupt_enabled", c.interrupt_enabled);
        ar.sync("interrupt_error", c.interrupt_error);
      }
    });
  }

private:
  // the registers' addresses (figures 12 to 17)
  static constexpr std::uint8_t kMasterInterrupt = 0x00;
  static constexpr std::uint8_t kMasterConfiguration = 0x01;
  static constexpr std::uint8_t kVectorA = 0x02;
  static constexpr std::uint8_t kVectorB = 0x03;
  static constexpr std::uint8_t kCounterVector = 0x04;
  static constexpr std::uint8_t kPolarityC = 0x05;
  static constexpr std::uint8_t kPortCommandA = 0x08; // and B's after it
  static constexpr std::uint8_t kPortModeA = 0x20;
  static constexpr std::uint8_t kPatternPolarityA = 0x25;
  static constexpr std::uint8_t kPatternTransitionA = 0x26;
  static constexpr std::uint8_t kPatternMaskA = 0x27;
  // the master interrupt control register's other bits
  static constexpr std::uint8_t kNoVector = 0x20;
  static constexpr std::uint8_t kVectorStatusA = 0x10;
  static constexpr std::uint8_t kVectorStatusB = 0x08;
  static constexpr std::uint8_t kCounterVectorStatus = 0x04;
  // a port's pattern mode, bits 2 and 1 of its mode specification
  static constexpr std::uint8_t kPatternOff = 0;
  static constexpr std::uint8_t kPatternAnd = 1;
  static constexpr std::uint8_t kOrWithNumber = 3;
  static constexpr std::uint8_t kDirectionC = 0x06;
  static constexpr std::uint8_t kSpecialC = 0x07;
  static constexpr std::uint8_t kCounterCommand = 0x0A;
  static constexpr std::uint8_t kDataA = 0x0D;
  static constexpr std::uint8_t kCurrentCount = 0x10;
  static constexpr std::uint8_t kTimeConstant = 0x16;
  static constexpr std::uint8_t kCounterMode = 0x1C;
  static constexpr std::uint8_t kPolarityA = 0x22;
  static constexpr std::uint8_t kDirectionA = 0x23;
  static constexpr std::uint8_t kSpecialA = 0x24;
  static constexpr std::uint8_t kPortBOffset = 0x08;

  static constexpr std::uint8_t kReset = 0x01;
  static constexpr std::uint8_t kMasterInterruptEnable = 0x80;

  // a counter's mode specification
  static constexpr std::uint8_t kContinuous = 0x80;
  static constexpr std::uint8_t kOutputEnable = 0x40;
  static constexpr std::uint8_t kExternalCount = 0x20;
  static constexpr std::uint8_t kExternalTrigger = 0x10;
  static constexpr std::uint8_t kExternalGate = 0x08;
  static constexpr std::uint8_t kRetrigger = 0x04;
  static constexpr std::uint8_t kOutputShape = 0x03;
  static constexpr std::uint8_t kPulse = 0x00;
  static constexpr std::uint8_t kOneShot = 0x01;
  static constexpr std::uint8_t kSquareWave = 0x02;

  struct Counter {
    std::uint16_t count = 0;
    std::uint16_t latched_count = 0;
    bool latched = false;       // read counter control: the current count held for reading
    bool in_progress = false;
    bool load_pending = false;  // triggered: the next clock edge loads the time constant
    bool output = false;
    bool second_half = false;   // of a square wave
    bool software_gate = false;
    bool interrupt_pending = false;
    bool under_service = false;
    bool interrupt_enabled = false;
    bool interrupt_error = false;
  };

  struct PortInterrupt {
    bool pending = false;
    bool under_service = false;
    bool enabled = false;
    bool error = false;   // a pattern matched again before the first was taken
    std::uint8_t bit = 0; // the highest bit that matched
  };
  [[nodiscard]] static std::size_t index(Port port) { return static_cast<std::size_t>(port); }
  [[nodiscard]] std::uint8_t pattern_mode(Port port) const {
    return static_cast<std::uint8_t>((port_register(port, kPortModeA, kPortModeA) >> 1) & 3);
  }
  // A bit port's pattern (the data sheet's "Pattern-Recognition Logic"): each bit is left out, wanted at a level, or
  // wanted to change (to a level, or either way), by its bits in the mask, transition and polarity registers. In the
  // OR modes any bit that comes to match asks for an interrupt, in the AND mode all of them together.
  void match_pattern(Port port, std::uint8_t before, std::uint8_t after) {
    const std::uint8_t mode = pattern_mode(port);
    if (mode == kPatternOff) {
      return;
    }
    const std::uint8_t invert = polarity(port);
    const auto was = static_cast<std::uint8_t>(before ^ invert);
    const auto is = static_cast<std::uint8_t>(after ^ invert);
    const std::uint8_t mask = port_register(port, kPatternMaskA, kPatternMaskA);
    const std::uint8_t transition = port_register(port, kPatternTransitionA, kPatternTransitionA);
    const std::uint8_t wanted = port_register(port, kPatternPolarityA, kPatternPolarityA);
    const auto levels = static_cast<std::uint8_t>(mask & ~transition);
    const auto edges = static_cast<std::uint8_t>(mask & transition);
    const auto either = static_cast<std::uint8_t>(~mask & transition);
    const auto changed = static_cast<std::uint8_t>(was ^ is);
    const auto fits = static_cast<std::uint8_t>(~(is ^ wanted));
    // the bits that have just come to be as they are wanted
    const auto came = static_cast<std::uint8_t>(changed & ((levels & fits) | (edges & fits) | either));
    bool matched = came != 0;
    if (mode == kPatternAnd) {
      const auto used = static_cast<std::uint8_t>(levels | edges | either);
      const auto held = static_cast<std::uint8_t>((levels & fits) | came);
      matched = came != 0 && (held & used) == used;
    }
    if (matched) {
      ask_for(port, came);
    }
  }
  // The bits that stand at a level that the port's pattern wants, with the registers as they are now.
  [[nodiscard]] std::uint8_t matching_levels(Port port) const {
    const std::uint8_t mode = pattern_mode(port);
    if (mode == kPatternOff || !port_enabled(port)) {
      return 0;
    }
    const std::uint8_t mask = port_register(port, kPatternMaskA, kPatternMaskA);
    const std::uint8_t transition = port_register(port, kPatternTransitionA, kPatternTransitionA);
    const std::uint8_t wanted = port_register(port, kPatternPolarityA, kPatternPolarityA);
    const auto levels = static_cast<std::uint8_t>(mask & ~transition);
    const auto fits = static_cast<std::uint8_t>(levels & ~(pins_[index(port)] ^ polarity(port) ^ wanted));
    if (mode == kPatternAnd) { // all of them together, and no bit that waits for a change
      return fits == levels && transition == 0 ? fits : std::uint8_t{0};
    }
    return fits;
  }
  // A pattern has come to match, at these bits.
  void ask_for(Port port, std::uint8_t came) {
    auto& p = port_interrupts_[index(port)];
    if (p.pending) {
      p.error = true;
      return;
    }
    p.pending = true;
    p.bit = 0;
    for (std::uint8_t bit = 0; bit < 8; ++bit) {
      if ((came & (1U << bit)) != 0) {
        p.bit = bit;
      }
    }
  }
  void write_port_command(Port port, std::uint8_t value) {
    auto& p = port_interrupts_[index(port)];
    switch (value >> 5) {
    case 1:
      p.pending = false;
      p.error = false;
      p.under_service = false;
      break;
    case 2: p.under_service = true; break;
    case 3: p.under_service = false; break;
    case 4: p.pending = true; break;
    case 5:
      p.pending = false;
      p.error = false;
      break;
    case 6: p.enabled = true; break;
    case 7: p.enabled = false; break;
    default: break;
    }
    registers_[kPortCommandA + index(port)] = value & 0x01; // interrupt on error
  }
  [[nodiscard]] std::uint8_t port_status(Port port) const {
    const auto& p = port_interrupts_[index(port)];
    int status = registers_[kPortCommandA + index(port)] & 0x01;
    status |= p.pending ? 0x02 : 0; // the pattern matched
    status |= p.error ? 0x10 : 0;
    status |= p.pending ? 0x20 : 0;
    status |= p.enabled ? 0x40 : 0;
    status |= p.under_service ? 0x80 : 0;
    return static_cast<std::uint8_t>(status);
  }
  [[nodiscard]] bool in_reset() const { return (registers_[kMasterInterrupt] & kReset) != 0; }

  void enter_reset() {
    registers_ = {};
    registers_[kMasterInterrupt] = kReset;
    port_interrupts_ = {};
    output_ = {};
    caught_ = {};
    counters_ = {};
    pointer_ = 0;
    expects_data_ = false;
    half_clock_ = false;
  }

  [[nodiscard]] bool port_enabled(Port port) const {
    static constexpr std::array<std::uint8_t, 3> kEnable = {0x04, 0x80, 0x10};
    return (registers_[kMasterConfiguration] & kEnable[index(port)]) != 0;
  }
  [[nodiscard]] bool counter_enabled(std::size_t counter) const {
    static constexpr std::array<std::uint8_t, 3> kEnable = {0x40, 0x20, 0x10};
    return (registers_[kMasterConfiguration] & kEnable[counter]) != 0;
  }
  [[nodiscard]] std::uint8_t port_register(Port port, std::uint8_t for_a, std::uint8_t for_c) const {
    switch (port) {
    case Port::A: return registers_[for_a];
    case Port::B: return registers_[static_cast<std::size_t>(for_a) + kPortBOffset];
    default: return registers_[for_c];
    }
  }
  [[nodiscard]] std::uint8_t polarity(Port port) const { return port_register(port, kPolarityA, kPolarityC); }
  [[nodiscard]] std::uint8_t direction(Port port) const { return port_register(port, kDirectionA, kDirectionC); }
  [[nodiscard]] std::uint8_t special(Port port) const { return port_register(port, kSpecialA, kSpecialC); }
  [[nodiscard]] std::uint8_t mode(std::size_t counter) const { return registers_[kCounterMode + counter]; }

  // ---- the ports ----

  // An input bit with its 1's catcher in holds a 1 until a 0 is written to it.
  void catch_ones(Port port) {
    const auto inside = static_cast<std::uint8_t>(pins_[index(port)] ^ polarity(port));
    caught_[index(port)] = static_cast<std::uint8_t>(caught_[index(port)] | (inside & direction(port) & special(port)));
  }

  [[nodiscard]] std::uint8_t port_data(Port port) const {
    const auto inside = static_cast<std::uint8_t>(pins(port) ^ polarity(port));
    const auto catchers = static_cast<std::uint8_t>(direction(port) & special(port));
    const auto value = static_cast<std::uint8_t>((inside & ~catchers) | (caught_[index(port)] & catchers));
    // port C's upper half reads as ones
    return port == Port::C ? static_cast<std::uint8_t>(value | 0xF0) : value;
  }

  void write_port(Port port, std::uint8_t value) {
    if (in_reset()) {
      return;
    }
    std::uint8_t written = 0xFF;
    if (port == Port::C) {
      // the upper half says which of the four bits keep their level
      written = static_cast<std::uint8_t>(~(value >> 4) & 0x0F);
    }
    auto& output = output_[index(port)];
    output = static_cast<std::uint8_t>((output & ~written) | (value & written));
    caught_[index(port)] = static_cast<std::uint8_t>(caught_[index(port)] & (value | ~written));
    catch_ones(port);
  }

  // ---- the counter/timers ----

  [[nodiscard]] std::uint16_t time_constant(std::size_t counter) const {
    const std::size_t at = kTimeConstant + 2 * counter;
    return static_cast<std::uint16_t>((registers_[at] << 8) | registers_[at + 1]);
  }

  // Where counter/timers 1 to 3 have their external lines: port B's upper and lower halves, and port C (table 2).
  // Within the four: the output, the count, the trigger and the gate.
  [[nodiscard]] std::uint8_t external_lines(std::size_t counter) const {
    const Port port = counter == 2 ? Port::C : Port::B;
    const auto inside = static_cast<std::uint8_t>(pins_[index(port)] ^ polarity(port));
    return static_cast<std::uint8_t>((counter == 0 ? inside >> 4 : inside) & 0x0F);
  }

  [[nodiscard]] bool gated_on(std::size_t counter) const {
    if (!counters_[counter].software_gate) {
      return false;
    }
    return (mode(counter) & kExternalGate) == 0 || (external_lines(counter) & 0x08) != 0;
  }

  [[nodiscard]] bool running(std::size_t counter) const {
    const auto& c = counters_[counter];
    return counter_enabled(counter) && (c.in_progress || c.load_pending || c.output) && gated_on(counter);
  }

  void counter_pins_changed(std::size_t counter, std::uint8_t before, std::uint8_t after, int shift) {
    if (!counter_enabled(counter)) {
      return;
    }
    const std::uint8_t invert = polarity(counter == 2 ? Port::C : Port::B);
    const auto was = static_cast<std::uint8_t>((before ^ invert) >> shift);
    const auto is = static_cast<std::uint8_t>((after ^ invert) >> shift);
    const auto rose = static_cast<std::uint8_t>(is & ~was);
    if ((rose & 0x02) != 0 && (mode(counter) & kExternalCount) != 0) {
      count_edge(counter);
    }
    if ((rose & 0x04) != 0 && (mode(counter) & kExternalTrigger) != 0) {
      trigger(counter);
    }
  }

  // The time constant goes into the down counter on the next edge that clocks it, as its reload does.
  void trigger(std::size_t counter) {
    auto& c = counters_[counter];
    if (!counter_enabled(counter) || (c.in_progress && (mode(counter) & kRetrigger) == 0)) {
      return;
    }
    c.load_pending = true;
    c.second_half = false;
    if ((mode(counter) & kOutputShape) == kOneShot) {
      c.output = true;
    }
  }

  void count_edge(std::size_t counter) {
    if (!counter_enabled(counter) || !gated_on(counter)) {
      return;
    }
    auto& c = counters_[counter];
    const std::uint8_t shape = mode(counter) & kOutputShape;
    if (shape == kPulse) {
      c.output = false;
    }
    if (c.in_progress) {
      if (c.count == 1) {
        terminal_count(counter);
      } else {
        --c.count;  // (a time constant of 0 is 65,536: it wraps)
      }
    }
    if (c.load_pending) {
      c.load_pending = false;
      c.in_progress = true;
      c.count = time_constant(counter);
    }
  }

  void terminal_count(std::size_t counter) {
    auto& c = counters_[counter];
    const std::uint8_t shape = mode(counter) & kOutputShape;
    if (shape == kSquareWave && !c.second_half) {
      // the first of the cycle's two sequences: no terminal count yet
      c.second_half = true;
      c.output = true;
      c.count = time_constant(counter);
      return;
    }
    c.second_half = false;
    c.output = shape == kPulse;
    if (c.interrupt_pending) {
      c.interrupt_error = true;
    }
    c.interrupt_pending = true;
    if ((mode(counter) & kContinuous) != 0) {
      c.count = time_constant(counter);
      if (shape == kOneShot) {
        c.output = true;
      }
    } else {
      c.count = 0;
      c.in_progress = false;
    }
  }

  void write_counter_command(std::size_t counter, std::uint8_t value) {
    auto& c = counters_[counter];
    switch (value >> 5) {
    case 1:
      c.interrupt_pending = false;
      c.interrupt_error = false;
      c.under_service = false;
      break;
    case 2: c.under_service = true; break;
    case 3: c.under_service = false; break;
    case 4: c.interrupt_pending = true; break;
    case 5:
      c.interrupt_pending = false;
      c.interrupt_error = false;
      break;
    case 6: c.interrupt_enabled = true; break;
    case 7: c.interrupt_enabled = false; break;
    default: break;
    }
    if ((value & 0x08) != 0 && !c.latched) {
      c.latched = true;
      c.latched_count = c.count;
    }
    c.software_gate = (value & 0x04) != 0;
    if ((value & 0x02) != 0) {
      trigger(counter);
    }
  }

  [[nodiscard]] std::uint8_t counter_status(std::size_t counter) const {
    const auto& c = counters_[counter];
    int status = c.in_progress || c.load_pending ? 0x01 : 0;
    status |= c.software_gate ? 0x04 : 0;
    status |= c.latched ? 0x08 : 0;
    status |= c.interrupt_error ? 0x10 : 0;
    status |= c.interrupt_pending ? 0x20 : 0;
    status |= c.interrupt_enabled ? 0x40 : 0;
    status |= c.under_service ? 0x80 : 0;
    return static_cast<std::uint8_t>(status);
  }

  // ---- the registers behind the pointer ----

  [[nodiscard]] std::uint8_t read_register(std::uint8_t address) {
    if (address == kPortCommandA || address == kPortCommandA + 1) {
      return port_status(static_cast<Port>(address - kPortCommandA));
    }
    if (address >= kCounterCommand && address < kDataA) {
      return counter_status(static_cast<std::size_t>(address - kCounterCommand));
    }
    if (address >= kDataA && address < kCurrentCount) {
      return port_data(static_cast<Port>(address - kDataA));
    }
    if (address >= kCurrentCount && address < kTimeConstant) {
      auto& c = counters_[static_cast<std::size_t>(address - kCurrentCount) / 2];
      const std::uint16_t count = c.latched ? c.latched_count : c.count;
      if ((address & 1) == 0) {
        return static_cast<std::uint8_t>(count >> 8);
      }
      c.latched = false;  // the low byte's read lets the count go
      return static_cast<std::uint8_t>(count & 0xFF);
    }
    return registers_[address];
  }

  void write_register(std::uint8_t address, std::uint8_t value) {
    if (address == kMasterInterrupt && (value & kReset) != 0) {
      enter_reset();
      return;
    }
    if (address == kPortCommandA || address == kPortCommandA + 1) {
      write_port_command(static_cast<Port>(address - kPortCommandA), value);
      return;
    }
    if (address >= kCounterCommand && address < kDataA) {
      write_counter_command(static_cast<std::size_t>(address - kCounterCommand), value);
      return;
    }
    if (address >= kDataA && address < kCurrentCount) {
      write_port(static_cast<Port>(address - kDataA), value);
      return;
    }
    if (address >= kCurrentCount && address < kTimeConstant) {
      return;  // read only
    }
    // A pattern's level can come to match without a pin moving: a program that takes a bit out of the pattern while it
    // serves it and puts it back afterwards (ABCenix's floppy driver) is told of a line that rose in between.
    const std::array<std::uint8_t, 2> before{matching_levels(Port::A), matching_levels(Port::B)};
    registers_[address] = value;
    if (address != kMasterConfiguration) { // switching a port on is no change of its pattern
      for (const Port port : {Port::A, Port::B}) {
        if (const auto came = static_cast<std::uint8_t>(matching_levels(port) & ~before[index(port)]); came != 0) {
          ask_for(port, came);
        }
      }
    }
    if (address == kMasterConfiguration) {
      for (std::size_t counter = 0; counter < counters_.size(); ++counter) {
        if (!counter_enabled(counter)) {
          auto& c = counters_[counter];
          c.in_progress = false;
          c.load_pending = false;
          c.output = false;
          c.second_half = false;
        }
      }
    }
  }

  std::array<std::uint8_t, 64> registers_{};
  std::array<std::uint8_t, 3> pins_{};    // from outside
  std::array<std::uint8_t, 3> output_{};  // as written
  std::array<std::uint8_t, 3> caught_{};
  std::array<Counter, 3> counters_{};
  std::array<PortInterrupt, 2> port_interrupts_{};
  std::uint8_t pointer_ = 0;
  bool expects_data_ = false;
  bool half_clock_ = false;
};

} // namespace vitrine::devices
