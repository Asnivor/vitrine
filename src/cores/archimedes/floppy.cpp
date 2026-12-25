// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/archimedes/floppy.h"

#include "common/hash.h"
#include "devices/storage/floppy/formats/acorn/archimedes_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"

namespace vitrine::cores::archimedes {
namespace {
constexpr unsigned kDrive0 = 1;
constexpr unsigned kSide = 0x10;
constexpr unsigned kMotor = 0x20;
constexpr unsigned kDensity = 2;
constexpr unsigned kReset = 8;
constexpr unsigned kAdfSize = 800 * 1024;
constexpr unsigned kBankMask = 0x03e70000;
constexpr unsigned kLatchMask = kBankMask | 0x7c;
// A5000 Super I/O, aa310.cpp memc_map. RISC OS 3.11 &03821BE4
// programs the chip at PC port numbers spaced four bytes apart.
constexpr unsigned kPeripheralMask = 0x03e7ffff;
constexpr unsigned kDma = 0x03012000;
constexpr unsigned kTerminal = 0x0302a000;
constexpr unsigned kEnd = 0x0302c000;
constexpr unsigned kOutput = 0x3f2;
constexpr unsigned kTape = 0x3f3;
constexpr unsigned kStatus = 0x3f4;
constexpr unsigned kData = 0x3f5;
constexpr unsigned kInput = 0x3f7;
constexpr unsigned kRun = 4;
constexpr unsigned kMotor0 = 16;
// the CCR's data rates (MAME upd765 set_rate): 500, 300, 250 kbit/s and 1 Mbit/s
constexpr int kRates[] = {500, 300, 250, 1000};
} // namespace

Floppy::Floppy(bool super_io) : super_io_(super_io) {
  pc_.drives[0] = &drive_;
  pc_.ready_tied = true;
  pc_.ready_all_units = true;
  // a PC-style controller's ST3 reports two sides (MAME's upd765 with a double-sided 3.5-inch drive)
  pc_.two_side_high = true;
  pc_.configure_timing(8000000);
  controller_.drives[0] = &drive_;
  controller_.configure_timing(8000000);
  controller_.set_external_motor(true);
  reset();
}

void Floppy::reset() {
  if (super_io_) {
    output_ = 0;
    rate_ = 0;
    pc_.data_rate_kbps = kRates[rate_];
    drive_.motor_on = false;
    pc_.fixed_high_rate = true;
    pc_.reset();
    return;
  }
  latch_a_ = 0xff;
  latch_b_ = 0;
  controller_.reset();
  update_lines();
}

void Floppy::update_lines() {
  // Acorn 500/R200 TRM pp. 1-5 to 1-6. Latch A selects the unit, upper
  // head and motor with active low outputs. Latch B drives DDEN and MR.
  const bool selected = (latch_a_ & kDrive0) == 0;
  drive_.motor_on = selected && (latch_a_ & kMotor) == 0;
  controller_.select(selected ? 0 : -1, (latch_a_ & kSide) == 0 ? 1 : 0, (latch_b_ & kDensity) == 0);
}

void Floppy::advance(unsigned clocks) {
  if (super_io_) {
    if ((output_ & kRun) != 0) {
      pc_.clock(static_cast<int>(clocks));
    }
  } else if ((latch_b_ & kReset) != 0) {
    controller_.clock(static_cast<int>(clocks));
  }
}

std::uint8_t Floppy::read(unsigned address) {
  if (!super_io_) {
    return controller_.read(static_cast<int>((address >> 2) & 3));
  }
  address &= kPeripheralMask;
  if (address >= kDma && address < kEnd) {
    const auto data = pc_.read_data();
    if (address >= kTerminal) {
      pc_.terminal_count();
    }
    return data;
  }
  // MAME upc82c710.cpp io_r: the DOR is write-only and port 3F3 reads 20.
  switch ((address >> 2) & 0x7ff) {
  case kTape:
    return 0x20;
  case kStatus:
    return pc_.read_status();
  case kData:
    return pc_.read_data();
  case kInput:
    // Bit 7 is the drive's disk-changed line. MAME (upc82c710.cpp dir_r) reports it set for an empty drive while its
    // motor runs; there RISC OS 3.11's ADFS never gives "Drive empty" (it hung on *CAT), where with the line clear it
    // tries the drive, finds no disc and says so, as the real machines do. With a disc in, it has always read clear.
    // Why the hardware differs from MAME (Acorn's drives and how they wire the line) is not known.
    return 0;
  default:
    return 0xff;
  }
}

void Floppy::write(unsigned address, std::uint8_t value) {
  if (super_io_) {
    address &= kPeripheralMask;
    if (address >= kDma && address < kEnd) {
      pc_.write_data(value);
      if (address >= kTerminal) {
        pc_.terminal_count();
      }
      return;
    }
    switch ((address >> 2) & 0x7ff) {
    case kOutput:
      // MAME upc82c710.cpp dor_w: bit 4 runs drive 0's motor; bit 2 low holds the controller in reset. The drive
      // stays attached: the chip's READY is tied, so leaving reset reports drive 0 ready with an interrupt, which
      // RISC OS 3.11's ADFS (&038E55E4) waits for.
      output_ = value;
      drive_.motor_on = (value & kMotor0) != 0;
      if ((value & kRun) == 0) {
        pc_.reset();
      }
      break;
    case kInput:
      rate_ = value & 3;
      pc_.fixed_high_rate = rate_ == 0;
      pc_.data_rate_kbps = kRates[rate_];
      break;
    case kData:
      pc_.write_data(value);
      break;
    }
    return;
  }
  if ((address & kBankMask) == (kController & kBankMask)) {
    if ((latch_b_ & kReset) != 0) {
      controller_.write(static_cast<int>((address >> 2) & 3), value);
    }
  } else if ((address & kLatchMask) == (kLatchA & kLatchMask)) {
    latch_a_ = value;
    update_lines();
  } else if ((address & kLatchMask) == (kLatchB & kLatchMask)) {
    latch_b_ = value;
    if ((latch_b_ & kReset) == 0) {
      controller_.reset();
    }
    update_lines();
  }
}

std::span<const emu::MediaSlot> Floppy::slots() const {
  static const emu::MediaSlot kSlots[] = {{"drive_0", "Drive 0", {"adf", "jfd", "apd", "scp", "ipf", "hfe", "hxcstream"}}};
  return kSlots;
}

std::size_t Floppy::add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) {
  if (slot != 0) {
    throw std::out_of_range("No such floppy drive.");
  }
  const bool high_density = image.size() == 2 * kAdfSize;
  if (high_density && !super_io_) {
    throw std::runtime_error("This high-density ADFS F disc needs a high-density drive.");
  }
  // SCP and SPS IPF (the protected originals' preservation formats) load as flux, read-only.
  const bool scp = devices::is_scp(image);
  const bool ipf = devices::is_ipf(image);
  const bool cells = devices::is_hfe(image) || devices::is_flux_stream_set(image);
  const bool writable = !scp && !ipf && !cells && (image.size() == kAdfSize || high_density);
  auto disk = std::make_shared<devices::FluxDisk>(scp   ? devices::flux_from_scp(image)
                                                  : ipf ? devices::flux_from_ipf(image)
                                                  : cells ? devices::load_disk_image(image)
                                                        : devices::load_archimedes_disc(image));
  disk->write_protected = !writable;
  const auto index =
      queue_.add(std::move(name), fnv1a64(std::as_bytes(std::span(image))), {std::move(disk), writable, high_density});
  if (!queue_.current()) {
    select(slot, index);
  }
  return index;
}

