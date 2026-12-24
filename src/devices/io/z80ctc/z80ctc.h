// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <limits>

namespace vitrine::devices {

// The Zilog Z80 CTC (Z8430): four 8-bit counter/timer channels with a shared interrupt vector, made to sit
// in a Z80 interrupt daisy chain. Written from Zilog's Z80 CTC product specification and user manual; MAME's
// z80ctc (BSD-3-Clause) was read to confirm the corner cases (a control word that changes mode while counting,
// a time constant written while counting). See README.md.
//
// Time is the CPU's clock (the CTC's own phi), counted by the machine as an absolute cycle number that only
// goes forward. The device is lazy: the machine calls run_to(now) whenever now reaches next_event() (the next
// zero count) and before it looks at the interrupt line. Reads and writes carry the cycle they happen on and
// catch the device up first. Nothing here allocates; there are no virtual calls.
//
// A channel's CLK/TRG input is driven either as a level (set_trigger, pulse_trigger: a line such as a video
// chip's interrupt or a tape's edges) or as a free-running clock of a fixed period (set_trigger_clock: the
// MTX's 4 MHz / 13 baud clock), which costs nothing per edge. Each channel's ZC/TO pulse can be wired to
// something else (another channel's trigger, a serial chip's baud clock) through a plain function pointer.
class Z80Ctc {
public:
  static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();

  // The channel control word's bits.
  static constexpr std::uint8_t kInterrupt = 0x80;     // interrupt on zero count
  static constexpr std::uint8_t kCounter = 0x40;       // counter mode (else timer)
  static constexpr std::uint8_t kPrescale256 = 0x20;   // timer: prescaler 256 (else 16)
  static constexpr std::uint8_t kRisingEdge = 0x10;    // CLK/TRG's active edge
  static constexpr std::uint8_t kTriggerStart = 0x08;  // timer: wait for a CLK/TRG edge to start
  static constexpr std::uint8_t kTimeConstant = 0x04;  // a time constant follows
  static constexpr std::uint8_t kReset = 0x02;         // software reset
  static constexpr std::uint8_t kControl = 0x01;       // a control word (else the vector, to channel 0)

  // A timer starts "on the rising edge of T2 of the machine cycle following" the one that loaded its time
  // constant, or after its trigger edge has been synchronised to the clock: modelled as this many clocks
  // after the event.
  static constexpr int kStartDelay = 2;

  using ZeroCountFn = void (*)(void* context, int channel, std::int64_t cycle);

  Z80Ctc() { reset(); }

  // /RESET: every channel stops, its interrupts are cleared (asking and in service). The vector is kept.
  void reset();

  // A ZC/TO output's listener (channels 0-2 have the pin; channel 3 has none, as on the chip).
  void set_zero_count_listener(ZeroCountFn fn, void* context) {
    zc_fn_ = fn;
    zc_context_ = context;
  }

  // The CPU's I/O to channel `channel` (the port's two low address bits) at `cycle`.
  [[nodiscard]] std::uint8_t read(int channel, std::int64_t cycle);
  void write(int channel, std::uint8_t value, std::int64_t cycle);

  // The CLK/TRG input of a channel, as a level: the active edge (the control word's bit 4) counts in counter
  // mode, or starts a timer waiting for its trigger.
  void set_trigger(int channel, bool level, std::int64_t cycle);
  // A pulse on CLK/TRG (the line changes and changes back): exactly one active edge.
  void pulse_trigger(int channel, std::int64_t cycle);
  // CLK/TRG driven by a free-running clock: an active edge every `period` cycles, the first at `phase`
  // (0 period: back to a level input). Fixed wiring, so not part of the state.
  void set_trigger_clock(int channel, int period, std::int64_t phase);
  // The same for a machine that switches what drives the input while it runs: a counter goes on from where it was.
  void switch_trigger_clock(int channel, int period, std::int64_t phase, std::int64_t cycle);

  // Runs the channels up to `cycle`: every zero count at or before it, in order.
  void run_to(std::int64_t cycle);
  // The cycle of the next zero count of a running channel (kNever if none is due).
  [[nodiscard]] std::int64_t next_event() const;
  // The same of one channel.
  [[nodiscard]] std::int64_t next_event(int channel) const;

  // ---- the daisy chain ----

