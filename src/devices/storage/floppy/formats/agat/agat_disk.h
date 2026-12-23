// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::devices::agat_disk {

inline constexpr std::size_t kCylinders = 80;
inline constexpr std::size_t kHeads = 2;
inline constexpr std::size_t kTracks = kCylinders * kHeads;
inline constexpr std::size_t kSectors = 21;
inline constexpr std::size_t kSectorSize = 256;
inline constexpr std::size_t kRawSize = kTracks * kSectors * kSectorSize;

// One turn of a track, as the Agat's controller sees it: bytes of MFM, some written without a clock pulse so that
// they stand out (the "sync" byte before each address and data field).
struct Track {
  std::vector<std::uint8_t> bytes;
  std::vector<std::uint8_t> sync; // 1 for a sync byte

  bool operator==(const Track&) const = default;
};

struct Sector {
  std::uint8_t volume = 0;
  std::uint8_t track = 0;
  std::array<std::uint8_t, kSectorSize> data{};
  bool good = false; // the checksum was right
};

// The Agat's 840K disk: 80 cylinders of two sides, 21 sectors of 256 bytes a track.
//
// `.dsk` is the sectors alone, track by track with the sides together, some with a short comment after them or an
// emulator's header before; `.aim` has each track's bytes with a mark beside each, so it keeps any format; `.nib` (and
// `.im`) has the bytes without the marks.
class Image {
public:
  // `extension` is the file's, in lower case without its dot. Throws std::runtime_error.
  static Image load(std::span<const std::uint8_t> data, std::string_view extension);
  // Whether a file's size and contents are an 840K disk's; the Agat's 140K disks have .dsk and .nib files too.
  [[nodiscard]] static bool recognises(std::span<const std::uint8_t> data);

  [[nodiscard]] const Track& track(std::size_t index) const { return tracks_[index]; }
  void write(std::size_t track, std::size_t position, std::uint8_t value, bool sync);
  [[nodiscard]] bool has_writes() const;
  [[nodiscard]] bool write_protected() const { return protected_; }
  void set_write_protected(bool on) { protected_ = on; }

  // The sectors found on a track, by number.
  [[nodiscard]] std::array<std::optional<Sector>, kSectors> sectors(std::size_t track) const;

  struct Export {
    std::vector<std::uint8_t> data;
    std::string extension;
  };
  // The disk as a file: a .dsk if it came as one and still has every sector, else an .aim.
  [[nodiscard]] Export export_image() const;

  void sync_state(emu::StateArchive& archive);

private:
  void load_raw(std::span<const std::uint8_t> data);
  void load_aim(std::span<const std::uint8_t> data);
  void load_nib(std::span<const std::uint8_t> data);
  [[nodiscard]] std::vector<std::uint8_t> as_aim() const;

  std::vector<Track> tracks_;
  std::vector<Track> loaded_; // as the file had them, for a state from before a write
  std::vector<bool> written_;
  std::vector<std::uint8_t> before_; // what stood round the sectors of a .dsk
  std::vector<std::uint8_t> after_;
  bool raw_ = false;
  bool protected_ = false;
};

// A standard track of the machine's own formatter.
[[nodiscard]] Track make_track(std::uint8_t volume, std::uint8_t track,
                               std::span<const std::uint8_t, kSectors * kSectorSize> data);

} // namespace vitrine::devices::agat_disk
