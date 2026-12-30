// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/media/drives.h"

#include "common/hash.h"
#include "host/session.h"
#include "media/look/disk_map.h"
#include "media/medium/medium.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <filesystem>
#include <initializer_list>
#include <span>
#include <string_view>
#include <utility>

namespace vitrine::host {

namespace {

constexpr std::size_t kMostFiles = 1000;                       // listed of a volume
constexpr std::size_t kCopied = std::size_t{64} * 1024 * 1024; // a larger image is read from its file, if it has one
constexpr std::size_t kKept = 16;                              // disks remembered
constexpr auto kLookAgain = std::chrono::seconds(10);          // for what the machine has written, at least
constexpr int kWorth = 200;                                    // and this many times as long as the last look took

bool starts_with_any(std::string_view id, std::initializer_list<std::string_view> starts) {
  return std::ranges::any_of(starts, [id](std::string_view start) { return id.starts_with(start); });
}

bool takes(const emu::MediaSlot& slot, std::string_view extension) {
  return std::ranges::find(slot.extensions, extension) != slot.extensions.end();
}

std::optional<std::size_t> find_slot(const emu::MediaBay& bay, std::string_view id) {
  const auto slots = bay.slots();
  const auto at = std::ranges::find_if(slots, [id](const auto& slot) { return slot.id == id; });
  return at == slots.end() ? std::nullopt : std::optional(static_cast<std::size_t>(at - slots.begin()));
}

std::string size_text(std::uint64_t bytes) {
  constexpr std::uint64_t kMegabyte = 1024 * 1024;
  if (bytes < 1024) {
    return std::to_string(bytes) + " bytes";
  }
  return bytes < 10 * kMegabyte ? std::to_string(bytes / 1024) + "K" : std::to_string(bytes / kMegabyte) + " MB";
}

emu::DiskInfo::Track panel_track(const media::MapTrack& track) {
  emu::DiskInfo::Track out{
      track.cylinder, track.side, !track.encoding.empty() || !track.sectors.empty(), track.unusual, {}};
  for (const auto& sector : track.sectors) {
    emu::DiskInfo::Sector s;
    s.c = static_cast<std::uint8_t>(sector.track);
    s.h = static_cast<std::uint8_t>(sector.head);
    s.r = static_cast<std::uint8_t>(sector.number);
    s.n = static_cast<std::uint8_t>(std::max(sector.size_code, 0));
    s.bytes = sector.bytes;
    s.deleted = sector.deleted;
    s.id_crc_error = !sector.id_ok;
    s.data_crc_error = !sector.data_ok;
    s.no_data = !sector.has_data;
    s.weak = sector.weak;
    out.sectors.push_back(s);
  }
  return out;
}

void add_tracks(emu::DiskInfo::Report& report, const media::Medium& medium) {
  try {
    const auto map = media::disk_map(medium);
    report.cylinders = map.cylinders;
    report.sides = map.sides;
    // "80 tracks, 2 sides, 9 sectors of 512 bytes": the panel says the first two itself
    const auto side = map.about.find(" side");
    const auto comma = side == std::string::npos ? side : map.about.find(", ", side);
    report.layout = comma == std::string::npos ? std::string() : map.about.substr(comma + 2);
    for (const auto& track : map.tracks) {
      report.tracks.push_back(panel_track(track));
    }
  } catch (const std::exception&) {
    report.layout = size_text(medium.size); // a hard disk or a CD: no tracks to show
  }
}

void add_files(emu::DiskInfo::Report& report, const media::Medium& medium) {
  const bool several = medium.volumes.size() > 1;
  std::uint64_t free = 0;
  bool free_known = false;
  for (const auto& volume : medium.volumes) {
    if (volume.files == nullptr) {
      continue;
    }
    if (report.filesystem.empty()) {
      report.filesystem = volume.files->name();
      report.label = volume.files->label();
    }
    if (const auto bytes = volume.files->free_bytes()) {
      free += *bytes;
      free_known = true;
    }
    std::size_t count = 0;
    for (const auto& file : volume.files->list()) {
      if (++count > kMostFiles) {
        break;
      }
      const bool hidden = file.attributes.find("hidden") != std::string::npos;
      const auto volume_name = several && !volume.name.empty() ? volume.name + ": " : std::string();
      report.files.push_back(
          {volume_name + file.name, static_cast<std::int64_t>(file.size), file.folder ? "folder" : file.kind, hidden});
    }
  }
  if (several) {
    report.label = std::to_string(medium.volumes.size()) + " volumes";
  }
  if (free_known) {
    report.free_bytes = static_cast<std::int64_t>(free);
  }
}

emu::DiskInfo::Report read_medium(std::vector<std::uint8_t> image, const std::filesystem::path& path,
                                  const std::string& name) {
  emu::DiskInfo::Report report;
  report.name = name;
  try {
    const auto medium = image.empty() ? media::open_medium_file(path) : media::open_medium(std::move(image), name);
    add_tracks(report, medium);
    add_files(report, medium);
  } catch (const std::exception&) {
    // it can't be read here: its name is all there is to show
  }
  return report;
}

bool is_cartridge_slot(const emu::MediaSlot& slot) { return starts_with_any(slot.id, {"cart", "capsule"}); }

} // namespace

std::optional<Drive::Kind> drive_kind(const emu::MediaSlot& slot) {
  const std::string_view id = slot.id;
  if (starts_with_any(id, {"hard", "hdd", "dh", "scsi", "ide", "win"})) {
    return Drive::Kind::HardDisk;
  }
  if (id == "cd" || id == "cdrom") {
    return Drive::Kind::Cd;
  }
  if (id == "sd" || id == "usb") {
    return Drive::Kind::Card;
  }
  // "flp" and "win": the QL's names for its floppy and hard disks, "ddp": the Adam's tape drives, "mdr" and
  // "mdv": Microdrives, "serial" on a C65: a drive on its serial bus
  if (starts_with_any(id, {"disk", "drive", "df", "dsk", "flp", "ddp", "mdr", "mdv", "quick_disk"}) ||
      (id == "serial" && (takes(slot, "d64") || takes(slot, "d81")))) {
    return Drive::Kind::Floppy;
  }
  return std::nullopt;
}

std::vector<Drive> machine_drives(emu::Core& core) {
  std::vector<Drive> drives;
  const auto* bay = core.service<emu::MediaBay>();
  const auto* info = core.service<emu::DiskInfo>();
  const auto* activity = core.service<emu::DriveActivity>();
  const int active = activity == nullptr ? 0 : static_cast<int>(activity->drives().size());
  std::vector<bool> used(bay == nullptr ? 0 : bay->slots().size());

  // the core's own: each in the slot that it names, else in the next one
  for (int number = 0; info != nullptr && number < info->disk_drives(); ++number) {
    Drive drive;
    drive.info = number;
    if (bay != nullptr) {
      if (const auto id = info->drive_slot_id(number); !id.empty()) {
        drive.slot = find_slot(*bay, id);
      }
      for (std::size_t slot = 0; !drive.slot && slot < used.size(); ++slot) {
        if (!used[slot] && drive_kind(bay->slots()[slot]) == Drive::Kind::Floppy) {
          drive.slot = slot;
        }
      }
    }
    if (drive.slot) {
      used[*drive.slot] = true;
      drive.name = bay->slots()[*drive.slot].label;
    } else {
      drive.name = "Drive " + std::to_string(number + 1);
    }
    drives.push_back(std::move(drive));
  }

  int floppy = 0;
  for (std::size_t slot = 0; slot < used.size(); ++slot) {
    const auto& at = bay->slots()[slot];
    const auto kind = drive_kind(at);
    if (!kind) {
      continue;
    }
    const int place = *kind == Drive::Kind::Floppy ? floppy++ : active;
    if (!used[slot]) {
      drives.push_back({at.label, *kind, slot, std::nullopt, place < active ? std::optional(place) : std::nullopt});
    }
  }
  return drives;
}

DriveReports::Answer DriveReports::report(Session& session, const Drive& drive, bool wait) {
  auto& core = session.core();
  if (drive.info) {
    const auto* info = core.service<emu::DiskInfo>();
    auto own = info == nullptr ? std::nullopt : info->disk_report(*drive.info);
    if (own && own->filesystem.empty() && own->files.empty()) {
      // a catalogue that the core doesn't know: the media library may
      if (auto read = library_report(session, drive, wait).report; read && !read->filesystem.empty()) {
        own->filesystem = std::move(read->filesystem);
        own->label = std::move(read->label);
        own->files = std::move(read->files);
        own->free_bytes = read->free_bytes;
      }
    }
    return {std::move(own), false};
  }
  return library_report(session, drive, wait);
}

DriveReports::Answer DriveReports::library_report(Session& session, const Drive& drive, bool wait) {
  auto& core = session.core();
  const auto* bay = core.service<emu::MediaBay>();
  const auto* medium = drive.slot ? session.current_media(*drive.slot) : nullptr;
  if (bay == nullptr || medium == nullptr || !bay->current(*drive.slot)) {
    return {};
  }
  const auto key = medium->sha1 + " " + medium->name;
  if (const auto* now = written_report(session, drive, key, wait)) {
    return {*now, false};
  }
  auto at = read_.find(key);
  if (at == read_.end()) {
    if (read_.size() >= kKept) {
      read_.erase(read_.begin());
    }
    const std::filesystem::path path(std::u8string(medium->path.begin(), medium->path.end()));
    std::error_code error;
    const bool from_file =
        medium->image.empty() || (medium->image.size() > kCopied && std::filesystem::is_regular_file(path, error));
    at = read_
             .emplace(key, std::async(std::launch::async, read_medium,
                                      from_file ? std::vector<std::uint8_t>{} : medium->image, path, medium->name)
                               .share())
             .first;
  }
  if (!wait && at->second.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
    return {std::nullopt, true};
  }
  return {at->second.get(), false};
}

const DriveReports::Report* DriveReports::written_report(Session& session, const Drive& drive, const std::string& key,
                                                         bool wait) {
  const auto slot = *drive.slot;
  const auto* bay = session.core().service<emu::MediaBay>();
  const auto* medium = session.current_media(slot);
  auto& state = written_[slot];
  if (state.medium != key) {
    state = {};
    state.medium = key;
  }
  const auto take = [&state] {
    if (auto report = state.reading.get(); !report.filesystem.empty() || !report.tracks.empty()) {
      state.report = std::move(report);
    }
    state.reading = {};
  };
  if (state.reading.valid() && state.reading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    take();
  }

  const auto now_live = live(session, drive);
  const bool motor = now_live && now_live->motor;
  const auto started = std::chrono::steady_clock::now();
  const bool due = wait || (state.motor && !motor) || started >= state.next;
  state.motor = motor;
  if (due && !state.reading.valid() && medium->image.size() <= kCopied) {
    auto written = bay->written(slot, *bay->current(slot));
    if (!written) {
      state.report.reset(); // (an earlier state loaded, say)
      state.hash = 0;
    } else if (!written->image.empty()) {
      if (const auto hash = fnv1a64(std::as_bytes(std::span(written->image))); hash != state.hash) {
        state.hash = hash;
        // read by what it is now, shown with its own name
        const auto as = medium->name.substr(0, medium->name.rfind('.')) + "." + written->extension;
        state.reading =
            std::async(std::launch::async, [image = std::move(written->image), as, name = medium->name]() mutable {
              auto report = read_medium(std::move(image), {}, as);
              report.name = name;
              return report;
            }).share();
      }
    }
    const auto ended = std::chrono::steady_clock::now();
    state.next = ended + std::max<std::chrono::steady_clock::duration>(kLookAgain, (ended - started) * kWorth);
  }
  if (wait && state.reading.valid()) {
    take();
  }
  return state.report ? &*state.report : nullptr;
}

std::optional<emu::DiskInfo::Live> DriveReports::live(Session& session, const Drive& drive) {
  auto& core = session.core();
  if (const auto* info = core.service<emu::DiskInfo>(); info != nullptr && drive.info) {
    return info->disk_live(*drive.info);
  }
  if (const auto* activity = core.service<emu::DriveActivity>(); activity != nullptr && drive.activity) {
    const auto drives = activity->drives();
    if (static_cast<std::size_t>(*drive.activity) < drives.size()) {
      const auto& at = drives[static_cast<std::size_t>(*drive.activity)];
      return emu::DiskInfo::Live{at.cylinder, at.motor};
    }
  }
  return std::nullopt;
}

bool has_cartridge_slot(emu::Core& core) {
  const auto* bay = core.service<emu::MediaBay>();
  return core.service<emu::CartridgeInfo>() != nullptr ||
         (bay != nullptr && std::ranges::any_of(bay->slots(), is_cartridge_slot));
}

std::optional<emu::CartridgeInfo::Report> cartridge_report(Session& session) {
  auto& core = session.core();
  if (const auto* info = core.service<emu::CartridgeInfo>()) {
    return info->cartridge_report();
  }
  const auto* bay = core.service<emu::MediaBay>();
  for (std::size_t slot = 0; bay != nullptr && slot < bay->slots().size(); ++slot) {
    const auto* medium = session.current_media(slot);
    if (is_cartridge_slot(bay->slots()[slot]) && medium != nullptr && bay->current(slot)) {
      return emu::CartridgeInfo::Report{
          medium->name, bay->slots()[slot].label, size_text(medium->image.size()), {}, false};
    }
  }
  return std::nullopt;
}

} // namespace vitrine::host
