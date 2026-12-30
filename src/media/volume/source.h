// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <span>
#include <utility>
#include <vector>

namespace vitrine::devices {
class FluxDisk;
}

namespace vitrine::media {

// The bytes of a disk (or of a partition of one) in its own sector order, whatever it was read from: a plain image, a
// hard disk image too large to hold, or the sectors decoded off a flux dump. A filing system reads only this.
class Source {
public:
  Source() = default;
  Source(const Source&) = delete;
  Source& operator=(const Source&) = delete;
  virtual ~Source() = default;

  [[nodiscard]] virtual std::uint64_t size() const = 0;
  // Fills `out` from `offset`. False if any of it lies outside, or in a sector that can't be read: those bytes come out
  // as they were recorded where there is anything, else zero, and are never to be taken for good.
  virtual bool read(std::uint64_t offset, std::span<std::uint8_t> out) const = 0;

  // Where the byte at `offset` is in the disk this one is a part or another order of. Sectors stay whole: the 128 bytes
  // from a multiple of 128 are together there too.
  [[nodiscard]] virtual std::uint64_t where(std::uint64_t offset) const { return offset; }
  // Conveniences: `count` bytes, and little- and big-endian numbers (0 where nothing can be read).
  [[nodiscard]] std::vector<std::uint8_t> bytes(std::uint64_t offset, std::size_t count) const;
};

struct Range {
  std::uint64_t offset = 0;
  std::uint64_t length = 0;
};

class MemorySource : public Source {
public:
  explicit MemorySource(std::vector<std::uint8_t> data, std::vector<Range> bad = {})
      : data_(std::move(data)), bad_(std::move(bad)) {}
  [[nodiscard]] std::uint64_t size() const override { return data_.size(); }
  bool read(std::uint64_t offset, std::span<std::uint8_t> out) const override;
  [[nodiscard]] const std::vector<Range>& bad() const { return bad_; }

private:
  std::vector<std::uint8_t> data_;
  std::vector<Range> bad_;
};

// A file read as it is needed, a 64 KB page at a time.
class FileSource : public Source {
public:
  explicit FileSource(const std::filesystem::path& path); // throws std::runtime_error
  [[nodiscard]] std::uint64_t size() const override { return size_; }
  bool read(std::uint64_t offset, std::span<std::uint8_t> out) const override;

private:
  static constexpr std::size_t kPage = 65536;
  static constexpr std::size_t kPages = 256;
  mutable std::ifstream file_;
  mutable std::map<std::uint64_t, std::vector<std::uint8_t>> pages_;
  std::uint64_t size_ = 0;
};

// One side of a disk whose image has the two sides' tracks by turns.
class SideSource : public Source {
public:
  SideSource(std::shared_ptr<const Source> whole, int side, std::uint64_t track_bytes)
      : whole_(std::move(whole)), side_(side), track_(track_bytes) {}
  [[nodiscard]] std::uint64_t size() const override;
  bool read(std::uint64_t offset, std::span<std::uint8_t> out) const override;
  [[nodiscard]] std::uint64_t where(std::uint64_t offset) const override;

private:
  std::shared_ptr<const Source> whole_;
  int side_;
  std::uint64_t track_;
};

// A disk whose filing system counts other sectors to a track, or other sides, than its image has: a sector is where the
// filing system's own count puts it on the disk. Bytes past the end of a shorter image can't be read.
class GeometrySource : public Source {
public:
  struct Geometry {
    std::uint64_t sides = 0, sectors = 0; // a track's, of 512 bytes
  };
  GeometrySource(std::shared_ptr<const Source> whole, Geometry image, Geometry system)
      : whole_(std::move(whole)), image_(image), system_(system) {}
  [[nodiscard]] std::uint64_t size() const override;
  bool read(std::uint64_t offset, std::span<std::uint8_t> out) const override;
  [[nodiscard]] std::uint64_t where(std::uint64_t offset) const override;

private:
  [[nodiscard]] std::uint64_t place(std::uint64_t offset) const;

