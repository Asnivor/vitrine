// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/edit/edit.h"

#include "devices/storage/floppy/formats/atarist/st.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"
#include "devices/storage/memory_card/mega_cd/mega_cd_backup.h"
#include "devices/storage/memory_card/psx/psx_card.h"
#include "devices/storage/memory_card/saturn/saturn_backup.h"
#include "devices/storage/memory_card/vmu/vmu_flash.h"
#include "media/edit/recorded_sectors.h"

#include <algorithm>
#include <array>
#include <format>
#include <optional>
#include <stdexcept>
#include <utility>

namespace vitrine::media {
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr int kDeepest = 32;
constexpr std::size_t kLargestRecord = 512; // of the systems that know a file's length in records

void put_le32(std::span<std::uint8_t> bytes, std::size_t at, std::uint32_t value) {
  bytes[at] = static_cast<std::uint8_t>(value);
  bytes[at + 1] = static_cast<std::uint8_t>(value >> 8);
  bytes[at + 2] = static_cast<std::uint8_t>(value >> 16);
  bytes[at + 3] = static_cast<std::uint8_t>(value >> 24);
}

bool is_one_of(std::string_view id, std::initializer_list<std::string_view> ids) {
  return std::ranges::find(ids, id) != ids.end();
}

// Puts changed sectors into a DSK or EDSK where they were.
void patch_dsk(Bytes& image, const EditSource& disk, const FluxLayout& layout) {
  const bool extended = std::equal(image.begin(), image.begin() + 8, "EXTENDED");
  const int tracks = image[0x30], sides = image[0x31];
  const auto size = static_cast<std::size_t>(layout.sector_size);
  std::vector<bool> done(disk.changed().size());
  std::size_t at = 0x100;
  for (int t = 0; t < tracks * sides; ++t) {
    const std::size_t length =
        extended ? std::size_t{image.at(0x34 + static_cast<std::size_t>(t))} * 256 : le16(image, 0x32);
    if (length < 0x100 || at + length > image.size()) {
      at += length;
      continue;
    }
    const auto track = std::span(image).subspan(at, length);
    at += length;
    std::size_t data = 0x100;
    for (std::size_t s = 0; s < track[0x15] && 0x18 + s * 8 + 8 <= 0x100; ++s) {
      const auto info = track.subspan(0x18 + s * 8, 8);
      const std::size_t own = std::size_t{128} << (info[3] & 7);
      const std::size_t stored = extended ? le16(info, 6) : std::size_t{128} << (track[0x14] & 7);
      const int n = info[2] - layout.first_sector;
      const auto place = data;
      data += stored;
      if (n < 0 || n >= layout.sectors || own != size || t / sides >= layout.cylinders || t % sides >= layout.sides) {
        continue;
      }
      const auto from = static_cast<std::size_t>((t / sides * layout.sides + t % sides) * layout.sectors + n) * size;
      bool any = false;
      for (std::size_t u = from / EditSource::kUnit; u < (from + size) / EditSource::kUnit; ++u) {
        any = any || (disk.changed()[u] && !done[u]);
      }
      if (!any) {
        continue;
      }
      if (stored != size || (info[4] | info[5]) != 0 || place + size > track.size()) {
        throw std::runtime_error("a sector that has to change is protected or damaged");
      }
      const auto got = disk.bytes(from, size);
      std::copy_n(got.begin(), size,
                  track.begin() + static_cast<std::ptrdiff_t>(place));
      std::fill_n(done.begin() + static_cast<std::ptrdiff_t>(from / EditSource::kUnit), size / EditSource::kUnit, true);
    }
  }
  if (disk.changed() != done) {
    for (std::size_t u = 0; u < done.size(); ++u) {
      if (disk.changed()[u] && !done[u]) {
        throw std::runtime_error("the image leaves out a sector that has to change");
      }
    }
  }
}

void patch_hfe(Bytes& image, const EditSource& disk, const FluxLayout& layout) {
  devices::FluxDisk flux = devices::flux_from_hfe(image);
  if (layout.sector_size <= 0 || layout.sectors <= 0 || layout.sides <= 0 ||
      layout.sector_size % static_cast<int>(EditSource::kUnit) != 0) {
    throw std::runtime_error("this HFE's sectors cannot be laid out for a change");
  }
  const auto size = static_cast<std::size_t>(layout.sector_size);
  const auto units = size / EditSource::kUnit;
  devices::WeakBitRng rng(1);
  for (std::size_t n = 0; n < disk.size() / size; ++n) {
    const auto changed = disk.changed().begin() + static_cast<std::ptrdiff_t>(n * units);
    if (std::find(changed, changed + static_cast<std::ptrdiff_t>(units), true) ==
        changed + static_cast<std::ptrdiff_t>(units)) {
      continue;
    }
    const auto cylinder = static_cast<int>(n / (layout.sectors * layout.sides));
    const auto side = static_cast<int>((n / layout.sectors) % layout.sides);
    const auto track = flux.track(cylinder, side);
    if (track == nullptr) {
      throw std::runtime_error("a sector that has to change is protected or damaged");
    }
    auto sectors = devices::mfm_format::to_track_sectors(*track, rng);
    const auto number = static_cast<std::uint8_t>(n % layout.sectors + layout.first_sector);
    const auto it = std::find_if(sectors.begin(), sectors.end(),
                                 [&](const devices::TrackSector& sector) { return sector.r == number; });
    if (it == sectors.end() || it->size_bytes() != layout.sector_size) {
      throw std::runtime_error("a sector that has to change is protected or damaged");
    }
    it->data = disk.bytes(n * size, size);
    it->data_crc_error = false;
    it->deleted = false;
    it->weak_copies.clear();
    flux.set_track(cylinder, side, devices::mfm_format::build_standard_track(sectors));
  }
  for (int c = 0; c < flux.cylinders(); ++c) {
    for (int s = 0; s < flux.sides(); ++s) {
      const auto track = flux.track(c, s);
      if (track != nullptr && track->has_timing()) {
        throw std::runtime_error("this HFE keeps measured timing that it cannot hold after a change");
      }
    }
  }
  try {
    image = devices::hfe_from_flux(flux);
  } catch (const devices::DiskFormatError&) {
    throw std::runtime_error("this HFE is too large for the HFE writer");
  }
}

} // namespace

