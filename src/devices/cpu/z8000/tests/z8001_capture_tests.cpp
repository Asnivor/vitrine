// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Programs of a few instructions against what a real Z8001 made of them (tests/data/z8000/z8001_captures.txt).

#include "devices/cpu/z8000/z8001.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

using vitrine::devices::Z8000Acknowledge;
using vitrine::devices::Z8000Space;
using vitrine::devices::Z8001;

namespace {

using Values = std::map<unsigned, std::uint16_t>;

std::vector<std::string> split(const std::string& text, char separator) {
  std::vector<std::string> parts;
  std::istringstream stream(text);
  std::string part;
  while (std::getline(stream, part, separator)) {
    parts.push_back(part);
  }
  return parts;
}

std::uint16_t number(const std::string& text) { return static_cast<std::uint16_t>(std::stoul(text, nullptr, 16)); }

Values pairs(const std::string& text) {
  Values values;
  if (text != "-") {
    for (const auto& pair : split(text, ',')) {
      const auto parts = split(pair, ':');
      values[number(parts.at(0))] = number(parts.at(1));
    }
  }
  return values;
}

// The board of the captures: 4K in each of two segments, and six word ports at 0100 in the ordinary and in the special
// space, some of which answer with a script of values.
struct CaptureBoard {
  static constexpr std::size_t kPorts = 12;

  CaptureBoard() : cpu(*this) {}

  [[nodiscard]] static std::size_t index(std::uint32_t address) {
    return ((address >> 4) & 0x1000) | (address & 0x0FFF);
  }
  [[nodiscard]] std::uint16_t word(std::size_t at) const {
    return static_cast<std::uint16_t>(memory[at] << 8 | memory[at + 1]);
  }
  void put(std::size_t at, std::uint16_t value) {
    memory[at] = static_cast<std::uint8_t>(value >> 8);
    memory[at + 1] = static_cast<std::uint8_t>(value);
  }
  [[nodiscard]] static std::size_t port_index(std::uint16_t port, bool special) {
    if (port < 0x0100 || port > 0x010B) {
      return kPorts;
    }
    return ((port >> 1) & 7U) + (special ? 6U : 0U);
  }

  std::uint16_t read_word(Z8000Space, std::uint32_t address) const { return word(index(address)); }
  std::uint8_t read_byte(Z8000Space, std::uint32_t address) const { return memory[index(address)]; }
  void write_word(Z8000Space, std::uint32_t address, std::uint16_t value) { put(index(address), value); }
  void write_byte(Z8000Space, std::uint32_t address, std::uint8_t value) { memory[index(address)] = value; }
  std::uint16_t input_word(std::uint16_t port, bool special) {
    const auto at = port_index(port, special);
    if (at == kPorts) {
      return 0xFFFF;
    }
    auto& script = scripts[at];
    if (script.empty()) {
      return ports[at];
    }
    const auto value = script.front();
    if (script.size() > 1) {
      script.erase(script.begin());
    }
    return value;
  }
  std::uint8_t input_byte(std::uint16_t port, bool special) {
    const auto value = input_word(port, special);
    return static_cast<std::uint8_t>((port & 1) == 0 ? value >> 8 : value);
  }
  void output_word(std::uint16_t port, bool special, std::uint16_t value) {
    if (const auto at = port_index(port, special); at != kPorts) {
      ports[at] = value;
    }
  }
  void output_byte(std::uint16_t port, bool special, std::uint8_t value) {
    if (const auto at = port_index(port, special); at != kPorts) {
      ports[at] = static_cast<std::uint16_t>((port & 1) == 0 ? (ports[at] & 0x00FF) | value << 8
                                                             : (ports[at] & 0xFF00) | value);
    }
  }
  std::uint16_t acknowledge(Z8000Acknowledge) { return 0; }
  void instruction(std::uint32_t) {}

