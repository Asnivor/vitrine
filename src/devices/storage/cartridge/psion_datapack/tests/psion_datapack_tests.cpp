// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/cartridge/psion_datapack/psion_datapack.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace {

using vitrine::devices::PsionDatapack;

constexpr std::uint8_t kIdle = PsionDatapack::kProgram | PsionDatapack::kSelect;

// A file of `size` bytes whose data byte n is the low byte of n, with the page in every page's last.
std::vector<std::uint8_t> file_of(std::uint8_t flags, std::size_t size) {
  std::vector<std::uint8_t> file = {'O', 'P', 'K', static_cast<std::uint8_t>(size >> 16),
                                    static_cast<std::uint8_t>(size >> 8), static_cast<std::uint8_t>(size)};
  for (std::size_t at = 0; at < size; ++at) {
    file.push_back(static_cast<std::uint8_t>((at & 0xFF) == 0xFF ? at >> 8 : at & 0xFF));
  }
  file[6] = flags;
  file[7] = static_cast<std::uint8_t>(size / 8192);
  return file;
}

void set_lines(PsionDatapack& pack, int lines) { pack.set_control(static_cast<std::uint8_t>(lines)); }

void reset(PsionDatapack& pack) {
  set_lines(pack, kIdle | PsionDatapack::kReset);
  set_lines(pack, kIdle);
}

void go_to(PsionDatapack& pack, int page, int byte) {
  reset(pack);
  for (int count = 0; count < page; ++count) {
    set_lines(pack, kIdle & ~PsionDatapack::kProgram);
    set_lines(pack, kIdle);
  }
  for (int count = 0; count < byte; ++count) {
    set_lines(pack, kIdle | ((count & 1) == 0 ? PsionDatapack::kClock : 0));
  }
}

std::uint8_t read(PsionDatapack& pack, int byte) {
  const int clock = (byte & 1) != 0 ? PsionDatapack::kClock : 0;
  set_lines(pack, PsionDatapack::kProgram | clock);
  const std::uint8_t value = pack.output();
  set_lines(pack, kIdle | clock);
  return value;
}

void write(PsionDatapack& pack, int byte, std::uint8_t value) {
  const int clock = (byte & 1) != 0 ? PsionDatapack::kClock : 0;
  set_lines(pack, kIdle | PsionDatapack::kOutput | clock);
  pack.set_data(value, true);
  set_lines(pack, PsionDatapack::kProgram | PsionDatapack::kOutput | clock);
  set_lines(pack, kIdle | PsionDatapack::kOutput | clock);
  pack.set_data(0, false);
}

} // namespace

TEST_CASE("Psion Datapak: each edge of the clock is a byte", "[psion_datapack]") {
  auto pack = PsionDatapack::from_file(file_of(0x7A, 16384), "linear.opk");
  go_to(pack, 0, 5);
  CHECK(read(pack, 5) == 5);
  CHECK(pack.output() == 0); // not selected
  go_to(pack, 0, 0x2FF);
  CHECK(read(pack, 0x2FF) == 2);
}

TEST_CASE("Psion Datapak: a paged pack has a page counter, and a large one segments", "[psion_datapack]") {
  auto pack = PsionDatapack::from_file(file_of(0x7E, 32768), "paged.opk");
  go_to(pack, 3, 0xFF);
  CHECK(read(pack, 0xFF) == 3);
  go_to(pack, 127, 0xFF);
  CHECK(read(pack, 0xFF) == 127);

  auto large = PsionDatapack::from_file(file_of(0x7E, 131072), "large.opk");
  set_lines(large, kIdle | PsionDatapack::kReset | PsionDatapack::kOutput);
  large.set_data(2, true);
  set_lines(large, PsionDatapack::kProgram | PsionDatapack::kReset | PsionDatapack::kOutput);
  set_lines(large, kIdle | PsionDatapack::kReset | PsionDatapack::kOutput);
  large.set_data(0, false);
  go_to(large, 1, 0xFF);
  CHECK(read(large, 0xFF) == 0x81);
}

TEST_CASE("Psion Datapak: RAM takes any byte, an EPROM clears bits with 21 volts", "[psion_datapack]") {
  auto ram = PsionDatapack::from_setting("ram32");
  CHECK_FALSE(ram.changed());
  go_to(ram, 0, 3);
  write(ram, 3, 0x5A);
  CHECK(read(ram, 3) == 0x5A);
  write(ram, 3, 0xA5);
  CHECK(read(ram, 3) == 0xA5);
  CHECK(ram.changed());
  set_lines(ram, PsionDatapack::kProgram | PsionDatapack::kReset);
  CHECK(ram.output() == 1); // its kind

  auto eprom = PsionDatapack::from_setting("eprom32");
  go_to(eprom, 0, 3);
  write(eprom, 3, 0x5A);
  CHECK(read(eprom, 3) == 0xFF);
  eprom.set_programming(true);
  write(eprom, 3, 0x5A);
  write(eprom, 3, 0x0F);
  CHECK(read(eprom, 3) == 0x0A);
}

TEST_CASE("Psion Datapak: a file goes there and back", "[psion_datapack]") {
  const auto file = file_of(0x7E, 32768);
  auto pack = PsionDatapack::from_file(file, "there.opk");
  auto expected = file;
  CHECK(pack.to_file() == expected);

  auto blank = PsionDatapack::from_setting("ram32");
  go_to(blank, 0, 1);
  write(blank, 1, 4);
  const auto saved = blank.to_file();
  CHECK(saved.size() == 6 + 4);
  CHECK(PsionDatapack::from_file(saved, "saved.opk").data().size() == 32768);

  CHECK_THROWS_AS(PsionDatapack::from_file(std::vector<std::uint8_t>(100, 0), "zeros.opk"), std::runtime_error);
}