  std::shared_ptr<const Source> whole_;
  Geometry image_, system_;
};

// Such a view of a disk that a FAT boot sector describes, or null: TOS goes by that and not by how the disk was
// formatted, so nine sectors on tracks of ten and one side of two are in use.
[[nodiscard]] std::shared_ptr<const Source> open_fat_geometry(const std::shared_ptr<const Source>& disk);

// An Apple II's 5.25-inch disk with the sectors of each track in the other of its two orders: DOS 3.3's or ProDOS's.
// The same swap goes either way.
class AppleOrderSource : public Source {
public:
  explicit AppleOrderSource(std::shared_ptr<const Source> whole) : whole_(std::move(whole)) {}
  [[nodiscard]] std::uint64_t size() const override { return whole_->size(); }
  bool read(std::uint64_t offset, std::span<std::uint8_t> out) const override;
  [[nodiscard]] std::uint64_t where(std::uint64_t offset) const override;

private:
  std::shared_ptr<const Source> whole_;
};

// A partition of another.
class PartSource : public Source {
public:
  PartSource(std::shared_ptr<const Source> whole, std::uint64_t offset, std::uint64_t size)
      : whole_(std::move(whole)), offset_(offset), size_(size) {}
  [[nodiscard]] std::uint64_t size() const override { return size_; }
  bool read(std::uint64_t offset, std::span<std::uint8_t> out) const override;
  [[nodiscard]] std::uint64_t where(std::uint64_t offset) const override;

private:
  std::shared_ptr<const Source> whole_;
  std::uint64_t offset_, size_;
};

// The sectors of a disk held as flux, laid out as a plain image would have them: cylinder by cylinder, the two sides
// together, each track's sectors by number. The layout is the one most tracks share.
struct FluxLayout {
  int cylinders = 0, sides = 0;
  int sectors = 0; // a track
  int sector_size = 0;
  int first_sector = 0; // the lowest number: &C1 on a CPC data disk
  int odd_sectors = 0;  // sectors on the disk that this layout has no place for
};
struct FluxImage {
  std::shared_ptr<const MemorySource> source; // null if no track has a sector
  FluxLayout layout;
};
[[nodiscard]] FluxImage flat_image(const devices::FluxDisk& disk);

[[nodiscard]] inline std::uint32_t le16(std::span<const std::uint8_t> d, std::size_t at) {
  return at + 2 <= d.size() ? d[at] | static_cast<std::uint32_t>(d[at + 1]) << 8 : 0;
}
[[nodiscard]] inline std::uint32_t le32(std::span<const std::uint8_t> d, std::size_t at) {
  return le16(d, at) | le16(d, at + 2) << 16;
}
inline void put_le16(std::span<std::uint8_t> d, std::size_t at, std::uint64_t v) {
  d[at] = static_cast<std::uint8_t>(v);
  d[at + 1] = static_cast<std::uint8_t>(v >> 8);
}
inline void put_be16(std::span<std::uint8_t> d, std::size_t at, std::uint64_t v) {
  d[at] = static_cast<std::uint8_t>(v >> 8);
  d[at + 1] = static_cast<std::uint8_t>(v);
}
inline void put_be32(std::span<std::uint8_t> d, std::size_t at, std::uint64_t v) {
  put_be16(d, at, v >> 16);
  put_be16(d, at + 2, v);
}
[[nodiscard]] inline std::uint32_t be16(std::span<const std::uint8_t> d, std::size_t at) {
  return at + 2 <= d.size() ? static_cast<std::uint32_t>(d[at]) << 8 | d[at + 1] : 0;
}
[[nodiscard]] inline std::uint32_t be32(std::span<const std::uint8_t> d, std::size_t at) {
  return at + 4 <= d.size() ? static_cast<std::uint32_t>(d[at]) << 24 | static_cast<std::uint32_t>(d[at + 1]) << 16 |
                                  static_cast<std::uint32_t>(d[at + 2]) << 8 | d[at + 3]
                            : 0;
}

} // namespace vitrine::media
