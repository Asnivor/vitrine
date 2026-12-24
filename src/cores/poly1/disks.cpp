// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/poly1/disks.h"

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flex_dsk/flex_dsk.h"

#include <span>
#include <string_view>

namespace vitrine::cores::poly1 {

FluxStationSetup disk_setup(std::int64_t clock_hz, bool eight_inch) {
  FluxStationSetup setup;
  setup.clock_hz = clock_hz;
  setup.extensions = {"dsk"};
  setup.written_as = "flex";
  setup.load = [eight_inch](std::span<const std::uint8_t> image, std::string_view /*name*/) {
    const auto geometry = devices::flex_geometry(image);
    if (geometry && geometry->eight_inch() != eight_inch) {
      throw devices::DiskFormatError(eight_inch ? "this is a 5.25-inch disk: only the development Poly takes them"
                                                : "this is an 8-inch disk: the development Poly has 5.25-inch drives");
    }
    return devices::flux_from_flex(image);
  };
  setup.profile = [eight_inch](const devices::FluxDisk* /*disk*/) {
    return eight_inch ? devices::FloppyDriveProfile::kFloppy2Hd : devices::FloppyDriveProfile::kFloppy525Pc360;
  };
  return setup;
}

void start_disks(FluxStation& disks, bool eight_inch) {
  devices::Wd1772& controller = disks.controller();
  controller.set_1771(true); // (its data lines are inverted, and the board inverts them back)
  controller.set_high_density(eight_inch);
  controller.reset();
  controller.select(0, 0, false);
  for (int index = 0; index < FluxStation::kDrives; ++index) {
    disks.drive(index).motor_on = true;
  }
}

} // namespace vitrine::cores::poly1