bool EditSource::read(std::uint64_t offset, std::span<std::uint8_t> out) const {
  std::ranges::fill(out, std::uint8_t{0});
  if (offset > size()) {
    return false;
  }
  const auto count = std::min<std::uint64_t>(out.size(), size() - offset);
  if (source_ != nullptr) {
    const bool good = source_->read(offset, out.first(static_cast<std::size_t>(count)));
    units(offset, out.first(static_cast<std::size_t>(count)));
    return good && count == out.size();
  }
  std::copy_n(data_.begin() + static_cast<std::ptrdiff_t>(offset), count, out.begin());
  return count == out.size();
}

std::vector<std::uint8_t> EditSource::bytes(std::uint64_t offset, std::size_t count) const {
  std::vector<std::uint8_t> out(count);
  (void)read(offset, out);
  return out;
}

void EditSource::units(std::uint64_t offset, std::span<std::uint8_t> out) const {
  while (!out.empty()) {
    const auto unit = static_cast<std::size_t>(offset / kUnit);
    if (const auto it = overlay_.find(unit); it != overlay_.end()) {
      const auto within = static_cast<std::size_t>(offset % kUnit);
      const auto count = std::min(out.size(), kUnit - within);
      std::copy_n(it->second.bytes.begin() + static_cast<std::ptrdiff_t>(within), count, out.begin());
    }
    const auto count = std::min(out.size(), kUnit - static_cast<std::size_t>(offset % kUnit));
    offset += count;
    out = out.subspan(count);
  }
}

EditSource::Units* EditSource::keep(Units* journal) { return std::exchange(journal_, journal); }

void EditSource::restore(const Units& units) {
  for (const auto& [n, unit] : units) {
    const auto at = n * kUnit;
    const auto count = std::min(kUnit, static_cast<std::size_t>(size() - at));
    if (source_ != nullptr) {
      if (unit.changed) {
        overlay_[n] = unit;
      } else {
        overlay_.erase(n);
      }
    } else {
      std::copy_n(unit.bytes.begin(), count, data_.begin() + static_cast<std::ptrdiff_t>(at));
    }
    changed_[n] = unit.changed;
  }
}

EditSource::Units EditSource::now(const Units& like) const {
  Units out;
  for (const auto& [n, unused] : like) {
    auto& unit = out[n];
    const auto at = n * kUnit;
    const auto count = std::min(kUnit, static_cast<std::size_t>(size() - at));
    if (source_ != nullptr) {
      const auto got = bytes(at, count);
      std::copy_n(got.begin(), count, unit.bytes.begin());
    } else {
      std::copy_n(data_.begin() + static_cast<std::ptrdiff_t>(at), count, unit.bytes.begin());
    }
    unit.changed = changed_[n];
  }
  return out;
}

void EditSource::write(const Source& view, std::uint64_t offset, std::span<const std::uint8_t> bytes) {
  while (!bytes.empty()) {
    const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(bytes.size(), kUnit - offset % kUnit));
    const auto at = view.where(offset);
    if (offset + count > view.size() || at + count > size()) {
      throw std::runtime_error("it would go past the end of the disk");
    }
    const auto unit = static_cast<std::size_t>(at / kUnit);
    if (journal_ != nullptr && !journal_->contains(unit)) {
      journal_->merge(now(Units{{unit, Unit{}}}));
    }
    if (source_ != nullptr) {
      const auto unit_at = unit * kUnit;
      if (!overlay_.contains(unit)) { // what is there has to be read before the overlay covers it
        const auto held = this->bytes(unit_at, std::min(kUnit, static_cast<std::size_t>(size() - unit_at)));
        std::ranges::copy(held, overlay_[unit].bytes.begin());
      }
      auto& unit_bytes = overlay_[unit];
      std::copy_n(bytes.begin(), count, unit_bytes.bytes.begin() + static_cast<std::ptrdiff_t>(at - unit_at));
      unit_bytes.changed = true;
    } else {
      std::ranges::copy(bytes.first(count), data_.begin() + static_cast<std::ptrdiff_t>(at));
    }
    changed_[unit] = true;
    offset += count;
    bytes = bytes.subspan(count);
  }
}

