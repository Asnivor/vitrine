// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/aquariusplus/programs.h"

#include "devices/storage/sd_card/fat32_card.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>

namespace vitrine::cores::aquariusplus {
namespace {

using devices::CardFile;

constexpr std::string_view kStartFile = "autoexec";
constexpr std::string_view kNoSplash = "system/plusbasic/_skipsplash"; // plusBASIC then doesn't wait for a key

// The endings of programs, those to choose first at the front.
constexpr std::array<std::string_view, 6> kEndings{".aqx", ".baq", ".bas", ".caq", ".rom", ".bin"};

std::string lower(std::string_view text) {
  std::string out(text);
  std::ranges::transform(out, out.begin(),
                         [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
  return out;
}

std::string_view last_name(std::string_view path) { return path.substr(path.rfind('/') + 1); }

// How soon a program is chosen: lower is sooner.
std::size_t rank(std::string_view path) {
  constexpr std::size_t kDeeper = 100;
  constexpr std::size_t kNotNamedToRun = 10;
  const std::string name = lower(last_name(path));
  const auto ending =
      std::ranges::find_if(kEndings, [&](std::string_view candidate) { return name.ends_with(candidate); });
  const bool named = name.starts_with("run-me") || name.starts_with("run.") || name.starts_with("start");
  return static_cast<std::size_t>(std::ranges::count(path, '/')) * kDeeper + (named ? 0 : kNotNamedToRun) +
         static_cast<std::size_t>(ending - kEndings.begin());
}

} // namespace

bool is_card_image(std::span<const std::uint8_t> bytes) {
  constexpr std::size_t kBlock = 512;
  return bytes.size() > kBlock && bytes.size() % kBlock == 0 && bytes[kBlock - 2] == 0x55 && bytes[kBlock - 1] == 0xAA;
}

bool is_program_name(std::string_view name) {
  const std::string small = lower(name);
  return std::ranges::any_of(kEndings, [&](std::string_view ending) { return small.ends_with(ending); });
}

std::optional<std::vector<std::uint8_t>> card_with(std::span<const emu::NamedFile> files) {
  std::vector<CardFile> on_card;
  std::string start;
  bool starts_itself = false;
  for (const emu::NamedFile& file : files) {
    if (file.name.empty() || file.name.back() == '/') {
      continue;
    }
    on_card.push_back({file.name, {file.data.begin(), file.data.end()}});
    starts_itself = starts_itself || lower(file.name) == kStartFile;
    if (is_program_name(file.name) && (start.empty() || rank(file.name) < rank(start))) {
      start = file.name;
    }
  }
  if (start.empty()) {
    return std::nullopt;
  }
  if (!starts_itself) {
    // Programs look for their files in the current folder.
    std::string script = "10 ";
    if (const std::size_t folder = start.rfind('/'); folder != std::string::npos) {
      script += "CD \"/" + start.substr(0, folder) + "\":";
    }
    script += "RUN \"" + std::string(last_name(start)) + "\"\r\n";
    on_card.push_back({std::string(kStartFile), {script.begin(), script.end()}});
    on_card.push_back({std::string(kNoSplash), {'\n'}});
  }
  return devices::make_fat32_card(on_card);
}

} // namespace vitrine::cores::aquariusplus
