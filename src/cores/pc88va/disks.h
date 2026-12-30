// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Angelo Salese
// Derived from: MAME @ db241df3f0 src/mame/nec/pc88va.cpp (the floppy interface's ports)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/pc88va/clock.h"
#include "devices/storage/drives/pc80s31/pc80s31.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/formats/pc98/pc98_formats.h"
#include "emu/media_queue.h"
#include "emu/services.h"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::pc88va {

// The two built-in 5.25-inch 2HD drives and what drives them. The machine can work them in two ways, by port 1B0:
//
// - itself, with the uPD765A at 1B8 and 1BA and the DMA controller (V3 mode);
// - through a PC-8801's disk unit, a Z80 of its own at the end of the cable at ports FC to FF ("intelligent" mode).
//
// They are one controller on the real machine. Here the disk unit is the PC-8801's (pc80s31) with its own, and both see
// the same disks. Time is master ticks.
class Disks final : public devices::FdcHost,
                    public emu::MediaBay,
                    public emu::DriveActivity,
                    public emu::DriveLight,
                    public emu::DiskInfo {
public:
  static constexpr std::size_t kDrives = 2;

  // `unit_rom`: the disk unit's program, or nothing.
  explicit Disks(std::span<const std::uint8_t> unit_rom);

  void reset(std::int64_t time);
  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return next_event_; }

  // Ports 1B0 to 1BA.
  std::uint8_t read(int port, std::int64_t time);
  void write(int port, std::uint8_t value, std::int64_t time);
  // Ports FC to FF, the cable to the disk unit.
  std::uint8_t read_unit(int port, std::int64_t time);
  void write_unit(int port, std::uint8_t value, std::int64_t time);

  // The controller's interrupt, or the 100 ms timer's.
  [[nodiscard]] bool interrupt() const { return direct_ && (interrupt_ || timer_interrupt_); }
  // Whether either has come since this was last called: they share a line that is pulled low for each.
  bool take_new_interrupt();
  [[nodiscard]] bool data_request() const { return data_request_ && (control_ & kDmaEnable) != 0; }
  std::uint8_t dma_read() { return controller_.dma_read(); }
  void dma_write(std::uint8_t value) { controller_.dma_write(value); }
  void terminal_count() { controller_.terminal_count(); }

  void on_fdc_interrupt(bool level) override {
    new_interrupt_ = new_interrupt_ || (level && !interrupt_);
    interrupt_ = level;
  }
  void on_fdc_data_request(bool level) override { data_request_ = level; }

  void sync_state(emu::StateArchive& archive);

  // ---- the host's side ----
  [[nodiscard]] bool light_on() const override { return controller_.active() || unit_.active(); }
  [[nodiscard]] std::string light_label() const override { return "Disk"; }

  [[nodiscard]] std::span<const emu::MediaSlot> slots() const override { return slots_; }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override;
  void select(std::size_t slot, std::optional<std::size_t> index) override;
  void remove(std::size_t slot, std::size_t index) override;
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override { return queues_.at(slot).names(); }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    return queues_.at(slot).current();
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override;
  bool set_write_protected(std::size_t slot, bool on) override;
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override;
  [[nodiscard]] std::optional<std::vector<std::uint8_t>>
  merge_files(std::size_t slot, std::span<const emu::NamedFile> files) const override;

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override;
  [[nodiscard]] int disk_drives() const override { return static_cast<int>(kDrives); }
  [[nodiscard]] Live disk_live(int drive) const override;
  [[nodiscard]] std::optional<Report> disk_report(int drive) const override;
  [[nodiscard]] std::string drive_slot_id(int drive) const override {
    return slots_[static_cast<std::size_t>(drive)].id;
  }

private:
  static constexpr int kDmaEnable = 0x10; // port 1B6

  struct Floppy {
    devices::Pc98Disk image;
    std::string extension;
  };

  void put_in(std::size_t drive, const std::shared_ptr<Floppy>& floppy);
  void load(std::size_t drive);
  void set_speeds();
  void hand_over(bool to_processor);
  void write_control(std::uint8_t value, std::int64_t time);

  std::array<emu::MediaQueue<std::shared_ptr<Floppy>>, kDrives> queues_;
  std::array<devices::FloppyDrive, kDrives> units_;
  devices::Upd765 controller_;
  devices::Pc80s31 unit_;
  bool unit_fitted_ = false;
  bool unit_knows_handover_ = false; // it has the VA's own ROM
  std::vector<emu::MediaSlot> slots_;
  std::int64_t time_ = 0;      // the controller's clock has run to here
  std::int64_t unit_time_ = 0; // and the disk unit's to here
  std::int64_t unit_awake_ = 0; // when the disk unit may stop: it is only run while somebody may be talking to it
  std::int64_t next_event_ = 0;
  // When a disk put in place of another arrives, or INT64_MAX.
  std::array<std::int64_t, kDrives> arrival_{INT64_MAX, INT64_MAX};
  bool direct_ = false; // port 1B0: the machine has the controller
  int mode_ = 0;        // port 1B2
  int control_ = 0;     // port 1B6
  std::int64_t timer_end_ = INT64_MAX;
  bool timer_interrupt_ = false;
  bool new_interrupt_ = false;
  bool interrupt_ = false;
  bool data_request_ = false;
  // The disk panel's last report on each drive, and the disk and its count of writes that it was made from.
  struct Reported {
    const devices::FluxDisk* disk = nullptr;
    std::uint64_t changes = 0;
    std::optional<Report> report;
  };
  mutable std::array<Reported, kDrives> reported_;
};

} // namespace vitrine::cores::pc88va