ImageEdit::ImageEdit(const Medium& medium) {
  const auto* f = medium.format();
  if (f == nullptr || f->kind == Kind::Tape || medium.sectors == nullptr || medium.volumes.empty()) {
    throw std::runtime_error("Vitrine can't change this kind of image yet");
  }
  // those whose sectors can be put back where they were
  if (is_one_of(f->id,
                {"hxcmfm", "scp", "mfi", "ipf", "ctraw", "udi", "td0",   "anadisk", "copyqm", "nfd", "scl",
                 "g64",    "g71", "p64", "stx", "iso",   "chd", "chdhd", "mmi",     "rshdf",  "cue", "nib",
                 "atx",    "dcm", "woz", "apd", "jfd",   "sad", "sdf",   "sbt",     "c64nib", "nbz", "apple2a2r"})) {
    throw std::runtime_error("this format keeps a disk's recording, not its files: convert it to a plain one first");
  }
  if ((is_one_of(f->id, {"dsk", "edsk"}) || can_patch_recorded(f->id)) && !medium.layout) {
    throw std::runtime_error("this disk's tracks aren't all alike: convert it to a plain image first");
  }
  original_ =
      Medium{medium.name, medium.size,   medium.matches,      medium.layout,         medium.data, medium.sectors,
             {},          medium.inside, medium.sector_bytes, medium.cylinder_bytes, {},          {},
             {}};
  if (f->id == "psxcard" && medium.data != nullptr &&
      devices::psx_card_file(*medium.data, medium.data->size()) == devices::PsxCardFile::Portable) {
    throw std::runtime_error("this card is signed for the console it is from: convert it to a plain one first");
  }
  Bytes all;
  if (medium.data != nullptr) {
    all.resize(static_cast<std::size_t>(medium.sectors->size()));
    if (!medium.sectors->read(0, all) && !can_patch_recorded(f->id)) { // whose bad sectors are never written to
      throw std::runtime_error("parts of it can't be read, so it can't be changed safely");
    }
  } else if (medium.sectors->size() > (std::uint64_t{2} << 30)) {
    throw std::runtime_error("it is larger than 2 GB, so it can't be changed here");
  }
  if ((f->id == "ssd" || f->id == "dsd") && all.size() >= 512) { // may stop after the last file: the rest is empty
    const auto side = std::size_t{(all[262] & 3u) << 8 | all[263]} * 256;
    all.resize(std::max(all.size(), f->id == "dsd" ? 2 * side : side));
  }
  disk_ = medium.data != nullptr ? std::make_shared<EditSource>(std::move(all))
                                 : std::make_shared<EditSource>(medium.sectors);
  medium_ = reopen(original_, disk_);
}

const FilingSystem& ImageEdit::files(std::size_t volume) const {
  if (volume >= medium_.volumes.size() || medium_.volumes[volume].files == nullptr) {
    throw std::runtime_error("Vitrine doesn't know how the files on it are kept");
  }
  return *medium_.volumes[volume].files;
}

bool ImageEdit::can_change(std::size_t volume) const {
  return volume < medium_.volumes.size() && medium_.volumes[volume].files != nullptr &&
         medium_.volumes[volume].files->can_change();
}

void ImageEdit::look(const FilingSystem& files, const FileEntry* folder, const std::string& path, int depth,
                     Files& out) {
  for (const auto& e : files.list(folder)) {
    if (e.folder) {
      out.emplace(path + e.name + "/", Known{});
      if (depth < kDeepest) {
        look(files, &e, path + e.name + "/", depth + 1, out);
      }
    } else if (e.directory) {
      out.emplace(path + e.name, Known{});
    } else {
      out.emplace(path + e.name, Known{std::make_shared<const Bytes>(files.read(e).bytes)});
    }
  }
}

// One change, all of it or nothing. Within a step it is part of that; by itself it is a step of its own.
template <typename F>
void ImageEdit::change(std::string name, F&& apply) {
  EditSource::Units before;
  auto* const outer = disk_->keep(&before);
  auto expected = expected_;
  try {
    apply();
    medium_ = reopen(original_, disk_);
  } catch (...) {
    disk_->keep(outer);
    disk_->restore(before);
    expected_ = std::move(expected);
    medium_ = reopen(original_, disk_);
    throw;
  }
  disk_->keep(outer);
  if (outer != nullptr) {
    outer->merge(before); // what the step had before is the older
    return;
  }
  if (before.empty()) {
    return; // nothing came of it, so there is nothing to undo
  }
  auto after = disk_->now(before);
  steps_.resize(at_);
  states_.resize(at_ + 1);
  steps_.push_back({std::move(name), std::move(before), std::move(after), std::move(expected), expected_});
  states_.push_back(++last_);
  done_ = last_;
  ++at_;
}

void ImageEdit::step(std::string name, const std::function<void()>& work) { change(std::move(name), work); }

