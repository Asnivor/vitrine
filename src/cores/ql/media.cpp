// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ql/media.h"

#include "common/hash.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::cores::ql {
namespace {

constexpr std::size_t kRomSlot = 2;
constexpr std::size_t kFirstDisk = 3;
constexpr std::size_t kHardDisk = 5;

// The QL's 720K format: 80 cylinders, two sides, nine sectors.
constexpr int kSectorBytes = 512;
constexpr devices::DiskGeometry kDisk{80, 2, 9, kSectorBytes, 1, 78};
constexpr std::size_t kDiskSize = 80 * 2 * 9 * kSectorBytes;

std::optional<std::vector<std::uint8_t>> sectors_of(const devices::FluxDisk& disk) {
  std::vector<std::uint8_t> image(kDiskSize);
  devices::WeakBitRng rng;
  for (int track = 0; track < kDisk.cylinders * kDisk.heads; ++track) {
    const auto flux = disk.track(track / kDisk.heads, track % kDisk.heads);
    if (!flux) {
      return std::nullopt;
    }
    int found = 0;
    for (const auto& sector : devices::mfm_format::decode_sectors(*flux, rng)) {
      if (sector.r >= 1 && sector.r <= kDisk.sectors_per_track && sector.data.size() == kSectorBytes &&
          sector.has_data && sector.id_crc_ok && sector.data_crc_ok) {
        std::ranges::copy(sector.data, image.begin() + (track * kDisk.sectors_per_track + sector.r - 1) * kSectorBytes);
        found |= 1 << (sector.r - 1);
      }
    }
    if (found != (1 << kDisk.sectors_per_track) - 1) {
      return std::nullopt; // a sector image can't say what this track holds
    }
  }
  return image;
}

} // namespace

Media::Media(devices::MicrodriveChain& chain, TrumpCard* card, ThorBoard* thor, bool hard_disk)
    : chain_(chain), thor_(thor) {
  std::size_t end = kFirstDisk;
  if (thor != nullptr) {
    first_ = kRomSlot;
    drives_ = &thor->drives;
    end = hard_disk ? kMostSlots : kHardDisk;
  } else if (card != nullptr) {
    drives_ = &card->drives;
    end = kHardDisk;
  }
  count_ = end - first_;
}

std::span<const std::uint8_t> Media::cartridge() const {
  const auto* entry = queues_[kRomSlot].current_entry();
  return entry != nullptr ? std::span<const std::uint8_t>(entry->value.rom) : std::span<const std::uint8_t>();
}

std::span<const emu::MediaSlot> Media::slots() const {
  static const std::array<emu::MediaSlot, kMostSlots> kSlots{
      {{"mdv1", "Microdrive 1", {"mdv", "mdi"}},
       {"mdv2", "Microdrive 2", {"mdv", "mdi"}},
       {"rom", "ROM cartridge", {"rom", "bin"}},
       {"flp1", "Disk drive 1", devices::with_flux_extensions({"img", "dsk", "scp", "hfe"})},
       {"flp2", "Disk drive 2", devices::with_flux_extensions({"img", "dsk", "scp", "hfe"})},
       {"win1", "Hard disk", {"img", "hdf", "win"}}}};
  return std::span(kSlots).subspan(first_, count_);
}

std::size_t Media::add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) {
  const auto number = slot;
  slot = place(slot);
  auto& queue = queues_.at(slot);
  const auto hash = fnv1a64(std::as_bytes(std::span(image)));
  Medium medium;
  if (slot < kRomSlot) {
    medium.tape = std::make_shared<devices::MicrodriveTape>(image);
  } else if (slot == kRomSlot) {
    if (image.empty() || image.size() > kCartridgeSize) {
      throw std::runtime_error("A QL ROM cartridge holds up to 16K.");
    }
    medium.rom = std::move(image);
  } else if (slot == kHardDisk) {
    std::string error;
    auto disk = devices::AtaImage::open(std::move(image), &error);
    if (!disk) {
      throw std::runtime_error(error);
    }
    medium.hard_disk = std::make_shared<devices::AtaImage>(std::move(*disk));
  } else {
    medium.sectors = image.size() == kDiskSize;
    medium.disk = std::make_shared<devices::FluxDisk>(medium.sectors ? devices::flux_from_raw_sectors(image, kDisk)
                                                                     : devices::load_disk_image(image));
    medium.disk->write_protected = !medium.sectors && !medium.disk->captured;
  }
  const auto index = queue.add(std::move(name), hash, std::move(medium));
  if (!queue.current()) {
    select(number, index);
  }
  return index;
}

