// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0
//               src/devices/bus/abcbus/db4105.cpp (`databoard_4105_device`), for the registers' bits
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/pc_drives.h"
#include "devices/storage/scsi/xebec_s1410/xebec_s1410.h"
#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::abc1600 {

// DataBoard's 4105 in the machine's own hard disk place, with a Xebec S1410 behind it and one drive of 512-byte
// sectors. The processor sees the SASI bus through a status and a data register, or a DMA moves a block's bytes while
// the card asks for them. The bus's acknowledgement is the card's own work: with every byte moved, and by itself for
// the message that ends a command.
class HardDiskCard final {
public:
  static constexpr std::uint8_t kAddress = 0x25; // the card select that its switches answer

  explicit HardDiskCard(std::int64_t clock_hz) : controller_(clock_hz, devices::XebecS1410::Sectors::k512) {}

  void attach(devices::DiskImage* disk) { controller_.attach(disk); }
  void reset() {
    mode_ = 0;
    controller_.reset();
  }

  void run_to(std::int64_t time) {
    if (time <= time_) {
      return;
    }
    time_ = time;
    controller_.run_to(time_);
    end_message();
  }
  [[nodiscard]] std::int64_t next_event() const { return controller_.next_event(); }

  // ---- the registers, for a processor that has selected the card ----
  [[nodiscard]] std::uint8_t status() const {
    int value = controller_.request() ? 0x01 : 0;
    value |= controller_.command() ? 0 : 0x02;
    value |= controller_.busy() ? 0x04 : 0;
    value |= controller_.input() ? 0 : 0x08;
    value |= (mode_ & kInterruptAlways) != 0 ? 0 : 0x20;
    value |= dma_mode() ? 0x40 : 0;
    value |= byte_wanted() ? 0 : 0x80;
    return static_cast<std::uint8_t>(value);
  }
  [[nodiscard]] std::uint8_t read_data() {
    if (!controller_.busy()) {
      return kDriveSwitches;
    }
    return take();
  }
  void write_data(std::uint8_t value) { give(value); }
  void select() { controller_.select(time_); }
  void write_mode(std::uint8_t value) { mode_ = value; }

  [[nodiscard]] bool interrupt() const {
    return dma_mode() ? (mode_ & kInterruptOnByte) != 0 && byte_wanted() : (mode_ & kInterruptAlways) != 0;
  }

  // ---- the DMA's side: the request, and the byte that goes with its memory cycle ----
  [[nodiscard]] bool dma_request() const { return dma_mode() && controller_.request() && !controller_.command(); }
  [[nodiscard]] std::uint8_t dma_read() { return dma_mode() && controller_.busy() ? take() : std::uint8_t{0xFF}; }
  void dma_write(std::uint8_t value) {
    if (dma_mode()) {
      give(value);
    }
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("hard_disk_card", 1, [&] {
      controller_.sync_state(archive);
      archive.sync("mode", mode_);
      archive.sync("time", time_);
    });
  }

private:
  // The mode register.
  static constexpr std::uint8_t kInterruptAlways = 0x20; // without the DMA
  static constexpr std::uint8_t kDma = 0x40;
  static constexpr std::uint8_t kInterruptOnByte = 0x80; // with it: at the bytes that it doesn't move
  // The switches that say what drive is fitted, read while the bus is free: buffered steps, four heads, an ST412.
  static constexpr std::uint8_t kDriveSwitches = 0x37;

  [[nodiscard]] bool dma_mode() const { return (mode_ & kDma) != 0; }
  // A byte for the processor: the status that ends a command, or data that no DMA takes.
  [[nodiscard]] bool byte_wanted() const {
    return controller_.request() && (controller_.command() ? controller_.input() : !dma_mode());
  }
  [[nodiscard]] std::uint8_t take() {
    const std::uint8_t value = controller_.data();
    if (controller_.request() && controller_.input()) {
      controller_.acknowledge(0, time_);
      end_message();
    }
    return value;
  }
  void give(std::uint8_t value) {
    if (controller_.request() && !controller_.input()) {
      controller_.acknowledge(value, time_);
      end_message();
    }
  }
  void end_message() {
    if (controller_.request() && controller_.message()) {
      controller_.acknowledge(0, time_);
    }
  }

  devices::XebecS1410 controller_;
  std::uint8_t mode_ = 0;
  std::int64_t time_ = 0;
};

} // namespace vitrine::cores::abc1600
