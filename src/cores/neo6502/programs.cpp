// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/neo6502/programs.h"

#include "devices/storage/sd_card/fat32_card.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <string_view>

namespace vitrine::neo6502 {
namespace {

using devices::CardFile;

// BASIC loads and runs this when the board starts. A program in machine code may have the name too: its header says
// where it goes and starts.
constexpr std::string_view kStartFile = "autostart.bas";
constexpr std::array<std::string_view, 2> kEndings{".neo", ".bas"};

std::string lower(std::string_view text) {
  std::string out(text);
  std::ranges::transform(out, out.begin(),
                         [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
  return out;
}

bool is_program(std::string_view name) {
  return std::ranges::any_of(kEndings, [&](std::string_view ending) { return name.ends_with(ending); });
}

auto depth(std::string_view path) { return std::ranges::count(path, '/'); }

} // namespace

bool is_stick_image(std::span<const std::uint8_t> bytes) {
  constexpr std::size_t kBlock = 512;
  return bytes.size() > kBlock && bytes.size() % kBlock == 0 && bytes[kBlock - 2] == 0x55 && bytes[kBlock - 1] == 0xAA;
}

std::optional<std::vector<std::uint8_t>> stick_with(std::span<const emu::NamedFile> files) {
  const emu::NamedFile* start = nullptr;
  bool starts_itself = false;
  for (const emu::NamedFile& file : files) {
    const std::string name = lower(file.name);
    starts_itself = starts_itself || name == kStartFile;
    if (is_program(name) && (start == nullptr || depth(name) < depth(start->name))) {
      start = &file;
    }
  }
  if (start == nullptr) {
    return std::nullopt;
  }
  // Programs look for their files beside them, and this one is to be in the stick's root.
  const std::string folder = start->name.substr(0, start->name.rfind('/') + 1);
  std::vector<CardFile> on_stick;
  for (const emu::NamedFile& file : files) {
    if (!file.name.empty() && file.name.back() != '/') {
      const bool beside = file.name.starts_with(folder);
      on_stick.push_back({beside ? file.name.substr(folder.size()) : file.name, {file.data.begin(), file.data.end()}});
    }
  }
  if (!starts_itself) {
    on_stick.push_back({std::string(kStartFile), {start->data.begin(), start->data.end()}});
  }
  return devices::make_fat32_card(on_stick);
}

} // namespace vitrine::neo6502
