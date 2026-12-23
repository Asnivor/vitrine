// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace vitrine::devices {

// What an Intel 80186 has on its chip besides the CPU (`devices/cpu/i80186`): the interrupt controller, three timers,
// two DMA channels and the chip selects, behind a block of 256 bytes of registers, the peripheral control block. The RM
// Nimbus, the Mindset and the TeleNova Compis are built on it. Written from Intel's 80186 data sheet and the
// "80186/80188 User's Manual"; MAME's i186.cpp (BSD-3-Clause) was the second opinion.
//
// Time is in clocks of the CPU, counted from any moment that the machine likes. The machine calls advance_to() before
// it touches anything here, and again at next_event(). Interrupts: interrupt_request() is the CPU's INTR. DMA: while
// dma_due() is true, the machine calls transfer() between instructions and stalls the CPU for the clocks it returns.
//
// The block is always found in the I/O space, as every machine here has it; the slave ("iRMX 86") mode of the interrupt
// controller isn't built. The registers of the chip selects only keep what is written to them.
class I80186Peripherals {
public:
  static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();
  static constexpr std::size_t kTimers = 3;
  static constexpr std::size_t kChannels = 2;
  static constexpr std::size_t kInterruptPins = 4;

  // The registers' offsets in the block.
  enum Register : std::uint8_t {
    kEndOfInterrupt = 0x22,
    kPoll = 0x24,
    kPollStatus = 0x26,
    kMask = 0x28,
    kPriorityMask = 0x2A,
    kInService = 0x2C,
    kRequest = 0x2E,
    kInterruptStatus = 0x30,
    kTimerControl = 0x32,
    kDma0Control = 0x34,
    kDma1Control = 0x36,
    kInt0Control = 0x38,
    kInt3Control = 0x3E,
    kTimer0 = 0x50, // each timer: count, maximum A, maximum B, mode
    kTimer1 = 0x58,
    kTimer2 = 0x60,
    kChipSelects = 0xA0, // UMCS, LMCS, PACS, MMCS, MPCS
    kDma0 = 0xC0,        // each channel: source (two words), destination (two words), count, control
    kDma1 = 0xD0,
    kRelocation = 0xFE,
  };

  // A timer's mode register.
  static constexpr std::uint16_t kTimerEnable = 0x8000;
  static constexpr std::uint16_t kTimerInhibit = 0x4000; // a write with it clear leaves EN alone
  static constexpr std::uint16_t kTimerInterrupt = 0x2000;
  static constexpr std::uint16_t kTimerInUseB = 0x1000;
  static constexpr std::uint16_t kTimerMaximumReached = 0x0020;
  static constexpr std::uint16_t kTimerRetrigger = 0x0010;
  static constexpr std::uint16_t kTimerPrescaled = 0x0008; // counts what timer 2 gives
  static constexpr std::uint16_t kTimerExternal = 0x0004;
  static constexpr std::uint16_t kTimerAlternate = 0x0002; // maximum A, then maximum B
  static constexpr std::uint16_t kTimerContinuous = 0x0001;

  // A DMA channel's control register.
  static constexpr std::uint16_t kDmaDestinationMemory = 0x8000;
  static constexpr std::uint16_t kDmaDestinationDown = 0x4000;
  static constexpr std::uint16_t kDmaDestinationUp = 0x2000;
  static constexpr std::uint16_t kDmaSourceMemory = 0x1000;
  static constexpr std::uint16_t kDmaSourceDown = 0x0800;
  static constexpr std::uint16_t kDmaSourceUp = 0x0400;
  static constexpr std::uint16_t kDmaStopAtZero = 0x0200;
  static constexpr std::uint16_t kDmaInterruptAtZero = 0x0100;
  static constexpr std::uint16_t kDmaSynchronised = 0x00C0;
  static constexpr std::uint16_t kDmaPriority = 0x0020;
  static constexpr std::uint16_t kDmaTimerRequest = 0x0010;
  static constexpr std::uint16_t kDmaChange = 0x0004; // a write with it clear leaves ST alone
  static constexpr std::uint16_t kDmaStart = 0x0002;
  static constexpr std::uint16_t kDmaWords = 0x0001;

  void reset(std::int64_t now);

  // ---- registers ----
  // Whether an I/O port is one of the block's.
  [[nodiscard]] bool answers(std::uint16_t port) const { return (port & 0xFF00) == ((relocation_ << 8) & 0xFF00); }
  [[nodiscard]] std::uint16_t read(int offset);
  [[nodiscard]] std::uint16_t peek(int offset) const; // without what reading it does
  // Always a whole register: for a byte, the CPU puts all of AX on the bus.
  void write(int offset, std::uint16_t value);

  // ---- time ----
  void advance_to(std::int64_t now);
  // The next moment when something here changes on its own that the CPU or the DMA would notice.
  [[nodiscard]] std::int64_t next_event() const { return next_event_; }

