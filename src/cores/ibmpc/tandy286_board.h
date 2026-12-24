// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ibmpc/board.h"

#include <cstdint>

namespace vitrine::cores::ibmpc {

// The Tandy 1000 TX and TL: an 80286 on what is otherwise a Tandy 1000. Its memory is 16 bits wide, but the slots, the
// ports and the TX's display have half of that. There is nothing beyond the first megabyte, where the address wraps
// round. This is Board as the side of an AT's processor (at_machine.cpp) asks for it: whole instructions, with what the
// DMA controller and the slower parts take from the processor added up.
class Tandy286Board final : public Board {
public:
  using Board::Board;

  void reset(std::int64_t time, bool cold);
  void run_events(std::int64_t time);

  bool take_processor_reset();
  bool take_map_change();
  int take_stall();
  // The processor's two pulses at once: the 8259 gives its vector with the second.
  std::uint8_t acknowledge_interrupt() {
    Board::acknowledge_interrupt();
    return Board::acknowledge_interrupt();
  }
  [[nodiscard]] devices::X87* coprocessor() { return x87_ ? &*x87_ : nullptr; }
  void coprocessor_error() { coprocessor_failed_ = true; }

  [[nodiscard]] const std::uint8_t* read_page(std::uint32_t address) const;
  [[nodiscard]] std::uint8_t* write_page(std::uint32_t address) const;
  [[nodiscard]] int memory_waits() const { return 1; }
  std::uint8_t read_memory(std::uint32_t address, std::int64_t time) {
    return Board::read_memory(wrapped(address), time);
  }
  void write_memory(std::uint32_t address, std::uint8_t value, std::int64_t time) {
    Board::write_memory(wrapped(address), value, time);
  }
  // What a byte takes beyond the two clocks of a cycle, where read_page() and write_page() have nothing.
  [[nodiscard]] int slow_waits(std::uint32_t address, std::int64_t time) const;
  // Whether a word there goes over the bus in two cycles.
  [[nodiscard]] bool narrow(std::uint32_t address) const;

  void write_port(std::uint16_t port, std::uint8_t value, std::int64_t time);
  [[nodiscard]] int slot_waits(bool) const;
  [[nodiscard]] bool wide_port(std::uint16_t) const { return false; }
  std::uint16_t read_wide_port(std::uint16_t, std::int64_t) { return 0xFFFF; }
  void write_wide_port(std::uint16_t, std::uint16_t, std::int64_t) {}

  [[nodiscard]] Keyboard& keys() { return keyboard_; }
  [[nodiscard]] emu::Printer& printer() { return *this; }

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] static std::uint32_t wrapped(std::uint32_t address) { return address & (kAddressSpace - 1); }
  void run_dma();
  void run_refresh();

  int stall_ = 0;
  std::int64_t refresh_event_ = 0;
};

} // namespace vitrine::cores::ibmpc