void ImageEdit::trial(const std::function<void()>& work) {
  EditSource::Units before;
  auto* const outer = disk_->keep(&before);
  auto expected = expected_;
  const auto back = [&] {
    disk_->keep(outer);
    disk_->restore(before);
    expected_ = std::move(expected);
    medium_ = reopen(original_, disk_);
  };
  try {
    work();
  } catch (...) {
    back();
    throw;
  }
  back();
}

std::string ImageEdit::undo_name() const { return at_ > 0 ? steps_[at_ - 1].name : std::string{}; }

std::string ImageEdit::redo_name() const { return at_ < steps_.size() ? steps_[at_].name : std::string{}; }

void ImageEdit::undo() {
  if (at_ == 0) {
    return;
  }
  --at_;
  disk_->restore(steps_[at_].before);
  expected_ = steps_[at_].files_before;
  done_ = states_[at_];
  medium_ = reopen(original_, disk_);
}

void ImageEdit::redo() {
  if (at_ == steps_.size()) {
    return;
  }
  disk_->restore(steps_[at_].after);
  expected_ = steps_[at_].files_after;
  ++at_;
  done_ = states_[at_];
  medium_ = reopen(original_, disk_);
}

namespace {

// A file or a folder, and the folder it is in, by the path the disk itself has for it.
struct Found {
  std::string path;
  std::optional<FileEntry> folder;
  FileEntry entry;
};

std::optional<Found> find(const FilingSystem& files, std::string_view path) {
  std::string at;
  std::optional<FileEntry> folder;
  for (int depth = 0; depth < kDeepest; ++depth) {
    std::optional<FileEntry> next;
    for (const bool exact : {true, false}) { // a disk may tell capitals apart
      for (const auto& e : files.list(folder ? &*folder : nullptr)) {
        const auto same = [&](std::string_view a) { return exact ? a == e.name : upper(a) == upper(e.name); };
        if (same(path)) { // the whole of it first: a name may hold a slash of its own
          return Found{at + e.name, folder, e};
        }
        if (!next && e.folder && path.size() > e.name.size() && path[e.name.size()] == '/' &&
            same(path.substr(0, e.name.size()))) {
          next = e;
        }
      }
    }
    if (!next) {
      return std::nullopt;
    }
    path.remove_prefix(next->name.size() + 1);
    at += next->name + "/";
    folder = std::move(next);
  }
  return std::nullopt;
}

// The folder, and its path as the start of a file's.
std::pair<std::optional<FileEntry>, std::string> folder_at(const FilingSystem& files, std::string_view path) {
  if (path.empty()) {
    return {};
  }
  auto f = find(files, path);
  if (!f || !f->entry.folder) {
    throw std::runtime_error("there is no folder \"" + std::string(path) + "\" on it");
  }
  return {std::move(f->entry), f->path + "/"};
}

Found file_at(const FilingSystem& files, std::string_view path) {
  auto f = find(files, path);
  if (!f) {
    throw std::runtime_error("\"" + std::string(path) + "\" isn't on it");
  }
  return std::move(*f);
}

} // namespace

std::string ImageEdit::add(std::size_t volume, std::string_view folder, const NewFile& given) {
  std::string name;
  change("Add " + given.name, [&] {
    const auto file = files(volume).as_stored(given);
    const auto& fs = files(volume);
    if (!expected_.contains(volume)) {
      look(fs, nullptr, "", 0, expected_[volume]);
    }
    const auto [in, path] = folder_at(fs, folder);
    name = fs.add(*disk_, in ? &*in : nullptr, file);
    expected_[volume].emplace(path + name, Known{std::make_shared<const Bytes>(file.bytes), true});
  });
  return name;
}

std::string ImageEdit::make_folder(std::size_t volume, std::string_view folder, std::string_view wanted) {
  std::string name;
  change("New folder " + std::string(wanted), [&] {
    const auto& fs = files(volume);
    if (!expected_.contains(volume)) {
      look(fs, nullptr, "", 0, expected_[volume]);
    }
    const auto [in, path] = folder_at(fs, folder);
    name = fs.make_folder(*disk_, in ? &*in : nullptr, wanted);
    expected_[volume].emplace(path + name + "/", Known{});
  });
  return name;
}

void ImageEdit::remove(std::size_t volume, std::string_view path) {
  change("Delete " + std::string(path), [&] {
    const auto& fs = files(volume);
    auto& expected = expected_[volume];
    if (expected.empty()) {
      look(fs, nullptr, "", 0, expected);
    }
    const auto [own, in, e] = file_at(fs, path);
    if (e.folder && !fs.list(&e).empty()) {
      throw std::runtime_error("the folder \"" + e.name + "\" isn't empty");
    }
    fs.remove(*disk_, in ? &*in : nullptr, e);
    if (const auto it = expected.find(own + (e.folder ? "/" : "")); it != expected.end()) {
      expected.erase(it);
    }
  });
}

