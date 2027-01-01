// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::devices::apple_disk {

// One circular stream of flux-transition cells, MSB first in storage.
struct Track {
  std::vector<std::uint8_t> bytes;
  std::uint32_t cells = 0;

  bool bit(std::uint32_t at) const { return (bytes[at / 8] >> (7 - at % 8)) & 1; }
  void set(std::uint32_t at, bool value) {
    const auto mask = static_cast<std::uint8_t>(0x80 >> (at % 8));
    bytes[at / 8] = static_cast<std::uint8_t>((bytes[at / 8] & ~mask) | (value ? mask : 0));
  }
};

// The two sizes of disk. A 5.25" image is indexed by quarter track; a 3.5" one by cylinder * 2 + side, as WOZ does.
enum class Medium : std::uint8_t { Inch525, Inch35 };

class Image {
public:
  // `extension` is the file's, in lower case without its dot. The 3.5" medium takes 400K and 800K images (.po, .2mg, .dsk,
  // .dc42, .image) and 3.5" .woz files; the 5.25" one takes .do, .dsk, .po, .nib, .2mg, 5.25" .woz and "laser2001".
  static Image load(std::span<const std::uint8_t> data, std::string_view extension, Medium medium = Medium::Inch525);
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> export_image() const;
  // The disk's sectors read back off its tracks: in DOS 3.3's order, or a 3.5" disk's blocks. Not whole if a sector is
  // missing, or damaged, or of another kind (it is zeros then), as a protected disk's are.
  struct Sectors {
    std::vector<std::uint8_t> bytes;
    bool whole = true;
  };
  [[nodiscard]] Sectors sectors() const;
  [[nodiscard]] const std::string& extension() const { return extension_; }
  [[nodiscard]] std::optional<std::size_t> track_number(unsigned quarter_track) const;
  [[nodiscard]] const Track* track(unsigned quarter_track) const;
  [[nodiscard]] unsigned bit_time() const { return bit_time_; } // 125 ns units
  [[nodiscard]] bool has_recorded_timing() const { return !woz_offsets_.empty(); }
  [[nodiscard]] unsigned cylinders() const { return cylinders_; }
  [[nodiscard]] unsigned sides() const { return sides_; }
  [[nodiscard]] Medium medium() const { return medium_; }
  [[nodiscard]] bool write_protected() const { return protected_; }
  void set_write_protected(bool protect) { protected_ = protect || encoding_ == "a2r"; } // flux isn't written back
  void write(unsigned quarter_track, std::uint32_t cell, bool value);
  void sync_state(emu::StateArchive& archive);

private:
  void load_a2r(std::span<const std::uint8_t> data);
  void load_woz(std::span<const std::uint8_t> data);
  void load_sectors(std::span<const std::uint8_t> data);
  void load_35(std::span<const std::uint8_t> data);
  // A sector image's track as its file has it.
  [[nodiscard]] Track encode(std::size_t index) const;
  // Writes a sector image's track into its place in `file`; false if a sector of it can't be read.
  [[nodiscard]] bool decode(std::size_t index, std::span<std::uint8_t> file) const;
  [[nodiscard]] std::span<const std::uint8_t> track_data(std::size_t index) const;

  Medium medium_ = Medium::Inch525;
  // How the tracks are stored: "woz", "a2r", "nib", a sector order ("dsk", "do", "po", "laser2001") or "sony".
  std::string encoding_;
  std::size_t data_start_ = 0; // past the container's header
  unsigned sides_ = 1;
  bool disk_copy_ = false; // in a DiskCopy 4.2 file, whose checksum goes with its data
  std::string extension_;
  std::vector<std::uint8_t> original_;
  std::vector<Track> tracks_;
  std::vector<std::size_t> woz_offsets_;
  std::array<std::uint8_t, 160> map_{};
  std::vector<bool> dirty_;
  unsigned bit_time_ = 32, cylinders_ = 0;
  bool protected_ = false;
};

} // namespace vitrine::devices::apple_disk
