// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/enterprise/program_disk.h"

#include "devices/storage/floppy/formats/pc/fat12_disk.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <string_view>

namespace vitrine::cores::enterprise {

namespace {

constexpr std::string_view kStart = "START";

struct Entry {
  std::string_view long_name; // without its folders
  std::string name;           // the disk's
  std::span<const std::uint8_t> data;
};

bool ends(const Entry& entry, std::string_view extension) { return entry.name.ends_with(extension); }

// Which of the programs starts the others: the one that a collection gave the game's whole title, else the only one of
// its kind.
const Entry* first_program(std::span<const Entry> entries) {
  std::vector<const Entry*> programs;
  for (const auto& entry : entries) {
    if (is_program(entry.data)) {
      programs.push_back(&entry);
    }
  }
  for (const std::string_view extension : {".COM", ".BAS"}) {
    constexpr std::size_t kLongest = 12; // of a name that the machine could have given it
    const auto titled = std::ranges::find_if(
        programs, [&](const Entry* e) { return ends(*e, extension) && e->long_name.size() > kLongest; });
    if (titled != programs.end()) {
      return *titled;
    }
  }
  for (const std::string_view extension : {".COM", ".BAS"}) {
    const auto of_kind = [&](const Entry* e) { return ends(*e, extension); };
    if (std::ranges::count_if(programs, of_kind) == 1) {
      return *std::ranges::find_if(programs, of_kind);
    }
  }
  return programs.empty() ? nullptr : programs.front();
}

} // namespace

bool is_program(std::span<const std::uint8_t> start) {
  constexpr std::size_t kHeader = 16;
  constexpr std::uint8_t kBasic = 4;
  constexpr std::uint8_t kMachineCode = 5;
  return start.size() > kHeader && start[0] == 0 && (start[1] == kBasic || start[1] == kMachineCode) &&
         (start[2] | start[3]) != 0;
}

std::optional<std::vector<std::uint8_t>> disk_of_programs(std::span<const emu::NamedFile> files) {
  std::vector<Entry> entries;
  for (const auto& file : files) {
    const std::string_view path = file.name;
    const auto name = path.substr(path.find_last_of("/\\") + 1);
    if (name.empty()) {
      continue;
    }
    entries.push_back({name, devices::fat12_name(name), file.data});
    constexpr std::array<std::string_view, 6> kMedia{".IMG", ".DSK", ".TAP", ".WAV", ".CSW", ".TZX"};
    if (std::ranges::any_of(kMedia, [&](std::string_view extension) { return ends(entries.back(), extension); })) {
      return std::nullopt;
    }
  }
  const auto* program = first_program(entries);
  if (program == nullptr) {
    return std::nullopt;
  }
  std::vector<devices::Fat12File> on_disk;
  if (std::ranges::find(entries, kStart, &Entry::name) == entries.end()) {
    on_disk.push_back({std::string(kStart), program->data});
  }
  for (const auto& entry : entries) {
    on_disk.push_back({entry.name, entry.data});
  }
  return devices::make_fat12_720k(on_disk);
}

} // namespace vitrine::cores::enterprise