std::string ImageEdit::rename(std::size_t volume, std::string_view path, std::string_view wanted) {
  std::string name;
  change("Rename " + std::string(path), [&] {
    const auto& fs = files(volume);
    auto& expected = expected_[volume];
    if (expected.empty()) {
      look(fs, nullptr, "", 0, expected);
    }
    const auto [from, in, e] = file_at(fs, path);
    name = fs.rename(*disk_, in ? &*in : nullptr, e, wanted);
    const auto to = from.substr(0, from.size() - e.name.size()) + name;
    Files moved;
    for (auto it = expected.begin(); it != expected.end();) {
      const bool own = it->first == from || (e.folder && it->first.starts_with(from + "/"));
      if (own && (e.folder || moved.empty())) {
        moved.emplace(to + it->first.substr(from.size()), std::move(it->second));
        it = expected.erase(it);
      } else {
        ++it;
      }
    }
    expected.merge(moved);
  });
  return name;
}

void ImageEdit::replace(std::size_t volume, std::string_view path, std::vector<std::uint8_t> bytes) {
  change("Change " + std::string(path), [&] {
    const auto found = file_at(files(volume), path);
    if (found.entry.folder) {
      throw std::runtime_error("\"" + found.entry.name + "\" is a folder");
    }
    const auto folder = found.path.substr(0, found.path.size() - found.entry.name.size());
    const std::string_view in =
        folder.empty() ? std::string_view{} : std::string_view(folder).substr(0, folder.size() - 1);
    remove(volume, found.path);
    const auto name = add(volume, in, {found.entry.name, std::move(bytes), found.entry.kind, found.entry.date});
    if (name != found.entry.name) {
      (void)rename(volume, folder + name, found.entry.name);
    }
    // what a file is, without the numbers that go with its length
    const auto sort = [](const std::string& kind) { return kind.substr(0, kind.find_first_of(" ,&$0123456789")); };
    if (sort(file_at(files(volume), found.path).entry.kind) != sort(found.entry.kind)) {
      throw std::runtime_error("a file of the type \"" + found.entry.kind + "\" can't be written again as it was");
    }
  });
}

std::optional<DiskSystem> ImageEdit::formats_as(std::size_t volume) const {
  const auto* f = original_.format();
  if (f == nullptr || f->kind != Kind::HardDisk || volume >= medium_.volumes.size()) {
    return std::nullopt; // a floppy is made blank again more easily than it is formatted
  }
  const auto& v = medium_.volumes[volume];
  const auto name = v.files != nullptr ? v.files->name() : std::string{};
  if (v.type.starts_with("DOS\\") || name.starts_with("AmigaDOS")) {
    const auto start = v.source->bytes(0, 4);
    const int kind = v.type.starts_with("DOS\\") ? v.type.back() - '0' : start[3];
    if (kind < 0 || kind > 3) {
      return std::nullopt; // with a directory cache, or long names
    }
    return kind % 2 == 0 ? DiskSystem::AmigaOfs : DiskSystem::AmigaFfs;
  }
  for (const auto& [text, system] : {std::pair{"FAT12", DiskSystem::Fat12}, std::pair{"FAT16", DiskSystem::Fat16},
                                     std::pair{"FAT32", DiskSystem::Fat32}}) {
    if (v.type == text || (v.type.empty() && name == text)) {
      return system;
    }
  }
  return std::nullopt;
}

void ImageEdit::format_volume(std::size_t volume, const std::string& name, std::uint32_t serial) {
  const auto system = formats_as(volume);
  if (!system) {
    throw std::runtime_error("Vitrine can't format this volume");
  }
  change("Format", [&] {
    const auto& v = medium_.volumes[volume];
    FormatOptions options{name, serial, static_cast<std::uint32_t>(v.offset / 512)};
    const auto start = v.source->bytes(0, 512);
    if (const auto sectors = le16(start, 24), heads = le16(start, 26);
        sectors != 0 && sectors < 64 && heads != 0 && heads < 256) { // the disk's shape, as it was said before
      options.sectors = sectors;
      options.heads = heads;
    } else if (original_.sectors->size() > (std::uint64_t{504} << 20)) {
      options.heads = 255;
    }
    auto fresh = media::format_volume(*system, v.source->size(), options);
    if (v.type.starts_with("DOS\\")) {
      fresh.pieces.front().second[3] = static_cast<std::uint8_t>(v.type.back() - '0'); // with its letters or without
    }
    for (const auto& [at, bytes] : fresh.pieces) {
      disk_->write(*v.source, at, bytes);
    }
    expected_[volume] = {};
  });
}

