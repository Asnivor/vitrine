// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: VirtualC64 by Dirk W. Hoffmann (github.com/dirkwhoffmann/virtualc64) @ 27231db3ee,
//   VCCore/Components/CIA/CIA.cpp, CIARegs.cpp, CIA.h, GPL-3.0-or-later (dual-licensed with MPL-2.0;
//   taken under the GPL)

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// The MOS 6526 CIA (Complex Interface Adapter) and its CMOS successor, the 8521: two 8-bit ports, two
// 16-bit interval timers (B can count A's underflows), a BCD time-of-day clock with an alarm, a serial
// shift register and an interrupt controller.
//
// The timing is VirtualC64's, after Wolfgang Lorenz's "A Software Model of the CIA6526": everything a
// write starts, or an underflow sets off, travels through a pipeline of delay bits, one stage a cycle, so
// the timers start, reload and interrupt with the chip's latencies (a timer started by a write counts
// from the third cycle after it; an underflow pulls INT one cycle later on the 6526, the cycle after that
// on the 8521's ICR-read race; the old chip's "timer B bug").
//
// The ports: each pin is driven by its data register when its DDR bit is 1 and pulled up when 0, and the
// machine can pull any pin low from outside (a keyboard matrix, a joystick, the serial bus):
// `set_port_a_input` / `set_port_b_input` (0 bits pull low) before the pins are read. PB6 and PB7 show the
// timers' underflows when CRA/CRB bit 1 asks.
//
// The time of day counts tenths from the mains: the machine calls `tod_pulse()` at the power line's
// frequency (50 or 60 Hz), and CRA bit 7 divides by 5 or 6.
class Cia6526 {
public:
  enum class Model : std::uint8_t {
    Mos6526,  // the original NMOS chip: the C64's (and the 1571's)
    Mos8521,  // the CMOS one of the C64C: interrupts a cycle later, no timer B bug
  };

  explicit Cia6526(Model model = Model::Mos6526) : model_(model) { reset(); }

  void set_model(Model model) { model_ = model; }
  [[nodiscard]] Model model() const { return model_; }

  // RES: the registers cleared, the timers' latches and counters to &FFFF, TOD stopped at 1:00.
  void reset();

  // One Phi2 clock.
  void tick();

  // The registers (0-15), as the CPU reads and writes them.
  std::uint8_t read(int reg);
  void write(int reg, std::uint8_t value);
  // A read without side effects (debuggers, the machine's bus view).
  [[nodiscard]] std::uint8_t peek(int reg) const;

  // ---- the pins ----
  // The levels on the port pins: the output drivers and pull-ups, less what is pulled low from outside.
  [[nodiscard]] std::uint8_t port_a() const;
  [[nodiscard]] std::uint8_t port_b() const;
  // What the chip itself drives: the data where DDR is 1, pulled up where 0 (the pins before anything
  // outside pulls them; a keyboard scan reads which lines the CIA drives low).
  [[nodiscard]] std::uint8_t port_a_driven() const { return static_cast<std::uint8_t>(pra_ | ~ddra_); }
  [[nodiscard]] std::uint8_t port_b_driven() const;
  [[nodiscard]] std::uint8_t ddr_a() const { return ddra_; }
  [[nodiscard]] std::uint8_t ddr_b() const { return ddrb_; }
  // Lines pulled low from outside (0 = pulled low, 1 = released).
  void set_port_a_input(std::uint8_t value) { ext_a_ = value; }
  void set_port_b_input(std::uint8_t value) { ext_b_ = value; }
  // The INT output (active low on the chip): true while the CIA requests an interrupt.
  [[nodiscard]] bool irq() const { return !int_; }
  // A falling edge on FLAG (the cassette read line on CIA1, the user port's on CIA2) sets ICR bit 4.
  void flag_falling_edge();
  // One cycle of the power line's frequency on the TOD pin.
  void tod_pulse();
  // PC pulses low for a cycle after each access to port B (the user port's handshake).
  [[nodiscard]] bool pc_pulsed() const { return pc_pulse_; }
  void clear_pc_pulse() { pc_pulse_ = false; }

