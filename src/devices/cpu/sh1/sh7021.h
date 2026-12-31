// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Hitachi's SH7021: an SH-1 with 32K of ROM, 1K of RAM, four channels of DMA, five timers, two serial lines and the
// control of the buses outside. Casio's Loopy is built round one. See README.md for the timing and where it is from.

#pragma once

#include "common/least.h"
#include "devices/cpu/sh1/sh7021_units.h"
#include "devices/cpu/sh2/sh2_units.h"
#include "devices/cpu/sh2/sh_program.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>

namespace vitrine::devices {

// Link is called directly. Addresses have 28 bits; bit 27 chooses between a bus of 8 bits and one of 16.
//   std::uint32_t sh7021_read(std::uint32_t address, int bytes);    // 1 or 2, even for 2
//   void sh7021_write(std::uint32_t address, std::uint32_t value, int bytes);
//   int sh7021_clocks(std::uint32_t address, int bytes, bool writes);  // what such an access takes in the areas 2, 3,
//                                                     // 4, 6 and 7. The chip knows the others itself
//   std::uint16_t sh7021_pins(int port);              // 0 for A, 1 for B
//   void sh7021_sent(int line, std::uint8_t value, std::int64_t time);
//   void sh7021_alarm(std::int64_t time);             // set_alarm()'s time has come
template <class Link>
class Sh7021 : public ShProgram<Sh7021<Link>, ShGeneration::One> {
  using Program = ShProgram<Sh7021<Link>, ShGeneration::One>;
  friend Program;

public:
  static constexpr std::size_t kRomSize = 0x8000;
  static constexpr std::size_t kRamSize = 0x400;

  // `rom` has to be kRomSize long, and stays the caller's.
  Sh7021(Link& link, std::span<const std::uint8_t> rom) : link_(link), rom_(rom) {}

  void power_on(std::int64_t time);
  // Reads where to start, and the stack.
  void reset(std::int64_t time);

  // One instruction with what comes before it, or a unit of DMA, or a rest.
  void step();

  [[nodiscard]] std::int64_t time() const { return time_; }
  // When something is being read, as the board sees it: a program that runs from outside samples a clock before its
  // access ends.
  [[nodiscard]] std::int64_t sample_time() const { return time_ - (reading_ && external_ && !dma_ ? 1 : 0); }
  // Of the instruction that comes next. What jumps leave in between has none.
  [[nodiscard]] std::uint32_t next() const { return ready_ ? op_at_ : pc_; }
  [[nodiscard]] bool at_instruction() const { return ready_; }
  // For a debugger, between two instructions
  void go_to(std::uint32_t address) {
    pc_ = address;
    ready_ = slot_ = false;
    fetch_clocks_ = 1;
  }

  // The board's next event. The chip looks after it between instructions, and while it waits for one.
  void set_alarm(std::int64_t time) {
    alarm_ = time;
    find_attention();
  }

  // Edges and levels from outside, which came at `time`.
  void pulse_nmi(std::int64_t time) {
    nmi_ = true;
    settle_interrupts(time);
  }
  // Pin 12 is IRQ0, 14 is IRQ2, if port A's control says so.
  void pulse_pin(int pin, std::int64_t time) {
    if (pin_function(pin) == 1) {
      edges_ |= static_cast<std::uint8_t>(1U << (pin - kFirstIrqPin));
      settle_interrupts(time);
    }
  }
  // Pin 13 is IRQ1 or asks for DMA.
  void set_pin13(bool low, std::int64_t time);
  [[nodiscard]] bool pin13_low() const { return pin13_low_; }
  // 1 for an interrupt; what the others mean depends on the pin
  [[nodiscard]] int pin_function(int pin) const { return port_control_[0] >> ((pin - 8) * 2) & 3; }

  // The word that the program will fetch next: a bus that nobody drives still has it.
  [[nodiscard]] std::uint16_t word_ahead() { return static_cast<std::uint16_t>(raw<2>(here_ & ~1U)); }
  [[nodiscard]] bool in_dma() const { return dma_; }

  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::span<const std::uint8_t> ram() const { return ram_; }

