// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/atarist/disks.h"
#include "devices/storage/scsi/ncr5380/ncr5380.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <span>

namespace vitrine::cores::falcon030 {

// The Falcon's SCSI port: an NCR 5380 where the ST has its hard disk port, behind the same DMA chip. A program picks a
// register with the DMA mode's low bits, and the chip's address and sector count serve the disk.
//
// Written from Hatari 2.6.1 src/ncr5380.c and src/fdc.c (the registers' behaviour; GPL-2.0-or-later) and EmuTOS 1.4
// bios/scsi.c (what a driver counts on).
class FalconScsi {
public:
  // Bytes come no faster than this, in master clocks: about 1.5 MB a second.
  static constexpr std::int64_t kByteTime = 21;

  explicit FalconScsi(atarist::Disks& dma) : dma_(dma) {}
  void connect(int id, devices::ScsiBusTarget* disk) { chip_.connect(id, disk); }
  void reset(std::int64_t now);

  // FF8604 and FF8605 are the 5380's just now, or the sector count, which has its high byte here.
  [[nodiscard]] bool selected() const { return (dma_.mode() & (kChip | kSectorCount)) == kChip; }
  std::uint8_t read(int offset, std::int64_t now);
  void write(int offset, std::uint8_t value, std::int64_t now);
  void write_count(int offset, std::uint8_t value);

  void advance(std::int64_t now, std::span<std::uint8_t> ram);
  // A transfer is on, so advance() is wanted often.
  [[nodiscard]] bool active() const { return left_ > 0 && serves() && chip_.data_request(); }
  [[nodiscard]] bool interrupt() const { return chip_.interrupt(); }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kChip = 0x08;
  static constexpr int kSectorCount = 0x10;
  static constexpr int kNoDma = 0x40;
  static constexpr int kFloppyDma = 0x80;
  static constexpr std::uint32_t kSector = 512;
  static constexpr std::uint32_t kFifo = 16;

  [[nodiscard]] bool serves() const { return (dma_.mode() & (kNoDma | kFloppyDma)) == 0; }

  atarist::Disks& dma_;
  devices::Ncr5380 chip_;
  std::uint16_t count_ = 0; // sectors, as written
  std::uint32_t left_ = 0;  // bytes
  bool moved_ = false;      // some have gone since the count was set
  std::int64_t next_byte_ = 0;
};

} // namespace vitrine::cores::falcon030
