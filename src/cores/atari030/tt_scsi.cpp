// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atari030/tt_scsi.h"

namespace vitrine::cores::atari030 {
namespace {
constexpr int kAddress = 0x01; // four bytes, on the odd addresses
constexpr int kCount = 0x09;
constexpr int kResidue = 0x10; // a longword
constexpr int kControl = 0x15;

int byte_shift(int offset, int first) { return 24 - (offset - first) * 4; }
} // namespace

void TtScsi::reset(std::int64_t now) {
  chip_.reset(static_cast<std::uint64_t>(now));
  address_ = 0;
  count_ = 0;
  residue_.fill(0);
  gathered_ = 0;
  control_ = 0;
  next_byte_ = now;
}

std::uint8_t TtScsi::read_dma(int offset) const {
  if (offset >= kResidue && offset < kResidue + 4) {
    return residue_[static_cast<std::size_t>(offset - kResidue)];
  }
  if ((offset & 1) == 0) {
    return 0;
  }
  if (offset < kCount) {
    return static_cast<std::uint8_t>(address_ >> byte_shift(offset, kAddress));
  }
  if (offset < kResidue) {
    return static_cast<std::uint8_t>(count_ >> byte_shift(offset, kCount));
  }
  return offset == kControl ? control_ : 0;
}

void TtScsi::write_dma(int offset, std::uint8_t value) {
  if ((offset & 1) == 0 || (offset >= kResidue && offset != kControl)) {
    return;
  }
  if (offset == kControl) {
    gathered_ = 0;
    control_ = value & (kToDevice | kEnable); // the two conditions end as it is written
    return;
  }
  auto& target = offset < kCount ? address_ : count_;
  const int shift = byte_shift(offset, offset < kCount ? kAddress : kCount);
  target = (target & ~(0xffu << shift)) | static_cast<std::uint32_t>(value) << shift;
}

void TtScsi::advance(std::int64_t now, const TtMemory& memory) {
  const auto time = static_cast<std::uint64_t>(now);
  chip_.advance(time);
  if (!active()) {
    next_byte_ = now;
    return;
  }
  while (next_byte_ <= now && chip_.data_request() && count_ > 0) {
    if ((control_ & kToDevice) != 0) {
      const auto* from = memory.at(address_);
      if (from == nullptr) {
        control_ = static_cast<std::uint8_t>((control_ | kBusError) & ~kEnable);
        return;
      }
      chip_.dma_write(*from, time);
      ++address_;
    } else {
      residue_[address_ & 3] = chip_.dma_read(time);
      ++address_;
      if ((address_ & 3) == 0) {
        auto* to = memory.at(address_ - 4);
        if (to == nullptr) {
          control_ = static_cast<std::uint8_t>((control_ | kBusError) & ~kEnable);
          return;
        }
        // a transfer that began inside this longword leaves the bytes before it alone
        for (std::size_t i = 3 - gathered_; i < 4; ++i) {
          to[i] = residue_[i];
        }
        gathered_ = 0;
      } else {
        ++gathered_;
      }
    }
    --count_;
    next_byte_ += kByteTime;
    chip_.advance(time);
  }
  if (count_ == 0) {
    control_ = static_cast<std::uint8_t>((control_ | kCountDone) & ~kEnable);
  } else if (!chip_.data_request()) {
    next_byte_ = now;
  }
}

void TtScsi::sync_state(emu::StateArchive& archive) {
  archive.section("TT SCSI", 1, [&] {
    chip_.sync_state(archive);
    archive.sync("Address", address_);
    archive.sync("Count", count_);
    archive.sync_array("Residue", std::span(residue_));
    archive.sync("Gathered", gathered_);
    archive.sync("Control", control_);
    archive.sync("NextByte", next_byte_);
  });
}

} // namespace vitrine::cores::atari030