  // The serial port samples SP on each external CNT rising edge in input mode.
  void serial_input(bool cnt, bool sp);
  [[nodiscard]] bool serial_cnt() const { return !(cra_ & 0x40) || cnt_out_; }
  [[nodiscard]] bool serial_sp() const { return !(cra_ & 0x40) || sp_out_; }

  void sync_state(emu::StateArchive& ar);

private:
  // The delay pipeline's bits (VirtualC64's, after Lorenz): Xn is the event n cycles on.
  static constexpr std::uint64_t CountA0 = 1ULL << 0, CountA1 = 1ULL << 1, CountA2 = 1ULL << 2, CountA3 = 1ULL << 3;
  static constexpr std::uint64_t CountB0 = 1ULL << 4, CountB1 = 1ULL << 5, CountB2 = 1ULL << 6, CountB3 = 1ULL << 7;
  static constexpr std::uint64_t LoadA0 = 1ULL << 8, LoadA1 = 1ULL << 9, LoadA2 = 1ULL << 10;
  static constexpr std::uint64_t LoadB0 = 1ULL << 11, LoadB1 = 1ULL << 12, LoadB2 = 1ULL << 13;
  static constexpr std::uint64_t PB6Low0 = 1ULL << 14, PB6Low1 = 1ULL << 15;
  static constexpr std::uint64_t PB7Low0 = 1ULL << 16, PB7Low1 = 1ULL << 17;
  static constexpr std::uint64_t SetInt0 = 1ULL << 18, SetInt1 = 1ULL << 19;
  static constexpr std::uint64_t ClearInt0 = 1ULL << 20;
  static constexpr std::uint64_t OneShotA0 = 1ULL << 21, OneShotB0 = 1ULL << 22;
  static constexpr std::uint64_t ReadIcr0 = 1ULL << 23, ReadIcr1 = 1ULL << 24;
  static constexpr std::uint64_t ClearIcr0 = 1ULL << 25, ClearIcr1 = 1ULL << 26, ClearIcr2 = 1ULL << 27;
  static constexpr std::uint64_t AckIcr0 = 1ULL << 28, AckIcr1 = 1ULL << 29;
  static constexpr std::uint64_t SetIcr0 = 1ULL << 30, SetIcr1 = 1ULL << 31;
  static constexpr std::uint64_t TodInt0 = 1ULL << 32;
  static constexpr std::uint64_t FlagInt0 = 1ULL << 42;
  static constexpr std::uint64_t Last = 1ULL << 43;
  // The bits that are fed in afresh each cycle (from `feed_`) rather than shifted on.
  static constexpr std::uint64_t DelayMask = ~Last & ~CountA0 & ~CountB0 & ~LoadA0 & ~LoadB0 & ~PB6Low0 & ~PB7Low0 &
                                             ~SetInt0 & ~ClearInt0 & ~OneShotA0 & ~OneShotB0 & ~ReadIcr0 &
                                             ~ClearIcr0 & ~AckIcr0 & ~SetIcr0 & ~TodInt0 & ~FlagInt0;

  void trigger_timer_irq(std::uint64_t& delay) const;

