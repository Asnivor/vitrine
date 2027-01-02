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

// A name as it can be typed: what has no key of its own as "#", which stands for any letter.
std::string typed(std::string_view name) {
  std::string out;
  for (std::size_t at = 0; at < name.size(); ++at) {
    const char c = name[at];
    if (c == '{') { // a letter's number, as far as the bracket
      at = std::min(name.find('}', at), name.size());
      out += '#';
    } else if ((c & 0xC0) != 0x80) { // (the rest of a letter in UTF-8 has come with its first byte)
      out += c > ' ' && c < 0x7F && c != '}' && c != '~' ? c : '#';
    }
  }
  return out;
}

} // namespace

std::string risc_os_script(std::span<const media::FileEntry> files, std::string_view name, RiscOs system) {
  const std::string command =
      system == RiscOs::RiscPc ? "~1150{F12}~30" : "~900{F12}~30"; // RISC OS 4 takes the longest
  static const std::set<std::string, std::less<>> kNotGames{
      "!system",  "!fonts",    "!scrap",  "!help",      "!readme",   "!read_me",
      "!info",    "!sysmerge", "!maxmem", "!maxmemory", "!control",  "!instruct",
      "!runinfo", "!patches",  "!js",     "!joystick",  "!decompdr", "!slowa3000"};
  constexpr std::size_t kAlike = 3; // letters of an application's name that start a word of the disk's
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
    if (!small.starts_with("!") || small.size() < 2 || kNotGames.contains(small)) {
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
  const std::string open = "Filer_OpenDir ADFS::0.$\n";
  const std::string leave = "~30\n"; // the command line, with an empty one
  if (chosen.empty()) {
    return command + open + leave;
  }
  const std::string path = "ADFS::0.$." + typed(chosen) + "\n";
  // (Asylum waits on the icon bar when started from there, and plays at once from the command line)
  const bool from_desktop = system != RiscOs::Early && lower(chosen) != "!asylum";
  return command + (from_desktop ? open + "Filer_Run " + path + leave : "Run " + path);
}

} // namespace vitrine::host
