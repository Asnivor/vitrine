// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::devices {

constexpr std::size_t kPsxCardSize = 0x20000;

// What a file for a PlayStation's memory card is: all of a card, alone or behind the header of a program or a device
// that read it; or one saved file.
enum class PsxCardFile : std::uint8_t {
  None,
  Card,         // .mcr, .mcd, .srm, .psm, .ddf and others
  DexDrive,     // .gme
  GameStation,  // .mem and .vgs, of Connectix
  Portable,     // .vmp, of the PlayStation Portable and the Vita; signed, so only read
  Entry,        // .mcs: a file behind its entry in the directory
  ActionReplay, // .psx: a file behind its name and title
  Ps3Save,      // .psv, of the PlayStation 3; signed as well
  Save          // a file by itself
};

// By the contents; `size` is the file's where `data` is only its beginning.
[[nodiscard]] PsxCardFile psx_card_file(std::span<const std::uint8_t> data, std::uint64_t size);
[[nodiscard]] constexpr bool is_whole_card(PsxCardFile kind) {
  return kind >= PsxCardFile::Card && kind <= PsxCardFile::Portable;
}
// Where the card is in such a file.
[[nodiscard]] std::size_t psx_card_at(PsxCardFile kind);
// Whether a saved file, from its title on, is a program for the PocketStation.
[[nodiscard]] bool is_pocketstation_program(std::span<const std::uint8_t> save);

// A card as the console formats it, without files.
[[nodiscard]] std::vector<std::uint8_t> blank_psx_card();
// One with what is in `file`. A save that doesn't say what it is called gets its name from `name`, the file's.
// Empty if it is none of the kinds above.
[[nodiscard]] std::vector<std::uint8_t> psx_card_with(std::span<const std::uint8_t> file, std::string_view name);

// ---- The files on a card ----

constexpr std::size_t kPsxBlock = 0x2000;
constexpr std::size_t kPsxNameLength = 20;

struct PsxSave {
  std::string name;                 // the card's, "BASLUS-00594MGS"
  std::vector<std::uint8_t> blocks; // 1 to 15, in the file's order
  std::string problem;              // for the user: "its chain of blocks loops"
};
[[nodiscard]] std::vector<PsxSave> psx_saves(std::span<const std::uint8_t> card);
[[nodiscard]] std::vector<std::uint8_t> psx_save_data(std::span<const std::uint8_t> card, const PsxSave& save);
// The title in a saved file, as the console's menu shows it, in ASCII; a letter that isn't there is '?'.
[[nodiscard]] std::string psx_save_title(std::span<const std::uint8_t> save);
[[nodiscard]] std::size_t psx_free_blocks(std::span<const std::uint8_t> card);
// A saved file taken out of what programs and devices put round it; the name is the card's. Nothing for a whole card.
struct PsxLooseSave {
  std::string name;
  std::vector<std::uint8_t> data;
};
[[nodiscard]] std::optional<PsxLooseSave> psx_loose_save(std::span<const std::uint8_t> file, std::string_view name);

// `data` is filled up to whole blocks. False if there is no room for it.
bool add_psx_save(std::span<std::uint8_t> card, std::string_view name, std::span<const std::uint8_t> data);
// As the console does: the blocks are marked, and what is in them stays.
void delete_psx_save(std::span<std::uint8_t> card, const PsxSave& save);
void rename_psx_save(std::span<std::uint8_t> card, const PsxSave& save, std::string_view name);

// A card as a file of a kind, and a saved file by itself. Empty for the kinds that are signed. `like`: a file of the
// same kind, whose header is kept.
[[nodiscard]] std::vector<std::uint8_t> psx_card_file_of(PsxCardFile kind, std::span<const std::uint8_t> card,
                                                         std::span<const std::uint8_t> like = {});
[[nodiscard]] std::vector<std::uint8_t> psx_save_file_of(PsxCardFile kind, std::string_view name,
                                                         std::span<const std::uint8_t> data);

} // namespace vitrine::devices
