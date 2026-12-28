// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"
#include "emu/services.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <future>
#include <map>
#include <optional>
#include <string>
#include <vector>

// The drives of a machine and what is in them, for the disk panel: floppy drives, hard disks, CD drives and memory
// cards. A core that reads its disks for the panel itself (emu::DiskInfo) is asked; the media library reads the rest,
// so that every machine with a drive has the panel.

namespace vitrine::host {

class Session;

struct Drive {
  enum class Kind : std::uint8_t { Floppy, HardDisk, Cd, Card };
  std::string name; // its slot's: "DF0:"
  Kind kind = Kind::Floppy;
  std::optional<std::size_t> slot; // of the core's MediaBay
  std::optional<int> info;         // its number for emu::DiskInfo, where the core reads its disks
  std::optional<int> activity;     // its place in emu::DriveActivity's list, where the core says what it does
};

[[nodiscard]] std::optional<Drive::Kind> drive_kind(const emu::MediaSlot& slot); // nullopt: a tape, a cartridge...
[[nodiscard]] std::vector<Drive> machine_drives(emu::Core& core);

// What the drives' disks hold. Reading a dump takes a moment, so it happens on a thread of its own, once for each disk.
class DriveReports {
public:
  struct Answer {
    std::optional<emu::DiskInfo::Report> report; // nullopt: no disk, or not read yet
    bool reading = false;
  };
  // `wait`: until it has been read, for a caller with nothing else to do.
  [[nodiscard]] Answer report(Session& session, const Drive& drive, bool wait = false);
  // The head and the motor; nullopt: the core doesn't say.
  [[nodiscard]] static std::optional<emu::DiskInfo::Live> live(Session& session, const Drive& drive);

private:
  // As the media library reads the slot's image.
  Answer library_report(Session& session, const Drive& drive, bool wait);

  using Report = emu::DiskInfo::Report;
  // A disk that the machine has written to, as it now is. Taking its image from the core has a cost, so that is done
  // when the drive's motor stops, and else now and then.
  struct Written {
    std::string medium; // its key in read_
    std::uint64_t hash = 0;
    std::optional<Report> report;
    std::shared_future<Report> reading;
    bool motor = false;
    std::chrono::steady_clock::time_point next;
  };
  const Report* written_report(Session& session, const Drive& drive, const std::string& key, bool wait);

  std::map<std::size_t, Written> written_;                 // by slot
  std::map<std::string, std::shared_future<Report>> read_; // by the medium's name and SHA-1
};

// The cartridge in a machine whose core doesn't tell of its own (emu::CartridgeInfo): its name, its kind and its size.
// nullopt: none is in.
[[nodiscard]] bool has_cartridge_slot(emu::Core& core);
[[nodiscard]] std::optional<emu::CartridgeInfo::Report> cartridge_report(Session& session);

} // namespace vitrine::host
