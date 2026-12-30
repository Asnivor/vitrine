// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/archimedes/storage.h"

#include "common/hash.h"
#include "devices/storage/optical/cd_image/cd_bundle.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::cores::archimedes {
namespace {

// ADFS keeps a disc record at the end of its boot block, which is at &C00 (RISC OS Programmer's Reference Manual,
// "FileCore"): the sector's size as a power of two, sectors to a track, heads, and the disc's size in bytes.
struct AdfsShape {
  devices::DiskShape shape;
  int sector_bytes = 0;
};
std::optional<AdfsShape> adfs_shape(const devices::DiskImage& image, std::uint32_t first, HardDiskCable cable) {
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
  const bool st506 = cable == HardDiskCable::St506;
  const int most_heads = st506 ? 8 : 16;
  if ((st506 ? sector_shift < 8 || sector_shift > 10 : sector_shift != 9) || sectors == 0 || sectors > 63 ||
      heads == 0 || heads > most_heads || size == 0) {
    return std::nullopt;
  }
  const std::uint64_t cylinders =
      (image.sectors() - first) * devices::DiskImage::kSectorBytes /
      ((static_cast<std::uint64_t>(sectors) * static_cast<std::uint64_t>(heads)) << sector_shift);
  const int most_cylinders = st506 ? 1024 : 65535;
  return AdfsShape{{static_cast<int>(std::min<std::uint64_t>(cylinders, static_cast<std::uint64_t>(most_cylinders))),
                    heads, sectors},
                   1 << sector_shift};
}

// A disk not yet formatted, for the ST-506 controller: the shape that `media create` gives one.
devices::DiskShape unformatted_st506(const devices::DiskImage& image) {
  constexpr int kHeads = 8;
  constexpr int kSectors = 32;
  constexpr std::uint64_t kCylinderSectors = kHeads * kSectors * 256 / devices::DiskImage::kSectorBytes;
  return {static_cast<int>(std::clamp<std::uint64_t>(image.sectors() / kCylinderSectors, 1, 1024)), kHeads, kSectors};
}

} // namespace

HardDisk::HardDisk(std::shared_ptr<devices::DiskImage> image, HardDiskCable cable)
    : image_(std::move(image)), shape_(image_->shape()) {
  if (cable == HardDiskCable::St506) {
    shape_ = unformatted_st506(*image_);
    sector_bytes_ = 256;
  }
  for (const std::uint32_t first : {0u, 1u}) {
    if (const auto found = adfs_shape(*image_, first, cable)) {
      first_ = first;
      shape_ = found->shape;
      sector_bytes_ = found->sector_bytes;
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

template <typename Use>
void HardDisk::pieces(int cylinder, int head, int sector, Use use) {
  constexpr std::size_t kBlock = devices::DiskImage::kSectorBytes;
  const auto bytes = static_cast<std::size_t>(sector_bytes_);
  const std::uint64_t place =
      static_cast<std::uint64_t>((std::int64_t{cylinder} * shape_.heads + head) * shape_.sectors + sector) * bytes;
  for (std::size_t done = 0; done < bytes;) {
    const std::size_t from = (place + done) % kBlock;
    const std::size_t count = std::min(kBlock - from, bytes - done);
    use(first_ + (place + done) / kBlock, from, done, count);
    done += count;
  }
}

void HardDisk::read(int cylinder, int head, int sector, std::span<std::uint8_t> data) {
  pieces(cylinder, head, sector, [&](std::uint64_t block, std::size_t from, std::size_t to, std::size_t count) {
    devices::DiskImage::Sector whole{};
    (void)image_->read(block, whole);
    std::ranges::copy(std::span(whole).subspan(from, count), data.begin() + static_cast<std::ptrdiff_t>(to));
  });
}

void HardDisk::write(int cylinder, int head, int sector, std::span<const std::uint8_t> data) {
  pieces(cylinder, head, sector, [&](std::uint64_t block, std::size_t to, std::size_t from, std::size_t count) {
    devices::DiskImage::Sector whole{};
    if (image_->read(block, whole)) {
      std::ranges::copy(data.subspan(from, count), whole.begin() + static_cast<std::ptrdiff_t>(to));
      (void)image_->write(block, whole);
    }
  });
}

Storage::Storage(const Fit& fit, std::int64_t clocks_per_second)
    : fit_(fit), floppy_clock_(clocks_per_second / kFloppyHz), floppy_(fit.super_io), ide_(clocks_per_second),
      st506_(clocks_per_second) {
  if (fit.i82077) {
    floppy_.use_82077();
  }
  slots_.push_back(floppy_.slots()[0]);
  if (fit.hard_disk != HardDiskCable::None) {
    slots_.push_back({"hard_disk", "Hard disk", {"hdf", "img", "hda", "chd"}});
  }
  if (fit.cdrom) {
    slots_.push_back({"cdrom", "CD-ROM", {"iso", "cue", "chd"}});
    ide_.cd(1).set_name("ACORN   ", "ATAPI CD-ROM    ");
    ide_.connect_cd(1, true);
  }
}

void Storage::reset(std::int64_t time) {
  floppy_.reset();
  floppy_time_ = time;
  ide_.reset(time);
  st506_.reset();
}

void Storage::run_to(std::int64_t time) {
  ide_.run_to(time);
  st506_.run_to(time);
  const std::int64_t clocks = (time - floppy_time_) / floppy_clock_;
  if (clocks > 0) {
    floppy_time_ += clocks * floppy_clock_;
    floppy_.advance(static_cast<unsigned>(clocks));
  }
}

std::int64_t Storage::next_event() const {
  const std::int64_t floppy = floppy_.light_on() ? floppy_time_ + kFloppyStep * floppy_clock_ : INT64_MAX;
  return std::min(floppy, ide_.next_event());
}

// ---- Media ----------------------------------------------------------------------------------------------------------

void Storage::connect_hard_disk() {
  const auto* entry = hard_disks_.current_entry();
  HardDisk* disk = entry != nullptr ? entry->value.get() : nullptr;
  if (fit_.hard_disk == HardDiskCable::St506) {
    constexpr int kFirstDrive = 1; // as ADFS selects its drive 4
    st506_.connect(kFirstDrive, disk);
  } else {
    ide_.connect_disk(0, disk);
  }
}

void Storage::connect_disc() {
  const auto* entry = discs_.current_entry();
  if (fit_.cdrom) {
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
  if (slot == kHardDiskSlot && fit_.hard_disk != HardDiskCable::None) {
    index = hard_disks_.add(std::move(name), hash,
                            std::make_shared<HardDisk>(devices::DiskImage::open(std::move(image)), fit_.hard_disk));
  } else if (slot == kDiscSlot && fit_.cdrom) {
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
  if (slot != kHardDiskSlot || fit_.hard_disk == HardDiskCable::None) {
    return std::nullopt;
  }
  const std::size_t index = hard_disks_.add(
      std::move(name), identity, std::make_shared<HardDisk>(devices::DiskImage::open_file(path), fit_.hard_disk));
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

void Storage::sync_floppy(emu::StateArchive& archive, std::int64_t time) {
  floppy_.sync_state(archive);
  floppy_time_ = time;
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
    if (fit_.hard_disk == HardDiskCable::St506) {
      st506_.sync_state(archive);
    }
  });
}

} // namespace vitrine::cores::archimedes