void Media::select(std::size_t slot, std::optional<std::size_t> index) {
  slot = place(slot);
  auto& queue = queues_.at(slot);
  const auto before = queue.current();
  queue.set_current(index);
  const auto* entry = queue.current_entry();
  if (slot < kRomSlot) {
    chain_.tapes[slot] = entry != nullptr ? entry->value.tape : nullptr;
  } else if (slot == kRomSlot) {
    power_cycle_ = power_cycle_ || queue.current() != before;
  } else if (slot == kHardDisk) {
    thor_->attach(entry != nullptr ? entry->value.hard_disk.get() : nullptr);
    thor_->set_hard_disk_protected(entry != nullptr && entry->value.hard_disk_protected);
  } else if (drives_ != nullptr) {
    (*drives_)[slot - kFirstDisk].disk = entry != nullptr ? entry->value.disk : nullptr;
  }
}

void Media::remove(std::size_t slot, std::size_t index) {
  if (current(slot) == index) {
    select(slot, std::nullopt);
  }
  queues_.at(place(slot)).remove(index);
}

std::vector<std::string> Media::queue(std::size_t slot) const { return queues_.at(place(slot)).names(); }
std::optional<std::size_t> Media::current(std::size_t slot) const { return queues_.at(place(slot)).current(); }

std::optional<bool> Media::write_protected(std::size_t slot) const {
  slot = place(slot);
  const auto* entry = queues_.at(slot).current_entry();
  if (entry == nullptr || slot == kRomSlot) {
    return std::nullopt;
  }
  if (slot == kHardDisk) {
    return entry->value.hard_disk_protected;
  }
  return slot < kRomSlot ? entry->value.tape->write_protected : entry->value.disk->write_protected;
}

bool Media::set_write_protected(std::size_t slot, bool on) {
  slot = place(slot);
  auto* entry = queues_.at(slot).current_entry();
  if (entry == nullptr || slot == kRomSlot) {
    return false;
  }
  if (slot < kRomSlot) {
    entry->value.tape->write_protected = on;
    return true;
  }
  if (slot == kHardDisk) {
    entry->value.hard_disk_protected = on;
    thor_->set_hard_disk_protected(on);
    return true;
  }
  if (!on && !entry->value.sectors) {
    return false;
  }
  entry->value.disk->write_protected = on;
  return true;
}

std::optional<std::vector<std::uint8_t>> Media::merge_files(std::size_t slot,
                                                            std::span<const emu::NamedFile> files) const {
  return place(slot) >= kFirstDisk && place(slot) < kHardDisk ? devices::merge_flux_streams(files) : std::nullopt;
}

std::optional<Media::Written> Media::written(std::size_t slot, std::size_t index) const {
  const auto& queue = queues_.at(place(slot));
  if (index >= queue.size()) {
    return std::nullopt;
  }
  const auto& medium = queue.entries()[index].value;
  if (medium.tape && medium.tape->written()) {
    return Written{medium.tape->image(), "mdv"};
  }
  if (medium.hard_disk && medium.hard_disk->written_sectors() != 0) {
    return Written{medium.hard_disk->contents(), "img"};
  }
  if (medium.disk && medium.disk->has_writes() && medium.disk->captured) {
    return devices::written_capture(*medium.disk, queue.entries()[index].name);
  }
  if (medium.disk && medium.sectors && medium.disk->has_writes()) {
    if (auto image = sectors_of(*medium.disk)) {
      return Written{std::move(*image), "img"};
    }
  }
  return std::nullopt;
}

std::vector<Media::Drive> Media::drives() const {
  std::vector<Drive> result;
  if (drives_ != nullptr) {
    for (const auto& drive : *drives_) {
      result.push_back(
          {"3.5inch", drive.motor_on, drive.disk != nullptr, drive.steps_taken, 3, 0, drive.current_cylinder()});
    }
  }
  return result;
}

bool Media::light_on() const {
  bool on = chain_.running(0) || chain_.running(1);
  if (drives_ != nullptr) {
    on = on || (*drives_)[0].motor_on || (*drives_)[1].motor_on;
  }
  if (thor_ != nullptr) {
    on = on || thor_->hard_disk_busy();
  }
  return on;
}

void Media::sync_state(emu::StateArchive& archive) {
  archive.section("Media", 1, [&] {
    const auto count = slots().size();
    for (std::size_t slot = 0; slot < count; ++slot) {
      auto& queue = queues_[place(slot)];
      queue.sync_state(archive, slots()[slot].label);
      if (archive.is_reading()) {
        select(slot, current(slot));
      }
      for (auto& entry : queue.entries()) {
        if (entry.value.tape) {
          entry.value.tape->sync_state(archive);
        } else if (entry.value.disk) {
          entry.value.disk->sync_writes(archive);
        } else if (entry.value.hard_disk) {
          entry.value.hard_disk->sync_state(archive);
        }
      }
    }
    archive.sync("PowerCycle", power_cycle_);
  });
}

} // namespace vitrine::cores::ql
