// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/agon/programs.h"

#include "devices/storage/sd_card/fat32_card.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

namespace vitrine::agon {
namespace {

using devices::CardFile;

constexpr std::string_view kStartFile = "autoexec.txt";
constexpr std::string_view kBasicFile = "bbcbasic.bin";
constexpr std::size_t kHeader = 0x40; // "MOS", a version and whether it runs with 24-bit addresses
constexpr std::uint8_t kJump = 0xC3;

std::string lower(std::string_view text) {
  std::string out(text);
  std::ranges::transform(out, out.begin(),
                         [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
  return out;
}

bool is_machine_code(const CardFile& file) {
  return lower(file.name).ends_with(".bin") && file.data.size() > kHeader + 4 && file.data[kHeader] == 'M' &&
         file.data[kHeader + 1] == 'O' && file.data[kHeader + 2] == 'S';
}

bool is_basic(const CardFile& file) {
  const std::string name = lower(file.name);
  return name.ends_with(".bas") || name.ends_with(".bbc");
}

// A command of MOS's own kind is made for the memory at &0B0000, where MOS loads it by its name; a program, for
// &040000. Both begin with a jump over the header.
bool is_moslet(const CardFile& file) {
  constexpr std::uint8_t kMosletPage = 0x0B;
  return file.data[0] == kJump && file.data[3] == kMosletPage;
}

bool starts_itself(const CardFile& file) {
  static constexpr std::array<std::string_view, 3> kNames{"!boot.obey", "autoexec.obey", kStartFile};
  return std::ranges::find(kNames, lower(file.name)) != kNames.end();
}

// How soon a program is chosen: lower is sooner.
int rank(const CardFile& file) {
  constexpr int kDeeper = 10;
  const auto depth = static_cast<int>(std::ranges::count(file.name, '/'));
  const std::string name = lower(file.name);
  int kind = 0;
  if (is_basic(file)) {
    kind = 1;
  } else if (name.ends_with(kBasicFile) || name.ends_with("bbcbasic24.bin")) {
    kind = 2; // what another program on the card needs, more often than not
  } else if (is_moslet(file)) {
    kind = 3;
  }
  return depth * kDeeper + kind;
}

std::string in_quotes(std::string_view name) {
  return name.find(' ') == std::string_view::npos ? std::string(name) : "\"" + std::string(name) + "\"";
}

// BBC BASIC takes its program's name only as one word.
std::string one_word(std::string_view name) {
  std::string word(name);
  std::ranges::replace(word, ' ', '_');
  return word;
}

std::string start_commands(const CardFile& program, std::string_view basic) {
  std::string commands;
  std::string_view name = program.name;
  if (const auto slash = name.rfind('/'); slash != std::string_view::npos) {
    commands = "CD " + in_quotes(name.substr(0, slash)) + "\r\n"; // it looks for its files beside itself
    name.remove_prefix(slash + 1);
  }
  if (is_basic(program)) {
    commands += "LOAD " + in_quotes("/" + std::string(basic)) + "\r\nRUN . " + one_word(name) + "\r\n";
  } else if (is_moslet(program)) {
    commands += "LOAD " + in_quotes(name) + " &0B0000\r\nRUN &0B0000\r\n";
  } else {
    commands += "LOAD " + in_quotes(name) + "\r\nRUN\r\n";
  }
  return commands;
}

} // namespace

bool is_card_image(std::span<const std::uint8_t> bytes) {
  constexpr std::size_t kBlock = 512;
  return bytes.size() > kBlock && bytes.size() % kBlock == 0 && bytes[kBlock - 2] == 0x55 && bytes[kBlock - 1] == 0xAA;
}

std::optional<std::vector<std::uint8_t>> card_with(std::span<const emu::NamedFile> files,
                                                   std::span<const std::uint8_t> basic) {
  std::vector<CardFile> on_card;
  for (const emu::NamedFile& file : files) {
    if (!file.name.empty() && file.name.back() != '/') {
      on_card.push_back({file.name, {file.data.begin(), file.data.end()}});
    }
  }
  if (on_card.empty()) {
    return std::nullopt;
  }
  for (;;) {
    const auto slash = on_card.front().name.find('/');
    if (slash == std::string::npos) {
      break;
    }
    const std::string folder = on_card.front().name.substr(0, slash + 1);
    if (!std::ranges::all_of(on_card, [&](const CardFile& file) { return file.name.starts_with(folder); })) {
      break;
    }
    for (CardFile& file : on_card) {
      file.name.erase(0, folder.size());
    }
  }
  if (std::ranges::any_of(on_card, starts_itself)) {
    return devices::make_fat32_card(on_card);
  }
  const CardFile* first = nullptr;
  for (const CardFile& file : on_card) {
    if ((is_machine_code(file) || (is_basic(file) && !basic.empty())) &&
        (first == nullptr || rank(file) < rank(*first))) {
      first = &file;
    }
  }
  if (first == nullptr) {
    return std::nullopt;
  }
  const std::string commands = start_commands(*first, kBasicFile);
  const bool needs_basic = is_basic(*first) && std::ranges::none_of(on_card, [](const CardFile& file) {
                             return lower(file.name) == kBasicFile;
                           });
  if (is_basic(*first)) {
    const auto name = first->name.rfind('/') + 1; // 0 when there is no folder
    if (first->name.find(' ', name) != std::string::npos) {
      CardFile copy{first->name.substr(0, name) + one_word(std::string_view(first->name).substr(name)), first->data};
      on_card.push_back(std::move(copy)); // `first` is not to be used after this
    }
  }
  on_card.push_back({std::string(kStartFile), {commands.begin(), commands.end()}});
  if (needs_basic) {
    on_card.push_back({std::string(kBasicFile), {basic.begin(), basic.end()}});
  }
  return devices::make_fat32_card(on_card);
}

} // namespace vitrine::agon
