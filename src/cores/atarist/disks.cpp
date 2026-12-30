// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atarist/disks.h"

#include "common/hash.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"

#include <algorithm>
#include <iterator>
#include <stdexcept>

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
constexpr int kNotFirst = 0x02; // the hard disk port's A1: not a command's first byte
constexpr int kNoDma = 0x40;
constexpr int kFloppyDma = 0x80; // the DMA chip serves the WD1772, not the hard disk port
} // namespace

Disks::Disks(int frequency, bool high_density_drives) : high_density_drives_(high_density_drives) {
  controller_.drives = {&units_[0], &units_[1]};
  controller_.configure_timing(frequency);
  controller_.set_high_density(false);
}

void Disks::reset() {
  controller_.reset();
  controller_.select(-1, 0);
  controller_.set_high_density(false);
  acsi_.reset();
  remaining_ = 0;
  held_ = 0;
  missed_ = false;
  stolen_ = 0;
  writing_ = false;
  mode_ = 0;
  address_ = 0;
}

void Disks::select_lines(std::uint8_t value) {
  // Atari ST schematic, YM2149 PA1/PA2 are active-low selects. PA0 is SIDE0.
  controller_.select((value & 2) == 0 ? 0 : (value & 4) == 0 ? 1 : -1, (~value) & 1);
}

bool Disks::waits(unsigned offset, bool write) const {
  // the data register, but for reading the sector count, and writes to the mode (Hatari fdc.c)
  return offset < 2 ? write || (mode_ & kSectorCount) == 0 : offset < 4 && write;
}