void ImageEdit::add_partition(const NewPartition& partition) {
  const auto* f = original_.format();
  if (f == nullptr || f->id != "mbr") {
    throw std::runtime_error("only a PC hard disk with an MBR partition table can have a partition added");
  }
  if (partition.system == DiskSystem::AmigaOfs || partition.system == DiskSystem::AmigaFfs) {
    throw std::runtime_error("a PC's partitions are FAT");
  }
  change("Add partition", [&] {
    auto table = disk_->bytes(0, 512);
    if (table.size() < 512) {
      throw std::runtime_error("the MBR partition table can't be read");
    }

    const std::uint64_t disk_sectors = disk_->size() / 512;
    std::vector<std::pair<std::uint64_t, std::uint64_t>> used;
    for (std::size_t entry = 0x1BE; entry < 0x1FE; entry += 16) {
      const auto type = table[entry + 4];
      const auto first = le32(table, entry + 8);
      const auto count = le32(table, entry + 12);
      if (type != 0 && first != 0 && count != 0) {
        used.emplace_back(std::min<std::uint64_t>(first, disk_sectors),
                          std::min<std::uint64_t>(first + count, disk_sectors));
      }
    }
    std::uint64_t chain = 0;
    for (std::size_t entry = 0x1BE; entry < 0x1FE; entry += 16) {
      const auto type = table[entry + 4];
      if (type == 5 || type == 0x0F || type == 0x85) {
        chain = le32(table, entry + 8);
        break;
      }
    }
    std::uint64_t ebr = chain;
    for (int i = 0; ebr != 0 && i < 64; ++i) {
      auto here = disk_->bytes(ebr * 512, 512);
      if (here.size() < 512 || here[510] != 0x55 || here[511] != 0xAA) {
        break;
      }
      used.emplace_back(ebr, std::min(ebr + 1, disk_sectors)); // the EBR sector is in use
      const auto type = here[0x1C2];
      const auto relative = le32(here, 0x1C8);
      const auto count = le32(here, 0x1CC);
      if (type != 0 && relative != 0 && count != 0) {
        const std::uint64_t first = ebr + relative;
        used.emplace_back(std::min(first, disk_sectors), std::min(first + count, disk_sectors));
      }
      const auto next_type = here[0x1D2];
      ebr = next_type == 5 || next_type == 0x0F || next_type == 0x85 ? chain + le32(here, 0x1D8) : 0;
    }
    std::ranges::sort(used);

    std::size_t free_entry = 0;
    for (std::size_t entry = 0x1BE; entry < 0x1FE; entry += 16) {
      if (table[entry + 4] == 0) {
        free_entry = entry;
        break;
      }
    }
    if (free_entry == 0) {
      throw std::runtime_error("the MBR has no free partition entry");
    }

    constexpr std::uint64_t kPerTrack = 63;
    std::uint64_t best_start = 0, best_count = 0;
    std::uint64_t candidate = kPerTrack;
    const std::uint64_t wanted = partition.megabytes == 0 ? 0 : std::uint64_t{partition.megabytes} * 2048;
    for (std::size_t i = 0; i <= used.size(); ++i) {
      const std::uint64_t end = i < used.size() ? used[i].first : disk_sectors;
      const std::uint64_t gap = end > candidate ? end - candidate : 0;
      if (wanted == 0) {
        if (gap > best_count) {
          best_start = candidate;
          best_count = gap;
        }
      } else if (gap >= wanted) {
        best_start = candidate;
        best_count = wanted;
        break;
      }
      if (i < used.size()) {
        candidate = std::max(candidate, used[i].second);
        candidate = (candidate + kPerTrack - 1) / kPerTrack * kPerTrack;
      }
    }
    if (best_count == 0) {
      throw std::runtime_error(partition.megabytes == 0 ? "there is no free space on the disk"
                                                        : "there is no gap large enough for that partition");
    }

    const std::uint64_t heads = disk_sectors <= 1024 * 16 * kPerTrack ? 16 : 255;
    const std::uint64_t per_cylinder = heads * kPerTrack;
    const auto place = [&](std::size_t at, std::uint64_t sector) {
      std::uint64_t cylinder = sector / per_cylinder;
      std::uint64_t head = sector / kPerTrack % heads;
      std::uint64_t number = sector % kPerTrack + 1;
      if (cylinder > 1023) {
        cylinder = 1023;
        head = 254;
        number = 63;
      }
      table[at] = static_cast<std::uint8_t>(head);
      table[at + 1] = static_cast<std::uint8_t>(number | (cylinder >> 8) << 6);
      table[at + 2] = static_cast<std::uint8_t>(cylinder);
    };
    table[free_entry] = 0;
    place(free_entry + 1, best_start);
    const bool far = best_start + best_count > 1024 * per_cylinder;
    const bool fat12 =
        partition.system == DiskSystem::Fat12 || (partition.system == DiskSystem::Fat && best_count <= 4068 * 8);
    const bool fat32 =
        partition.system == DiskSystem::Fat32 || (partition.system == DiskSystem::Fat && best_count > 2047 * 2048);
    table[free_entry + 4] = fat12   ? 0x01
                            : fat32 ? (far ? 0x0C : 0x0B)
                                    : (best_count < 65536 ? 0x04 : (far ? 0x0E : 0x06));
    place(free_entry + 5, best_start + best_count - 1);
    put_le32(table, free_entry + 8, static_cast<std::uint32_t>(best_start));
    put_le32(table, free_entry + 12, static_cast<std::uint32_t>(best_count));
    disk_->write(*disk_, 0, table);

    FormatOptions options{partition.name, 1, static_cast<std::uint32_t>(best_start), 63,
                          static_cast<std::uint32_t>(heads)};
    auto fresh = media::format_volume(partition.system, best_count * 512, options);
    for (const auto& [at, bytes] : fresh.pieces) {
      disk_->write(*disk_, best_start * 512 + at, bytes);
    }
    expected_.clear();
  });
}

