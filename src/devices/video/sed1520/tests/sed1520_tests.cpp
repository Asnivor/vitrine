// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/sed1520/sed1520.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::Sed1520;

TEST_CASE("SED1520: bytes are columns, and the pointer stops at the end of a page", "[sed1520]") {
  Sed1520 driver;
  driver.reset();
  driver.write_command(0xAF);
  driver.write_command(0xB9); // the second page
  driver.write_command(79);
  driver.write_data(0x81);
  driver.write_data(0xFF);
  CHECK(driver.lit(79, 8));
  CHECK_FALSE(driver.lit(79, 9));
  CHECK(driver.lit(79, 15));
  CHECK_FALSE(driver.lit(0, 16));
  driver.write_command(0xC8); // from the ninth line on
  CHECK(driver.lit(79, 0));
  driver.write_command(0xAE);
  CHECK_FALSE(driver.lit(79, 0));
}

TEST_CASE("SED1520: reading is one byte behind, and stands still while modifying", "[sed1520]") {
  Sed1520 driver;
  driver.reset();
  driver.write_command(0xB8);
  driver.write_command(0);
  driver.write_data(0x11);
  driver.write_data(0x22);
  driver.write_command(0);
  (void)driver.read_data();
  CHECK(driver.read_data() == 0x11);
  CHECK(driver.read_data() == 0x22);
  driver.write_command(0);
  driver.write_command(0xE0);
  (void)driver.read_data();
  CHECK(driver.read_data() == 0x11);
  driver.write_data(0x33);
  driver.write_command(0xEE);
  (void)driver.read_data();
  CHECK(driver.read_data() == 0x33);
}