void Floppy::select(std::size_t slot, std::optional<std::size_t> index) {
  if (slot != 0) {
    return;
  }
  queue_.set_current(index);
  const auto* entry = queue_.current_entry();
  drive_.disk = entry ? entry->value.disk : nullptr;
  if (!super_io_) {
    controller_.select(-1, 0);
    update_lines();
  }
}

void Floppy::remove(std::size_t slot, std::size_t index) {
  if (slot == 0) {
    if (queue_.current() == index) {
      select(slot, std::nullopt);
    }
    queue_.remove(index);
  }
}

std::vector<std::string> Floppy::queue(std::size_t slot) const {
  return slot == 0 ? queue_.names() : std::vector<std::string>{};
}

std::optional<std::size_t> Floppy::current(std::size_t slot) const {
  return slot == 0 ? queue_.current() : std::nullopt;
}

std::optional<bool> Floppy::write_protected(std::size_t slot) const {
  if (slot == 0 && drive_.disk) {
    return drive_.write_protected();
  }
  return std::nullopt;
}

bool Floppy::set_write_protected(std::size_t slot, bool on) {
  if (slot != 0 || !drive_.disk || (!on && !queue_.current_entry()->value.writable)) {
    return false;
  }
  drive_.disk->write_protected = on;
  return true;
}

std::optional<Floppy::Written> Floppy::written(std::size_t slot, std::size_t index) const {
  if (slot != 0 || index >= queue_.size()) {
    return std::nullopt;
  }
  const auto& disc = queue_.entries()[index].value;
  if (!disc.writable || !disc.disk->has_writes()) {
    return std::nullopt;
  }
  try {
    return Written{devices::write_archimedes_adf(*disc.disk, disc.high_density), "adf"};
  } catch (const devices::DiskFormatError&) {
    return std::nullopt;
  }
}

std::vector<Floppy::Drive> Floppy::drives() const {
  return {{"3.5inch", drive_.motor_on, drive_.disk != nullptr, drive_.steps_taken, 3}};
}

std::optional<std::vector<std::uint8_t>> Floppy::merge_files(std::size_t slot,
                                                            std::span<const emu::NamedFile> files) const {
  std::vector<devices::FluxStreamTrack> tracks;
  for (const auto& file : files) {
    int cylinder = 0;
    int side = 0;
    if (slot == 0 && devices::parse_flux_stream_name(file.name, file.data, cylinder, side)) {
      tracks.push_back({cylinder, side, {file.data.begin(), file.data.end()}});
    }
  }
  if (tracks.empty()) {
    return std::nullopt;
  }
  return devices::pack_flux_stream_set(std::move(tracks));
}

void Floppy::sync_state(emu::StateArchive& archive) {
  archive.sync("LatchA", latch_a_);
  archive.sync("LatchB", latch_b_);
  queue_.sync_state(archive, "Archimedes drive 0");
  if (archive.is_reading()) {
    const auto* entry = queue_.current_entry();
    drive_.disk = entry ? entry->value.disk : nullptr;
  }
  for (auto& entry : queue_.entries()) {
    entry.value.disk->sync_writes(archive);
  }
  drive_.sync_state(archive);
  if (super_io_) {
    archive.sync("Output", output_);
    archive.sync("Rate", rate_);
    pc_.fixed_high_rate = rate_ == 0;
    pc_.data_rate_kbps = kRates[rate_];
    pc_.sync_state(archive);
  } else {
    controller_.sync_state(archive);
  }
}
} // namespace vitrine::cores::archimedes
