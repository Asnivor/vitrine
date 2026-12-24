// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/nvram/i28f008sa/i28f008sa.h"

#include <algorithm>
#include <cstddef>

namespace vitrine::devices {
namespace {

// Typical times: 8 us a byte, 1.6 s a block.
constexpr std::uint32_t kProgramsPerSecond = 125'000;
constexpr std::uint32_t kEraseTenths = 16;

} // namespace

I28f008sa::I28f008sa(std::uint32_t cycles_per_second)
    : program_cycles_(std::max(cycles_per_second / kProgramsPerSecond, 1u)),
      erase_cycles_(cycles_per_second / 10 * kEraseTenths), array_(kSize, 0xFF), loaded_(kSize, 0xFF) {}

void I28f008sa::load(std::span<const std::uint8_t> image, std::uint32_t at) {
  std::fill(array_.begin(), array_.end(), std::uint8_t{0xFF});
  const std::size_t length = std::min<std::size_t>(image.size(), kSize - std::min(at, kSize));
  std::copy_n(image.begin(), length, array_.begin() + static_cast<std::ptrdiff_t>(at));
  loaded_ = array_;
  written_.fill(false);
}

void I28f008sa::power_on() {
  mode_ = Mode::Array;
  setup_ = Setup::None;
  task_ = Task::None;
  status_ = kReady;
  erase_suspended_ = false;
  countdown_ = 0;
  erase_left_ = 0;
}

std::uint8_t I28f008sa::read(std::uint32_t address) const {
  address &= kSize - 1;
  switch (mode_) {
  case Mode::Array:
    return array_[address];
  case Mode::Identifier:
    return (address & 1) == 0 ? kManufacturer : kDevice;
  case Mode::Status:
    break;
  }
  return status_;
}

void I28f008sa::write(std::uint32_t address, std::uint8_t value) {
  address &= kSize - 1;
  if (setup_ == Setup::Program) {
    setup_ = Setup::None;
    start_program(address, value);
    return;
  }
  if (setup_ == Setup::Erase) {
    setup_ = Setup::None;
    if (value == 0xD0) {
      start_erase(address);
    } else {
      status_ |= kEraseError | kProgramError; // the sequence is wrong
    }
    return;
  }
  if (task_ != Task::None) {
    // Busy: an erase takes only its suspension, and a program nothing.
    if (value == 0xB0 && task_ == Task::Erase) {
      erase_left_ = countdown_;
      countdown_ = 0;
      task_ = Task::None;
      erase_suspended_ = true;
      status_ |= kReady | kSuspended;
    }
    return;
  }
  switch (value) {
  case 0xFF:
    mode_ = Mode::Array;
    break;
  case 0x90:
    mode_ = Mode::Identifier;
    break;
  case 0x70:
    mode_ = Mode::Status;
    break;
  case 0x50:
    status_ &= static_cast<std::uint8_t>(~(kEraseError | kProgramError | kVppLow));
    break;
  case 0x10:
  case 0x40:
    if (!erase_suspended_) {
      setup_ = Setup::Program;
      mode_ = Mode::Status;
    }
    break;
  case 0x20:
    if (!erase_suspended_) {
      setup_ = Setup::Erase;
      mode_ = Mode::Status;
    }
    break;
  case 0xD0:
    if (erase_suspended_) {
      erase_suspended_ = false;
      status_ &= static_cast<std::uint8_t>(~(kReady | kSuspended));
      mode_ = Mode::Status;
      task_ = Task::Erase;
      countdown_ = std::max(erase_left_, 1u);
    }
    break;
  default:
    break;
  }
}

void I28f008sa::start_program(std::uint32_t address, std::uint8_t value) {
  if (!vpp_) {
    status_ |= kProgramError | kVppLow;
    return;
  }
  address_ = address;
  value_ = value;
  task_ = Task::Program;
  countdown_ = program_cycles_;
  status_ &= static_cast<std::uint8_t>(~kReady);
}

void I28f008sa::start_erase(std::uint32_t address) {
  if (!vpp_) {
    status_ |= kEraseError | kVppLow;
    return;
  }
  erase_block_ = address / kBlockSize;
  task_ = Task::Erase;
  countdown_ = erase_cycles_;
  status_ &= static_cast<std::uint8_t>(~kReady);
}

void I28f008sa::advance(std::uint64_t cycles) {
  if (task_ == Task::None) {
    return;
  }
  if (cycles < countdown_) {
    countdown_ -= static_cast<std::uint32_t>(cycles);
    return;
  }
  countdown_ = 0;
  finish();
}

void I28f008sa::finish() {
  if (task_ == Task::Program) {
    if ((array_[address_] & value_) != array_[address_]) {
      array_[address_] &= value_;
      mark_written(address_);
    }
    if (array_[address_] != value_) {
      status_ |= kProgramError;
    }
  } else {
    const std::uint32_t start = erase_block_ * kBlockSize;
    std::fill_n(array_.begin() + static_cast<std::ptrdiff_t>(start), kBlockSize, std::uint8_t{0xFF});
    for (std::uint32_t at = start; at < start + kBlockSize; at += kPageSize) {
      mark_written(at);
    }
  }
  task_ = Task::None;
  status_ |= kReady;
}

bool I28f008sa::written() const {
  return std::any_of(written_.begin(), written_.end(), [](bool page) { return page; });
}

void I28f008sa::sync_state(emu::StateArchive& archive, const std::string& name) {
  archive.section(name, 1, [&] {
    archive.sync("mode", mode_);
    archive.sync("setup", setup_);
    archive.sync("task", task_);
    archive.sync("status", status_);
    archive.sync("vpp", vpp_);
    archive.sync("erase_suspended", erase_suspended_);
    archive.sync("countdown", countdown_);
    archive.sync("erase_left", erase_left_);
    archive.sync("address", address_);
    archive.sync("value", value_);
    archive.sync("erase_block", erase_block_);
    archive.sync_array("written", std::span(written_));
    // only the pages written since the image went in; the rest are the image's
    for (std::size_t page = 0; page < kPages; ++page) {
      const auto at = static_cast<std::ptrdiff_t>(page * kPageSize);
      if (written_[page]) {
        archive.sync_array("page", std::span(array_.data() + at, kPageSize));
      } else if (archive.is_reading()) {
        std::copy_n(loaded_.begin() + at, kPageSize, array_.begin() + at);
      }
    }
  });
}

} // namespace vitrine::devices
