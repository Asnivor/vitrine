// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/sprinter/drives.h"

#include "common/hash.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/pc/pc_formats.h"
#include "devices/storage/optical/cd_image/cd_bundle.h"
#include "devices/storage/program/sprinter_exe/sprinter_exe.h"

#include <algorithm>
#include <cctype>
#include <string_view>
#include <utility>

namespace vitrine::cores::sprinter {
namespace {

using devices::FluxDisk;

devices::DiskGeometry pc_shape(const FluxDisk& disk) {
  constexpr int kDoubleDensity = 9;
  constexpr int kHighDensity = 18;
  constexpr int kHighDensityCells = 150'000; // between the two densities' tracks
  const FluxDisk::Track first = disk.track(0, 0);
  const bool high = first != nullptr && first->cell_count() > kHighDensityCells;
  return {disk.cylinders(), 2, high ? kHighDensity : kDoubleDensity, 512, 1, 78};
}

bool is_trdos(const FluxDisk& disk) {
  const FluxDisk::Track first = disk.track(0, 0);
  if (first == nullptr) {
    return false;
  }
  devices::WeakBitRng rng;
  const auto sectors = devices::mfm_format::decode_sectors(*first, rng);
  return !sectors.empty() && sectors.front().data.size() == 256;
}

FluxDisk load_floppy(std::span<const std::uint8_t> image, std::string_view name) {
  if (devices::is_sprinter_exe(image)) {
    const std::vector<std::uint8_t> disk = devices::disk_with_sprinter_exe(image, name);
    return devices::load_pc_disk(disk).disk;
  }
  if (devices::is_trd(image) || devices::is_scl(image) || devices::is_fdi(image) || devices::is_udi(image)) {
    return devices::load_disk_image(image);
  }
  return devices::load_pc_disk(image).disk;
}

std::optional<emu::MediaBay::Written> save_floppy(const FluxDisk& disk, std::string_view name) {
  if (is_trdos(disk)) {
    return devices::write_disk_image(disk, name.ends_with(".trd") ? name : std::string_view{}, "trd");
  }
  const devices::DiskGeometry geometry = pc_shape(disk);
  auto written = devices::checked_disk(disk, devices::pc_sectors_from_flux(disk, geometry), "img",
                                       [geometry](std::span<const std::uint8_t> image) {
                                         return devices::flux_from_pc_sectors(image, geometry);
                                       });
  if (!name.ends_with("." + written.extension) && !(written.extension == "img" && name.ends_with(".ima"))) {
    written.converted = true;
  }
  return written;
}

std::string extension_of(std::string_view name) {
  const std::size_t dot = name.rfind('.');
  std::string extension(dot == std::string_view::npos ? std::string_view{} : name.substr(dot + 1));
  std::ranges::transform(extension, extension.begin(),
                         [](unsigned char letter) { return static_cast<char>(std::tolower(letter)); });
  return extension;
}

} // namespace

FluxStationSetup floppy_setup(std::int64_t clock_hz) {
  FluxStationSetup setup;
  setup.clock_hz = clock_hz;
  setup.extensions = {"img", "ima", "trd", "scl", "udi", "fdi", "td0", "imd", "hfe", "scp", "mfi", "exe"};
  setup.load = load_floppy;
  setup.save = save_floppy;
  setup.written_as = "img";
  setup.profile = [](const FluxDisk* /*disk*/) { return devices::FloppyDriveProfile::kFloppy35; };
  return setup;
}

// ---- hard disks ----

HardDiskSlot::HardDiskSlot(std::string id, std::string name, devices::IdeChannel& cable, int unit)
    : QueuedSlot({std::move(id), std::move(name), {"img", "vhd", "hdf", "hdd", "chd"}, false}), cable_(cable),
      unit_(unit) {}

void HardDiskSlot::Drive::read_sector(std::uint32_t block, std::span<std::uint8_t, kSector> data) {
  if (!image_->read(block, data)) {
    std::ranges::fill(data, std::uint8_t{0});
  }
}

void HardDiskSlot::Drive::write_sector(std::uint32_t block, std::span<const std::uint8_t, kSector> data) {
  (void)image_->write(block, data);
}

std::size_t HardDiskSlot::add(std::vector<std::uint8_t> image, std::string name) {
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  return enqueue(std::move(name), hash, devices::DiskImage::open(std::move(image)));
}

std::optional<emu::MediaBay::Written> HardDiskSlot::written(std::size_t index) const {
  if (index >= queue_.entries().size() || !queue_.entries()[index].value->has_writes()) {
    return std::nullopt;
  }
  const auto& entry = queue_.entries()[index];
  emu::MediaBay::Written out;
  out.image = entry.value->contents();
  out.extension = extension_of(entry.name);
  if (out.extension.empty() || out.extension == "chd") {
    out.extension = "img";
    out.converted = true;
  }
  return out;
}

void HardDiskSlot::changed(bool /*restored*/) {
  auto* entry = queue_.current_entry();
  drive_.set_image(entry != nullptr ? entry->value.get() : nullptr);
  cable_.connect_disk(unit_, entry != nullptr ? &drive_ : nullptr);
}

void HardDiskSlot::sync_state(emu::StateArchive& archive) {
  archive.section("slot_" + slot_.id, 1, [&] {
    sync_queue(archive);
    for (auto& entry : queue_.entries()) {
      entry.value->sync_writes(archive);
    }
  });
}

// ---- the CD-ROM drive ----

DiscSlot::DiscSlot(devices::IdeChannel& cable, int unit)
    : QueuedSlot({"cdrom", "CD-ROM", {"iso", "cue", "chd"}}), cable_(cable), unit_(unit) {
  cable_.connect_cd(unit_, true);
}

std::size_t DiscSlot::add(std::vector<std::uint8_t> image, std::string name) {
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  return enqueue(std::move(name), hash, devices::optical::cd_from_image(image));
}

std::optional<std::vector<std::uint8_t>> DiscSlot::merge_files(std::span<const emu::NamedFile> files) const {
  return devices::optical::cd_bundle_from_files(files);
}

void DiscSlot::changed(bool /*restored*/) {
  const auto* entry = queue_.current_entry();
  cable_.set_disc(unit_, entry != nullptr ? entry->value.get() : nullptr);
}

void DiscSlot::sync_state(emu::StateArchive& archive) {
  archive.section("slot_" + slot_.id, 1, [&] { sync_queue(archive); });
}

} // namespace vitrine::cores::sprinter
