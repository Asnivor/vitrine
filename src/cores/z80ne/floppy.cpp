// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/z80ne/floppy.h"

#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/formats/imd/imd.h"
#include "devices/storage/floppy/formats/trs80/trs80_formats.h"

#include <algorithm>
#include <string>

namespace vitrine::cores {

namespace {

emu::MediaSlot disk_slot(int number) {
  return {"disk" + std::to_string(number + 1), "Disk drive " + std::to_string(number),
          devices::with_flux_extensions({"imd", "dmk", "dsk"}), true};
}

devices::FluxDisk load_disk(std::span<const std::uint8_t> image, std::string_view name) {
  // NE-DOS and 5.5K floppy BASIC are TRS-80 compatible, single density; the FD1771 reads its directory's own
  // data mark (&FA). z80ne.com's NE-DOS ImageDisk files record those directory marks as deleted (&F8), the only
  // other mark ImageDisk can hold: they go back to &FA here. DMK, JV1 and JV3 come through the TRS-80 reader.
  if (devices::is_imd(image)) {
    devices::FluxDisk disk;
    for (auto& track : devices::parse_imd(image)) {
      if (track.sectors.empty()) {
        continue;
      }
      if (track.fm) {
        for (auto& sector : track.sectors) {
          if (sector.deleted) {
            sector.deleted = false;
            sector.fm_mark = 0xFA;
          }
        }
      }
      disk.set_track(track.cylinder, track.side,
                     devices::build_fitting_track(track.sectors, track.fm, track.high_density));
    }
    return disk;
  }
  return devices::load_trs80_disk(image, name, true);
}

// One line runs all the drives' motors. The controller's head load output starts it, and a one-shot (half of IC17)
// keeps it up for 4 seconds after the last operation: Nuova Elettronica's article on the LX390, in its number 75.
constexpr std::int64_t kMotorSeconds = 4;

} // namespace

Lx390::Lx390(SlotBay& bay, std::int64_t clock_hz)
    : drives_{devices::FloppyDrive(drive_profile()), devices::FloppyDrive(drive_profile()),
              devices::FloppyDrive(drive_profile()), devices::FloppyDrive(drive_profile())},
      slots_{FluxSlot(disk_slot(0), setup_, drives_[0]), FluxSlot(disk_slot(1), setup_, drives_[1]),
             FluxSlot(disk_slot(2), setup_, drives_[2]), FluxSlot(disk_slot(3), setup_, drives_[3])} {
  setup_.clock_hz = clock_hz;
  setup_.extensions = {"imd", "dmk", "dsk"};
  setup_.load = load_disk;
  setup_.written_as = "imd";
  setup_.profile = [](const devices::FluxDisk*) { return drive_profile(); };
  for (FluxSlot& slot : slots_) {
    bay.attach(slot);
  }
  controller_.drives = {nullptr, nullptr};
  controller_.set_1771(true);
  controller_.set_external_motor(true);
  controller_.configure_timing(clock_hz);
  controller_.reset();
}

void Lx390::point_controller() {
  if (selected_ >= 0) {
    devices::FloppyDrive* drive = &drives_[static_cast<std::size_t>(selected_)];
    controller_.drives = {drive, drive};
  } else {
    controller_.drives = {nullptr, nullptr};
  }
}

bool Lx390::motor_on() const {
  for (const auto& drive : drives_) {
    if (drive.motor_on) {
      return true;
    }
  }
  return false;
}

void Lx390::catch_up(std::int64_t now) {
  if (motor_on() && !controller_.busy() && now >= motor_until_) {
    advance_controller(motor_until_);
    set_motors(false);
  }
  const bool busy = controller_.busy();
  advance_controller(now);
  if (busy && motor_on()) {
    motor_until_ = caught_up_ + setup_.clock_hz * kMotorSeconds;
  }
}

void Lx390::set_motors(bool on) {
  for (auto& drive : drives_) {
    drive.motor_on = on;
  }
}

void Lx390::command(std::uint8_t value) {
  const bool moves_head = (value & 0x80) == 0;
  const bool stops = (value & 0xF0) == 0xD0;
  constexpr std::uint8_t kLoad = 0x08;
  constexpr std::uint8_t kVerify = 0x04;
  if (moves_head ? (value & (kLoad | kVerify)) != 0 : !stops) { // these load the head
    set_motors(true);
    motor_until_ = caught_up_ + setup_.clock_hz * kMotorSeconds;
  }
  controller_.write(0, value);
}

void Lx390::advance_controller(std::int64_t now) {
  constexpr std::int64_t kLongestClock = 100'000;
  std::int64_t left = std::max<std::int64_t>(now - caught_up_, 0);
  caught_up_ = std::max(caught_up_, now);
  while (left > 0) {
    const std::int64_t step = std::min(left, kLongestClock);
    controller_.clock(static_cast<int>(step));
    left -= step;
  }
}

void Lx390::reset(std::int64_t now) {
  catch_up(now);
  controller_.reset();
  selected_ = -1;
  side_ = 0;
  set_motors(false);
  point_controller();
  controller_.select(-1, 0, false);
}

void Lx390::select_drives(std::uint8_t value) {
  int selected = -1;
  for (int drive = 0; drive < kDrives; ++drive) {
    if ((value & (1u << drive)) != 0) {
      selected = drive;
    }
  }
  selected_ = selected;
  side_ = (value & 0x20) != 0 ? 1 : 0;
  point_controller();
  if (selected >= 0) {
    controller_.select(0, side_, false);
  } else {
    controller_.select(-1, side_, false);
  }
}

std::uint8_t Lx390::read(std::int64_t now, int offset) {
  catch_up(now);
  switch (offset & 7) {
  case 0:
    return controller_.read(0);
  case 1:
    return controller_.read(1);
  case 2:
    return controller_.read(2);
  case 3:
    return controller_.read(3);
  case 6:
    return 0xFF;
  case 7:
    return controller_.read(3);
  default:
    return 0xFF;
  }
}

void Lx390::write(std::int64_t now, int offset, std::uint8_t value) {
  catch_up(now);
  switch (offset & 7) {
  case 0:
    command(value);
    break;
  case 1:
    controller_.write(1, value);
    break;
  case 2:
    controller_.write(2, value);
    break;
  case 3:
    controller_.write(3, value);
    break;
  case 6:
    select_drives(value);
    break;
  case 7:
    controller_.write(3, value);
    break;
  default:
    break;
  }
}

std::vector<emu::DriveActivity::Drive> Lx390::drives() const {
  std::vector<Drive> out;
  for (const auto& drive : drives_) {
    Drive activity;
    activity.kind = "5.25inch";
    activity.motor = drive.motor_on && drive.disk != nullptr;
    activity.disk = drive.disk != nullptr;
    activity.steps = drive.steps_taken;
    activity.step_ms = std::max(1, drive.track_to_track_ms());
    out.push_back(activity);
  }
  return out;
}

emu::DiskInfo::Live Lx390::disk_live(int drive) const {
  const auto& unit = drives_[slot_id(drive)];
  return {unit.current_cylinder(), unit.motor_on};
}

std::optional<emu::DiskInfo::Report> Lx390::disk_report(int drive) const {
  const std::size_t index = slot_id(drive);
  const devices::FluxDisk* disk = drives_[index].disk.get();
  if (disk == nullptr) {
    return std::nullopt;
  }
  CachedReport& cached = reports_[index];
  if (disk != cached.disk || disk->changes() != cached.changes) {
    cached.disk = disk;
    cached.changes = disk->changes();
    cached.report = devices::disk_info_report(devices::analyse_disk(*disk), slots_[index].current_name());
  }
  return cached.report;
}

void Lx390::sync_state(emu::StateArchive& archive) {
  archive.section("lx390", 2, [&] {
    archive.sync("caught_up", caught_up_);
    if (archive.section_version() >= 2) {
      archive.sync("motor_until", motor_until_);
    } else {
      motor_until_ = caught_up_ + setup_.clock_hz * kMotorSeconds;
    }
    archive.sync("selected", selected_);
    archive.sync("side", side_);
    for (FluxSlot& slot : slots_) {
      slot.sync_state(archive);
    }
    controller_.sync_state(archive);
    for (auto& drive : drives_) {
      drive.sync_state(archive);
    }
    if (archive.is_reading()) {
      point_controller();
      if (selected_ >= 0) {
        controller_.select(0, side_, false);
      }
    }
  });
}

} // namespace vitrine::cores
