// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/cartridge/psion_datapack/psion_programs.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <string_view>
#include <vector>

namespace vitrine::devices {
namespace {

constexpr std::size_t kFileHeader = 6;
constexpr std::size_t kPackHeader = 10;
constexpr std::size_t kNameLength = 8;

struct Procedure {
  std::string name;
  std::string code; // in capitals, as the names in it that it calls
};

std::span<const std::uint8_t> pack_in(std::span<const std::uint8_t> file) {
  constexpr std::array<std::uint8_t, 3> kMagic = {'O', 'P', 'K'};
  const bool good = file.size() > kFileHeader + kPackHeader && std::equal(kMagic.begin(), kMagic.end(), file.begin());
  return good ? file.subspan(kFileHeader) : std::span<const std::uint8_t>{};
}

std::string capitals(std::span<const std::uint8_t> bytes) {
  std::string text(bytes.size(), '\0');
  std::ranges::transform(bytes, text.begin(), [](std::uint8_t byte) { return static_cast<char>(std::toupper(byte)); });
  return text;
}

// The records follow each other, each with its length and its type. A procedure is a name and then a long record, whose
// length is a word.
std::vector<Procedure> procedures_in(std::span<const std::uint8_t> pack) {
  constexpr std::uint8_t kEnd = 0xFF;
  constexpr std::uint8_t kLong = 0x80;
  constexpr std::uint8_t kProcedure = 0x83;
  std::vector<Procedure> found;
  std::string name;
  std::size_t at = kPackHeader;
  while (at + 4 <= pack.size() && pack[at] != kEnd) {
    const std::size_t length = pack[at];
    const std::uint8_t type = pack[at + 1];
    if (length == 2 && type == kLong) {
      const std::size_t size = static_cast<std::size_t>(pack[at + 2] << 8 | pack[at + 3]);
      const std::size_t start = at + 4;
      if (!name.empty()) {
        found.push_back({name, capitals(pack.subspan(start, std::min(size, pack.size() - start)))});
        name.clear();
      }
      at = start + size;
      continue;
    }
    name.clear();
    if (type == kProcedure && length == kNameLength + 1 && at + 2 + kNameLength <= pack.size()) {
      name = capitals(pack.subspan(at + 2, kNameLength));
      name.erase(name.find_last_not_of(' ') + 1);
    }
    at += length + 2;
  }
  return found;
}

// Every procedure that `first` leads to, itself with them.
std::size_t count_reached(const std::vector<std::vector<std::size_t>>& calls, std::size_t first) {
  std::vector<bool> seen(calls.size());
  std::vector<std::size_t> waiting{first};
  seen[first] = true;
  std::size_t count = 0;
  while (!waiting.empty()) {
    const std::size_t next = waiting.back();
    waiting.pop_back();
    ++count;
    for (const std::size_t called : calls[next]) {
      if (!seen[called]) {
        seen[called] = true;
        waiting.push_back(called);
      }
    }
  }
  return count;
}

} // namespace

bool psion_pack_installs(std::span<const std::uint8_t> file) {
  constexpr std::uint8_t kOnlyFiles = 0x10;
  const auto pack = pack_in(file);
  return !pack.empty() && (pack[0] & kOnlyFiles) == 0;
}

std::optional<std::string> psion_main_program(std::span<const std::uint8_t> file) {
  const auto procedures = procedures_in(pack_in(file));
  std::vector<std::vector<std::size_t>> calls(procedures.size());
  std::vector<bool> called(procedures.size());
  for (std::size_t to = 0; to < procedures.size(); ++to) {
    const std::string wanted = static_cast<char>(procedures[to].name.size()) + procedures[to].name;
    for (std::size_t from = 0; from < procedures.size(); ++from) {
      if (from != to && procedures[from].code.find(wanted) != std::string::npos) {
        calls[from].push_back(to);
        called[to] = true;
      }
    }
  }
  const Procedure* best = nullptr;
  std::size_t most = 0;
  for (std::size_t index = 0; index < procedures.size(); ++index) {
    if (procedures[index].name.empty() ||
        std::string_view("$%").find(procedures[index].name.back()) != std::string_view::npos) {
      continue; // it gives a value to another
    }
    // Among equals, one that no other calls.
    const std::size_t score = 2 * count_reached(calls, index) + (called[index] ? 0 : 1);
    if (score > most) {
      most = score;
      best = &procedures[index];
    }
  }
  return best != nullptr ? std::optional(best->name) : std::nullopt;
}

} // namespace vitrine::devices
