// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/sd_card/fat32_card.h"
#include "emu/services.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cerberus {

// CAT boots from a FAT card in the SD socket (docs/cerberus.md): chardefs.bin holds the character shapes and
// cerbicon.img the start-up picture; basicz80.bin and basic65.bin are the two BASICs, and capitan.fnt is the
// character set the 6502 BASIC loads. A program by itself is put on a card with those files.

// A card's image: whole 512-byte blocks with the boot sector's 55 AA at the end of the first.
[[nodiscard]] bool is_card_image(std::span<const std::uint8_t> bytes);

// Whether a program loaded at 0205 is a 6502 one (docs/cerberus.md, "Telling the processors apart"): the 6502's
// instructions reachable from 0205 are followed; a 6502 program reaches none that a 65C02 lacks, while a Z80
// program reaches an undefined opcode within a few bytes.
[[nodiscard]] bool is_6502_program(std::span<const std::uint8_t> bytes);

// What starts a program put on a card, and how the core types the BIOS's commands for it.
struct ProgramStart {
  enum class Kind : std::uint8_t { kNone, kMachineZ80, kMachine6502, kBbc, kPrg };
  Kind kind = Kind::kNone;
  std::string name; // the program's name on the card
};

// The files from the core's firmware that go on a card made for a program.
struct CardFirmware {
  std::span<const std::uint8_t> chardefs;
  std::span<const std::uint8_t> banner;
  std::span<const std::uint8_t> basicz80;
  std::span<const std::uint8_t> basic65;
  std::span<const std::uint8_t> capitan;
  std::span<const std::uint8_t> help;
};

// What the maker's card has, of what the firmware has.
[[nodiscard]] std::vector<devices::CardFile> maker_files(const CardFirmware& firmware);

struct CardBuild {
  std::vector<std::uint8_t> image;
  ProgramStart start;
};

// A card with these files on it, ready to start the first program among them: machine code at 0205 on the
// processor its bytes are for, BBC BASIC's CHAIN for a .bbc listing, the 6502 BASIC for a .prg one. nullopt when
// there is nothing on it the core knows how to start.
[[nodiscard]] std::optional<CardBuild> card_with(std::span<const emu::NamedFile> files, const CardFirmware& firmware);

} // namespace vitrine::cerberus
