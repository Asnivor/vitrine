// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/controllers/disk2/disk2.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::Disk2;
using vitrine::devices::apple_disk::Image;

TEST_CASE("Disk II reads and writes bit cells and senses its write-protect tab", "[apple2][disk2]") {
  std::vector<std::uint8_t> raw(6656 * 35, 0x96);
  auto image = Image::load(raw, "nib");
  Disk2 controller;
  controller.mount(0, &image);
  controller.access(9, 0);
  for (unsigned cell = 0; cell < 8; ++cell)
    controller.tick(56, 4);
  CHECK(controller.access(12, 0) == 0x96);

  controller.access(13, 0);
  CHECK(controller.access(14, 0) == 0);
  image.set_write_protected(true);
  CHECK(controller.access(14, 0) == 0x80);
  controller.access(15, 0, true, 0xff);
  controller.access(12, 0);
  for (unsigned cell = 0; cell < 8; ++cell)
    controller.tick(56, 4);
  CHECK_FALSE(image.export_image());
  image.set_write_protected(false);
  controller.access(13, 0, true, 0xff);
  controller.access(12, 0);
  for (unsigned cell = 0; cell < 8; ++cell)
    controller.tick(56, 4);
  const auto updated = image.export_image();
  REQUIRE(updated);
  CHECK((*updated)[2] == 0xff);
}

TEST_CASE("Disk II steps at quarter tracks and delays motor shutdown", "[apple2][disk2]") {
  Disk2 controller;
  controller.access(9, 0);
  controller.access(1, 0);
  controller.access(3, 0);
  CHECK(controller.drive(0).quarter_track == 1);
  controller.access(0, 0);
  CHECK(controller.drive(0).quarter_track == 2);
  controller.access(5, 0);
  controller.access(2, 0);
  CHECK(controller.drive(0).quarter_track == 4);

  controller.access(11, 0);
  CHECK(controller.drive(1).quarter_track == 0);
  CHECK_FALSE(controller.motor(0));
  CHECK(controller.motor(1));
  controller.access(8, 0);
  for (unsigned i = 0; i < 999; ++i)
    controller.tick(14318);
  CHECK(controller.motor(1));
  controller.tick(15000);
  CHECK_FALSE(controller.motor(1));
}

TEST_CASE("IWM reports its mode and motor bits", "[apple2][disk2]") {
  Disk2 controller(true);
  controller.access(13, 0);
  controller.access(15, 0, true, 0x17);
  CHECK((controller.access(14, 0) & 0x3f) == 0x17);
  controller.access(9, 0);
  CHECK((controller.access(14, 0) & 0x3f) == 0x37);
}
