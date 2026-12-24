// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/disk_station.h"
#include "devices/storage/floppy/controllers/kmd/kmd.h"
#include "devices/storage/floppy/controllers/rx01/rx01.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::cores::dvk {

// The КМД with the two drives of 800K that are in the DVK-3's case. The controller could have two more.
class KmdStation final : public DiskDrives {
public:
  KmdStation(devices::KmdHost& host, std::int64_t clock_hz);

  void catch_up(std::int64_t now) { run(controller_, now); }
  [[nodiscard]] devices::Kmd& controller() { return controller_; }
  [[nodiscard]] const devices::Kmd& controller() const { return controller_; }
  [[nodiscard]] bool busy() const override { return controller_.busy(); }

  void sync_state(emu::StateArchive& archive) { sync_station(archive, controller_); }

private:
  std::array<devices::FloppyDrive, 2> absent_;
  devices::Kmd controller_;
};

// The two 8-inch drives of 256K beside a DVK-2, with their controller.
class DxStation final : public DiskDrives {
public:
  explicit DxStation(std::int64_t clock_hz);

  void catch_up(std::int64_t now) { run(controller_, now); }
  [[nodiscard]] devices::Rx01& controller() { return controller_; }
  [[nodiscard]] const devices::Rx01& controller() const { return controller_; }
  [[nodiscard]] bool busy() const override { return controller_.busy(); }

  void sync_state(emu::StateArchive& archive) { sync_station(archive, controller_); }

private:
  devices::Rx01 controller_;
};

} // namespace vitrine::cores::dvk