  // ---- the serial shift register: VICE's model (ciacore.c, its "sdr_delay" line; VICE bug 1219) ----
  // Events a few cycles ahead (...0 is now) and the CNT output's recent history, shifted on each cycle while
  // anything is pending. Timer A's underflows in output mode toggle CNT; every other toggle shifts a bit out;
  // the eighth sets the SDR interrupt two cycles later. A byte written to SDR is taken two cycles on.
  static constexpr std::uint32_t SdrToggleCnt2 = 0x0001, SdrToggleCnt1 = 0x0002, SdrToggleCnt0 = 0x0004,
                                 SdrToggleCntM1 = 0x0008;
  static constexpr std::uint32_t SdrNoggleCnt2 = 0x0010, SdrNoggleCnt1 = 0x0020, SdrNoggleCnt0 = 0x0040,
                                 SdrNoggleCntM1 = 0x0080;
  static constexpr std::uint32_t SdrIrq3 = 0x0100, SdrIrq2 = 0x0200, SdrIrq1 = 0x0400, SdrIrq0 = 0x0800;
  static constexpr std::uint32_t SdrCnt0 = 0x1000, SdrCnt1 = 0x2000, SdrCnt2 = 0x4000, SdrCnt3 = 0x8000;
  static constexpr std::uint32_t SdrSet3 = 0x10000, SdrSet2 = 0x20000, SdrSet1 = 0x40000, SdrSet0 = 0x80000;
  static constexpr std::uint32_t SdrLeftmost = 0x100000;
  static constexpr std::uint32_t SdrClear = SdrNoggleCnt2 | SdrIrq3 | SdrCnt0 | SdrSet3 | SdrLeftmost;
  static constexpr std::uint32_t SdrActive = 0x0FFF | SdrSet3 | SdrSet2 | SdrSet1 | SdrSet0;
  static constexpr std::uint32_t SdrAllCnt = SdrCnt0 | SdrCnt1 | SdrCnt2 | SdrCnt3;
  // One cycle of the line; true if the SDR interrupt flag is set now.
  bool sdr_cycle();
  [[nodiscard]] bool sdr_active() const {
    const auto cnt = sdr_delay_ & SdrAllCnt;
    return (sdr_delay_ & SdrActive) != 0 || (cnt != 0 && cnt != SdrAllCnt);
  }
  void sdr_irq(std::uint64_t& delay);
  void sdr_direction_change(std::uint8_t cra);
  void tod_increment();
  void tod_check_alarm();

  Model model_;
  std::uint16_t counter_a_ = 0xFFFF, counter_b_ = 0xFFFF;
  std::uint16_t latch_a_ = 0xFFFF, latch_b_ = 0xFFFF;
  std::uint64_t delay_ = 0, feed_ = 0;
  std::uint8_t cra_ = 0, crb_ = 0;
  std::uint8_t icr_ = 0, icr_ack_ = 0, imr_ = 0;
  std::uint8_t pb67_timer_mode_ = 0, pb67_timer_out_ = 0, pb67_toggle_ = 0;
  std::uint8_t pra_ = 0, prb_ = 0, ddra_ = 0, ddrb_ = 0;
  std::uint8_t ext_a_ = 0xFF, ext_b_ = 0xFF;
  bool cnt_in_ = true, sp_out_ = true;
  std::uint8_t serial_input_bits_ = 0, serial_input_byte_ = 0;
  std::uint8_t sdr_ = 0;
  std::uint32_t sdr_delay_ = SdrAllCnt;
  std::uint16_t shifter_ = 0;
  std::uint8_t sr_bits_ = 0;
  bool sdr_valid_ = false, sdr_force_finish_ = false, cnt_out_ = true;
  bool int_ = true;  // the INT pin's level: low (false) requests an interrupt
  bool pc_pulse_ = false;

  // The time of day: BCD tenths, seconds, minutes, hours (bit 7 PM), and the alarm.
  struct Tod {
    std::uint8_t tenth = 0, sec = 0, min = 0, hour = 1;
    [[nodiscard]] std::uint32_t value() const {
      return static_cast<std::uint32_t>(tenth) | static_cast<std::uint32_t>(sec) << 8 |
             static_cast<std::uint32_t>(min) << 16 | static_cast<std::uint32_t>(hour) << 24;
    }
  };
  Tod tod_, alarm_, latched_;
  bool tod_stopped_ = true;  // stopped by a write to the hours, until the tenths are written
  bool tod_frozen_ = false;  // the read latch: held from a read of the hours to a read of the tenths
  bool tod_matching_ = false;
  std::uint8_t tod_divider_ = 0;  // mains cycles towards the next tenth
};

} // namespace vitrine::devices
