// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/filesystems/filing_system.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// A file taken from one kind of disk or tape to another: what each says of it (its type, where it loads, the line it
// starts from, its date) in the other's words. One table for all of them, so that every way of copying does the same.
namespace vitrine::media {

// Whose files these are, as far as their types and headings go.
enum class Home : std::uint8_t {
  Other, // no types of its own: MS-DOS, the Amiga, a CD
  Fat,
  Amiga,
  Commodore,
  Atari8,
  AppleDos,
  ProDos,
  AcornDfs,
  AcornAdfs,
  AcornTape,
  TrDos,
  Mgt,
  Sam,
  Spectrum, // its other disks, its Microdrive and its tapes
  Plus3,    // CP/M as the +3 has it, with +3DOS's headings
  Cpc,      // CP/M as the CPC has it, with AMSDOS's
  CpcTape,
  Msx, // its tapes
};
[[nodiscard]] Home home_of(std::string_view filing_system); // by FilingSystem::name()

enum class Machine : std::uint8_t { None, Spectrum, Cpc, Commodore, Apple, Acorn, Msx, Atari, Sam };
[[nodiscard]] Machine machine_of(Home home);

enum class FileSort : std::uint8_t { Unknown, Basic, Code, Text };

// What is known of a file, whoever said it.
struct FileMeaning {
  FileSort sort = FileSort::Unknown;
  Machine machine = Machine::None;
  std::optional<std::uint32_t> load, run; // addresses
  std::optional<std::uint32_t> line;      // that a BASIC program starts from
  std::size_t heading = 0;                // bytes at its start that say so, and are not the file itself
};
[[nodiscard]] FileMeaning meaning_of(const FileEntry& entry, std::span<const std::uint8_t> bytes, Home from);

struct CarriedFile {
  NewFile file;                  // for the other's add()
  std::vector<std::string> lost; // what it can't say there, for the user: "where it loads (&4000)"
};
// Throws nothing: a file that can't go there at all is for add() to refuse.
[[nodiscard]] CarriedFile carry(const FileEntry& entry, std::vector<std::uint8_t> bytes, Home from, Home to);

// The 128 bytes +3DOS and AMSDOS keep before a file. `name`: for AMSDOS's.
[[nodiscard]] std::vector<std::uint8_t> plus3_heading(const FileMeaning& meaning, std::size_t size);
[[nodiscard]] std::vector<std::uint8_t> amsdos_heading(const FileMeaning& meaning, std::size_t size,
                                                       std::string_view name);

} // namespace vitrine::media