std::uint8_t Disks::access(unsigned offset, bool write, std::uint8_t value) {
  if (offset == kDirection && write && writing_ != ((value & 1) != 0)) {
    writing_ = !writing_;
    remaining_ = 0; // changing direction resets the DMA FIFO and count
    held_ = 0;
    acsi_.clear_fifo();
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
      if (write) {
        acsi_.write((mode_ & kNotFirst) == 0, value);
        return 0;
      }
      return acsi_.read_status();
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

bool Disks::advance(int cycles, std::span<std::uint8_t> ram) {
  controller_.clock(cycles);
  const auto before = address_;
  acsi_.advance(cycles, (mode_ & (kNoDma | kFloppyDma)) == 0, writing_, address_, remaining_, ram);
  // A byte that came while the count was zero isn't fetched later: the next command drops its request.
  missed_ = controller_.drq() && (missed_ || (remaining_ == 0 && held_ == 0));
  if (controller_.drq() && !missed_) {
    // The DMA chip gathers sixteen bytes and has the bus once for all of them (Hatari fdc.c, FDC_DMA_FIFO_Push and
    // _Pull): Turrican's protection watches the address and drops what has just come.
    if (writing_) {
      if (held_ == 0 && remaining_ > 0) {
        for (std::size_t i = 0; i < kBurst; ++i) {
          fifo_[i] = address_ + i < ram.size() ? ram[address_ + i] : 0xff;
        }
        held_ = kBurst;
        burst();
      }
      if (held_ > 0) {
        controller_.write(3, fifo_[kBurst - held_--]);
      }
    } else if (remaining_ > 0) {
      fifo_[held_++] = controller_.read(3);
      if (held_ == kBurst) {
        for (std::size_t i = 0; i < kBurst; ++i) {
          if (address_ + i < ram.size()) {
            ram[address_ + i] = fifo_[i];
          }
        }
        held_ = 0;
        burst();
      }
    }
  }
  return address_ != before;
}

void Disks::burst() {
  address_ = (address_ + kBurst) & 0xffffff;
  remaining_ -= std::min<unsigned>(remaining_, kBurst);
  stolen_ += 2 * kBurst; // eight words
}

std::span<const emu::MediaSlot> Disks::slots() const {
  static const emu::MediaSlot kSlots[] = {
      {"drive_a", "Drive A",
       devices::with_flux_extensions({"st", "msa", "dim", "stx", "ipf", "scp", "hfe", "prg", "tos"})},
      {"drive_b", "Drive B", devices::with_flux_extensions({"st", "msa", "dim", "stx", "ipf", "scp", "hfe"})},
      {"hard_disk", "Hard disk", {"hd", "ahd", "img"}},
      {"hard_disk_2", "Second hard disk", {"hd", "ahd", "img"}},
      {"cartridge", "Cartridge", {"rom", "bin", "stc"}}};
  return kSlots;
}

std::size_t Disks::add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) {
  if (slot == kCartridgeSlot) {
    if (image.size() == kCartridgeSize + 4) {
      image.erase(image.begin(), image.begin() + 4); // an .stc file's empty heading
    }
    if (image.empty() || image.size() > kCartridgeSize) {
      throw std::runtime_error("An ST cartridge holds up to 128 KB.");
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const auto index = cartridges_.add(std::move(name), hash, std::move(image));
    if (!cartridges_.current()) {
      select(slot, index);
    }
    return index;
  }
  if (slot >= kFloppyDrives) {
    auto& disks = hard_disks_.at(slot - kFloppyDrives);
    if (image.empty() || image.size() % devices::HardDiskImage::kBlock != 0) {
      throw std::runtime_error("A hard disk image is a whole number of 512-byte blocks.");
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const auto index = disks.add(std::move(name), hash, std::make_shared<devices::HardDiskImage>(std::move(image)));
    if (!disks.current()) {
      select(slot, index);
    }
    return index;
  }
  auto& queue = queues_.at(slot);
  const bool program = name.ends_with(".prg") || name.ends_with(".PRG") || name.ends_with(".tos") ||
                       name.ends_with(".TOS");
  if (program) {
    constexpr std::size_t kLongestProgram = 700 * 1024; // on a 720 KB disc, beside its FATs and directories
    image = devices::st_program_disc(image, high_density_drives_ && image.size() > kLongestProgram);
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

void Disks::select(std::size_t slot, std::optional<std::size_t> index) {
  if (slot == kCartridgeSlot) {
    cartridges_.set_current(index);
    return;
  }
  if (slot >= kFloppyDrives) {
    auto& disks = hard_disks_.at(slot - kFloppyDrives);
    disks.set_current(index);
    const auto* entry = disks.current_entry();
    acsi_.media[slot - kFloppyDrives] = entry != nullptr ? entry->value.get() : nullptr;
    return;
  }
  auto& queue = queues_.at(slot);
  queue.set_current(index);
  const auto* entry = queue.current_entry();
  units_[slot].disk = entry ? std::shared_ptr<devices::FluxDisk>(entry->value, &entry->value->disk) : nullptr;
}

void Disks::remove(std::size_t slot, std::size_t index) {
  if (current(slot) == index) {
    select(slot, std::nullopt);
  }
  if (slot == kCartridgeSlot) {
    cartridges_.remove(index);
    return;
  }
  if (slot >= kFloppyDrives) {
    hard_disks_.at(slot - kFloppyDrives).remove(index);
    return;
  }
  queues_.at(slot).remove(index);
}

std::vector<std::string> Disks::queue(std::size_t slot) const {
  return slot == kCartridgeSlot  ? cartridges_.names()
         : slot >= kFloppyDrives ? hard_disks_.at(slot - kFloppyDrives).names()
                                 : queues_.at(slot).names();
}
std::optional<std::size_t> Disks::current(std::size_t slot) const {
  return slot == kCartridgeSlot  ? cartridges_.current()
         : slot >= kFloppyDrives ? hard_disks_.at(slot - kFloppyDrives).current()
                                 : queues_.at(slot).current();
}

std::optional<bool> Disks::write_protected(std::size_t slot) const {
  if (slot < queues_.size() && units_[slot].disk) {
    return units_[slot].write_protected();
  }
  return std::nullopt;
}

bool Disks::set_write_protected(std::size_t slot, bool on) {
  if (slot >= kFloppyDrives) {
    return false;
  }
  const auto* entry = queues_.at(slot).current_entry();
  if (entry == nullptr || (!on && entry->value->extension.empty())) {
    return false;
  }
  entry->value->disk.write_protected = on;
  return true;
}

std::optional<std::vector<std::uint8_t>> Disks::merge_files(std::size_t slot,
                                                            std::span<const emu::NamedFile> files) const {
  return slot < kFloppyDrives ? devices::merge_flux_streams(files) : std::nullopt;
}

std::optional<Disks::Written> Disks::written(std::size_t slot, std::size_t index) const {
  if (slot == kCartridgeSlot) {
    return std::nullopt;
  }
  if (slot >= kFloppyDrives) {
    const auto& disks = hard_disks_.at(slot - kFloppyDrives);
    if (index < disks.size() && disks.entries()[index].value->has_writes()) {
      const auto& name = disks.entries()[index].name;
      const auto dot = name.rfind('.');
      return Written{disks.entries()[index].value->contents(), dot == std::string::npos ? "img" : name.substr(dot + 1)};
    }
    return std::nullopt;
  }
  const auto& queue = queues_.at(slot);
  if (index < queue.size()) {
    const auto& disc = *queue.entries()[index].value;
    if (disc.disk.captured && disc.disk.has_writes()) {
      return devices::written_capture(disc.disk, queue.entries()[index].name);
    }
    if (!disc.extension.empty() && disc.disk.has_writes()) {
      return Written{devices::write_st(disc), disc.extension};
    }
  }
  return std::nullopt;
}

// A drive turns while the controller's motor line is up, the drive is the one selected (its lamp is lit then) and a
// disk is in it. The WD1772 counts index pulses to stop its motor and gets none once the drive is deselected, so its
// motor line can stay up for ever (a Falcon's TOS deselects at once; with no disk there are no pulses either): the
// drive itself is still then, and must not be heard.
bool Disks::turning(std::size_t index) const { return lit(index) && units_[index].disk != nullptr; }

std::vector<Disks::Drive> Disks::drives() const {
  std::vector<Drive> result;
  for (std::size_t index = 0; index < std::size(units_); ++index) {
    const auto& unit = units_[index];
    result.push_back(
        {"3.5inch", turning(index), unit.disk != nullptr, unit.steps_taken, 3, 0, unit.current_cylinder()});
  }
  return result;
}

void Disks::sync_state(emu::StateArchive& archive) {
  archive.sync("Address", address_);
  archive.sync("Remaining", remaining_);
  archive.sync_array("Fifo", std::span(fifo_));
  archive.sync("Held", held_);
  archive.sync("Missed", missed_);
  archive.sync("Stolen", stolen_);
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
  for (std::size_t i = 0; i < hard_disks_.size(); ++i) {
    hard_disks_[i].sync_state(archive, i == 0 ? "Hard disk" : "Second hard disk");
    if (archive.is_reading()) {
      select(kFloppyDrives + i, hard_disks_[i].current());
    }
    for (auto& entry : hard_disks_[i].entries()) {
      entry.value->sync_writes(archive);
    }
  }
  acsi_.sync_state(archive);
  cartridges_.sync_state(archive, "Cartridge");
}
} // namespace vitrine::cores::atarist
