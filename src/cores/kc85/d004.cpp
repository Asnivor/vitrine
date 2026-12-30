// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/kc85/d004.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace vitrine::cores::kc85 {
namespace {

constexpr std::size_t kWindow = 0xFC00;

// The U880's ports.
constexpr std::uint8_t kController = 0xF0; // its status and data registers, and at 2 and 3 its data by DMA
constexpr std::uint8_t kLines = 0xF4;
constexpr std::uint8_t kSelect = 0xF6;
constexpr std::uint8_t kTerminalCount = 0xF8;
constexpr std::uint8_t kCounter = 0xFC;

// kLines: low when it is so, but for the drive's READY.
constexpr std::uint8_t kIndex = 0x10;
constexpr std::uint8_t kReady = 0x20;
constexpr std::uint8_t kInterrupt = 0x40;
constexpr std::uint8_t kDataRequest = 0x80;

// The KC 85's port F4.
constexpr std::uint8_t kStart = 0x01;
constexpr std::uint8_t kClear = 0x02;
constexpr std::uint8_t kRestart = 0x04;
constexpr std::uint8_t kNmi = 0x08;

// MicroDOS's own format on 5.25-inch disks: five sectors of 1K, 800K in all.
constexpr devices::DiskGeometry kGeometry{80, 2, 5, 1024, 1, 50};

} // namespace

D004::D004(std::vector<std::uint8_t> rom)
    : DiskDrives(kGeometry, {"img", "td0", "dsk", "edsk", "imd", "hfe"}, {}), rom_(std::move(rom)), ram_(0x10000) {
  if (rom_.size() != kRomSize) {
    throw std::runtime_error("The D004 ROM has the wrong size");
  }
  controller_.ready_tied = true; // the U880 reads the READY line itself
  controller_.configure_timing(kClockHz);
  ctc_.set_zero_count_listener(&D004::zero_count, this);
  reset(true);
}

void D004::reset(bool power) {
  if (power) {
    std::ranges::fill(ram_, std::uint8_t{0});
  }
  rom_base_ = 0xC000;
  enabled_ = connected_ = false;
  held_ = true;
  controller_.reset();
  ctc_.reset();
  select(1);
  set_motors(false);
}

void D004::catch_up(std::int64_t cycles) {
  while (now() < cycles) {
    if (held_) {
      cpu_.TotalExecutedCycles = cycles;
      break;
    }
    if (ctc_.next_event() <= now()) {
      ctc_.run_to(now());
    }
    cpu_.FlagI = ctc_.interrupt_request();
    cpu_.ExecuteOne();
  }
  run(controller_, now());
  ctc_.run_to(now());
}

// ---- The KC 85's side -----------------------------------------------------------------------------------------------

void D004::control(std::uint8_t value) {
  enabled_ = (value & 0x01) != 0;
  connected_ = (value & 0x04) != 0;
  rom_base_ = (value & 0x20) != 0 ? 0xE000 : 0xC000;
}

std::size_t D004::window(std::uint16_t port) {
  return kWindow | static_cast<std::size_t>(port & 3) << 8 | static_cast<std::size_t>(port >> 8);
}

std::uint8_t D004::read_window(std::uint16_t port) const { return (port & 4) == 0 ? ram_[window(port)] : 0xFF; }

void D004::write_port(std::uint16_t port, std::uint8_t value) {
  if ((port & 4) == 0) {
    ram_[window(port)] = value;
    return;
  }
  if ((port & 0xFF) != kLines) {
    return;
  }
  if ((value & kStart) != 0 && held_) {
    held_ = false;
    cpu_.ResetLine();
  }
  if ((value & kClear) != 0) {
    std::fill_n(ram_.begin(), kWindow, std::uint8_t{0});
    held_ = true;
  }
  if ((value & kRestart) != 0) {
    held_ = false;
    cpu_.ResetLine();
  }
  if ((value & kNmi) != 0) {
    cpu_.SetNonMaskableInterrupt(true);
  }
}

