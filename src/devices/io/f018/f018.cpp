// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/f018/f018.h"

namespace vitrine::devices {

namespace {

// the command byte
constexpr std::uint8_t kOperation = 0x03, kChain = 0x04, kInterruptible = 0x08;
constexpr std::uint8_t kSourceDown = 0x10, kTargetDown = 0x20;  // the F018B's
// a bank byte
constexpr std::uint8_t kIo = 0x80;
constexpr std::uint8_t kDown = 0x40, kModulo = 0x20, kHold = 0x10;  // the first version's
// the F018B's second command byte
constexpr std::uint8_t kSourceModulo = 0x01, kSourceHold = 0x02, kTargetModulo = 0x04, kTargetHold = 0x08;
// the status register
constexpr std::uint8_t kBusy = 0x80, kChained = 0x01;

} // namespace

void F018::reset() {
  registers_.fill(0);
  busy_ = paused_ = interruptible_ = chained_ = false;
  list_position_ = 0;
  step_ = 0;
}

void F018::write(int reg, std::uint8_t value) {
  if (reg > 2) {
    return;
  }
  registers_[static_cast<std::size_t>(reg)] = value;
  if (reg == 0) {
    const std::uint32_t bank = registers_[2] & (revision_ == Revision::F018B ? 0x7Fu : 0x0Fu);
    list_address_ = bank << 16 | static_cast<std::uint32_t>(registers_[1]) << 8 | registers_[0];
    chained_ = false;
    begin_command();
  }
}

std::uint8_t F018::peek(int reg) const {
  return reg == 3 ? static_cast<std::uint8_t>((busy_ ? kBusy : 0) | (busy_ && chained_ ? kChained : 0)) : 0xFF;
}

std::uint8_t F018::read(int reg) {
  const std::uint8_t value = peek(reg);
  if (reg == 3) {
    paused_ = false;
  }
  return value;
}

void F018::begin_command() {
  busy_ = true;
  paused_ = false;
  interruptible_ = false;
  list_position_ = 0;
  step_ = 0;
}

void F018::decode() {
  const std::uint8_t command = list_[0];
  operation_ = static_cast<Operation>(command & kOperation);
  chained_ = (command & kChain) != 0;
  interruptible_ = (command & kInterruptible) != 0;
  fill_ = list_[3];
  const bool second = revision_ == Revision::F018B;
  const std::uint8_t options = second ? list_[9] : std::uint8_t{0};
  const std::size_t modulo_at = second ? 10 : 9;
  modulo_ = static_cast<std::uint16_t>(list_[modulo_at] | list_[modulo_at + 1] << 8);
  minterms_ = static_cast<std::uint8_t>((second ? options : command) >> 4);

  const auto pointer = [&](std::size_t at, bool down, bool hold, bool modulo) {
    Pointer result;
    const std::uint8_t bank = list_[at + 2];
    result.io = (bank & kIo) != 0;
    result.bank = static_cast<std::uint32_t>(bank & (second ? 0x7F : 0x0F)) << 16;
    result.offset = static_cast<std::uint16_t>(list_[at] | list_[at + 1] << 8);
    result.direction = static_cast<std::int8_t>(hold ? 0 : down ? -1 : 1);
    result.modulo = modulo;
    return result;
  };
  constexpr std::size_t kSource = 3, kTarget = 6;
  if (second) {
    source_ = pointer(kSource, (command & kSourceDown) != 0, (options & kSourceHold) != 0,
                      (options & kSourceModulo) != 0);
    target_ = pointer(kTarget, (command & kTargetDown) != 0, (options & kTargetHold) != 0,
                      (options & kTargetModulo) != 0);
  } else {
    const auto first_version = [&](std::size_t at) {
      const std::uint8_t bank = list_[at + 2];
      return pointer(at, (bank & kDown) != 0, (bank & kHold) != 0, (bank & kModulo) != 0);
    };
    source_ = first_version(kSource);
    target_ = first_version(kTarget);
  }
  // With a modulo the count is a row's length and the number of rows; a zero is the most either can be.
  if (source_.modulo || target_.modulo) {
    row_length_ = list_[1] != 0 ? list_[1] : 0x100u;
    rows_ = (list_[2] != 0 ? list_[2] : 0x100u) - 1;
  } else {
    const auto length = static_cast<std::uint32_t>(list_[1] | list_[2] << 8);
    row_length_ = length != 0 ? length : 0x10000u;
    rows_ = 0;
  }
  left_ = row_length_;
}

std::uint8_t F018::mixed() const {
  int result = 0;
  if ((minterms_ & 1) != 0) {
    result |= ~source_byte_ & ~target_byte_;
  }
  if ((minterms_ & 2) != 0) {
    result |= ~source_byte_ & target_byte_;
  }
  if ((minterms_ & 4) != 0) {
    result |= source_byte_ & ~target_byte_;
  }
  if ((minterms_ & 8) != 0) {
    result |= source_byte_ & target_byte_;
  }
  return static_cast<std::uint8_t>(result);
}

// A byte is done.
void F018::next() {
  step_ = 0;
  source_.move(source_.direction);
  target_.move(target_.direction);
  if (--left_ != 0) {
    return;
  }
  if (rows_ != 0) {
    --rows_;
    left_ = row_length_;
    if (source_.modulo) {
      source_.move(modulo_);
    }
    if (target_.modulo) {
      target_.move(modulo_);
    }
    return;
  }
  list_address_ = (list_address_ & 0xFF0000) | ((list_address_ + list_length()) & 0xFFFF);
  if (chained_) {
    begin_command();
  } else {
    busy_ = false;
    interruptible_ = false;
  }
}

void F018::Pointer::sync_state(emu::StateArchive& ar) {
  ar.sync("bank", bank);
  ar.sync("offset", offset);
  ar.sync("direction", direction);
  ar.sync("modulo", modulo);
  ar.sync("io", io);
}

void F018::sync_state(emu::StateArchive& ar) {
  ar.section("F018", 1, [&] {
    ar.sync_array("registers", std::span(registers_));
    ar.sync("busy", busy_);
    ar.sync("paused", paused_);
    ar.sync("interruptible", interruptible_);
    ar.sync("chained", chained_);
    ar.sync("list_address", list_address_);
    ar.sync_array("list", std::span(list_));
    ar.sync("list_position", list_position_);
    ar.sync("operation", operation_);
    source_.sync_state(ar);
    target_.sync_state(ar);
    ar.sync("fill", fill_);
    ar.sync("minterms", minterms_);
    ar.sync("step", step_);
    ar.sync("source_byte", source_byte_);
    ar.sync("target_byte", target_byte_);
    ar.sync("left", left_);
    ar.sync("rows", rows_);
    ar.sync("row_length", row_length_);
    ar.sync("modulo_distance", modulo_);
  });
}

} // namespace vitrine::devices
