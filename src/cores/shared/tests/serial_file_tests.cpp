// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/serial_file.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using vitrine::cores::SerialFile;

namespace {

constexpr std::int64_t kByte = 10;
constexpr std::int64_t kSettle = 100;

std::vector<std::uint8_t> bytes(std::string_view text) { return {text.begin(), text.end()}; }

// What arrives in the time from `from` to `to`, at a machine that reads each byte at once.
std::string receive(SerialFile& line, std::int64_t from, std::int64_t to) {
  std::string heard;
  for (auto time = from; time < to; ++time) {
    if (const auto byte = line.next(time, kByte, kSettle, true, true)) {
      heard += static_cast<char>(*byte);
    }
  }
  return heard;
}

} // namespace

TEST_CASE("A computer on the serial port sends its text with the machine's line ends", "[serial-file]") {
  SerialFile both;
  SerialFile one(SerialFile::LineEnd::Return);
  for (auto* line : {&both, &one}) {
    CHECK_FALSE(line->connected());
    line->add(bytes("A\r\nB\n\nC"), "a.txt");
    CHECK(line->connected());
  }
  CHECK(receive(both, 0, 1000) == "A\r\nB\r\n\r\nC\r\n\x1A");
  CHECK(receive(one, 0, 1000) == "A\rB\r\rC\r\x1A");
}

TEST_CASE("It waits for the receiver, at the line's speed, and for XON", "[serial-file]") {
  SerialFile line;
  line.add(bytes("ABCD"), "a.txt");
  CHECK_FALSE(line.next(0, kByte, kSettle, false, true));   // the receiver is off
  CHECK(receive(line, 50, 50 + kSettle).empty());           // it has just gone on
  CHECK_FALSE(line.next(150, kByte, kSettle, true, false)); // the last byte is still there
  CHECK(receive(line, 150, 161) == "AB");
  line.heard(0x13);
  CHECK(receive(line, 170, 400).empty());
  line.heard(0x11);
  CHECK(receive(line, 400, 401) == "C");
}

TEST_CASE("A file is sent again from its start when it goes in again, and a state knows how far it was",
          "[serial-file]") {
  SerialFile line;
  line.add(bytes("ABCD"), "a.txt");
  CHECK(receive(line, 0, 111) == "AB");
  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  line.sync_state(writer);
  CHECK(receive(line, 120, 121) == "C");
  auto reader = vitrine::emu::StateArchive::reader(state);
  line.sync_state(reader);
  CHECK(receive(line, 120, 131) == "CD");
  line.select(std::nullopt);
  CHECK(receive(line, 200, 400).empty());
  line.select(0);
  CHECK(receive(line, 400, 501) == "A");
}
