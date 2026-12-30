// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) R. Belmont, Olivier Galibert
// Derived from: MAME @ db241df3f0 src/devices/cpu/m6502/m5074x.cpp, m5074x.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/m740/m740.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// What the parts differ in: the RAM, the address lines, the ports, and what else is on the chip.
struct M50740Part {
  static constexpr std::size_t kRam = 0x60;
  static constexpr std::uint16_t kAddresses = 0x1FFF;
  static constexpr std::uint16_t kRomArea = 0x1000;
  static constexpr int kPorts = 4;
  static constexpr bool kAnalogue = false;
};
// The M50753: 6 KB of ROM, twice the RAM, a fifth port of four bits, an input port and an analogue-to-digital
// converter, whose request takes timer 1's place. INT1 has the CNTR pin's vector and request, and INT2 INT1's.
struct M50753Part {
  static constexpr std::size_t kRam = 0xC0;
  static constexpr std::uint16_t kAddresses = 0xFFFF;
  static constexpr std::uint16_t kRomArea = 0xE800;
  static constexpr int kPorts = 5;
  static constexpr bool kAnalogue = true;
};

// The Mitsubishi M50740 and M50741: a 740 processor with 96 bytes of RAM, 3 or 4 KB of mask ROM, four 8-bit ports,
// timers 1 and 2 on a shared prescaler, timer X on its own, and the INT1 and CNTR pins.
//
// Its cycle is four clocks of XIN. Host provides the pins, called directly:
//
//   std::uint8_t mcu_port_in(int port);                          // the pins as the outside drives them
//   void mcu_port_out(int port, std::uint8_t pins, std::uint8_t direction); // the latch where it drives, else pull-ups
//   void mcu_cycle();                                            // one cycle passes
//
// and for the M50753:
//
//   std::uint8_t mcu_input_pins();             // the input port
//   std::uint8_t mcu_analogue(int channel);    // the voltage at one of the converter's pins
template <class Host, class Part = M50740Part>
class M50740 {
public:
  explicit M50740(Host& host) : host_(host), cpu_(*this) { cpu_.set_brk_vector(kIntVector); }

  // The mask ROM: 3 KB (M50740, from $1400) or 4 KB (M50741, from $1000), ending at $1FFF.
  void set_rom(std::span<const std::uint8_t> rom) { rom_ = rom; }
  // The pins with pull-up resistors, which an input port's pins show to the outside.
  void set_pull_ups(int port, std::uint8_t mask) { pull_ups_[static_cast<std::size_t>(port)] = mask; }

  void reset();
  void execute() { cpu_.execute(); }
  // The M50753's INT1 pin going low: a request.
  void request_int1() {
    interrupt_control_ |= kCntrRequest;
    update_interrupts();
  }
  // The INT1 pin (the M50753's INT2): its request follows the level while the program has not cleared it.
  void set_int1(bool asserted);

  [[nodiscard]] std::uint8_t direction(int port) const { return directions_[static_cast<std::size_t>(port)]; }
  [[nodiscard]] std::uint16_t pc() const { return cpu_.pc; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::span<const std::uint8_t> ram() const { return ram_; }

  void sync_state(emu::StateArchive& archive);

  // ---- M740's Link ----
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  void idle() { cycle(); }

private:
  static constexpr std::uint16_t kCntrVector = 0xFFFC;
  static constexpr std::uint16_t kTimerXVector = 0xFFFA;
  static constexpr std::uint16_t kTimer1Vector = 0xFFF8;
  static constexpr std::uint16_t kTimer2Vector = 0xFFF6;
  static constexpr std::uint16_t kIntVector = 0xFFF4;

  // The interrupt control register ($FE): a request and an enable for each source.
  static constexpr std::uint8_t kCntrRequest = 0x80, kCntrEnable = 0x40;
  static constexpr std::uint8_t kTimer1Request = 0x20, kTimer1Enable = 0x10;
  static constexpr std::uint8_t kTimer2Request = 0x08, kTimer2Enable = 0x04;
  static constexpr std::uint8_t kIntRequest = 0x02, kIntEnable = 0x01;
  // The timer control register ($FF).
  static constexpr std::uint8_t kTimerXRequest = 0x80, kTimerXEnable = 0x40;
  static constexpr std::uint8_t kTimerXStop = 0x20;

  // A down-counter that reloads from its latch as it passes zero.
  struct Counter {
    std::uint8_t latch = 0xFF, value = 0xFF;
    bool step() {
      if (value-- != 0) {
        return false;
      }
      value = latch;
      return true;
    }
  };

  static constexpr std::size_t kPorts = static_cast<std::size_t>(Part::kPorts);
  // The converter: 72 us at 3.93 MHz.
  static constexpr std::uint8_t kConversion = 71;
  static constexpr std::uint8_t kConverterInterrupt = 0x04; // in its control register, over the channel's bits

  void cycle();
  // The port that a register belongs to: the ports' data and direction registers are in pairs from $E0, with a gap.
  static constexpr int port_of(int reg) { return reg < 6 ? reg / 2 : reg / 2 - 1; }
  static constexpr bool is_port(int reg) { return reg < 6 || (reg >= 8 && reg < 2 * Part::kPorts + 2); }
  std::uint8_t read_port(int port);
  void write_port(int port, std::uint8_t value);
  void write_direction(int port, std::uint8_t value);
  void send_port(int port);
  void update_interrupts();

  Host& host_;
  M740<M50740<Host, Part>> cpu_;
  std::span<const std::uint8_t> rom_;
  std::array<std::uint8_t, Part::kRam> ram_{};
  std::array<std::uint8_t, kPorts> latches_{}, directions_{}, pull_ups_{};
  std::uint8_t interrupt_control_ = 0, timer_control_ = 0;
  Counter prescaler12_, timer1_, timer2_, prescaler_x_, timer_x_;
  std::uint8_t divider_ = 0; // the timers count every fourth cycle (XIN / 16)
  std::uint8_t converter_control_ = 0, converting_ = 0; // cycles left of a conversion
  bool pulse_width_ = false;                            // the pulse width modulator's switch, which drives nothing here
};

template <class Host>
using M50753 = M50740<Host, M50753Part>;

} // namespace vitrine::devices

#include "devices/cpu/m740/m50740.inl"