void ImageEdit::remove_partition(std::size_t volume) {
  const auto* f = original_.format();
  if (f == nullptr || f->id != "mbr") {
    throw std::runtime_error("only a PC hard disk with an MBR partition table can have a partition taken off");
  }
  if (volume >= medium_.volumes.size()) {
    throw std::runtime_error("it has no such partition");
  }
  change("Remove partition", [&] {
    auto table = disk_->bytes(0, 512);
    if (table.size() < 512) {
      throw std::runtime_error("the MBR partition table can't be read");
    }
    const std::uint64_t offset = medium_.volumes[volume].offset / 512;
    for (std::size_t entry = 0x1BE; entry < 0x1FE; entry += 16) {
      const auto type = table[entry + 4];
      if (type != 0 && type != 5 && type != 0x0F && type != 0x85 && le32(table, entry + 8) == offset) {
        std::fill_n(table.begin() + static_cast<std::ptrdiff_t>(entry), 16, std::uint8_t{0});
        disk_->write(*disk_, 0, table);
        expected_.clear();
        return;
      }
    }
    std::uint64_t chain = 0;
    for (std::size_t entry = 0x1BE; entry < 0x1FE; entry += 16) {
      const auto type = table[entry + 4];
      if (type == 5 || type == 0x0F || type == 0x85) {
        chain = le32(table, entry + 8);
        break;
      }
    }
    std::uint64_t ebr = chain;
    for (int i = 0; ebr != 0 && i < 64; ++i) {
      auto here = disk_->bytes(ebr * 512, 512);
      if (here.size() < 512 || here[510] != 0x55 || here[511] != 0xAA) {
        break;
      }
      const auto type = here[0x1C2];
      if (type != 0 && ebr + le32(here, 0x1C8) == offset) {
        std::fill_n(here.begin() + 0x1BE, 16, std::uint8_t{0});
        disk_->write(*disk_, ebr * 512, here);
        expected_.clear();
        return;
      }
      const auto next_type = here[0x1D2];
      ebr = next_type == 5 || next_type == 0x0F || next_type == 0x85 ? chain + le32(here, 0x1D8) : 0;
    }
    throw std::runtime_error("it has no such partition");
  });
}

void ImageEdit::write(std::uint64_t offset, std::span<const std::uint8_t> bytes) {
  change(std::format("Change bytes at &{:X}", offset), [&] {
    disk_->write(*disk_, offset, bytes);
    expected_.clear(); // the files are whatever these make them
  });
}

void ImageEdit::work_on(std::size_t volume, const std::function<void(const FilingSystem&, EditSource&)>& work) {
  change("Repair", [&] {
    work(files(volume), *disk_);
    expected_.erase(volume);
  });
}

