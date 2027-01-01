// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/apple/apple_disk.h"

#include "devices/storage/floppy/formats/a2r/a2r.h"
#include "devices/storage/floppy/formats/apple/sony_gcr.h"
#include "devices/storage/floppy/formats/apple/two_img.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace vitrine::devices::apple_disk {

namespace {

using Byte = std::uint8_t;
constexpr unsigned kSector = 256;
constexpr unsigned kNibTrack = 6656;
constexpr std::array<Byte, 16> kDos{0, 7, 14, 6, 13, 5, 12, 4, 11, 3, 10, 2, 9, 1, 8, 15};
constexpr std::array<Byte, 16> kPro{0, 8, 1, 9, 2, 10, 3, 11, 4, 12, 5, 13, 6, 14, 7, 15};
// Laser DOS 1.0 uses the same 6-and-2 coding. Its format loop at $17F8 stops
// after 14 sectors. IMG stores them in physical order, with DOS doing the skew at $187C.
constexpr std::array<Byte, 14> kLaser{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13};
constexpr std::uint32_t kAppleCells = 50'000;
// A turn of the Laser's disk is taken from its FORMAT: the 14 sectors and gaps it writes are about 45,400 cells, of
// which the first 1,280 are a gap for the end to run into. A longer turn leaves an old sector standing, and FORMAT
// gives up.
constexpr std::uint32_t kLaserCells = 45'000;

std::span<const Byte> sector_order(std::string_view extension) {
  if (extension == "laser2001") {
    return kLaser;
  }
  return extension == "po" ? kPro : kDos;
}

// Whether the first block of a ProDOS or SOS volume's directory (block 2) starts at `at`: no block before it, the
// next one after it, a volume header, and 13 entries of 39 bytes (12 from the first versions of SOS).
bool volume_directory_at(std::span<const Byte> data, std::size_t at) {
  constexpr std::size_t kEntryLength = 0x23;
  const auto block = data.subspan(at, kSector);
  return block[0] == 0 && block[1] == 0 && block[2] == 3 && block[3] == 0 && block[4] >= 0xF1 &&
         block[kEntryLength] == 39 && (block[kEntryLength + 1] == 13 || block[kEntryLength + 1] == 12);
}

// The order that a sector image is really in. Many ProDOS and SOS disks are in files named for the other order, and the
// place of their directory shows it. Any other disk is as its extension says.
std::string_view real_order(std::span<const Byte> data, std::string_view named) {
  constexpr std::size_t kInBlockOrder = 0x400;
  constexpr std::size_t kInDosOrder = 0xB00;
  const bool blocks = volume_directory_at(data, kInBlockOrder);
  const bool dos = volume_directory_at(data, kInDosOrder);
  if (blocks == dos) {
    return named;
  }
  return blocks ? "po" : "do";
}

constexpr std::array<Byte, 64> kGcr{
    0x96, 0x97, 0x9a, 0x9b, 0x9d, 0x9e, 0x9f, 0xa6, 0xa7, 0xab, 0xac, 0xad, 0xae, 0xaf, 0xb2, 0xb3,
    0xb4, 0xb5, 0xb6, 0xb7, 0xb9, 0xba, 0xbb, 0xbc, 0xbd, 0xbe, 0xbf, 0xcb, 0xcd, 0xce, 0xcf, 0xd3,
    0xd6, 0xd7, 0xd9, 0xda, 0xdb, 0xdc, 0xdd, 0xde, 0xdf, 0xe5, 0xe6, 0xe7, 0xe9, 0xea, 0xeb, 0xec,
    0xed, 0xee, 0xef, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf9, 0xfa, 0xfb, 0xfc, 0xfd, 0xfe, 0xff,
};
constexpr auto kUngcr = [] {
  std::array<Byte, 256> result{};
  result.fill(255);
  for (unsigned i = 0; i < kGcr.size(); ++i)
    result[kGcr[i]] = static_cast<Byte>(i);
  return result;
}();

unsigned swap_two(unsigned value) { return ((value & 1) << 1) | ((value & 2) >> 1); }

class TrackWriter {
public:
  void put(unsigned value, unsigned bits = 8) {
    for (unsigned n = bits; n > 0; --n) {
      if ((track.cells & 7) == 0)
        track.bytes.push_back(0);
      track.set(track.cells++, ((value >> (n - 1)) & 1) != 0);
    }
  }
  void field(std::initializer_list<unsigned> bytes) {
    for (const auto byte : bytes)
      put(byte);
  }
  void sync(unsigned count) {
    for (unsigned n = 0; n < count; ++n)
      put(0x3fc, 10);
  }
  void address(unsigned value) {
    put((value >> 1) | 0xaa);
    put(value | 0xaa);
  }
  void data(std::span<const Byte> sector) {
    std::array<unsigned, 86> low{};
    for (unsigned i = 0; i < kSector; ++i) {
      low[i % 86] |= swap_two(sector[i]) << (2 * (i / 86));
    }
    unsigned last = 0;
    for (const auto bits : low) {
      put(kGcr[last ^ bits]);
      last = bits;
    }
    for (const auto byte : sector) {
      const unsigned bits = byte >> 2;
      put(kGcr[last ^ bits]);
      last = bits;
    }
    put(kGcr[last]);
  }
  Track track;
};

Track encode_track(std::span<const Byte> data, unsigned cylinder, std::span<const Byte> order, std::uint32_t cells) {
  TrackWriter writer;
  writer.sync(48);
  for (unsigned sector = 0; sector < order.size(); ++sector) {
    constexpr unsigned volume = 254;
    writer.sync(16);
    writer.field({0xd5, 0xaa, 0x96});
    writer.address(volume);
    writer.address(cylinder);
    writer.address(sector);
    writer.address(volume ^ cylinder ^ sector);
    writer.field({0xde, 0xaa, 0xeb});
    writer.sync(8);
    writer.field({0xd5, 0xaa, 0xad});
    writer.data(data.subspan(order[sector] * kSector, kSector));
    writer.field({0xde, 0xaa, 0xeb});
  }
  while (writer.track.cells < cells)
    writer.sync(1);
  return std::move(writer.track);
}

// Sync fields have extra zero cells. Convert to disk bytes by waiting for the high bit instead of taking
// consecutive groups of eight cells. Read twice so a prologue split at the index is also recognised.
std::vector<Byte> nibbles(const Track& track, bool twice) {
  std::vector<Byte> bytes;
  bytes.reserve(track.cells / (twice ? 4 : 8));
  unsigned reg = 0;
  for (unsigned i = 0; i < track.cells * (twice ? 2u : 1u); ++i) {
    reg = (reg << 1) | static_cast<unsigned>(track.bit(i % track.cells));
    if ((reg & 128) != 0) {
      bytes.push_back(static_cast<Byte>(reg));
      reg = 0;
    }
  }
  return bytes;
}

std::uint16_t decode_track(const Track& track, std::span<Byte> result, unsigned cylinder,
                           std::span<const Byte> order) {
  const auto bytes = nibbles(track, true);
  unsigned sector = 16;
  std::uint16_t found = 0;
  for (std::size_t i = 0; i + 12 < bytes.size(); ++i) {
    if (bytes[i] != 0xd5 || bytes[i + 1] != 0xaa)
      continue;
    if (bytes[i + 2] == 0x96) {
      const auto address = [&](unsigned j) { return ((bytes[i + j] << 1) | 1) & bytes[i + j + 1]; };
      const auto id = static_cast<unsigned>(address(7));
      sector =
          (id < order.size() && address(5) == static_cast<int>(cylinder) && (address(3) ^ address(5) ^ address(7)) == address(9))
              ? id
              : 16;
    } else if (bytes[i + 2] == 0xad && sector < order.size() && i + 348 <= bytes.size()) {
      unsigned last = 0;
      std::array<unsigned, 342> data{};
      bool valid = true;
      for (unsigned j = 0; j < data.size(); ++j) {
        const auto code = kUngcr[bytes[i + j + 3]];
        if (code == 255) {
          valid = false;
          break;
        }
        data[j] = last ^= code;
      }
      if (valid && kUngcr[bytes[i + 345]] == last && bytes[i + 346] == 0xde && bytes[i + 347] == 0xaa) {
        for (unsigned j = 0; j < kSector; ++j) {
          const auto low = swap_two(data[j % 86] >> (2u * (j / 86u)));
          result[order[sector] * kSector + j] = static_cast<Byte>((data[86 + j] << 2) | low);
        }
        found |= static_cast<std::uint16_t>(1u << sector);
      }
      sector = 16;
    }
  }
  return found;
}

std::uint32_t woz_crc(std::span<const Byte> data) {
  std::uint32_t crc = 0xffffffff;
  for (const auto byte : data) {
    crc ^= byte;
    for (unsigned i = 0; i < 8; ++i) {
      crc = (crc >> 1) ^ ((crc & 1) != 0 ? 0xedb88320 : 0);
    }
  }
  return ~crc;
}

std::uint32_t read_le(std::span<const Byte> data, std::size_t start, unsigned count) {
  if (start > data.size() || count > data.size() - start)
    throw std::runtime_error("Truncated WOZ data");
  std::uint32_t value = 0;
  for (unsigned i = 0; i < count; ++i)
    value |= std::uint32_t(data[start + i]) << (i * 8);
  return value;
}

std::uint32_t read_be(std::span<const Byte> data, std::size_t start) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    value = (value << 8) | data[start + i];
  }
  return value;
}