  // ---- interrupts ----
  void set_interrupt_pin(std::size_t pin, bool level);
  [[nodiscard]] bool interrupt_request() const { return requested_vector_ >= 0; }
  struct Acknowledged {
    std::uint8_t vector = 0;
    int cascade = -1; // the pin (0 or 1) whose external controller gives the vector instead
  };
  [[nodiscard]] Acknowledged acknowledge();

  // ---- timers ----
  // TMR IN 0 and 1: high with nothing on them, which lets the timers run.
  void set_timer_input(std::size_t timer, bool level);
  [[nodiscard]] bool timer_output(std::size_t timer) const { return (timers_[timer].control & kTimerInUseB) == 0; }
  // Clocks from one end of the count to the next, both counts together in the alternate mode; 0 while it is stopped or
  // counts something else than the CPU's clock and timer 2. For baud rates.
  [[nodiscard]] std::int64_t timer_period(std::size_t timer) const;

  // ---- DMA ----
  void set_dma_request(std::size_t channel, bool level);
  [[nodiscard]] bool dma_due() const { return due_channel() >= 0; }
  // One transfer of the channel whose turn it is, in clocks. Bus has:
  //   std::uint16_t dma_read(bool memory, std::uint32_t address, bool word);
  //   void dma_write(bool memory, std::uint32_t address, std::uint16_t value, bool word);
  template <class Bus>
  int transfer(Bus& bus);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kClocksPerCount = 4;
  static constexpr int kTransferClocks = 8; // two bus cycles

  struct Timer {
    std::uint16_t count = 0;
    std::uint16_t maximum_a = 0;
    std::uint16_t maximum_b = 0;
    std::uint16_t control = 0;
    bool input = true;
    bool triggered = false; // in the retrigger mode: the input has risen since the timer was enabled
  };
  struct Channel {
    std::uint32_t source = 0;
    std::uint32_t destination = 0;
    std::uint16_t count = 0;
    std::uint16_t control = 0;
    bool request = false;       // the pin
    bool timer_request = false; // timer 2 has asked for a transfer
  };
  // Where a request came from, and which bit of the in-service register it takes.
  enum Source : std::uint8_t { kSourceTimer, kSourceDma0, kSourceDma1, kSourcePin0, kSourcePin3 = kSourcePin0 + 3 };

  [[nodiscard]] static int distance(const Timer& timer);
  [[nodiscard]] bool counts_clocks(std::size_t timer) const;
  void count_once(std::size_t timer);
  void reach_maximum(std::size_t timer);
  void write_timer_mode(std::size_t timer, std::uint16_t value);
  void plan();

  [[nodiscard]] static std::uint8_t service_bit(int source) {
    return source == kSourceTimer ? 0x01 : static_cast<std::uint8_t>(0x04 << (source - kSourceDma0));
  }
  [[nodiscard]] std::uint8_t control_of(int source) const;
  [[nodiscard]] bool pending(int source) const;
  void choose_interrupt();
  void end_of_interrupt(std::uint16_t value);
  [[nodiscard]] std::uint16_t read_masks() const;
  void write_masks(std::uint16_t value);
  [[nodiscard]] std::uint16_t requests() const;

  [[nodiscard]] bool due(const Channel& channel) const;
  [[nodiscard]] int due_channel() const;
  void finish_transfer(std::size_t channel, int size);

  std::array<Timer, kTimers> timers_{};
  std::array<Channel, kChannels> channels_{};
  std::array<std::uint16_t, 5> chip_selects_{};
  std::uint16_t relocation_ = 0x20FF;
  std::int64_t counted_ = 0; // the time up to which the timers have counted, a multiple of four clocks
  std::int64_t next_event_ = kNever;
  int last_channel_ = 1; // the one that had the last transfer: equal ones take turns

  std::array<std::uint8_t, 4> pin_controls_{};
  std::array<bool, 4> pins_{};
  std::array<bool, 4> pin_latched_{};
  std::uint8_t timer_interrupt_control_ = 0x0F;
  std::array<std::uint8_t, 2> dma_interrupt_controls_{};
  std::uint8_t timer_status_ = 0; // which timers ask
  std::array<bool, 2> dma_pending_{};
  std::uint8_t priority_mask_ = 7;
  std::uint8_t in_service_ = 0;
  int requested_vector_ = -1;
  int requested_source_ = 0;
};

template <class Bus>
int I80186Peripherals::transfer(Bus& bus) {
  const int turn = due_channel();
  if (turn < 0) {
    return 0;
  }
  const auto index = static_cast<std::size_t>(turn);
  // A copy, as the transfer itself may change the request.
  const Channel channel = channels_[index];
  channels_[index].timer_request = false;
  const bool word = (channel.control & kDmaWords) != 0;
  const std::uint16_t value = bus.dma_read((channel.control & kDmaSourceMemory) != 0, channel.source, word);
  bus.dma_write((channel.control & kDmaDestinationMemory) != 0, channel.destination, value, word);
  finish_transfer(index, word ? 2 : 1);
  last_channel_ = turn;
  return kTransferClocks;
}

} // namespace vitrine::devices