  std::array<std::uint8_t, 0x2000> memory{};
  std::array<std::uint16_t, kPorts> ports{};
  std::array<std::vector<std::uint16_t>, kPorts> scripts;
  Z8001<CaptureBoard> cpu;
};

// Runs one line of the file; what differs, or nothing.
std::string check(const std::vector<std::string>& fields) {
  constexpr std::size_t kCode = 0x0200;
  constexpr std::size_t kStop = 0x00C0;
  constexpr std::uint16_t kHalt = 0x7A00;
  constexpr int kLongest = 200'000;
  constexpr std::uint16_t kInitialPort = 0;

  CaptureBoard board;
  const auto fcw = number(fields[1]);
  board.put(2, fcw);
  board.put(4, 0x8000);
  board.put(6, static_cast<std::uint16_t>(kCode));
  board.cpu.power_on();
  board.put(2, 0);
  board.put(4, 0);
  board.put(6, 0);

  board.put(kStop, kHalt);
  std::size_t at = kCode;
  for (const auto& word : split(fields[2], ',')) {
    board.put(at, number(word));
    at += 2;
  }
  board.put(at, kHalt);
  std::array<std::uint16_t, 16> expected{};
  for (const auto& [index, value] : pairs(fields[3])) {
    expected[index] = value;
  }
  for (unsigned index = 0; index < expected.size(); ++index) {
    board.cpu.set_word_register(index, expected[index]);
  }
  for (const auto& [address, value] : pairs(fields[4])) {
    board.put(address & 0x1FFE, value); // some captures name an odd address: the bus writes the word below it
  }
  board.ports.fill(kInitialPort);
  for (const auto& [index, value] : pairs(fields[5])) {
    board.ports.at(index) = value;
  }
  if (fields[6] != "-") {
    for (const auto& script : split(fields[6], ',')) {
      const auto parts = split(script, ':');
      for (const auto& value : split(parts.at(1), '.')) {
        board.scripts.at(number(parts.at(0))).push_back(number(value));
      }
    }
  }

  int steps = 0;
  while (!board.cpu.halted() && steps < kLongest) {
    board.cpu.step();
    ++steps;
  }
  std::string wrong;
  if (!board.cpu.halted()) {
    wrong += " didn't stop;";
  }
  for (const auto& [index, value] : pairs(fields[8])) {
    expected[index] = value;
  }
  const unsigned any_register = number(fields[12]);
  for (unsigned index = 0; index < expected.size(); ++index) {
    const auto value = board.cpu.word_register(index);
    if ((any_register >> index & 1U) == 0 && value != expected[index]) {
      wrong += std::format(" R{} {:04X} not {:04X};", index, value, expected[index]);
    }
  }
  const auto final_fcw = number(fields[9]);
  if (((board.cpu.fcw() ^ final_fcw) & ~number(fields[13])) != 0) {
    wrong += std::format(" FCW {:04X} not {:04X};", board.cpu.fcw(), final_fcw);
  }
  for (const auto& [address, value] : pairs(fields[10])) {
    if (board.word(address & 0x1FFF) != value) {
      wrong += std::format(" {:04X} has {:04X} not {:04X};", address, board.word(address & 0x1FFF), value);
    }
  }
  for (const auto& [index, value] : pairs(fields[11])) {
    if (board.ports.at(index) != value) {
      wrong += std::format(" port {} has {:04X} not {:04X};", index, board.ports.at(index), value);
    }
  }
  return wrong;
}

} // namespace

TEST_CASE("Z8001: instructions do what a real chip's do", "[z8000]") {
  const auto path = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/z8000/z8001_captures.txt";
  std::ifstream file(path);
  REQUIRE(file);
  int programs = 0;
  std::string line;
  while (std::getline(file, line)) {
    if (!line.empty() && line.back() == '\r') {
      line.pop_back();
    }
    if (line.empty() || line.front() == '#') {
      continue;
    }
    const auto fields = split(line, ' ');
    REQUIRE(fields.size() == 14);
    INFO(fields[0] << " " << fields[2]);
    CHECK(check(fields) == "");
    ++programs;
  }
  CHECK(programs == 1879);
}