// DiskCopy 4.2 puts an 84-byte header in front of the sectors: the disk's name, then the lengths of the data and of the
// tags that follow it, and their checksums.
constexpr std::size_t kDiskCopyHeader = 84;
constexpr std::size_t kSonyBlocks = 800;

// Its data checksum adds each big-endian word and rotates the sum right by one. `file` starts at the header.
void write_disk_copy_checksum(std::span<Byte> file) {
  const std::size_t length = read_be(file, 64);
  std::uint32_t sum = 0;
  for (std::size_t at = kDiskCopyHeader; at < kDiskCopyHeader + length; at += 2) {
    sum += (static_cast<std::uint32_t>(file[at]) << 8) | file[at + 1];
    sum = (sum >> 1) | (sum << 31);
  }
  for (std::size_t i = 0; i < 4; ++i) {
    file[72 + i] = static_cast<Byte>(sum >> (24 - 8 * i));
  }
}

} // namespace

Image Image::load(std::span<const Byte> data, std::string_view extension, Medium medium) {
  Image image;
  image.medium_ = medium;
  image.extension_ = extension;
  image.encoding_ = extension;
  image.original_.assign(data.begin(), data.end());
  image.map_.fill(255);
  auto contents = data;
  if (extension == "2mg" || extension == "2img") {
    const auto header = TwoImg::parse(data);
    if (!header) {
      throw std::runtime_error("Not a 2MG image");
    }
    static constexpr std::array<std::string_view, 3> kOrders{"do", "po", "nib"};
    image.encoding_ = kOrders[static_cast<std::size_t>(header->order)];
    image.protected_ = header->write_protected;
    image.data_start_ = header->start;
    contents = data.subspan(header->start, header->length);
  }
  if (extension == "woz") {
    image.load_woz(data);
  } else if (extension == "a2r" || is_a2r(data)) {
    image.load_a2r(data);
  } else if (medium == Medium::Inch35) {
    image.load_35(contents);
  } else {
    image.load_sectors(contents);
  }
  image.dirty_.resize(image.tracks_.size());
  return image;
}

