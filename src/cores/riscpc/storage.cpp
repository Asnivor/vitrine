// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/riscpc/storage.h"

#include "common/hash.h"
#include "devices/storage/optical/cd_image/cd_bundle.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::cores::riscpc {
namespace {

// ADFS keeps a disc record at the end of its boot block, which is at &C00 (RISC OS Programmer's Reference Manual,
// "FileCore"): the sector's size as a power of two, sectors to a track, heads, and the disc's size in bytes.
std::optional<devices::DiskShape> adfs_shape(const devices::DiskImage& image, std::uint32_t first) {
  constexpr std::uint32_t kRecordSector = 6;
  constexpr std::size_t kRecord = 0x1C0;
  constexpr std::size_t kDiscSize = kRecord + 0x10;
  devices::DiskImage::Sector sector{};
  if (!image.read(first + kRecordSector, sector)) {
    return std::nullopt;
  }
  const int sector_shift = sector[kRecord];
  const int sectors = sector[kRecord + 1];
  const int heads = sector[kRecord + 2];
  const std::uint32_t size = sector[kDiscSize] | sector[kDiscSize + 1] << 8 | sector[kDiscSize + 2] << 16 |
                             static_cast<std::uint32_t>(sector[kDiscSize + 3]) << 24;
  if (sector_shift != 9 || sectors == 0 || sectors > 63 || heads == 0 || heads > 16 || size == 0) {
    return std::nullopt;
  }
  const std::uint64_t cylinders =
      (image.sectors() - first) / (static_cast<std::uint64_t>(sectors) * static_cast<std::uint64_t>(heads));
  return devices::DiskShape{static_cast<int>(std::min<std::uint64_t>(cylinders, 65535)), heads, sectors};
}

} // namespace

HardDisk::HardDisk(std::shared_ptr<devices::DiskImage> image) : image_(std::move(image)), shape_(image_->shape()) {
  for (const std::uint32_t first : {0u, 1u}) {
    if (const auto shape = adfs_shape(*image_, first)) {
      first_ = first;
      shape_ = *shape;
      return;
    }
  }
}

void HardDisk::read_sector(std::uint32_t block, std::span<std::uint8_t, kSector> data) {
  if (!image_->read(std::uint64_t{block} + first_, data)) {
    std::ranges::fill(data, std::uint8_t{0});
  }
}

void HardDisk::write_sector(std::uint32_t block, std::span<const std::uint8_t, kSector> data) {
  (void)image_->write(std::uint64_t{block} + first_, data);
}

Storage::Storage(bool cdrom) : cdrom_(cdrom) {
  floppy_.use_82077();
  slots_.push_back(floppy_.slots()[0]);
  slots_.push_back({"hard_disk", "Hard disk", {"hdf", "img", "hda", "chd"}});
  if (cdrom) {
    slots_.push_back({"cdrom", "CD-ROM", {"iso", "cue", "chd"}});
    ide_.cd(1).set_name("ACORN   ", "ATAPI CD-ROM    ");
    ide_.connect_cd(1, true);
  }
}

void Storage::reset(std::int64_t time) {
  floppy_.reset();
  floppy_time_ = time;
  ide_.reset(time);
}

void Storage::run_to(std::int64_t time) {
  ide_.run_to(time);
  const std::int64_t clocks = (time - floppy_time_) / kFloppyClock;
  if (clocks > 0) {
    floppy_time_ += clocks * kFloppyClock;
    floppy_.advance(static_cast<unsigned>(clocks));
  }
}

std::int64_t Storage::next_event() const {
  const std::int64_t floppy = floppy_.light_on() ? floppy_time_ + kFloppyStep : kNever;
  return std::min(floppy, ide_.next_event());
}

// ---- Media ----------------------------------------------------------------------------------------------------------

void Storage::connect_hard_disk() {
  const auto* entry = hard_disks_.current_entry();
  ide_.connect_disk(0, entry != nullptr ? entry->value.get() : nullptr);
}

void Storage::connect_disc() {
  const auto* entry = discs_.current_entry();
  if (cdrom_) {
    ide_.set_disc(1, entry != nullptr ? entry->value.get() : nullptr);
  }
}

devices::DiskImage* Storage::disk_image(std::size_t slot) const {
  const auto* entry = slot == kHardDiskSlot ? hard_disks_.current_entry() : nullptr;
  return entry != nullptr ? &entry->value->image() : nullptr;
}

std::size_t Storage::add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) {
  if (slot == kFloppySlot) {
    return floppy_.add(0, std::move(image), std::move(name));
  }
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  std::size_t index = 0;
  if (slot == kHardDiskSlot) {
    index = hard_disks_.add(std::move(name), hash,
                            std::make_shared<HardDisk>(devices::DiskImage::open(std::move(image))));
  } else if (slot == kDiscSlot && cdrom_) {
    index = discs_.add(std::move(name), hash, devices::optical::cd_from_image(image));
  } else {
    throw std::out_of_range("No such drive.");
  }
  if (!current(slot)) {
    select(slot, index);
  }
  return index;
}

