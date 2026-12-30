// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/typing/risc_os_desktop.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <functional>
#include <set>

namespace vitrine::host {

namespace {

std::string lower(std::string_view s) {
  std::string out(s);
  std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

} // namespace

std::string risc_os_script(std::span<const media::FileEntry> files, std::string_view name, bool risc_pc) {
  const std::string command = risc_pc ? "~1150{F12}~30" : "~900{F12}~30"; // RISC OS 4 takes the longest
  static const std::set<std::string, std::less<>> kNotGames{
      "!system",  "!fonts",    "!scrap",  "!help",      "!readme",   "!read_me",
      "!info",    "!sysmerge", "!maxmem", "!maxmemory", "!control",  "!instruct",
      "!runinfo", "!patches",  "!js",     "!joystick",  "!decompdr", "!slowa3000"};
  constexpr std::size_t kAlike = 3; // letters of an application's name that start a word of the disk's
  const auto plain = [](const std::string& text) {
    return std::ranges::all_of(text, [](char c) { return c > ' ' && c < 0x7F && c != '{' && c != '}' && c != '~'; });
  };
  const auto game = lower(name);
  const auto alike = [&](const std::string& application) {
    const auto letters = application.substr(1, kAlike);
    for (auto at = game.find(letters); at != std::string::npos; at = game.find(letters, at + 1)) {
      if (at == 0 || std::isalnum(static_cast<unsigned char>(game[at - 1])) == 0) {
        return true;
      }
    }
    return false;
  };
  std::string boot, first, named;
  for (const auto& file : files) {
    const auto small = lower(file.name);
    if (!small.starts_with("!") || small.size() < 2 || !plain(file.name) || kNotGames.contains(small)) {
      continue;
    }
    if (small == "!boot") {
      boot = file.name;
    } else if (file.folder) {
      first = first.empty() ? file.name : first;
      named = named.empty() && alike(small) ? file.name : named;
    }
  }
  const auto& chosen = !named.empty() ? named : !boot.empty() ? boot : first;
  return command + (chosen.empty() ? "Filer_OpenDir ADFS::0.$\n~30\n" : "Run ADFS::0.$." + chosen + "\n");
}

} // namespace vitrine::host