// Applesauce's flux, one revolution of each track in cells of the usual length. Of several captures of a track, the
// one put right by hand, else the first.
void Image::load_a2r(std::span<const Byte> data) {
  constexpr std::uint32_t kCell525 = 4'000'000; // picoseconds
  constexpr std::uint32_t kCell35 = 2'000'000;
  constexpr Byte kNoTrack = 255;
  const bool small = medium_ == Medium::Inch35;
  const A2rImage source = parse_a2r(data);
  if (source.drive != (small ? A2rImage::kDriveApple35 : A2rImage::kDrive525)) {
    throw std::runtime_error(small ? "The A2R image isn't of a 3.5-inch Apple disk"
                                   : "The A2R image isn't of a 5.25-inch disk");
  }
  protected_ = true; // flux isn't written back
  encoding_ = "a2r";
  bit_time_ = small ? 16 : 32;
  tracks_.resize(160);
  for (std::size_t place = 0; place < tracks_.size(); ++place) {
    const A2rCapture* chosen = nullptr;
    for (const auto& capture : source.captures) {
      if (capture.location != static_cast<int>(place) || capture.kind == A2rCapture::Kind::kBits ||
          capture.flux.empty()) {
        continue;
      }
      if (chosen == nullptr || capture.kind == A2rCapture::Kind::kSolved) {
        chosen = &capture;
      }
    }
    if (chosen == nullptr) {
      continue;
    }
    auto cells = a2r_revolution(*chosen, small ? kCell35 : kCell525);
    if (cells.count == 0) {
      continue;
    }
    tracks_[place].bytes = std::move(cells.bits);
    tracks_[place].cells = cells.count;
    map_[place] = static_cast<Byte>(place);
    cylinders_ = std::max(cylinders_, static_cast<unsigned>(place) / (small ? 2 : 4) + 1);
    sides_ = small && place % 2 == 1 ? 2 : sides_;
  }
  if (cylinders_ == 0) {
    throw std::runtime_error("The A2R image holds no track's flux");
  }
  if (!small) { // the head a quarter track beside a track still reads it
    const auto captured = map_;
    for (std::size_t place = 0; place < map_.size(); ++place) {
      if (captured[place] == kNoTrack && place > 0 && captured[place - 1] != kNoTrack) {
        map_[place] = captured[place - 1];
      } else if (captured[place] == kNoTrack && place + 1 < map_.size() && captured[place + 1] != kNoTrack) {
        map_[place] = captured[place + 1];
      }
    }
  }
}