std::vector<std::uint8_t> ImageEdit::put_back() const {
  const std::string id(original_.format()->id);
  Bytes out;
  if (original_.data != nullptr) {
    out = *original_.data;
  } else {
    out.resize(static_cast<std::size_t>(original_.sectors->size()));
    for (std::uint64_t at = 0; at < original_.sectors->size();) {
      constexpr std::size_t kPage = 65536;
      const auto count = std::min<std::size_t>(kPage, static_cast<std::size_t>(original_.sectors->size() - at));
      const auto got = original_.sectors->bytes(at, count);
      std::copy(got.begin(), got.end(), out.begin() + static_cast<std::ptrdiff_t>(at));
      at += count;
    }
  }
  if (id == "dsk" || id == "edsk") {
    patch_dsk(out, *disk_, *original_.layout);
    return out;
  }
  if (id == "hfe") {
    if (original_.layout == std::nullopt) {
      throw std::runtime_error("this HFE's sectors cannot be laid out for a change");
    }
    patch_hfe(out, *disk_, *original_.layout);
    return out;
  }
  if (can_patch_recorded(id)) {
    patch_recorded(out, id, *disk_, *original_.layout);
    return out;
  }
  if (id == "trd") { // an image may stop after its last used track
    out.resize(std::max(out.size(), static_cast<std::size_t>(disk_->size())));
    for (std::uint64_t at = 0; at < disk_->size();) {
      const auto count = std::min<std::uint64_t>(65536, disk_->size() - at);
      const auto got = disk_->bytes(at, static_cast<std::size_t>(count));
      std::copy(got.begin(), got.end(), out.begin() + static_cast<std::ptrdiff_t>(at));
      at += count;
    }
    return out;
  }
  if (id == "psxcard") { // one that left out its free blocks has them all from now on
    if (disk_->data().empty()) {
      throw std::runtime_error("this image has to be converted to a plain copy before it can be changed");
    }
    return devices::psx_card_file_of(devices::psx_card_file(out, out.size()), disk_->data(), out);
  }
  if (id == "vmuflash") {
    if (disk_->data().empty()) {
      throw std::runtime_error("this image has to be converted to a plain copy before it can be changed");
    }
    return devices::vmu_flash_as(devices::vmu_file(out, out.size()), disk_->data());
  }
  if (id == "satbackup") {
    if (disk_->data().empty()) {
      throw std::runtime_error("this image has to be converted to a plain copy before it can be changed");
    }
    std::size_t at = 0;
    for (const auto& part : devices::saturn_backups(out)) {
      devices::put_saturn_backup(out, part, std::span(disk_->data()).subspan(at, part.size));
      at += part.size;
    }
    return out;
  }
  if (id == "msa") {
    if (disk_->data().empty()) {
      throw std::runtime_error("this image has to be converted to a plain copy before it can be changed");
    }
    auto st = devices::load_st(disk_->data());
    st.extension = "msa";
    return devices::write_st(st);
  }
  const auto& changed = disk_->changed();
  // an Atari 8-bit's image: a header, and three short sectors at the start
  // or one of the PC-98's or X68000's, with the sectors as they are after a header
  const std::size_t header = id == "atr" ? 16 : id == "pc98fdi" ? std::size_t{out[8]} | std::size_t{out[9]} << 8 : id == "dim" ? 256 : 0;
  const bool short_start = (id == "atr" || id == "xfd") && disk_->size() != out.size() - header;
  for (std::size_t u = 0; u < changed.size(); ++u) {
    if (!changed[u]) {
      continue;
    }
    const auto from = u * EditSource::kUnit;
    const auto count = std::min(EditSource::kUnit, static_cast<std::size_t>(disk_->size() - from));
    auto to = static_cast<std::size_t>(original_.sectors->where(from)) + header;
    if (short_start) {
      if (from < 768 && from % 256 >= 128) {
        continue; // the half those sectors don't have
      }
      to = header + (from < 768 ? from / 2 : from - 384);
    }
    if (to + count > out.size() && (id == "ssd" || id == "dsd")) {
      out.resize(to + count);
    }
    if (to + count > out.size()) {
      throw std::runtime_error("the image is shorter than the disk");
    }
    const auto got = disk_->bytes(from, count);
    std::copy_n(got.begin(), count,
                out.begin() + static_cast<std::ptrdiff_t>(to));
  }
  if (id == "dc42") { // its checksum: each word added, then the sum turned right by a bit
    std::uint32_t sum = 0;
    const auto size = be32(out, 64);
    for (std::size_t i = 84; i + 1 < 84 + size && i + 1 < out.size(); i += 2) {
      sum += static_cast<std::uint32_t>(out[i] << 8 | out[i + 1]);
      sum = sum >> 1 | sum << 31;
    }
    for (std::size_t i = 0; i < 4; ++i) {
      out[72 + i] = static_cast<std::uint8_t>(sum >> (24 - 8 * i));
    }
  }
  return out;
}

std::vector<std::uint8_t> ImageEdit::image() const {
  if (at_ == 0) {
    if (original_.data != nullptr) {
      return *original_.data;
    }
    return disk_->bytes(0, static_cast<std::size_t>(disk_->size()));
  }
  auto out = put_back();
  const auto again = open_medium(out, original_.name);
  if (again.sectors != nullptr) { // every sector, whoever's it is
    const auto size = std::min<std::uint64_t>(again.sectors->size(), disk_->size());
    constexpr std::size_t kPage = 65536;
    for (std::uint64_t at = 0; at < size;) {
      const auto count = std::min<std::uint64_t>(kPage, size - at);
      const auto held = again.sectors->bytes(at, static_cast<std::size_t>(count));
      const auto got = disk_->bytes(at, static_cast<std::size_t>(count));
      if (!std::equal(held.begin(), held.end(), got.begin())) {
        throw std::runtime_error("the changed image didn't read back as it should, so it is not to be used");
      }
      at += count;
    }
  }
  for (const auto& [volume, expected] : expected_) {
    Files found;
    std::size_t entry = 0; // changes with the name and the place
    if (volume < again.volumes.size() && again.volumes[volume].files != nullptr) {
      look(*again.volumes[volume].files, nullptr, "", 0, found);
      entry = again.volumes[volume].files->entry_bytes();
    }
    const auto same = [entry](const Files::value_type& a, const Files::value_type& b) {
      // some machines know a file's length only to its last record or sector
      if (a.second.bytes == nullptr || b.second.bytes == nullptr) { // folders, or the directory as a file
        return a.first == b.first && a.second.bytes == b.second.bytes;
      }
      const auto contents = [entry](const Bytes& bytes) {
        return std::span(bytes).subspan(std::min(entry, bytes.size()));
      };
      const auto x = contents(*a.second.bytes), y = contents(*b.second.bytes);
      return a.first == b.first && (std::ranges::equal(x, y) ||
                                    (b.second.added && x.size() > y.size() && x.size() <= y.size() + kLargestRecord &&
                                     std::equal(y.begin(), y.end(), x.begin())));
    };
    if (!std::ranges::equal(found, expected, same)) {
      const auto wrong = std::ranges::mismatch(found, expected, same).in2;
      throw std::runtime_error(
          std::format("the changed image didn't read back as it should ({}), so it is not to be used",
                      wrong != expected.end() ? "\"" + wrong->first + "\"" : std::string("files too many")));
    }
  }
  return out;
}

} // namespace vitrine::media
