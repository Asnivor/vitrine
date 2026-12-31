// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/nvram/nmc93c46/nmc93c46.h"

#include <span>

namespace vitrine::devices {

std::uint32_t Nmc93c46::read_cell() const {
  if (cell_bits_ == 8) {
    return words_[static_cast<std::size_t>(address_ >> 1) % count_] >> ((address_ & 1) != 0 ? 0 : 8) & 0xFFU;
  }
  return words_[static_cast<std::size_t>(address_) % count_];
}

void Nmc93c46::write_cell(std::uint32_t value) {
  if (cell_bits_ == 8) {
    std::uint16_t& word = words_[static_cast<std::size_t>(address_ >> 1) % count_];
    word = static_cast<std::uint16_t>((address_ & 1) != 0 ? (word & 0xFF00U) | (value & 0xFF)
                                                          : (word & 0x00FFU) | (value & 0xFF) << 8);
  } else {
    words_[static_cast<std::size_t>(address_) % count_] = static_cast<std::uint16_t>(value);
  }
}

void Nmc93c46::set_lines(bool select, bool clock, bool data) {
  if (!select) {
    if (select_ && phase_ == Phase::kWritten) {
      commit();
    }
    phase_ = Phase::kIdle;
    output_ = true;
  } else if (clock && !clock_) {
    take_bit(data);
  }
  select_ = select;
  clock_ = clock;
}

void Nmc93c46::take_bit(bool data) {
  switch (phase_) {
  case Phase::kIdle:
    if (data) {
      phase_ = Phase::kCommand;
      bits_ = 2 + address_bits_;
      shift_ = 0;
    }
    break;
  case Phase::kCommand:
    shift_ = shift_ << 1 | static_cast<std::uint32_t>(data);
    if (--bits_ == 0) {
      run_command();
    }
    break;
  case Phase::kReading:
    if (bits_ == 0) {
      address_ = (address_ + 1) & ((1 << address_bits_) - 1);
      shift_ = read_cell();
      bits_ = cell_bits_;
    }
    --bits_;
    output_ = (shift_ >> bits_ & 1) != 0;
    break;
  case Phase::kWriting:
    shift_ = shift_ << 1 | static_cast<std::uint32_t>(data);
    if (--bits_ == 0) {
      phase_ = Phase::kWritten;
    }
    break;
  default:
    break;
  }
}

void Nmc93c46::run_command() {
  address_ = static_cast<int>(shift_ & ((1U << address_bits_) - 1));
  every_word_ = false;
  switch (shift_ >> address_bits_) {
  case 1: // write
    phase_ = Phase::kWriting;
    shift_ = 0;
    bits_ = cell_bits_;
    break;
  case 2: // read
    phase_ = Phase::kReading;
    shift_ = read_cell();
    bits_ = cell_bits_;
    output_ = false;
    break;
  case 3: // erase
    phase_ = Phase::kWritten;
    shift_ = 0xFFFF;
    break;
  default: // the address's top two bits say which: writing off, all to one value, all erased, writing on
    every_word_ = true;
    switch (address_ >> (address_bits_ - 2)) {
    case 0:
      writable_ = false;
      phase_ = Phase::kIdle;
      break;
    case 1:
      phase_ = Phase::kWriting;
      shift_ = 0;
      bits_ = cell_bits_;
      break;
    case 2:
      phase_ = Phase::kWritten;
      shift_ = 0xFFFF;
      break;
    default:
      writable_ = true;
      phase_ = Phase::kIdle;
      break;
    }
    break;
  }
}

void Nmc93c46::commit() {
  if (!writable_) {
    return;
  }
  if (every_word_) {
    const std::uint32_t both = cell_bits_ == 8 ? (shift_ & 0xFF) * 0x101 : shift_;
    words_.fill(static_cast<std::uint16_t>(both));
  } else {
    write_cell(shift_);
  }
}

void Nmc93c46::sync_state(emu::StateArchive& archive) {
  archive.section("NMC93C46", 1, [&] {
    archive.sync_array("words", std::span(words_).first(count_));
    archive.sync("phase", phase_);
    archive.sync("select", select_);
    archive.sync("clock", clock_);
    archive.sync("output", output_);
    archive.sync("writable", writable_);
    archive.sync("bits", bits_);
    archive.sync("shift", shift_);
    archive.sync("address", address_);
    archive.sync("every_word", every_word_);
  });
}

} // namespace vitrine::devices