void Image::load_woz(std::span<const Byte> data) {
  if (data.size() < 12 ||
      (std::string_view(reinterpret_cast<const char*>(data.data()), 4) != "WOZ1" &&
       std::string_view(reinterpret_cast<const char*>(data.data()), 4) != "WOZ2") ||
      read_le(data, 4, 4) != 0x0a0d0aff) {
    throw std::runtime_error("Invalid WOZ header");
  }
  const auto crc = read_le(data, 8, 4);
  if (crc != 0 && crc != woz_crc(data.subspan(12)))
    throw std::runtime_error("WOZ checksum mismatch");
  const bool version2 = data[3] == '2';
  std::span<const Byte> info, map, tracks;
  for (std::size_t offset = 12; offset < data.size();) {
    const auto size = read_le(data, offset + 4, 4);
    const auto id = std::string_view(reinterpret_cast<const char*>(data.data() + offset), 4);
    offset += 8;
    if (size > data.size() - offset)
      throw std::runtime_error("Truncated WOZ chunk");
    if (id == "INFO")
      info = data.subspan(offset, size);
    if (id == "TMAP")
      map = data.subspan(offset, size);
    if (id == "TRKS")
      tracks = data.subspan(offset, size);
    if (id == "FLUX")
      throw std::runtime_error("WOZ flux timing tracks are unsupported");
    offset += size;
  }
  if (info.size() < 60 || map.size() != map_.size() || tracks.empty()) {
    throw std::runtime_error("WOZ image requires INFO, TMAP and TRKS chunks");
  }
  const bool small = medium_ == Medium::Inch35;
  if (info[1] != (small ? 2 : 1)) {
    throw std::runtime_error(small ? "WOZ image requires 3.5-inch media" : "WOZ image requires 5.25-inch media");
  }
  sides_ = small && info[37] == 2 ? 2 : 1;
  std::copy(map.begin(), map.end(), map_.begin());
  protected_ = info[2] != 0;
  bit_time_ = version2 && info[39] != 0 ? info[39] : (small ? 16 : 32);
  tracks_.resize(160);
  woz_offsets_.resize(160);
  for (unsigned q = 0; q < map.size(); ++q) {
    const unsigned index = map[q];
    if (index == 255)
      continue;
    if (index >= tracks_.size())
      throw std::runtime_error("WOZ TMAP index out of range");
    cylinders_ = std::max(cylinders_, q / (small ? 2 : 4) + 1);
    auto& track = tracks_[index];
    if (track.cells != 0)
      continue;
    if (version2) {
      const auto block = read_le(tracks, index * 8, 2);
      const auto block_count = read_le(tracks, index * 8 + 2, 2);
      track.cells = read_le(tracks, index * 8 + 4, 4);
      const auto first = block * 512;
      const auto length = block_count * 512;
      if (block < 3 || first > data.size() || length > data.size() - first || track.cells == 0 ||
          track.cells > length * 8) {
        throw std::runtime_error("Invalid WOZ2 track");
      }
      const auto part = data.subspan(first, (track.cells + 7) / 8);
      track.bytes.assign(part.begin(), part.end());
      woz_offsets_[index] = first;
    } else {
      const auto first = index * 6656;
      const auto length = read_le(tracks, first + 6646, 2);
      track.cells = read_le(tracks, first + 6648, 2);
      if (length > 6646 || track.cells == 0 || track.cells > length * 8) {
        throw std::runtime_error("Invalid WOZ1 track");
      }
      const auto part = tracks.subspan(first, length);
      track.bytes.assign(part.begin(), part.end());
      woz_offsets_[index] = static_cast<std::size_t>(part.data() - data.data());
    }
  }
}

