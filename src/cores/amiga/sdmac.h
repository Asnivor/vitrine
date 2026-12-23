// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// The A3000's Super DMAC (390537, the -02 part) with its WD33C93A SCSI controller and the drives on its bus. Written
// from the A3000+ System Specification (Dave Haynie, Commodore, 1991), "SDMAC", and checked against how NetBSD's
// sys/arch/amiga/dev/ahsc.c drives it.
//
// Time is in half cycles of the 28 MHz master clock, some 14.2 MHz, which is also the WD33C93A's clock. The machine
// calls run_to() once a scanline, and the CPU's accesses bring the device up to date first.
#pragma once

#include "devices/storage/harddisk/image/image_store.h"
#include "devices/storage/scsi/chain/scsi_chain.h"
#include "devices/storage/scsi/controllers/wd33c93/wd33c93.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::cores::amiga {

// A hard disk image as a SCSI disk. One with a rigid disk block is the whole disk; a bare partition (vAmiga's and
// WinUAE's "hardfiles") gets a rigid disk block in front of it that describes it, since the A3000's scsi.device mounts
// only what one names.
class ScsiHardDisk final : public devices::ScsiMedium {
public:
  // `number`: the drive's, for the name of a bare partition (DH0 and so on).
  ScsiHardDisk(devices::ImageStore image, int number);

  // An image that stops short of the disk its rigid disk block describes, filled out with zeros (in memory, up to
  // 512 MB more).
  [[nodiscard]] static std::vector<std::uint8_t> whole(std::vector<std::uint8_t> image);

  [[nodiscard]] std::uint32_t blocks() const override;
  void read_block(std::uint32_t block, std::span<std::uint8_t, kBlock> data) override;
  void write_block(std::uint32_t block, std::span<const std::uint8_t, kBlock> data) override;

  [[nodiscard]] devices::ImageStore& image() { return image_; }
  [[nodiscard]] const devices::ImageStore& image() const { return image_; }

private:
  static constexpr std::uint32_t kHeaderBlocks = 32;

  void describe_partition(int number);

  devices::ImageStore image_;
  std::vector<std::uint8_t> header_; // the blocks in front of a bare partition; empty for a whole disk
};

class Sdmac {
public:
  static constexpr int kHardDisks = 4;
  // The SCSI IDs. Kickstart looks from 0 up, so the first disk's is the lowest; the CD drive has the ID that
  // Workbench 3.1's CD0 expects. The controller's own is 7.
  static constexpr std::array<int, kHardDisks> kDiskIds = {0, 1, 3, 4};
  static constexpr int kCdromId = 2;
  static constexpr int kClockHz = 14'187'580;

  // The machine: its memory, a byte at a time, and the processor held up for some of its cycles.
  struct Bus {
    void* context = nullptr;
    std::uint8_t (*read8)(void* context, std::uint32_t address) = nullptr;
    void (*write8)(void* context, std::uint32_t address, std::uint8_t value) = nullptr;
    void (*stall)(void* context, int cycles) = nullptr;
  };

  Sdmac(Bus bus, bool cdrom);

  void reset(std::int64_t clock);

  // The chip's 64 KB at 0xDD0000. Its registers are 32 bits wide, and any access to one of the strobes works it.
  std::uint8_t read8(std::uint32_t address, std::int64_t clock);
  void write8(std::uint32_t address, std::uint8_t value, std::int64_t clock);
  std::uint16_t read16(std::uint32_t address, std::int64_t clock);
  void write16(std::uint32_t address, std::uint16_t value, std::int64_t clock);

  void run_to(std::int64_t clock);
  // The INT2 line.
  [[nodiscard]] bool irq() const { return (interrupt_status() & 0x10) != 0; }

  void attach(int unit, devices::ImageStore image);
  void detach(int unit);
  [[nodiscard]] ScsiHardDisk* disk(int unit) const { return disks_[static_cast<std::size_t>(unit)].get(); }

  [[nodiscard]] bool has_cdrom() const { return chain_.has_cdrom(); }
  void insert_cd(std::shared_ptr<const devices::optical::CdImage> disc);
  // The CD's audio for one frame, mixed onto `out` (stereo s16 at 48 kHz).
  void mix_audio(std::span<std::int16_t> out);

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] std::uint8_t interrupt_status() const; // ISTR
  void strobe(std::uint32_t reg, std::int64_t clock);
  void write_control(std::uint8_t value, std::int64_t clock);
  void move_byte(std::int64_t clock);

  Bus bus_;
  devices::ScsiChain chain_;
  devices::Wd33c93 controller_;
  std::array<std::unique_ptr<ScsiHardDisk>, kHardDisks> disks_;
  std::shared_ptr<const devices::optical::CdImage> disc_;

  std::uint8_t control_ = 0;
  std::uint32_t word_count_ = 0; // WTC
  std::uint32_t address_ = 0;    // ACR
  bool dma_ = false;             // ST_DMA to SP_DMA
  std::int64_t dma_start_ = 0;
  bool end_of_count_ = false; // E_INT
  bool odd_byte_ = false;     // half of a word has gone
  int stolen_bytes_ = 0;      // of the longword being gathered

  // The CD's 44.1 kHz pairs either side of the output's place between them.
  std::array<std::int16_t, 2> previous_{};
  std::array<std::int16_t, 2> next_{};
  std::uint32_t audio_phase_ = 0;
};

} // namespace vitrine::cores::amiga
