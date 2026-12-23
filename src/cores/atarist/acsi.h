// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/harddisk/image/hard_disk_image.h"
#include "devices/storage/scsi/disk/scsi_disk.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::cores::atarist {

// The hard disk port (ACSI): up to two disks, each a SCSI disk behind an adapter, as the SH204, the Megafiles and the
// adapters sold for SCSI disks were. A command is bytes the program writes one by one, each answered by the port's
// interrupt line; the data goes by DMA; then the line says that the status byte is there ("Atari ACSI/DMA Integration
// Guide", 1991). A command of ten bytes or more comes after ICD's prefix, 1F.
class Acsi {
public:
  static constexpr std::size_t kDisks = 2;
  // The DMA chip passes on what a disk sends sixteen bytes at a time: a shorter end stays in it.
  static constexpr std::size_t kBurst = 16;

  void reset();
  void write(bool first, std::uint8_t value);
  [[nodiscard]] std::uint8_t read_status();
  [[nodiscard]] bool irq() const { return irq_; }
  [[nodiscard]] bool busy() const { return selected_ >= 0; }

  // Lets time pass, in CPU clocks. `dma`: the DMA chip serves this port. `address` and `remaining` are its own.
  void advance(int cycles, bool dma, bool writing, std::uint32_t& address, unsigned& remaining,
               std::span<std::uint8_t> ram);
  void clear_fifo() { fifo_length_ = 0; }

  void sync_state(emu::StateArchive& archive);

  std::array<devices::HardDiskImage*, kDisks> media{};

private:
  [[nodiscard]] devices::ScsiDisk& disk() { return disks_[static_cast<std::size_t>(selected_)]; }
  void hand_over(std::uint8_t value);

  // From a command to its first block, 8 ms (a Megafile's disk took about three times as long on average), and
  // from byte to byte, 1 MB a second.
  static constexpr std::int64_t kAccess = 64000;
  static constexpr std::int64_t kByte = 8;

  std::array<devices::ScsiDisk, kDisks> disks_{devices::ScsiDisk(0, kAccess, kByte),
                                               devices::ScsiDisk(1, kAccess, kByte)};
  std::int64_t clock_ = 0;
  int selected_ = -1;
  bool irq_ = false;
  bool waiting_ = false; // a command byte to hand over
  std::uint8_t byte_ = 0;
  std::uint8_t status_ = 0;
  std::array<std::uint8_t, kBurst> fifo_{};
  std::uint8_t fifo_length_ = 0;
};

} // namespace vitrine::cores::atarist