void Image::load_sectors(std::span<const Byte> data) {
  const bool nib = encoding_ == "nib";
  const auto order = sector_order(encoding_);
  const auto size = nib ? kNibTrack : static_cast<unsigned>(order.size()) * kSector;
  const bool known = nib || encoding_ == "dsk" || encoding_ == "do" || encoding_ == "po" || encoding_ == "laser2001";
  if (!known || data.size() % size != 0 || data.size() / size < 35 || data.size() / size > 40) {
    throw std::runtime_error("Expected a 35–40 track Apple 16-sector or NIB image");
  }
  if (!nib && encoding_ != "laser2001") {
    encoding_ = real_order(data, encoding_);
  }
  cylinders_ = static_cast<unsigned>(data.size() / size);
  for (unsigned i = 0; i < cylinders_; ++i) {
    tracks_.push_back(encode(i));
    for (unsigned q = i * 4; q < std::min((i + 1) * 4, 160u); ++q) {
      map_[q] = static_cast<Byte>(q % 4 == 3 && i + 1 < cylinders_ ? i + 1 : i);
    }
  }
}

void Image::load_35(std::span<const Byte> data) {
  constexpr std::size_t kSide = kSonyBlocks * kSonySectorSize;
  if (data.size() > kDiskCopyHeader && data[82] == 1 && data[83] == 0 && data[0] < 64) {
    const std::size_t length = read_be(data, 64);
    if ((length == kSide || length == kSide * 2) && length <= data.size() - kDiskCopyHeader) {
      data_start_ += kDiskCopyHeader;
      data = data.subspan(kDiskCopyHeader, length);
      disk_copy_ = true;
    }
  }
  if (data.size() != kSide && data.size() != kSide * 2) {
    throw std::runtime_error("Expected a 400K or 800K image of a 3.5-inch disk");
  }
  encoding_ = "sony";
  bit_time_ = 16;
  cylinders_ = kSonyCylinders;
  sides_ = data.size() == kSide ? 1 : 2;
  for (unsigned index = 0; index < cylinders_ * sides_; ++index) {
    tracks_.push_back(encode(index));
    map_[sides_ == 1 ? index * 2 : index] = static_cast<Byte>(index);
  }
}

std::span<const Byte> Image::track_data(std::size_t index) const {
  const auto data = std::span(original_).subspan(data_start_);
  if (encoding_ == "sony") {
    const auto cylinder = static_cast<unsigned>(index / sides_);
    const auto side = static_cast<unsigned>(index % sides_);
    return data.subspan(std::size_t{sony_first_block(cylinder, side, sides_)} * kSonySectorSize,
                        std::size_t{sony_sectors(cylinder)} * kSonySectorSize);
  }
  const std::size_t size = encoding_ == "nib" ? kNibTrack : sector_order(encoding_).size() * kSector;
  return data.subspan(index * size, size);
}

Track Image::encode(std::size_t index) const {
  const auto data = track_data(index);
  if (encoding_ == "sony") {
    return encode_sony_track(data, static_cast<unsigned>(index / sides_), static_cast<unsigned>(index % sides_), sides_);
  }
  if (encoding_ == "nib") {
    return {{data.begin(), data.end()}, static_cast<std::uint32_t>(data.size() * 8)};
  }
  if (encoding_ == "laser2001") {
    // A file of zeros is a new disk, which has no sectors. Laser DOS would read them as a disk of none a track, and
    // format it so.
    const bool blank = std::ranges::all_of(original_, [](Byte byte) { return byte == 0; });
    return encode_track(data, static_cast<unsigned>(index), blank ? std::span<const Byte>{} : sector_order(encoding_),
                        kLaserCells);
  }
  return encode_track(data, static_cast<unsigned>(index), sector_order(encoding_), kAppleCells);
}

