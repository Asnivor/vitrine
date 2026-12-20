// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// WHDLoad packs: a game installed to run from a hard disk (a folder with its slave, data and icon, as an LHA or zip
// archive), made into a hard disk the Amiga boots straight into the game from. WHDLoad itself, and the Kickstart
// images and relocation tables some slaves ask for, are the user's own files (firmware): none of them may be bundled.

#pragma once

#include "emu/services.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores::amiga {

// A file from a pack: its path inside it ('/' between folders) and its bytes.
struct PackEntry {
  std::string path;
  std::vector<std::uint8_t> data;
  bool directory = false; // a folder (kept even when empty: a game may save into it)
};

// An LHA archive (the method at bytes 2 to 6, "-lh5-" and the like).
[[nodiscard]] bool is_lha(std::span<const std::uint8_t> data);
// Its files, or nullopt if it doesn't unpack.
[[nodiscard]] std::optional<std::vector<PackEntry>> unpack_lha(std::span<const std::uint8_t> data);

// The files of a zip pack, kept as one medium (MediaBay::merge_files): a WHDLoad pack has a slave somewhere; nullopt
// otherwise. The image is Vitrine's own: "VTRWHDP1", then the count and each file's path and bytes (little-endian
// 32-bit lengths); a folder's path ends in '/' and has no bytes.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> pack_from_files(std::span<const emu::NamedFile> files);
[[nodiscard]] bool is_pack(std::span<const std::uint8_t> data);
[[nodiscard]] std::optional<std::vector<PackEntry>> unpack_pack(std::span<const std::uint8_t> data);

// An Amiga icon's (.info) tool types, in order (empty if it isn't an icon).
[[nodiscard]] std::vector<std::string> icon_tool_types(std::span<const std::uint8_t> icon);

// What the disk needs besides the pack: WHDLoad, and the Kickstarts a slave may ask for, by the names WHDLoad looks
// for in Devs:Kickstarts ("kick34005.A500", "kick34005.A500.RTB", ...).
struct WhdloadKit {
  std::vector<std::uint8_t> whdload;
  std::vector<std::pair<std::string, std::vector<std::uint8_t>>> kickstarts;
};

struct WhdloadDisk {
  std::vector<std::uint8_t> hdf; // an FFS partition (no RDB), named "WHD"
  std::string slave;             // its path on the disk
  std::string command;           // the startup-sequence's WHDLoad line
};

// The pack on a bootable disk: its files, C/WHDLoad, Devs/Kickstarts, and an S/startup-sequence that changes to the
// slave's folder and starts WHDLoad with the options in its icon. Throws std::runtime_error when the pack holds no
// slave. The same pack and kit always give the same bytes.
[[nodiscard]] WhdloadDisk whdload_disk(std::span<const PackEntry> pack, const WhdloadKit& kit);

} // namespace vitrine::cores::amiga
