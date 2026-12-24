// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/falcon030/falcon_scsi.h"

namespace vitrine::cores::falcon030 {

void FalconScsi::reset(std::int64_t now) {
  chip_.reset(static_cast<std::uint64_t>(now));
  count_ = 0;
  left_ = 0;
  moved_ = false;
  next_byte_ = now;
}

std::uint8_t FalconScsi::read(int offset, std::int64_t now) {
  return offset == 0 ? std::uint8_t{0} : chip_.read(dma_.mode() & 7, static_cast<std::uint64_t>(now));
}

void FalconScsi::write(int offset, std::uint8_t value, std::int64_t now) {
  if (offset != 0) {
    chip_.write(dma_.mode() & 7, value, static_cast<std::uint64_t>(now));
  }
}

void FalconScsi::write_count(int offset, std::uint8_t value) {
  count_ = static_cast<std::uint16_t>(offset == 0 ? value << 8 | (count_ & 0xff) : (count_ & 0xff00) | value);
  left_ = count_ * kSector;
  moved_ = false;
}

void FalconScsi::advance(std::int64_t now, std::span<std::uint8_t> ram) {
  const auto time = static_cast<std::uint64_t>(now);
  chip_.advance(time);
  if (!serves() || left_ == 0) {
    next_byte_ = now;
    return;
  }
  while (next_byte_ <= now && chip_.data_request() && left_ > 0) {
    const auto address = dma_.dma_address();
    if (dma_.to_disk()) {
      chip_.dma_write(address < ram.size() ? ram[address] : std::uint8_t{0xff}, time);
    } else {
      const auto value = chip_.dma_read(time);
      if (address < ram.size()) {
        ram[address] = value;
      }
    }
    dma_.set_dma_address(address + 1);
    moved_ = true;
    --left_;
    next_byte_ += kByteTime;
    chip_.advance(time);
  }
  if (!chip_.data_request()) {
    next_byte_ = now;
  }
  if (moved_ && left_ > 0 && !dma_.to_disk() && chip_.interrupt()) {
    // The disk had less than was asked for: the chip has already taken the room for its next sixteen bytes, and the
    // address reads that much too high (Hatari ncr5380.c, dma_check).
    dma_.set_dma_address(dma_.dma_address() + kFifo);
    moved_ = false;
    left_ = 0;
  }
}

void FalconScsi::sync_state(emu::StateArchive& archive) {
  archive.section("Falcon SCSI", 1, [&] {
    chip_.sync_state(archive);
    archive.sync("Count", count_);
    archive.sync("Left", left_);
    archive.sync("Moved", moved_);
    archive.sync("NextByte", next_byte_);
  });
}

} // namespace vitrine::cores::falcon030