  void sync_state(emu::StateArchive& archive);

private:
  using Program::asleep_;
  using Program::bad_slot_;
  using Program::here_;
  using Program::kAddressError;
  using Program::kDmaAddressError;
  using Program::kIllegalSlot;
  using Program::kNone;
  using Program::kStack;
  using Program::late_;
  using Program::mask_;
  using Program::pc_;
  using Program::r_;
  using Program::shielded_;
  using Program::slot_;
  using Program::vbr_;
  using typename Program::Need;

  static constexpr int kFirstIrqPin = 12;
  static constexpr int kMaskable = 15;
  static constexpr int kRefreshClocks = 3;

  [[nodiscard]] static constexpr std::uint32_t area_of(std::uint32_t address) { return address >> 24 & 15; }
  [[nodiscard]] static constexpr bool on_chip_ram(std::uint32_t address) { return area_of(address) == 15; }
  [[nodiscard]] static constexpr bool dynamic(std::uint32_t address) { return (area_of(address) & 7) == 1; }
  // What is fetched over the chip's own bus, of 32 bits
  [[nodiscard]] static constexpr bool inside(std::uint32_t address) {
    return on_chip_ram(address) || (area_of(address) & 7) == 0;
  }

  // ---- memory ----
  template <int kBytes>
  std::uint32_t read(std::uint32_t address);
  template <int kBytes>
  void write(std::uint32_t address, std::uint32_t value);
  [[nodiscard]] std::uint32_t read_locked(std::uint32_t address) { return read<1>(address); }
  // The access itself, without its time
  template <int kBytes>
  std::uint32_t raw(std::uint32_t address);
  template <int kBytes>
  void put_raw(std::uint32_t address, std::uint32_t value);
  void charge(std::uint32_t address, int bytes, bool writes);
  [[nodiscard]] std::int64_t refresh_wait(std::int64_t time) const;
  int dynamic_clocks(std::uint32_t address, int bytes, bool writes);
  [[nodiscard]] int dma_clocks(std::uint32_t address, int bytes, bool writes, std::int64_t at);
  int dma_access(std::uint32_t address, int bytes, bool writes, std::int64_t at);
  void fetch();

  // ---- the registers inside, from 05FFFE00h ----
  template <int kBytes>
  std::uint32_t read_inside(std::uint32_t address);
  template <int kBytes>
  void write_inside(std::uint32_t address, std::uint32_t value);
  std::uint16_t read_register(std::uint32_t offset);
  void write_register(std::uint32_t offset, std::uint16_t value);
  std::uint16_t read_dma_register(std::uint32_t offset);
  void write_dma_register(std::uint32_t offset, std::uint16_t value);

  // ---- DMA ----
  struct Channel {
    std::uint32_t source = 0;
    std::uint32_t target = 0;
    std::uint32_t count = 0;
    std::uint16_t control = 0;
    bool end_seen = false;
    bool runs = false;
    bool started = false;
    std::int64_t begins = 0;
    std::uint32_t edges = 0;
    [[nodiscard]] unsigned mode() const { return control >> 8 & 15U; }
    [[nodiscard]] bool burst() const { return (control & 0x10) != 0; }
    [[nodiscard]] bool by_edge() const { return mode() == 0 && (control & 0x20) != 0; }
    [[nodiscard]] bool wanted() const { return (control & 3) == 1 && count != 0; }
    [[nodiscard]] bool interrupt() const { return (control & 6) == 6; }
  };
  [[nodiscard]] bool asked(const Channel& channel) const;
  [[nodiscard]] bool can_move(const Channel& channel) const {
    return (dma_operation_ & 5) == 1 && channel.wanted() && asked(channel);
  }
  [[nodiscard]] bool dma_answers(unsigned mode) const {
    return std::ranges::any_of(channels_, [mode](const Channel& each) { return each.wanted() && each.mode() == mode; });
  }
  void wake_dma();
  bool run_dma();
  int transfer(Channel& channel);

