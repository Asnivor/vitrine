// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// The CSG F018, the Commodore 65's "DMAgic": it takes the processor's bus and copies, fills, swaps or mixes blocks of
// memory from a list of commands in RAM. Written from the "C64DX System Specification" (Commodore, 1991), section 2.7,
// which describes the first version. The second one's list, a byte longer, is as the later ROMs' own lists and Xemu's
// notes on them have it (http://c65.lgb.hu/dma.html).
//
// cycle() makes one access to memory through `bus`:
//
//   std::uint8_t dma_read(std::uint32_t address, bool io);
//   void dma_write(std::uint32_t address, bool io, std::uint8_t value);
//
// Addresses are 23 bits. `io` is the bank byte's I/O bit: the machine shows its registers at $D000-$DFFF, and memory
// everywhere else.
class F018 {
public:
  enum class Revision : std::uint8_t {
    F018,   // eleven bytes a command, the direction, modulo and hold bits in the bank bytes
    F018B,  // twelve: the direction bits in the command, and a second command byte
  };

  void set_revision(Revision revision) { revision_ = revision; }
  [[nodiscard]] Revision revision() const { return revision_; }

  void reset();
  // Registers 0 to 2 are the list's address, and writing 0 starts it. 3 is the status, and reading it resumes a
  // command that an interrupt has stopped.
  void write(int reg, std::uint8_t value);
  std::uint8_t read(int reg);
  [[nodiscard]] std::uint8_t peek(int reg) const;

  // The processor has to wait.
  [[nodiscard]] bool active() const { return busy_ && !paused_; }
  // An interrupt request, which stops the commands that allow it.
  void set_interrupt(bool asserted) {
    if (asserted && busy_ && interruptible_) {
      paused_ = true;
    }
  }

  template <class Bus>
  void cycle(Bus& bus) {
    if (list_position_ < list_length()) {
      const std::uint32_t address = (list_address_ & 0xFF0000) | ((list_address_ + list_position_) & 0xFFFF);
      list_[list_position_++] = bus.dma_read(address, false);
      if (list_position_ == list_length()) {
        decode();
      }
      return;
    }
    switch (operation_) {
    case Operation::Fill:
      bus.dma_write(target_.full(), target_.io, fill_);
      next();
      break;
    case Operation::Copy:
      if (step_++ == 0) {
        source_byte_ = bus.dma_read(source_.full(), source_.io);
      } else {
        bus.dma_write(target_.full(), target_.io, source_byte_);
        next();
      }
      break;
    case Operation::Mix:
      if (step_ == 0) {
        source_byte_ = bus.dma_read(source_.full(), source_.io);
        ++step_;
      } else if (step_ == 1) {
        target_byte_ = bus.dma_read(target_.full(), target_.io);
        ++step_;
      } else {
        bus.dma_write(target_.full(), target_.io, mixed());
        next();
      }
      break;
    case Operation::Swap:
      switch (step_++) {
      case 0: source_byte_ = bus.dma_read(source_.full(), source_.io); break;
      case 1: target_byte_ = bus.dma_read(target_.full(), target_.io); break;
      case 2: bus.dma_write(source_.full(), source_.io, target_byte_); break;
      default:
        bus.dma_write(target_.full(), target_.io, source_byte_);
        next();
        break;
      }
      break;
    }
  }

  void sync_state(emu::StateArchive& ar);

private:
  enum class Operation : std::uint8_t { Copy, Mix, Swap, Fill };
  // One end of a transfer. The offset stays in its 64K.
  struct Pointer {
    std::uint32_t bank = 0;
    std::uint16_t offset = 0;
    std::int8_t direction = 1;  // 0: held
    bool modulo = false, io = false;
    [[nodiscard]] std::uint32_t full() const { return bank | offset; }
    void move(int distance) { offset = static_cast<std::uint16_t>(offset + distance); }
    void sync_state(emu::StateArchive& ar);
  };

  [[nodiscard]] unsigned list_length() const { return revision_ == Revision::F018B ? 12u : 11u; }
  void begin_command();
  void decode();
  void next();
  [[nodiscard]] std::uint8_t mixed() const;

  Revision revision_ = Revision::F018;
  std::array<std::uint8_t, 3> registers_{};
  bool busy_ = false, paused_ = false, interruptible_ = false, chained_ = false;
  std::uint32_t list_address_ = 0;
  std::array<std::uint8_t, 12> list_{};
  std::uint8_t list_position_ = 0;
  Operation operation_ = Operation::Copy;
  Pointer source_, target_;
  std::uint8_t fill_ = 0, minterms_ = 0;
  std::uint8_t step_ = 0, source_byte_ = 0, target_byte_ = 0;
  std::uint32_t left_ = 0;      // bytes, or bytes of a row with a modulo
  std::uint32_t rows_ = 0;      // rows after this one
  std::uint32_t row_length_ = 0;
  std::uint16_t modulo_ = 0;
};

} // namespace vitrine::devices