std::optional<std::size_t> Storage::add_file(std::size_t slot, const std::filesystem::path& path, std::string name,
                                             std::uint64_t identity) {
  if (slot != kHardDiskSlot) {
    return std::nullopt;
  }
  const std::size_t index =
      hard_disks_.add(std::move(name), identity, std::make_shared<HardDisk>(devices::DiskImage::open_file(path)));
  if (!hard_disks_.current()) {
    select(slot, index);
  }
  return index;
}

std::optional<std::uint64_t> Storage::file_writes(std::size_t slot) const {
  const devices::DiskImage* image = disk_image(slot);
  return image != nullptr && image->file_backed() ? std::optional(image->changes()) : std::nullopt;
}

void Storage::file_parts(std::size_t slot,
                         const std::function<void(std::uint64_t, std::span<const std::uint8_t>)>& use) const {
  if (const devices::DiskImage* image = disk_image(slot); image != nullptr) {
    image->for_each_write([&](std::uint64_t sector, std::span<const std::uint8_t> bytes) {
      use(sector * devices::DiskImage::kSectorBytes, bytes);
    });
  }
}

void Storage::write_file_part(std::size_t slot, std::uint64_t offset, std::span<const std::uint8_t> bytes) {
  constexpr std::size_t kSector = devices::DiskImage::kSectorBytes;
  devices::DiskImage* image = disk_image(slot);
  for (std::size_t at = 0; image != nullptr && at + kSector <= bytes.size(); at += kSector) {
    (void)image->write((offset + at) / kSector, bytes.subspan(at).first<kSector>());
  }
}

void Storage::select(std::size_t slot, std::optional<std::size_t> index) {
  if (slot == kFloppySlot) {
    floppy_.select(0, index);
  } else if (slot == kHardDiskSlot) {
    hard_disks_.set_current(index);
    connect_hard_disk();
  } else if (slot == kDiscSlot) {
    discs_.set_current(index);
    connect_disc();
  }
}

void Storage::remove(std::size_t slot, std::size_t index) {
  if (current(slot) == index) {
    select(slot, std::nullopt);
  }
  if (slot == kFloppySlot) {
    floppy_.remove(0, index);
  } else if (slot == kHardDiskSlot) {
    hard_disks_.remove(index);
  } else if (slot == kDiscSlot) {
    discs_.remove(index);
  }
}

std::vector<std::string> Storage::queue(std::size_t slot) const {
  return slot == kFloppySlot     ? floppy_.queue(0)
         : slot == kHardDiskSlot ? hard_disks_.names()
         : slot == kDiscSlot     ? discs_.names()
                                 : std::vector<std::string>{};
}

std::optional<std::size_t> Storage::current(std::size_t slot) const {
  return slot == kFloppySlot     ? floppy_.current(0)
         : slot == kHardDiskSlot ? hard_disks_.current()
         : slot == kDiscSlot     ? discs_.current()
                                 : std::nullopt;
}

std::optional<bool> Storage::write_protected(std::size_t slot) const {
  return slot == kFloppySlot ? floppy_.write_protected(0) : std::nullopt;
}

bool Storage::set_write_protected(std::size_t slot, bool on) {
  return slot == kFloppySlot && floppy_.set_write_protected(0, on);
}

std::optional<Storage::Written> Storage::written(std::size_t slot, std::size_t index) const {
  if (slot == kFloppySlot) {
    return floppy_.written(0, index);
  }
  if (slot != kHardDiskSlot || index >= hard_disks_.size()) {
    return std::nullopt;
  }
  const auto& entry = hard_disks_.entries()[index];
  const devices::DiskImage& image = entry.value->image();
  if (!image.has_writes() || image.file_backed()) {
    return std::nullopt;
  }
  const bool compressed = entry.name.size() > 4 && entry.name.ends_with(".chd");
  return Written{image.contents(), "hdf", compressed,
                 compressed ? "saved as a plain image: a CHD can't be written" : ""};
}

std::optional<std::vector<std::uint8_t>> Storage::merge_files(std::size_t slot,
                                                              std::span<const emu::NamedFile> files) const {
  if (slot == kFloppySlot) {
    return floppy_.merge_files(0, files);
  }
  return slot == kDiscSlot ? devices::optical::cd_bundle_from_files(files) : std::nullopt;
}

void Storage::sync_state(emu::StateArchive& archive) {
  archive.section("Storage", 1, [&] {
    floppy_.sync_state(archive);
    archive.sync("FloppyTime", floppy_time_);
    hard_disks_.sync_state(archive, "Hard disk");
    discs_.sync_state(archive, "CD-ROM");
    if (archive.is_reading()) {
      connect_hard_disk();
      connect_disc();
    }
    for (auto& entry : hard_disks_.entries()) {
      entry.value->image().sync_writes(archive);
    }
    ide_.sync_state(archive);
  });
}

} // namespace vitrine::cores::riscpc
