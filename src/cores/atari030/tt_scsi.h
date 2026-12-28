// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/scsi/ncr5380/ncr5380.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::cores::atari030 {

// The memory that a DMA controller reaches on the TT: the ST RAM and the TT RAM.
struct TtMemory {
  std::span<std::uint8_t> st;
  std::span<std::uint8_t> tt; // from 01000000
  [[nodiscard]] std::uint8_t* at(std::uint32_t address) const {
    if (address < st.size()) {
      return &st[address];
    }
    return address >= kTtBase && address - kTtBase < tt.size() ? &tt[address - kTtBase] : nullptr;
  }
  static constexpr std::uint32_t kTtBase = 0x01000000;
};

// The TT's SCSI port: an NCR 5380 and a DMA controller of its own, which moves whole longwords. What is left of an
// unfinished one stays in its residue register, for the program to put away.
//
// Written from Atari's TT030 Hardware Reference Manual, Hatari 2.6.1 src/ncr5380.c (the registers' behaviour;
// GPL-2.0-or-later) and EmuTOS 1.4 bios/scsi.c (what a driver counts on).
class TtScsi {
public:
  // Bytes come no faster than this, in master clocks: about 1.5 MB a second, a disk's of 1990.
  static constexpr std::int64_t kByteTime = 21;

  void connect(int id, devices::ScsiBusTarget* disk) { chip_.connect(id, disk); }
  void reset(std::int64_t now);

  // FF8700 to FF8717.
  [[nodiscard]] std::uint8_t read_dma(int offset) const;
  void write_dma(int offset, std::uint8_t value);
  // FF8781 to FF878F, by register.
  std::uint8_t read_chip(int reg, std::int64_t now) { return chip_.read(reg, static_cast<std::uint64_t>(now)); }
  void write_chip(int reg, std::uint8_t value, std::int64_t now) {
    chip_.write(reg, value, static_cast<std::uint64_t>(now));
  }

  void advance(std::int64_t now, const TtMemory& memory);
  // A transfer is on, so advance() is wanted often.
  [[nodiscard]] bool active() const { return (control_ & kEnable) != 0; }

  [[nodiscard]] bool interrupt() const { return chip_.interrupt(); }
  [[nodiscard]] bool dma_interrupt() const { return (control_ & (kBusError | kCountDone)) != 0; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint8_t kToDevice = 0x01;
  static constexpr std::uint8_t kEnable = 0x02;
  static constexpr std::uint8_t kCountDone = 0x40;
  static constexpr std::uint8_t kBusError = 0x80;

  devices::Ncr5380 chip_;
  std::uint32_t address_ = 0;
  std::uint32_t count_ = 0;
  std::array<std::uint8_t, 4> residue_{};
  std::uint8_t gathered_ = 0; // of the longword under way, the bytes before the latest
  std::uint8_t control_ = 0;
  std::int64_t next_byte_ = 0;
};

} // namespace vitrine::cores::atari030
