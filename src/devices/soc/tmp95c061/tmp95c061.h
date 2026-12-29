// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/ngp/cpu/ (interrupts.cpp, timers.cpp, adc.cpp, watchdog.cpp, io.cpp, memory.cpp)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/cpu/tlcs900h/tlcs900h.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace vitrine::devices {

// What Toshiba's TMP95C061 has round its TLCS-900/H: interrupts and the vectors of the four channels, two pairs of
// timers of eight bits and two of sixteen, a converter, a watchdog and the selects of outside memory. The machine has
// the processor: it calls serve() between instructions, step() for every clock, and read() and write() for the
// registers at 00h to 7Fh.
class Tmp95c061 {
public:
  static constexpr std::size_t kRegisters = 0x80;
  static constexpr int kNoSelect = -1;

  // The pins that a machine drives.
  enum class Pin : std::uint8_t { Nmi, Int0, Int4, Int5, Int6, Int7, Ti0 };
  // Interrupts by their vectors, a quarter of them less 20h.
  enum class Source : std::uint8_t {
    Nmi = 0,
    Watchdog = 1,
    Int0 = 2,
    Int4 = 3,
    Int5 = 4,
    Int6 = 5,
    Int7 = 6,
    Timer0 = 8,
    Timer1,
    Timer2,
    Timer3,
    Compare4,
    Compare5,
    Compare6,
    Compare7,
    Received0,
    Sent0,
    Received1,
    Sent1,
    Converted,
    Channel0,
    Channel1,
    Channel2,
    Channel3
  };

  void power_on();

  void step(int clocks) {
    if (busy_ || watching()) {
      step_slowly(clocks);
    }
    if ((registers_[kRun] & kPrescaler) != 0) {
      prescale(static_cast<std::uint32_t>(clocks));
    }
  }

  [[nodiscard]] std::uint8_t read(unsigned address);
  [[nodiscard]] std::uint8_t look(unsigned address) const; // without what reading does
  void write(unsigned address, std::uint8_t value);

  void set_pin(Pin pin, bool level);
  void set_nmi_enabled(bool enabled) { nmi_enabled_ = enabled; }
  void set_analog(unsigned channel, unsigned value) { analog_[channel & 3] = static_cast<std::uint16_t>(value); }
  // TO3 has gone up since the last call.
  bool take_to3() {
    const bool risen = to3_risen_;
    to3_risen_ = false;
    return risen;
  }

  // Which select an address outside the chip has, or kNoSelect, and how it is reached.
  [[nodiscard]] int select(std::uint32_t address) const {
    for (std::size_t index = 0; index < kSelects; ++index) {
      if (selects_[index].enabled && ((address ^ selects_[index].start) & selects_[index].compared) == 0) {
        return static_cast<int>(index);
      }
    }
    return kNoSelect;
  }
  [[nodiscard]] Tlcs900Access access(int select) const {
    return select == kNoSelect ? others_ : selects_[static_cast<std::size_t>(select)].access;
  }

  // Lets the processor take what waits: an interrupt, or a transfer in its place. True if there was something.
  template <class Cpu>
  bool serve(Cpu& cpu) {
    if (pending_ == 0) {
      return false;
    }
    const auto next = choose(cpu.mask());
    if (!next) {
      return false;
    }
    cpu.wake();
    accept(next->number);
    const unsigned vector = vector_of(next->number);
    if (next->channel >= 0) {
      const auto channel = static_cast<unsigned>(next->channel);
      if (cpu.transfer(channel)) {
        registers_[kStarts + channel] = 0;
        raise(static_cast<Source>(static_cast<unsigned>(Source::Channel0) + channel));
      }
      return true;
    }
    cpu.interrupt(static_cast<std::uint8_t>(vector));
    constexpr unsigned kHighest = 7;
    cpu.set_mask(next->priority < kHighest ? next->priority + 1 : kHighest);
    return true;
  }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr unsigned kPortA = 0x1E, kRun = 0x20, kStarts = 0x7C;
  static constexpr unsigned kPrescaler = 0x80;
  static constexpr std::size_t kSelects = 4;

  struct Chosen {
    unsigned number = 0;
    unsigned priority = 0;
    int channel = -1;
  };
  struct Select {
    bool enabled = false;
    std::uint32_t start = 0;
    std::uint32_t compared = 0;
    Tlcs900Access access;
  };
  struct Wide { // a timer of sixteen bits
    std::uint16_t counter = 0;
    std::uint16_t compare = 0; // the first one, which can wait in a buffer
    std::array<std::uint16_t, 2> captured{};
  };

  [[nodiscard]] static constexpr unsigned vector_of(unsigned number) { return 0x20 + number * 4; }
  [[nodiscard]] static constexpr std::uint32_t bit_of(Source source) { return 1U << static_cast<unsigned>(source); }
  [[nodiscard]] std::optional<Chosen> choose(unsigned mask) const;
  void accept(unsigned number);
  void raise(Source source) { pending_ |= bit_of(source); }
  void drop(Source source) { pending_ &= ~bit_of(source); }
  void write_priorities(unsigned address, std::uint8_t value);
  void update_selects();

  [[nodiscard]] bool watching() const { return (registers_[kWatchMode] & 0x80) != 0; }
  void step_slowly(int clocks);
  void prescale(std::uint32_t clocks);
  void tick(std::uint32_t number);
  [[nodiscard]] bool runs(unsigned timer) const { return (registers_[kRun] >> timer & 1) != 0; }
  void clock_lower(unsigned pair);
  void clock_upper(unsigned pair);
  void lower_alone(unsigned pair);
  void lower_with_two(unsigned pair);
  void lower_as_pulse(unsigned pair);
  void load_buffer(unsigned pair);
  void flip(unsigned pair, bool wanted);
  void clock_wide(unsigned which);
  void capture(unsigned which, unsigned place);
  void capture_edge(unsigned which, unsigned input, bool level);
  void write_run(std::uint8_t value);
  void write_flip_flops(std::uint8_t value);
  void write_wide(unsigned which, unsigned address, std::uint8_t value);
  void write_wide_flips(unsigned which, std::uint8_t value);
  void update_to3();

  static constexpr unsigned kWatchMode = 0x6E;

  std::array<std::uint8_t, kRegisters> registers_{}; // as they were written
  std::uint32_t pending_ = 0;
  bool nmi_enabled_ = false;
  std::array<bool, 7> pins_{};

  std::uint32_t prescaler_ = 0;
  std::array<std::uint8_t, 4> counters_{};
  std::array<std::uint8_t, 2> compares_{}; // of timers 0 and 2, which can wait in a buffer
  std::array<bool, 2> flips_{};            // TFF1 and TFF3
  std::array<Wide, 2> wides_{};
  std::array<bool, 3> wide_flips_{}; // TFF4, TFF5 and TFF6
  bool to3_ = false;
  bool to3_risen_ = false;

  std::array<std::uint16_t, 4> analog_{};
  std::array<std::uint16_t, 4> results_{};
  bool busy_ = false;
  bool converted_ = false;
  std::int32_t converting_ = 0;
  std::int32_t watched_ = 0;

  std::array<Select, kSelects> selects_{};
  Tlcs900Access others_;
};

} // namespace vitrine::devices
