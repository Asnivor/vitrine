// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: PCE_Save128 @ b6101d6668 firmware/Save128.v (the steps of a transfer and the answers in each), Copyright
// (c) 2020, 2021 David Shadoff, MIT (licenses/PCE_Save128-MIT.txt)

#include "devices/storage/memory_card/memory_base/memory_base.h"

#include "emu/state_archive.h"

namespace vitrine::devices {
namespace {

constexpr std::uint8_t kCall = 0xA8;
constexpr std::uint8_t kData = 1;
constexpr std::uint8_t kPresent = 4;
constexpr unsigned kAddressBits = 10; // of the first byte, in units of 128
constexpr unsigned kUnitBits = 7 + 3;
constexpr unsigned kCountBits = 3;  // bits beyond whole bytes
constexpr unsigned kLengthBits = 17; // bytes
constexpr unsigned kReadTrail = 3;
constexpr unsigned kWriteTrail = 5;
constexpr std::uint32_t kPlaces = MemoryBase::kSize * 8;

} // namespace

MemoryBase::MemoryBase() { memory_.fill(0); }

void MemoryBase::reset() {
  step_ = Step::Call;
  call_ = 0;
  value_ = count_ = place_ = length_ = 0;
  reads_ = answers_ = leaves_ = clock_ = false;
  lines_ = 0;
}

void MemoryBase::write(bool clock, bool data) {
  if (clock && !clock_) {
    take_bit(data);
  } else if (!clock && leaves_) {
    answers_ = leaves_ = false;
  }
  clock_ = clock;
}

void MemoryBase::take_bit(bool bit) {
  const auto collect = [&](unsigned bits) {
    value_ |= std::uint32_t{bit} << count_;
    return ++count_ == bits;
  };
  const auto next = [&](Step step) {
    step_ = step;
    value_ = count_ = 0;
  };
  switch (step_) {
  case Step::Call:
    answers_ = leaves_ = false;
    lines_ = 0;
    call_ = static_cast<std::uint8_t>(call_ >> 1 | (bit ? 0x80 : 0));
    count_ = count_ < 8 ? count_ + 1 : 8;
    if (count_ == 8 && call_ == kCall) {
      answers_ = true;
      next(Step::Called);
    }
    return;
  case Step::Called:
    next(Step::Present);
    return;
  case Step::Present: // it gives the bit back, so that the console knows it
    lines_ = bit ? kPresent : 0;
    next(Step::Request);
    return;
  case Step::Request:
    reads_ = bit;
    lines_ = 0;
    next(Step::Address);
    return;
  case Step::Address:
    if (collect(kAddressBits)) {
      place_ = value_ << kUnitBits;
      next(Step::Bits);
    }
    return;
  case Step::Bits:
    if (collect(kCountBits)) {
      length_ = value_;
      next(Step::Bytes);
    }
    return;
  case Step::Bytes:
    if (collect(kLengthBits)) {
      length_ += value_ << 3;
      lines_ = reads_ ? kData : 0;
      next(length_ != 0 ? Step::Transfer : Step::Trail);
    }
    return;
  case Step::Transfer:
    transfer_bit(bit);
    if (--length_ == 0) {
      next(Step::Trail);
    }
    return;
  case Step::Trail:
    lines_ = 0;
    if (++count_ == (reads_ ? kReadTrail : kWriteTrail)) {
      leaves_ = true;
      call_ = 0;
      next(Step::Call);
    }
    return;
  }
}

void MemoryBase::transfer_bit(bool bit) {
  auto& byte = memory_[place_ >> 3];
  const unsigned at = place_ & 7;
  if (reads_) {
    lines_ = (byte >> at & 1) != 0 ? kData : 0;
  } else {
    lines_ = 0;
    byte = static_cast<std::uint8_t>((byte & ~(1U << at)) | unsigned{bit} << at);
  }
  place_ = (place_ + 1) % kPlaces;
}

void MemoryBase::sync_state(emu::StateArchive& archive) {
  archive.section("memory_base", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync("step", step_);
    archive.sync("call", call_);
    archive.sync("value", value_);
    archive.sync("count", count_);
    archive.sync("place", place_);
    archive.sync("length", length_);
    archive.sync("reads", reads_);
    archive.sync("answers", answers_);
    archive.sync("leaves", leaves_);
    archive.sync("clock", clock_);
    archive.sync("lines", lines_);
  });
}

} // namespace vitrine::devices
