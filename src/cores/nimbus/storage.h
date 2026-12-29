// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Phill Harvey-Smith, Carl
// Derived from: MAME @ db241df3f0 src/mame/rm/rmnimbus_m.cpp (the disk ports' bits)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/pc_drives.h"
#include "cores/shared/slot_bay.h"
#include "devices/storage/floppy/controllers/wd1793/wd1793.h"
#include "devices/storage/scsi/disk/scsi_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::nimbus {

// The Nimbus's disk system, ports 400h to 41Fh: a WD2793 with two 3.5" drives of 720K and a plain SCSI interface with a
// hard disk as number 0. They share an interrupt and a DMA channel. Time is in clocks of the CPU.
class Storage {
public:
  static constexpr std::size_t kDrives = 2;

  explicit Storage(int clock_hz);
  Storage(const Storage&) = delete;
  Storage& operator=(const Storage&) = delete;

  void attach(SlotBay& bay);
  [[nodiscard]] PcDriveReports& reports() { return reports_; }

  void reset();
  void run_to(std::int64_t clock);
  [[nodiscard]] std::int64_t next_event() const;

  // Even ports, the low byte.
  [[nodiscard]] std::uint8_t read(int port);
  void write(int port, std::uint8_t value);

  [[nodiscard]] bool interrupt() const;
  [[nodiscard]] bool dma_request() const;

  void sync_state(emu::StateArchive& archive);

private:
  // The hard disk's bytes, wherever its slot keeps them.
  class Medium final : public devices::ScsiMedium {
  public:
    explicit Medium(const HardDiskSlot& slot) : slot_(slot) {}
    [[nodiscard]] bool present() const { return slot_.disk() != nullptr; }
    [[nodiscard]] std::uint32_t blocks() const override;
    void read_block(std::uint32_t block, std::span<std::uint8_t, kBlock> data) override;
    void write_block(std::uint32_t block, std::span<const std::uint8_t, kBlock> data) override;

  private:
    const HardDiskSlot& slot_;
  };

  [[nodiscard]] devices::ScsiMedium* medium() { return medium_.present() ? &medium_ : nullptr; }
  [[nodiscard]] int selected_drive() const;
  void write_control(std::uint8_t value);
  void write_bus_control(std::uint8_t value);
  std::uint8_t handshake(std::uint8_t value);
  void watch_request();

  int clock_hz_;
  std::array<PcDriveSlot, kDrives> drives_;
  HardDiskSlot hard_disk_;
  Medium medium_{hard_disk_};
  PcDriveReports reports_;
  devices::Wd1793 floppy_;
  devices::ScsiDisk disk_;

  std::int64_t clock_ = 0;
  std::int64_t floppy_clock_ = 0;
  std::uint8_t control_ = 0;
  std::uint8_t bus_control_ = 0;
  std::uint8_t bus_data_ = 0;
  bool was_requesting_ = false;
  bool request_latch_ = false; // REQ has come and no byte has gone since: the DMA's request
};

} // namespace vitrine::cores::nimbus
