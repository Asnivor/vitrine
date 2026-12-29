// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::host {

// A medium read from disk, ready for Session::add_media / insert_media.
struct MediaFile {
  std::string name; // shown to the user: the file's name, or the entry's within an archive
  std::string path; // where it came from: "C:/games/x.tzx", or "C:/games/x.zip|disk1.dsk" (BizHawk's notation)
  std::vector<std::uint8_t> data;
  bool streamed = false; // too large to read (kStreamedMediaBytes and up): data is empty, the core reads the file
};

[[nodiscard]] bool is_archive(const std::filesystem::path& path);
// The same, but not where a slot takes such a file whole (an Amiga's hard disk made from a WHDLoad pack's .lha).
[[nodiscard]] bool is_archive(const std::filesystem::path& path, const emu::MediaBay& bay);

// The media `path` holds for `slot` (docs/media-queue.md): the file itself; or, for a zip, the
// entries whose extensions the slot takes, in name order (a D88 or D77 file of several disks: each of them, with the
// path "C:/games/x.d77|x (disk 2).d77") - except that files the core merges into
// one medium (a flux dump's per-track files) come back as one, named after the archive. Throws
// std::runtime_error with a user-facing message if there is nothing usable.
[[nodiscard]] std::vector<MediaFile> read_media_files(const std::filesystem::path& path, const emu::MediaBay& bay,
                                                      std::size_t slot);

// The slot that takes `path` (for a zip, the first slot that takes one of its entries), if any.
[[nodiscard]] std::optional<std::size_t> media_slot_for(const std::filesystem::path& path, const emu::MediaBay& bay);

// What a machine with nothing in any slot lacks to be itself (MediaSlot::needed), for the host to show at its start.
// Empty when something is in, or the machine needs nothing.
[[nodiscard]] std::string missing_media(const emu::MediaBay& bay);

// A medium the core merged from an archive's files has the path "archive.zip|*"; this redoes the
// merge from the archive's bytes and name. nullopt if the core makes nothing of them.
[[nodiscard]] std::optional<std::vector<std::uint8_t>>
merge_archive(std::span<const std::uint8_t> bytes, std::string_view name, const emu::MediaBay& bay, std::size_t slot);

// The bytes at a MediaFile path, archive entries included ("x.zip|*" gives the whole archive, for
// merge_archive). nullopt if it cannot be read.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> read_media_path(std::string_view path);

// A file that is one of a set the slot makes one medium of (MediaBay::merge_files), its fellows beside it in its
// folder: a flux dump's track files (the folder's files of the same type, as TOSEC keeps each HxC stream and KryoFlux
// set), or a multipart game's parts (the files of the same name, as TOSEC's Oric .tap, .ta1, .ta2...), or a program
// that opens files of its own (a Spectrum Next's .nex: its folder). The merged image, or nullopt when the core takes
// the file alone. A medium made so is recorded with its file's path and "|+", so a movie finds the set again.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_siblings(const std::filesystem::path& file,
                                                                      const emu::MediaBay& bay, std::size_t slot);

// Media from this size up are offered to the core as files (MediaBay::add_file) rather than read into memory: a hard
// disk image of several gigabytes would otherwise be copied, hashed and held whole.
inline constexpr std::uint64_t kStreamedMediaBytes = 256ull * 1024 * 1024;

// The identity of a file too large to hash whole: a SHA-1 of its size and 64 blocks of 64 KB spread evenly through it,
// the first and the last included (hex). Two different disk images of the same size that agree in every sample are
// taken for the same one. nullopt if the file can't be read.
[[nodiscard]] std::optional<std::string> sampled_sha1(const std::filesystem::path& path);

} // namespace vitrine::host