// ---- The U880's side ------------------------------------------------------------------------------------------------

std::uint8_t D004::fetch(std::uint16_t address) {
  constexpr std::uint8_t kPrefix = 0xED;
  constexpr std::uint8_t kReti = 0x4D;
  const std::uint8_t value = ram_[address];
  if (value == kReti && last_fetch_ == kPrefix) {
    ctc_.reti();
  }
  last_fetch_ = value;
  return value;
}

void D004::acknowledge() {
  ctc_.run_to(now());
  vector_ = ctc_.interrupt_request() ? ctc_.acknowledge() : std::uint8_t{0xFF};
  cpu_.FlagI = ctc_.interrupt_request();
}

std::uint8_t D004::in(std::uint8_t port) {
  if (port >= kCounter) {
    ctc_.run_to(now());
    return ctc_.read(port - kCounter, now());
  }
  run(controller_, now());
  switch (port) {
  case kController:
    return controller_.read_status();
  case kController + 1:
    return controller_.read_data();
  case kController + 2:
  case kController + 3:
    return controller_.dma_read();
  case kLines: {
    const devices::FloppyDrive* drive = controller_.drives[0];
    std::uint8_t lines = 0xFF;
    if (drive != nullptr && drive->index()) {
      lines &= static_cast<std::uint8_t>(~kIndex);
    }
    if (drive == nullptr || !drive->ready()) {
      lines &= static_cast<std::uint8_t>(~kReady);
    }
    if (controller_.int_pending()) {
      lines &= static_cast<std::uint8_t>(~kInterrupt);
    }
    if (controller_.drq()) {
      lines &= static_cast<std::uint8_t>(~kDataRequest);
    }
    return lines;
  }
  default:
    return 0xFF;
  }
}

void D004::out(std::uint8_t port, std::uint8_t value) {
  if (port >= kCounter) {
    ctc_.run_to(now());
    ctc_.write(port - kCounter, value, now());
    return;
  }
  run(controller_, now());
  switch (port) {
  case kController + 1:
    controller_.write_data(value);
    break;
  case kController + 2:
  case kController + 3:
    controller_.dma_write(value);
    break;
  case kSelect:
  case kSelect + 1:
    select(value);
    break;
  case kTerminalCount:
  case kTerminalCount + 1:
    controller_.terminal_count();
    break;
  default:
    break;
  }
}

// The unit that the U8272 names isn't connected: this register selects, and a drive's motor runs from then on.
void D004::select(std::uint8_t drives) {
  selected_ = drives;
  devices::FloppyDrive* drive = nullptr;
  for (std::size_t i = 0; i < kDrives && drive == nullptr; ++i) {
    drive = (drives >> i & 1) != 0 ? &drives_[i] : nullptr;
  }
  if (drive != nullptr) {
    drive->motor_on = true;
  }
  controller_.drives.fill(drive);
}

// Each channel's output is the next one's trigger.
void D004::zero_count(void* context, int channel, std::int64_t cycle) {
  if (channel < 3) {
    static_cast<D004*>(context)->ctc_.pulse_trigger(channel + 1, cycle);
  }
}

void D004::sync_state(emu::StateArchive& archive) {
  archive.section("D004", 1, [&] {
    archive.sync_array("RAM", std::span(ram_));
    archive.sync("ROM base", rom_base_);
    archive.sync("Enabled", enabled_);
    archive.sync("Connected", connected_);
    archive.sync("Held", held_);
    archive.sync("Selected", selected_);
    archive.sync("Vector", vector_);
    archive.sync("Last fetch", last_fetch_);
    cpu_.sync_state(archive);
    ctc_.sync_state(archive);
    if (archive.is_reading()) {
      select(selected_);
    }
    sync_station(archive, controller_); // the motors last
  });
}

} // namespace vitrine::cores::kc85
