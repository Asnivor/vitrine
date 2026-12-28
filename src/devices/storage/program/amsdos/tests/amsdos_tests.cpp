// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/amsdos/amsdos.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <vector>

namespace vitrine::devices {

TEST_CASE("AMSDOS header fields and names", "[amsdos]") {
  std::array<std::uint8_t, 128> file{};
  file[0] = 0xAA;
  file[1] = 'H';
  file[2] = 'I';
  file[3] = '.';
  file[4] = 'B';
  file[5] = 'A';
  file[6] = 'S';
  file[18] = 0xA5; // protected plus BASIC flags
  file[21] = 0x00;
  file[22] = 0x40; // load address 0x4000
  file[24] = 0x34;
  file[25] = 0x12;
  file[26] = 0x78;
  file[27] = 0x56; // execution address 0x5678
  file[64] = 0x34;
  file[65] = 0x12;
  file[66] = 0x00; // length 0x1234
  int sum = [&] {
    int value = 0;
    for (int i = 0; i <= 66; ++i) {
      value += file[i];
    }
    return value;
  }();
  file[67] = static_cast<std::uint8_t>(sum);
  file[68] = static_cast<std::uint8_t>(sum >> 8);

  REQUIRE(amsdos_has_header(file));
  const auto header = read_amsdos_header(file);
  CHECK(header.type == 0xA5);
  CHECK(header.load == 0x4000);
  CHECK(header.length == 0x1234);
  CHECK(header.start == 0x5678);
  CHECK(amsdos_name(file) == "HI.BAS");
  const auto [name, extension] = amsdos_name_parts(file);
  CHECK(name == "HI      ");
  CHECK(extension == "BAS");

  file.fill(0);
  CHECK_FALSE(amsdos_has_header(file));
  CHECK_FALSE(amsdos_has_header(std::span<const std::uint8_t>(file).first(127)));

  file[1] = 'T';
  file[2] = 'E';
  file[3] = 'S';
  file[4] = 'T';
  file[5] = '.';
  file[6] = 'T';
  file[7] = 'X';
  file[8] = 'T';
  sum = 0;
  for (int i = 0; i <= 66; ++i) {
    sum += file[i];
  }
  file[67] = static_cast<std::uint8_t>(sum);
  file[68] = static_cast<std::uint8_t>(sum >> 8);
  REQUIRE(amsdos_has_header(file));
  CHECK(amsdos_name(file) == "TEST.TXT");
}

TEST_CASE("AMSDOS rejects damaged headers", "[amsdos]") {
  std::vector<std::uint8_t> file(128, 0);
  file[1] = 'A';
  file[2] = ' ';
  file[18] = 2;
  int sum = 0;
  for (int i = 0; i <= 66; ++i) {
    sum += file[i];
  }
  file[67] = static_cast<std::uint8_t>(sum);
  file[68] = static_cast<std::uint8_t>(sum >> 8);
  CHECK(amsdos_has_header(file));

  ++file[67];
  CHECK_FALSE(amsdos_has_header(file));
  file.clear();
  CHECK_FALSE(amsdos_has_header(file));
}

} // namespace vitrine::devices
