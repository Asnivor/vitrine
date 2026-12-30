// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::host {

// Which machine a game's file is for (docs/game-shelf.md). Told, in this order of trust, by what is in the file, by its
// extension, and by the names of its folders ("Commodore C64", as TOSEC has them); its own name's tags then say which
// model ("(128K)", "(AGA)").
struct Recognised {
  struct Machine {
    std::string core;   // "zxspectrum"
    std::string preset; // a MachinePreset of it, or empty: the machine as the user last had it
  };
  std::vector<Machine> machines; // best first; empty: not a game Vitrine knows
  bool sure = false;             // the first can be started without asking

  [[nodiscard]] bool known() const { return !machines.empty(); }
};

// `start` is the file's first bytes (kRecogniseBytes, or all there are) and `size` its whole size. For a file in an
// archive, `path` is the archive's and `name` the entry's.
inline constexpr std::size_t kRecogniseBytes = 0x1800;
[[nodiscard]] Recognised recognise(const std::filesystem::path& path, std::string_view name,
                                   std::span<const std::uint8_t> start, std::uint64_t size);
// The preset that such a file wants of a machine which the user has named, or empty.
[[nodiscard]] std::string preset_of(std::string_view core, const std::filesystem::path& path, std::string_view name,
                                    std::span<const std::uint8_t> start, std::uint64_t size);
// An archive that holds a cartridge's ROMs one by one, by its files' names.
[[nodiscard]] Recognised recognise_set(std::span<const std::string> names);
// Whether a file of this name could be a game at all, before anything is read.
[[nodiscard]] bool may_be_game(std::string_view name);

// A game's name out of a file's, in TOSEC's way of naming: "Elite (1985)(Firebird)(Side A)[a].tzx".
struct GameName {
  std::string title;     // "Elite"
  std::string year;      // "1985", or empty
  std::string publisher; // "Firebird", or empty
  std::string part;      // "Side A", "Disk 1 of 2": which of a set it is, or empty
  std::string version;   // everything else that tells releases apart: "(128K)[a]"
};
[[nodiscard]] GameName game_name(std::string_view file_name);

} // namespace vitrine::host
