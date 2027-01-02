// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/nvram/at29c010/at29c010.h"

#include <algorithm>

namespace vitrine::devices {

namespace {
constexpr std::uint32_t kUnlockFirst = 0x5555;
constexpr std::uint32_t kUnlockSecond = 0x2AAA;
constexpr std::uint32_t kUnlockMask = 0x7FFF;
} // namespace

At29c010::At29c010(std::int64_t clocks_per_second)
    : load_gap_(clocks_per_second * 150 / 1'000'000), write_time_(clocks_per_second / 100),
      erase_time_(clocks_per_second / 50), charges_(kSize, 0) {}

void At29c010::power_on() {
  step_ = Step::None;
  work_ = Work::None;
  identifies_ = erase_next_ = unlocked_ = toggle_ = erases_all_ = false;
}

void At29c010::settle(std::int64_t time) {
  if (work_ == Work::Loading && time >= due_) {
    work_ = Work::Writing;
    due_ += write_time_;
  }
  if (work_ == Work::Writing && time >= due_) {
    if (erases_all_) {
      std::ranges::fill(charges_, std::uint8_t{0});
    } else {
      std::ranges::copy(page_, charges_.begin() + page_at_);
    }
    erases_all_ = false;
    work_ = Work::None;
  }
}

std::uint8_t At29c010::peek(std::uint32_t address) const {
  address &= kSize - 1;
  return static_cast<std::uint8_t>(~charges_[address]);
}

std::uint8_t At29c010::read(std::uint32_t address, std::int64_t time) {
  settle(time);
  if (work_ != Work::None) {
    toggle_ = !toggle_;
    constexpr unsigned kPolled = 0x80; // the last byte's top bit turned over
    constexpr unsigned kToggling = 0x40;
    return static_cast<std::uint8_t>((~last_value_ & kPolled) | (toggle_ ? kToggling : 0U) | (last_value_ & 0x3FU));
  }
  if (identifies_) {
    return (address & 1) == 0 ? kManufacturer : kDevice;
  }
  return peek(address);
}

void At29c010::load(std::uint32_t address, std::uint8_t value, std::int64_t time) {
  const std::uint32_t page = address & (kSize - 1) & ~(kPageSize - 1);
  if (work_ == Work::None) {
    work_ = Work::Loading;
    page_at_ = page;
    page_.fill(0); // what isn't loaded is left erased
  }
  page_[address & (kPageSize - 1)] = static_cast<std::uint8_t>(~value);
  last_value_ = value;
  due_ = time + load_gap_;
}

void At29c010::command(std::uint8_t value) {
  const bool erase = erase_next_ && value == 0x10;
  erase_next_ = value == 0x80;
  if (erase) {
    work_ = Work::Writing;
    erases_all_ = true;
    last_value_ = 0xFF;
  } else if (value == 0xA0) {
    unlocked_ = is_protected_ = true;
  } else if (value == 0x90) {
    identifies_ = true;
  } else if (value == 0xF0) {
    identifies_ = false;
  }
}

void At29c010::write(std::uint32_t address, std::uint8_t value, std::int64_t time) {
  settle(time);
  if (work_ == Work::Writing) {
    return;
  }
  if (work_ == Work::Loading || unlocked_) {
    unlocked_ = false;
    load(address, value, time);
    return;
  }
  const std::uint32_t place = address & kUnlockMask;
  if (step_ == Step::Second && place == kUnlockFirst) {
    step_ = Step::None;
    command(value);
    if (work_ == Work::Writing) {
      due_ = time + erase_time_;
    }
  } else if (step_ == Step::First && place == kUnlockSecond && value == 0x55) {
    step_ = Step::Second;
  } else if (place == kUnlockFirst && value == 0xAA) {
    step_ = Step::First;
  } else {
    step_ = Step::None;
    if (!is_protected_ && !identifies_) {
      load(address, value, time);
    }
  }
}

void At29c010::sync_state(emu::StateArchive& archive) {
  archive.section("at29c010", 1, [&] {
    archive.sync("step", step_);
    archive.sync("work", work_);
    archive.sync("identifies", identifies_);
    archive.sync("erase_next", erase_next_);
    archive.sync("unlocked", unlocked_);
    archive.sync("protected", is_protected_);
    archive.sync("toggle", toggle_);
    archive.sync("erases_all", erases_all_);
    archive.sync("page_at", page_at_);
    archive.sync_array("page", std::span(page_));
    archive.sync("last_value", last_value_);
    archive.sync("due", due_);
    archive.sync_array("charges", std::span(charges_));
  });
}

} // namespace vitrine::devices