bool Image::decode(std::size_t index, std::span<Byte> file) const {
  const auto place = track_data(index);
  const auto target = file.subspan(static_cast<std::size_t>(place.data() - original_.data()), place.size());
  if (encoding_ == "sony") {
    return decode_sony_track(tracks_[index], target, static_cast<unsigned>(index / sides_),
                             static_cast<unsigned>(index % sides_));
  }
  if (encoding_ == "nib") {
    std::copy(tracks_[index].bytes.begin(), tracks_[index].bytes.end(), target.begin());
    return true;
  }
  const auto order = sector_order(encoding_);
  return decode_track(tracks_[index], target, static_cast<unsigned>(index), order) == (1u << order.size()) - 1;
}

std::optional<std::size_t> Image::track_number(unsigned quarter_track) const {
  const auto index = map_[std::min<std::size_t>(quarter_track, map_.size() - 1)];
  return index < tracks_.size() ? std::optional<std::size_t>(index) : std::nullopt;
}

const Track* Image::track(unsigned quarter_track) const {
  const auto index = track_number(quarter_track);
  return index ? &tracks_[*index] : nullptr;
}

void Image::write(unsigned quarter_track, std::uint32_t cell, bool value) {
  if (protected_)
    return;
  const auto index = track_number(quarter_track);
  if (index) {
    auto& stream = tracks_[*index];
    if (cell < stream.cells && stream.bit(cell) != value) {
      stream.set(cell, value);
      dirty_[*index] = true;
    }
  }
}

std::optional<std::vector<Byte>> Image::export_image() const {
  if (std::none_of(dirty_.begin(), dirty_.end(), [](bool dirty) { return dirty; }))
    return std::nullopt;
  auto result = original_;
  for (unsigned i = 0; i < tracks_.size(); ++i) {
    if (!dirty_[i])
      continue;
    if (extension_ == "woz") {
      std::copy(tracks_[i].bytes.begin(), tracks_[i].bytes.end(), result.begin() + woz_offsets_[i]);
    } else if (!decode(i, result)) {
      // A sector image cannot represent an incomplete format or a missing sector.
      return std::nullopt;
    }
  }
  if (disk_copy_) {
    write_disk_copy_checksum(std::span(result).subspan(data_start_ - kDiskCopyHeader));
  }
  if (extension_ == "woz") {
    const auto crc = woz_crc(std::span(result).subspan(12));
    for (unsigned i = 0; i < 4; ++i)
      result[8 + i] = static_cast<Byte>(crc >> (i * 8));
  }
  return result;
}

Image::Sectors Image::sectors() const {
  Sectors out;
  if (medium_ == Medium::Inch35) {
    out.bytes.resize(kSonyBlocks * kSonySectorSize * sides_);
    for (unsigned cylinder = 0; cylinder < kSonyCylinders; ++cylinder) {
      for (unsigned side = 0; side < sides_; ++side) {
        const auto place = std::span(out.bytes)
                               .subspan(std::size_t{sony_first_block(cylinder, side, sides_)} * kSonySectorSize,
                                        std::size_t{sony_sectors(cylinder)} * kSonySectorSize);
        const auto* t = track(cylinder * 2 + side);
        out.whole = t != nullptr && decode_sony_track(*t, place, cylinder, side) && out.whole;
      }
    }
    return out;
  }
  const unsigned cylinders = std::clamp(cylinders_, 35u, 40u);
  out.bytes.resize(std::size_t{cylinders} * kDos.size() * kSector);
  for (unsigned cylinder = 0; cylinder < cylinders; ++cylinder) {
    const auto place = std::span(out.bytes).subspan(std::size_t{cylinder} * kDos.size() * kSector, kDos.size() * kSector);
    const auto* t = track(cylinder * 4);
    out.whole = t != nullptr && decode_track(*t, place, cylinder, kDos) == 0xFFFF && out.whole;
  }
  return out;
}

void Image::sync_state(emu::StateArchive& archive) {
  archive.sync("WriteProtected", protected_);
  for (unsigned i = 0; i < tracks_.size(); ++i) {
    bool dirty = dirty_[i];
    archive.sync("Dirty", dirty);
    if (archive.is_reading() && dirty_[i] && !dirty) {
      auto& track = tracks_[i];
      if (extension_ == "woz") {
        std::copy_n(original_.begin() + woz_offsets_[i], track.bytes.size(), track.bytes.begin());
      } else {
        track = encode(i);
      }
    }
    dirty_[i] = dirty;
    if (dirty)
      archive.sync_array("Track", std::span(tracks_[i].bytes));
  }
}

} // namespace vitrine::devices::apple_disk
