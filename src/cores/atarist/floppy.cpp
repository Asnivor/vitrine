// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atarist/floppy.h"

#include "common/hash.h"

namespace vitrine::cores::atarist {
namespace {
constexpr unsigned kData = 1;
constexpr unsigned kDirection = 2;
constexpr unsigned kMode = 3;
constexpr unsigned kAddressHigh = 5;
constexpr unsigned kAddressLow = 9;
constexpr int kSectorCount = 0x10;
constexpr int kAcsi = 0x08;
constexpr int kSectorBytes = 512;
} // namespace

Floppy::Floppy(int frequency) {
  controller_.drives = {&units_[0], &units_[1]};
  controller_.configure_timing(frequency);
}

void Floppy::reset() {
  controller_.reset();
  controller_.select(-1, 0);
  remaining_ = 0;
  writing_ = false;
  mode_ = 0;
  address_ = 0;
}

void Floppy::select_lines(std::uint8_t value) {
  // Atari ST schematic, YM2149 PA1/PA2 are active-low selects. PA0 is SIDE0.
  controller_.select((value & 2) == 0 ? 0 : (value & 4) == 0 ? 1 : -1, (~value) & 1);
}

std::uint8_t Floppy::access(unsigned offset, bool write, std::uint8_t value) {
  if (offset == kDirection && write && writing_ != ((value & 1) != 0)) {
    writing_ = !writing_;
    remaining_ = 0; // changing direction resets the DMA FIFO and count
  }
  if (offset == kMode) {
    if (write) {
      mode_ = value;
    }
    return static_cast<std::uint8_t>(remaining_ > 0 ? 3 : 1);
  }
  if (offset == kData) {
    if ((mode_ & kSectorCount) != 0) {
      if (write) {
        remaining_ = value * kSectorBytes;
      }
      return static_cast<std::uint8_t>((remaining_ + kSectorBytes - 1) / kSectorBytes);
    }
    if ((mode_ & kAcsi) != 0) {
      return 0xff;
    }
    const int reg = (mode_ >> 1) & 3;
    if (!write) {
      auto result = controller_.read(reg);
      const int drive = controller_.selected_drive();
      // Hatari fdc.c, Type I status. The write-protect optical sensor
      // sees the same open path on an empty drive as on a protected disc.
      if (reg == 0 && type_one_ && drive >= 0 && !units_[drive].disk) {
        result |= 0x40;
      }
      return result;
    }
    if (reg == 0) {
      type_one_ = value < 0x80 || (value & 0xf0) == 0xd0;
    }
    controller_.write(reg, value);
  }
  if (offset >= kAddressHigh && offset <= kAddressLow && (offset & 1) != 0) {
    const int shift = (kAddressLow - offset) * 4;
    if (write) {
      address_ = (address_ & ~(0xffu << shift)) | (static_cast<unsigned>(value) << shift);
    }
    return static_cast<std::uint8_t>(address_ >> shift);
  }
  return 0;
}

void Floppy::advance(int cycles, std::span<std::uint8_t> ram) {
  controller_.clock(cycles);
  if (!controller_.drq() || remaining_ == 0) {
    return;
  }
  if (writing_) {
    controller_.write(3, address_ < ram.size() ? ram[address_] : 0xff);
  } else {
    const auto data = controller_.read(3);
    if (address_ < ram.size()) {
      ram[address_] = data;
    }
  }
  address_ = (address_ + 1) & 0xffffff;
  --remaining_;
}

std::span<const emu::MediaSlot> Floppy::slots() const {
  static const emu::MediaSlot kSlots[] = {
      {"drive_a", "Drive A", {"st", "msa", "dim", "stx", "ipf", "scp", "hfe", "prg"}},
      {"drive_b", "Drive B", {"st", "msa", "dim", "stx", "ipf", "scp", "hfe"}}};
  return kSlots;
}

std::size_t Floppy::add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) {
  auto& queue = queues_.at(slot);
  const bool program = name.ends_with(".prg") || name.ends_with(".PRG");
  if (program) {
    image = devices::st_program_disc(image);
  }
  auto disc = std::make_shared<devices::StImage>(devices::load_st(image));
  if (program) {
    // A generated AUTO disc cannot be written back as an executable.
    disc->extension.clear();
  }
  disc->disk.write_protected = disc->extension.empty();
  const auto index = queue.add(std::move(name), fnv1a64(std::as_bytes(std::span(image))), std::move(disc));
  if (!queue.current()) {
    select(slot, index);
  }
  return index;
}

void Floppy::select(std::size_t slot, std::optional<std::size_t> index) {
  auto& queue = queues_.at(slot);
  queue.set_current(index);
  const auto* entry = queue.current_entry();
  units_[slot].disk = entry ? std::shared_ptr<devices::FluxDisk>(entry->value, &entry->value->disk) : nullptr;
}

void Floppy::remove(std::size_t slot, std::size_t index) {
  if (current(slot) == index) {
    select(slot, std::nullopt);
  }
  queues_.at(slot).remove(index);
}

std::vector<std::string> Floppy::queue(std::size_t slot) const { return queues_.at(slot).names(); }
std::optional<std::size_t> Floppy::current(std::size_t slot) const { return queues_.at(slot).current(); }

std::optional<bool> Floppy::write_protected(std::size_t slot) const {
  if (slot < queues_.size() && units_[slot].disk) {
    return units_[slot].write_protected();
  }
  return std::nullopt;
}

bool Floppy::set_write_protected(std::size_t slot, bool on) {
  const auto* entry = queues_.at(slot).current_entry();
  if (entry == nullptr || (!on && entry->value->extension.empty())) {
    return false;
  }
  entry->value->disk.write_protected = on;
  return true;
}

std::optional<Floppy::Written> Floppy::written(std::size_t slot, std::size_t index) const {
  const auto& queue = queues_.at(slot);
  if (index < queue.size()) {
    const auto& disc = *queue.entries()[index].value;
    if (!disc.extension.empty() && disc.disk.has_writes()) {
      return Written{devices::write_st(disc), disc.extension};
    }
  }
  return std::nullopt;
}

std::vector<Floppy::Drive> Floppy::drives() const {
  std::vector<Drive> result;
  for (const auto& unit : units_) {
    result.push_back({"3.5inch", unit.motor_on, unit.disk != nullptr, unit.steps_taken, 3});
  }
  return result;
}

void Floppy::sync_state(emu::StateArchive& archive) {
  archive.sync("Address", address_);
  archive.sync("Remaining", remaining_);
  archive.sync("Direction", writing_);
  archive.sync("Mode", mode_);
  archive.sync("TypeOne", type_one_);
  for (std::size_t i = 0; i < queues_.size(); ++i) {
    queues_[i].sync_state(archive, i == 0 ? "Drive A" : "Drive B");
    if (archive.is_reading()) {
      select(i, current(i));
    }
    for (auto& entry : queues_[i].entries()) {
      entry.value->disk.sync_writes(archive);
    }
    units_[i].sync_state(archive);
  }
  controller_.sync_state(archive);
}
} // namespace vitrine::cores::atarist