  // /INT: a channel asks for an interrupt and no channel of higher priority in this device is in service.
  [[nodiscard]] bool interrupt_request() const;
  // IEO, given IEI: high only with IEI high and no channel in service (from its acknowledge to its RETI).
  [[nodiscard]] bool ieo(bool iei) const;
  // The interrupt acknowledge, when this device's request is the one taken: the highest-priority channel
  // asking goes into service and its vector is returned.
  std::uint8_t acknowledge();
  // The CPU fetched RETI (ED 4D), with IEI high: the channel in service with the highest priority leaves it.
  void reti();
  // What the device would put on the bus at an acknowledge, without acknowledging.
  [[nodiscard]] std::uint8_t vector_peek() const;

  // ---- for debuggers and tests ----
  [[nodiscard]] std::uint8_t control(int channel) const { return ch_[ch(channel)].control; }
  [[nodiscard]] int time_constant(int channel) const { return ch_[ch(channel)].tc; }
  [[nodiscard]] std::uint8_t vector() const { return vector_; }
  [[nodiscard]] bool pending(int channel) const { return ch_[ch(channel)].pending; }
  [[nodiscard]] bool in_service(int channel) const { return ch_[ch(channel)].in_service; }
  [[nodiscard]] bool running(int channel) const { return ch_[ch(channel)].state == State::Running; }
  // The down counter as a read would give it, without side effects (after run_to).
  [[nodiscard]] std::uint8_t peek_counter(int channel, std::int64_t cycle) const;

  void sync_state(emu::StateArchive& ar);

private:
  enum class State : std::uint8_t {
    Stopped,      // reset, or waiting for its time constant
    WaitTrigger,  // a timer waiting for its trigger edge
    Running,      // counting
  };

  struct Channel {
    std::uint8_t control = kReset;
    int tc = 256;             // the time constant register (0 written means 256)
    int down = 256;           // the down counter, when not counting on a grid (below)
    State state = State::Stopped;
    bool waiting_tc = false;  // the next write is a time constant
    bool trigger = false;     // CLK/TRG's level (a level input)
    // Counting on a grid (a running timer, or a counter on a clocked CLK/TRG): the down counter was
    // `count_from` at `start`, and steps at every grid point `phase` + k * `step` after it.
    bool grid = false;
    std::int64_t start = 0;
    std::int64_t phase = 0;
    int step = 16;
    int count_from = 256;
    bool pending = false;     // asking for an interrupt
    bool in_service = false;  // acknowledged, until its RETI
    // a clocked CLK/TRG (wiring, not state)
    int clock_period = 0;
    std::int64_t clock_phase = 0;
  };

  static std::size_t ch(int channel) { return static_cast<std::size_t>(channel & 3); }
  [[nodiscard]] static int prescale(const Channel& c) { return (c.control & kPrescale256) != 0 ? 256 : 16; }
  [[nodiscard]] static bool timer(const Channel& c) { return (c.control & kCounter) == 0; }
  [[nodiscard]] static std::int64_t floor_div(std::int64_t a, std::int64_t b) {
    return a >= 0 ? a / b : -((-a + b - 1) / b);
  }
  // Grid points in (from, to].
  [[nodiscard]] static std::int64_t steps(const Channel& c, std::int64_t from, std::int64_t to) {
    return to <= from ? 0 : floor_div(to - c.phase, c.step) - floor_div(from - c.phase, c.step);
  }
  [[nodiscard]] static std::int64_t zero_at(const Channel& c) {
    return c.phase + (floor_div(c.start - c.phase, c.step) + c.count_from) * c.step;
  }
  [[nodiscard]] static int value_at(const Channel& c, std::int64_t cycle);
  // Puts a channel on its grid from `at`, counting down from `from`: a timer on its prescaler (from `at`), a
  // counter on its CLK/TRG clock.
  void start_grid(Channel& c, std::int64_t at, int from) const;
  // Takes a channel off its grid, keeping its count.
  static void freeze(Channel& c, std::int64_t cycle);
  void zero_count(int channel, std::int64_t cycle);
  void active_edge(int channel, std::int64_t cycle);
  void begin_counting(int channel, std::int64_t cycle);

  std::array<Channel, 4> ch_{};
  std::uint8_t vector_ = 0;
  std::int64_t now_ = 0;  // run_to's high-water mark
  ZeroCountFn zc_fn_ = nullptr;
  void* zc_context_ = nullptr;
};

} // namespace vitrine::devices