  // ---- interrupts, and what else comes by itself ----
  void settle_interrupts(std::int64_t time);
  void settle_pin13(bool may_be_edge, std::int64_t time);
  void find_attention() {
    attention_ = least(timers_.due(), watchdog_.due(), lines_[0].due(), lines_[1].due(), refresh_.due(), alarm_);
  }
  void catch_up() {
    while (time_ >= attention_) {
      attend();
    }
  }
  void attend();
  bool rest();
  void take_interrupt();
  void raise(std::uint8_t vector, std::uint32_t back);

  // ---- the program ----
  void prepare(std::uint32_t op, std::uint32_t need);
  void spend(ShCost cost);
  void multiplied(int clocks);
  void jump_now(std::uint32_t target);
  void jump_late(std::uint32_t target);
  static constexpr bool touches(std::uint32_t op, std::uint32_t need, std::size_t index);

  Link& link_;
  std::span<const std::uint8_t> rom_;
  std::array<std::uint8_t, kRamSize> ram_{};
  std::int64_t time_ = 0;
  std::int64_t attention_ = 0; // when something beside the program needs to be looked at
  std::int64_t alarm_ = kSh2Never;

  // The instruction that has been fetched, and the one that is on its way
  std::uint16_t op_ = 0;
  std::uint32_t op_at_ = 0;
  bool ready_ = false;
  std::uint16_t fetched_ = 0;
  int fetch_clocks_ = 1;
  std::uint32_t jump_at_ = 0; // of the jump before a slot
  std::uint32_t target_ = 0;
  enum class Jump : std::uint8_t { None, Now, Late } jump_ = Jump::None;

  // What decides over a clock more or less
  bool external_ = false; // the instruction came over a bus outside
  bool executing_ = false;
  bool reading_ = false;
  bool sequence_ = false; // an exception's
  bool pushed_ = false;   // and it has pushed the first word
  bool accessed_ = false; // this instruction has been to the buses outside, or the one before
  bool accessed_before_ = false;
  bool loaded_dynamic_ = false; // has read dynamic memory
  bool loaded_dynamic_before_ = false;
  bool returned_ = false; // the next instruction is the one that RTE returns to
  bool fault_ = false;    // an address that isn't even
  int port_clocks_ = 0;   // on the chip's own bus, which the fetches share
  bool port_only_inside_ = false;
  bool port_waited_ = false;
  int trailing_ = 0; // a clock that comes after the next look at the interrupts
  std::int64_t multiplier_free_ = 0;
  std::int64_t multiplier_ready_ = 0;
  std::uint32_t row_ = std::numeric_limits<std::uint32_t>::max(); // of the dynamic memory that is open
  std::int64_t row_used_ = -1;

  Sh7021Timers timers_;
  Sh7021Refresh refresh_;
  Sh2Watchdog watchdog_;
  std::array<Sh2Serial, 2> lines_{};

  std::array<Channel, 4> channels_{};
  std::uint16_t dma_operation_ = 0;
  int owed_ = 0;      // units that DMA has before the program's next instruction
  int transfers_ = 0; // that the last instruction has made
  bool dma_busy_ = false;
  bool dma_ = false; // it is DMA that accesses

  std::array<std::uint16_t, 5> levels_{};
  std::uint16_t interrupt_control_ = 0;
  std::uint8_t edges_ = 0; // of the eight pins, kept until they are answered
  bool nmi_ = false;
  bool pin13_low_ = false;
  bool irq1_low_ = false; // as the interrupts see it
  int level_ = 0;         // of the most urgent, 16 for the one that can't be masked
  std::uint8_t vector_ = 0;
  int edge_ = -1; // the pin whose edge that is
  std::int64_t asked_at_ = 0;

  std::array<std::uint16_t, 2> port_out_{};
  std::array<std::uint16_t, 2> port_direction_{};
  std::array<std::uint16_t, 4> port_control_{};
  std::uint16_t strobes_ = 0;
  std::array<std::uint16_t, 6> bus_control_{}; // 05FFFFA0h
  std::array<std::uint16_t, 5> breaks_{};      // 05FFFF90h, kept only
  std::array<std::uint8_t, 8> patterns_{};     // 05FFFFF0h, kept only
  std::uint8_t standby_ = 0;
};

} // namespace vitrine::devices

#include "devices/cpu/sh1/sh7021.inl"
