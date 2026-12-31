// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/lib/formats/victor9k_dsk.cpp (the zones and the tracks' layout)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/gcr_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::devices {

// A disk of the Victor 9000 (Sirius 1): 80 tracks a side of Commodore's GCR, always 468750 bits a second, in a drive
// that turns more slowly over the longer tracks. So the outer tracks hold 19 sectors of 512 bytes and the inner 11.
class VictorDisk {
public:
  static constexpr int kTracks = 80;
  static constexpr int kSides = 2;
  static constexpr std::size_t kSectorBytes = 512;
  using Track = GcrDisk::Track;

  // From an image of its sectors in order, the first side's and then the second's; throws GcrFormatError for a size
  // that isn't one side or both.
  [[nodiscard]] static VictorDisk from_sectors(std::span<const std::uint8_t> image);
  // From an Applesauce flux image (.a2r) of one, each track the best of its readings; throws GcrFormatError.
  [[nodiscard]] static VictorDisk from_flux(std::span<const std::uint8_t> image);
  [[nodiscard]] static bool is_image_size(std::size_t bytes);
  [[nodiscard]] static bool is_image(std::span<const std::uint8_t> image);

  // The turns a minute that a track is recorded at.
  [[nodiscard]] static int speed_of(int side, int track);
  [[nodiscard]] static int sectors_of(int side, int track);
  [[nodiscard]] static std::uint32_t bits_of(int side, int track); // in a turn

  [[nodiscard]] bool double_sided() const { return double_sided_; }
  [[nodiscard]] const Track& track(int side, int track) const { return tracks_[index(side, track)]; }
  void write_bit(int side, int track, std::uint32_t at, bool bit);

  // Every sector as an image again; one that can't be read is zeroes, and `complete` is then false.
  struct Sectors {
    std::vector<std::uint8_t> image;
    bool complete = true;
  };
  [[nodiscard]] Sectors sectors() const;
  // One sector off its track, its checksums right.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> read_sector(int side, int track, int sector) const;

  [[nodiscard]] bool has_writes() const { return has_writes_; }
  bool write_protected = false;

  // What the machine wrote, for a savestate.
  void sync_writes(emu::StateArchive& archive);

private:
  static constexpr std::size_t kAllTracks = static_cast<std::size_t>(kTracks) * kSides;

  [[nodiscard]] static std::size_t index(int side, int track) {
    return static_cast<std::size_t>(side * kTracks + track);
  }

  std::array<Track, kAllTracks> tracks_;
  std::array<std::uint8_t, kAllTracks> written_{};
  std::array<Track, kAllTracks> originals_; // of the tracks written
  bool double_sided_ = false;
  bool has_writes_ = false;
};

} // namespace vitrine::devices
