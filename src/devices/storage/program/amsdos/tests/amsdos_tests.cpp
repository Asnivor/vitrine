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

TEST_CASE("AMSDOS damaged lengths leave header recognition false", "[amsdos][damage]") {
  std::vector<std::uint8_t> file(128, 0);
  file[1] = 'T';
  file[2] = 'E';
  file[3] = 'S';
  file[4] = 'T';
  int sum = 0;
  for (int i = 0; i <= 66; ++i) {
    sum += file[i];
  }
  file[67] = static_cast<std::uint8_t>(sum);
  file[68] = static_cast<std::uint8_t>(sum >> 8);
  REQUIRE(amsdos_has_header(file));

  for (std::size_t length = 0; length <= 127; ++length) {
    INFO("header length " << length);
    CHECK_FALSE(amsdos_has_header(std::span<const std::uint8_t>(file).first(length)));
  }
}

TEST_CASE("AMSDOS header fields accept zero and 16-bit and 24-bit maxima", "[amsdos][damage]") {
  std::array<std::uint8_t, 128> file{};
  file[1] = 'M';
  file[18] = 0xFF;
  file[21] = 0xFF;
  file[22] = 0xFF;
  file[26] = 0xFF;
  file[27] = 0xFF;
  file[64] = 0xFF;
  file[65] = 0xFF;
  file[66] = 0xFF;
  int sum = 0;
  for (int i = 0; i <= 66; ++i) {
    sum += file[i];
  }
  file[67] = static_cast<std::uint8_t>(sum);
  file[68] = static_cast<std::uint8_t>(sum >> 8);
  REQUIRE(amsdos_has_header(file));

  const auto maximum = read_amsdos_header(file);
  CHECK(maximum.type == 0xFF);
  CHECK(maximum.load == 0xFFFF);
  CHECK(maximum.length == 0xFFFFFF);
  CHECK(maximum.start == 0xFFFF);

  file.fill(0);
  file[1] = 'Z';
  sum = 0;
  for (int i = 0; i <= 66; ++i) {
    sum += file[i];
  }
  file[67] = static_cast<std::uint8_t>(sum);
  file[68] = static_cast<std::uint8_t>(sum >> 8);
  REQUIRE(amsdos_has_header(file));
  const auto zero = read_amsdos_header(file);
  CHECK(zero.type == 0);
  CHECK(zero.load == 0);
  CHECK(zero.length == 0);
  CHECK(zero.start == 0);
}

TEST_CASE("AMSDOS all FF, all zero and empty input are not headers", "[amsdos][damage]") {
  CHECK_FALSE(amsdos_has_header({}));
  CHECK_FALSE(amsdos_has_header(std::vector<std::uint8_t>(128, 0)));
  CHECK_FALSE(amsdos_has_header(std::vector<std::uint8_t>(128, 0xFF)));
  CHECK_FALSE(amsdos_has_header(std::vector<std::uint8_t>(127, 0xFF)));
}

TEST_CASE("AMSDOS checksum cut in the middle leaves header recognition false", "[amsdos][damage]") {
  std::array<std::uint8_t, 128> file{};
  file[1] = 'C';
  file[2] = 'U';
  file[3] = 'T';
  for (int at = 0; at <= 66; ++at) {
    file[67] = static_cast<std::uint8_t>(at);
  }
  int sum = 0;
  for (int i = 0; i <= 66; ++i) {
    sum += file[i];
  }
  file[67] = static_cast<std::uint8_t>(sum);
  file[68] = static_cast<std::uint8_t>(sum >> 8);
  REQUIRE(amsdos_has_header(file));

  for (std::size_t length = 67; length <= 127; ++length) {
    INFO("cut at " << length);
    CHECK_FALSE(amsdos_has_header(std::span<const std::uint8_t>(file).first(length)));
  }
  ++file[67];
  CHECK_FALSE(amsdos_has_header(file));
}

TEST_CASE("AMSDOS hostile names never make a header look real", "[amsdos][damage]") {
  std::array<std::uint8_t, 128> file{};
  for (std::size_t at = 1; at <= 8; ++at) {
    file[at] = at == 1 ? 0 : 0x7F;
  }
  int sum = 0;
  for (int i = 0; i <= 66; ++i) {
    sum += file[i];
  }
  file[67] = static_cast<std::uint8_t>(sum);
  file[68] = static_cast<std::uint8_t>(sum >> 8);
  CHECK_FALSE(amsdos_has_header(file));
}

} // namespace vitrine::devices
