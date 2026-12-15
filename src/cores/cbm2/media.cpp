// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Commodore DOS disk images (D64, D80 and D82: the 2031/1541, 8050 and 8250 geometries) and device 8 on
// the IEEE-488 bus at the DOS level, adapted from the PET core's implementation (cores/pet/media.*).

#include "cores/cbm2/media.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <utility>

namespace vitrine::cores::cbm2 {
namespace {

std::uint16_t word(std::span<const std::uint8_t> bytes, std::size_t index) {
  return static_cast<std::uint16_t>(bytes[index] | bytes[index + 1] << 8);
}

std::string extension(std::string_view name) {
  const auto dot = name.rfind('.');
  std::string ext(dot == std::string_view::npos ? "" : name.substr(dot + 1));
  for (auto& c : ext) {
    if (c >= 'A' && c <= 'Z') {
      c = static_cast<char>(c + ('a' - 'A'));
    }
  }
  return ext;
}

class Sectors {
public:
  Sectors(std::span<const std::uint8_t> bytes, std::string_view ext) : bytes_(bytes) {
    const bool gcr = ext == "d64";
    const int one_side = gcr ? (bytes.size() >= 205312 ? 42 : bytes.size() >= 196608 ? 40 : 35) : 77;
    const int tracks = ext == "d82" ? 154 : one_side;
    for (int t = 0; t < tracks; ++t) {
      const int side_track = t % one_side;
      const int sectors = gcr ? (t < 17   ? 21
                                 : t < 24 ? 19
                                 : t < 30 ? 18
                                          : 17)
                              : (side_track < 39   ? 29
                                 : side_track < 53 ? 27
                                 : side_track < 64 ? 25
                                                   : 23);
      offsets_.push_back(offsets_.back() + sectors);
    }
    const auto size = offsets_.back() * 256;
    if (bytes.size() < size)
      throw std::runtime_error("Truncated CBM-II disk image");
  }

  [[nodiscard]] int tracks() const { return static_cast<int>(offsets_.size()) - 1; }
  [[nodiscard]] int sectors(int track) const {
    return track >= 1 && track <= tracks() ? static_cast<int>(offsets_[track] - offsets_[track - 1]) : 0;
  }
  // the block's byte offset in the image, or -1
  [[nodiscard]] std::ptrdiff_t offset(int track, int sector) const {
    if (sector < 0 || sector >= sectors(track))
      return -1;
    return static_cast<std::ptrdiff_t>((offsets_[track - 1] + static_cast<std::size_t>(sector)) * 256);
  }

  [[nodiscard]] std::span<const std::uint8_t> get(int track, int sector) const {
    if (track < 1 || static_cast<std::size_t>(track) >= offsets_.size() || sector < 0)
      return {};
    const auto index = offsets_[track - 1] + static_cast<std::size_t>(sector);
    if (index >= offsets_[track])
      return {};
    return bytes_.subspan(index * 256, 256);
  }

  [[nodiscard]] std::vector<std::uint8_t> chain(int track, int sector) const {
    std::vector<std::uint8_t> output;
    for (std::size_t left = offsets_.back(); track != 0 && left != 0; --left) {
      const auto block = get(track, sector);
      if (block.empty())
        return {};
      track = block[0];
      sector = block[1];
      const int size = track == 0 ? std::max(0, sector - 1) : 254;
      output.insert(output.end(), block.begin() + 2, block.begin() + 2 + size);
    }
    if (track != 0)
      return {};
    return output;
  }

private:
  std::span<const std::uint8_t> bytes_;
  std::vector<std::size_t> offsets_{0};
};

void directory_line(std::vector<std::uint8_t>& bytes, unsigned number, std::span<const std::uint8_t> text) {
  const auto next = static_cast<unsigned>(0x0401 + bytes.size() - 2 + text.size() + 5);
  for (const auto value : {next, number}) {
    bytes.push_back(static_cast<std::uint8_t>(value));
    bytes.push_back(static_cast<std::uint8_t>(value >> 8));
  }
  bytes.insert(bytes.end(), text.begin(), text.end());
  bytes.push_back(0);
}

bool matches(std::span<const std::uint8_t> pattern, const Disk::File& file) {
  std::size_t i = 0;
  for (const auto c : pattern) {
    if (c == '*' || c == ',')
      return true;
    if (i >= file.name.size() || (c != '?' && c != file.name[i]))
      return false;
    ++i;
  }
  return i == file.name.size() || file.name[i] == 0xa0;
}

constexpr std::string_view kSuccess = "00, OK,00,00\r";
constexpr std::string_view kMissing = "62, FILE NOT FOUND,00,00\r";
constexpr std::string_view kProtected = "26, WRITE PROTECT ON,00,00\r";
constexpr std::string_view kExists = "63,FILE EXISTS,00,00\r";
constexpr std::string_view kFull = "72,DISK FULL,00,00\r";

// The BAM entry for a track: its free count, then one bit a sector (set: free). D64: at 18/0, four bytes a track
// from offset 4. D80/D82: blocks at 38/0, 38/3 (and 38/6, 38/9 on the D82) of fifty tracks each, five bytes a track
// from offset 6.
std::ptrdiff_t bam_entry(const Sectors& sectors, std::string_view ext, int track) {
  if (ext == "d64") {
    return track <= 35 ? sectors.offset(18, 0) + 4 + 4 * (track - 1) : -1;
  }
  const int block = (track - 1) / 50;
  if (block > 3)
    return -1;
  return sectors.offset(38, block * 3) + 6 + 5 * ((track - 1) % 50);
}

bool sector_free(const std::vector<std::uint8_t>& image, std::ptrdiff_t entry, int sector) {
  return (image[static_cast<std::size_t>(entry + 1 + sector / 8)] & (1 << (sector % 8))) != 0;
}

void set_sector(std::vector<std::uint8_t>& image, std::ptrdiff_t entry, int sector, bool free) {
  auto& bits = image[static_cast<std::size_t>(entry + 1 + sector / 8)];
  const auto mask = static_cast<std::uint8_t>(1 << (sector % 8));
  if (free != ((bits & mask) != 0)) {
    bits = static_cast<std::uint8_t>(free ? bits | mask : bits & ~mask);
    auto& count = image[static_cast<std::size_t>(entry)];
    count = static_cast<std::uint8_t>(free ? count + 1 : count - 1);
  }
}

} // namespace

Disk read_disk(std::span<const std::uint8_t> bytes, std::string_view name) {
  const auto ext = extension(name);
  if (ext != "d64" && ext != "d80" && ext != "d82")
    throw std::runtime_error("Unsupported CBM-II disk format");
  const Sectors sectors(bytes, ext);
  const int directory_track = ext == "d64" ? 18 : 39;
  const auto header = sectors.get(directory_track, 0);
  const int title_offset = ext == "d64" ? 0x90 : 6;
  Disk disk;
  disk.directory = {1, 4};
  std::array<std::uint8_t, 19> title{};
  title[0] = 0x12;
  title[1] = '"';
  std::copy_n(header.begin() + title_offset, 16, title.begin() + 2);
  std::replace(title.begin(), title.end(), std::uint8_t{0xa0}, std::uint8_t{' '});
  title[18] = '"';
  directory_line(disk.directory, 0, title);

  int track = header[0], sector = header[1];
  // IEEE double-density and quad-density disks have the directory at 39/1.
  if (ext != "d64") {
    track = directory_track;
    sector = 1;
  }
  for (int guard = 0; track != 0 && guard < 256; ++guard) {
    const auto block = sectors.get(track, sector);
    if (block.empty())
      throw std::runtime_error("Invalid CBM-II disk directory link");
    for (std::size_t at = 0; at < block.size(); at += 32) {
      if ((block[at + 2] & 0x87) != 0x82)
        continue;
      Disk::File file;
      std::copy_n(block.begin() + at + 5, 16, file.name.begin());
      file.bytes = sectors.chain(block[at + 3], block[at + 4]);
      if (file.bytes.empty())
        continue;
      std::array<std::uint8_t, 23> line{};
      line.fill(' ');
      line[0] = '"';
      std::ranges::copy(file.name, line.begin() + 1);
      const auto padding = std::ranges::find(line.begin() + 1, line.begin() + 17, 0xa0);
      std::replace(line.begin(), line.end(), std::uint8_t{0xa0}, std::uint8_t{' '});
      *padding = '"';
      std::copy_n(" PRG ", 5, line.begin() + 18);
      directory_line(disk.directory, word(block, at + 30), line);
      disk.files.push_back(std::move(file));
    }
    track = block[0];
    sector = block[1];
  }
  disk.directory.insert(disk.directory.end(), {0, 0});
  disk.image.assign(bytes.begin(), bytes.end());
  disk.original = disk.image;
  disk.ext = ext;
  return disk;
}

bool save_file(Disk& disk, std::span<const std::uint8_t> name, std::span<const std::uint8_t> data, bool replace) {
  auto image = disk.image;
  const Sectors sectors(image, disk.ext);
  const bool d64 = disk.ext == "d64";
  const int dir_track = d64 ? 18 : 39;
  const int bam_tracks = d64 ? std::min(35, sectors.tracks()) : sectors.tracks();
  std::array<std::uint8_t, 16> padded{};
  padded.fill(0xA0);
  std::copy_n(name.begin(), std::min<std::size_t>(name.size(), 16), padded.begin());
  const auto block_at = [&](int t, int s) { return image.begin() + sectors.offset(t, s); };

  // the directory's entries, and the one of this name
  struct Slot {
    int track, sector, at;
  };
  std::vector<Slot> slots;
  std::optional<Slot> existing, free_slot;
  int last_t = dir_track, last_s = 1;
  for (int t = dir_track, s = 1, guard = 0; t != 0 && guard < 256; ++guard) {
    if (sectors.offset(t, s) < 0)
      return false;
    const auto b = block_at(t, s);
    for (int at = 0; at < 256; at += 32) {
      const Slot slot{t, s, at};
      const auto type = b[at + 2];
      if ((type & 0x07) == 0 && !free_slot) {
        free_slot = slot;
      } else if ((type & 0x87) == 0x82 && std::equal(padded.begin(), padded.end(), b + at + 5)) {
        existing = slot;
      }
    }
    last_t = t;
    last_s = s;
    t = b[0];
    s = b[1];
  }
  if (existing && !replace)
    return false;
  if (existing) {
    // scratch it: its blocks back to the BAM, its entry free
    const auto e = block_at(existing->track, existing->sector) + existing->at;
    for (int t = e[3], s = e[4], guard = 0; t != 0 && guard < 4096; ++guard) {
      const auto entry = bam_entry(sectors, disk.ext, t);
      if (entry < 0 || sectors.offset(t, s) < 0)
        break;
      set_sector(image, entry, s, true);
      const auto b = block_at(t, s);
      t = b[0];
      s = b[1];
    }
    e[2] = 0;
    free_slot = existing;  // the new file takes the scratched one's entry
  }

  // the tracks in the DOS's order: from the directory outward, below it first
  std::vector<int> order;
  for (int t = dir_track - 1; t >= 1; --t)
    if (d64 || t != 38)
      order.push_back(t);
  for (int t = dir_track + 1; t <= bam_tracks; ++t)
    order.push_back(t);
  const int interleave = d64 ? 10 : 1;
  int previous = -interleave;
  const auto allocate = [&](std::span<const int> tracks) -> std::optional<std::pair<int, int>> {
    for (const int t : tracks) {
      const auto entry = bam_entry(sectors, disk.ext, t);
      if (entry < 0 || image[static_cast<std::size_t>(entry)] == 0)
        continue;
      const int n = sectors.sectors(t);
      for (int k = 0; k < n; ++k) {
        const int s = (previous + interleave + k) % n;
        if (sector_free(image, entry, s)) {
          set_sector(image, entry, s, false);
          previous = s;
          return std::pair{t, s};
        }
      }
      previous = -interleave;
    }
    return std::nullopt;
  };

  // a new directory block if every entry is taken
  if (!free_slot) {
    const std::array<int, 1> dir{dir_track};
    const auto block = allocate(dir);
    if (!block)
      return false;
    const auto last = block_at(last_t, last_s);
    last[0] = static_cast<std::uint8_t>(block->first);
    last[1] = static_cast<std::uint8_t>(block->second);
    const auto b = block_at(block->first, block->second);
    std::fill(b, b + 256, std::uint8_t{0});
    b[1] = 0xFF;
    free_slot = Slot{block->first, block->second, 0};
    previous = -interleave;
  }

  // the file's blocks: 254 bytes each after the link
  const std::size_t blocks = std::max<std::size_t>(1, (data.size() + 253) / 254);
  std::vector<std::pair<int, int>> chain;
  for (std::size_t i = 0; i < blocks; ++i) {
    const auto block = allocate(order);
    if (!block)
      return false;  // full: `image` is a copy, the disk is untouched
    chain.push_back(*block);
  }
  for (std::size_t i = 0; i < blocks; ++i) {
    const auto b = block_at(chain[i].first, chain[i].second);
    std::fill(b, b + 256, std::uint8_t{0});
    const std::size_t from = i * 254, n = std::min<std::size_t>(254, data.size() - std::min(from, data.size()));
    std::copy_n(data.begin() + static_cast<std::ptrdiff_t>(from), n, b + 2);
    if (i + 1 < blocks) {
      b[0] = static_cast<std::uint8_t>(chain[i + 1].first);
      b[1] = static_cast<std::uint8_t>(chain[i + 1].second);
    } else {
      b[0] = 0;
      b[1] = static_cast<std::uint8_t>(n + 1);
    }
  }
  const auto e = block_at(free_slot->track, free_slot->sector) + free_slot->at;
  std::fill(e + 2, e + 32, std::uint8_t{0});
  e[2] = 0x82;  // PRG, closed
  e[3] = static_cast<std::uint8_t>(chain.front().first);
  e[4] = static_cast<std::uint8_t>(chain.front().second);
  std::copy(padded.begin(), padded.end(), e + 5);
  e[30] = static_cast<std::uint8_t>(blocks);
  e[31] = static_cast<std::uint8_t>(blocks >> 8);

  auto updated = read_disk(image, "disk." + disk.ext);
  updated.original = std::move(disk.original);
  updated.changed = true;
  disk = std::move(updated);
  return true;
}

void IeeeDrive::mount(Disk* disk) {
  *this = {};
  disk_ = disk;
}

void IeeeDrive::command(std::uint8_t byte) {
  if (byte == 0x28 || byte == 0x48) {
    listening_ = byte == 0x28;
    talking_ = !listening_;
  } else if (byte == 0x3f) {
    if (opening_)
      open_finished();
    listening_ = opening_ = false;
  } else if (byte == 0x5f) {
    talking_ = false;
  } else if ((listening_ || talking_) && (byte & 0xf0) >= 0x60) {
    const std::uint8_t new_channel = byte & 15;
    if (new_channel != channel_) {
      talk_started_ = false;
    }
    channel_ = new_channel;
    if (listening_) {
      opening_ = (byte & 0xf0) == 0xf0;
      if ((byte & 0xf0) == 0xe0)
        close_channel(channel_);
      if (opening_ || (byte & 0xf0) == 0xe0)
        channels_[channel_].length = 0;
    }
  }
}

// An OPEN's name is in: a write if the channel is 1 (SAVE's) or the name says ",W"; "@" replaces, "0:" is the drive.
void IeeeDrive::open_finished() {
  talk_started_ = false;
  if (channel_ == 15 || channel_ == 0)
    return;
  const auto& channel = channels_[channel_];
  std::vector<std::uint8_t> name(channel.name.begin(), channel.name.begin() + channel.length);
  const auto comma = std::ranges::find(name, std::uint8_t{','});
  const bool write = channel_ == 1 || (comma != name.end() && std::ranges::find(comma, name.end(), 'W') != name.end());
  if (!write)
    return;
  name.erase(comma, name.end());
  bool replace = false;
  if (!name.empty() && name.front() == '@') {
    replace = true;
    name.erase(name.begin());
  }
  if (name.size() >= 2 && name[1] == ':')
    name.erase(name.begin(), name.begin() + 2);
  write_channel_ = channel_;
  write_name_ = std::move(name);
  write_replace_ = replace;
  write_data_.clear();
  exists_error_ = full_error_ = file_missing_ = write_protect_error_ = false;
}

void IeeeDrive::close_channel(std::uint8_t channel) {
  talk_started_ = false;
  if (channel != write_channel_ || !disk_)
    return;
  write_channel_ = 0xFF;
  const bool taken = std::ranges::any_of(disk_->files, [&](const Disk::File& f) {
    std::array<std::uint8_t, 16> padded{};
    padded.fill(0xA0);
    std::copy_n(write_name_.begin(), std::min<std::size_t>(write_name_.size(), 16), padded.begin());
    return f.name == padded;
  });
  if (taken && !write_replace_) {
    exists_error_ = true;
  } else if (!save_file(*disk_, write_name_, write_data_, write_replace_)) {
    full_error_ = true;
  }
  write_data_.clear();
}

void IeeeDrive::start_talk() {
  if (talk_started_ && channel_ != 15) {
    return;
  }
  talk_started_ = true;
  offset_ = 0;
  if (channel_ == 15) {
    file_ = -1;
    return;
  }
  const auto& channel = channels_[channel_];
  auto name = std::span(channel.name).first(channel.length);
  if (name.size() >= 2 && name[1] == ':')
    name = name.subspan(2);
  if (!name.empty() && name.front() == '$') {
    file_ = -2;
    return;
  }
  const auto found = std::ranges::find_if(
      disk_->files, [name](const Disk::File& file) { return name.empty() || matches(name, file); });
  file_missing_ = found == disk_->files.end();
  write_protect_error_ = false;
  file_ = file_missing_ ? -3 : static_cast<std::int32_t>(found - disk_->files.begin());
}

std::span<const std::uint8_t> IeeeDrive::transfer() const {
  if (file_ == -2)
    return disk_->directory;
  if (file_ == -3)
    return {};
  if (file_ >= 0 && static_cast<std::size_t>(file_) < disk_->files.size())
    return disk_->files[file_].bytes;
  const auto status = write_protect_error_ ? kProtected
                     : exists_error_     ? kExists
                     : full_error_       ? kFull
                     : file_missing_     ? kMissing
                                         : kSuccess;
  return {reinterpret_cast<const std::uint8_t*>(status.data()), status.size()};
}

void IeeeDrive::tick(const Lines& host) {
  if (!disk_)
    return;
  if (host.atn != lines_.atn) {
    if (host.atn && talking_)
      start_talk();
    latched_ = sending_ = false;
  }
  lines_ = {};
  lines_.atn = host.atn;
  if (!host.atn || listening_) {
    if (!host.dav && !latched_) {
      latched_ = true;
      if (!host.atn) {
        command(static_cast<std::uint8_t>(~host.data));
      } else if (opening_) {
        auto& channel = channels_[channel_];
        if (channel.length < channel.name.size())
          channel.name[channel.length++] = static_cast<std::uint8_t>(~host.data);
      } else if (channel_ == write_channel_ && write_data_.size() < 0x40000) {
        write_data_.push_back(static_cast<std::uint8_t>(~host.data));  // SAVE's bytes
      }
    } else if (host.dav) {
      latched_ = false;
    }
    lines_.ndac = latched_;
    lines_.nrfd = !latched_;
  } else if (talking_) {
    const auto bytes = transfer();
    if (sending_ && host.ndac) {
      sending_ = false;
      ++offset_;
    } else if (!sending_ && host.nrfd && !host.ndac && offset_ < bytes.size()) {
      sending_ = true;
    }
    if (sending_ && offset_ < bytes.size()) {
      lines_.dav = false;
      lines_.data = static_cast<std::uint8_t>(~bytes[offset_]);
      lines_.eoi = offset_ + 1 < bytes.size();
    }
  }
}

void IeeeDrive::sync_state(emu::StateArchive& ar) {
  ar.section("ieee488", 3, [&] {
    ar.sync("ATN", lines_.atn);
    ar.sync("DAV", lines_.dav);
    ar.sync("NRFD", lines_.nrfd);
    ar.sync("NDAC", lines_.ndac);
    ar.sync("EOI", lines_.eoi);
    ar.sync("DIO", lines_.data);
    for (auto& channel : channels_) {
      ar.sync_array("Name", std::span(channel.name));
      ar.sync("Length", channel.length);
      if (channel.length > channel.name.size())
        throw emu::StateError("Invalid drive channel name");
    }
    ar.sync("Channel", channel_);
    if (channel_ >= channels_.size())
      throw emu::StateError("Invalid drive channel");
    ar.sync("Listening", listening_);
    ar.sync("Talking", talking_);
    if (ar.section_version() >= 3) {
      ar.sync("TalkStarted", talk_started_);
    }
    ar.sync("Opening", opening_);
    ar.sync("Latched", latched_);
    ar.sync("Sending", sending_);
    ar.sync("Offset", offset_);
    ar.sync("File", file_);
    ar.sync("FileMissing", file_missing_);
    ar.sync("WriteProtected", write_protect_error_);
    if (ar.section_version() >= 2) {
      ar.sync("ExistsError", exists_error_);
      ar.sync("FullError", full_error_);
      ar.sync("WriteChannel", write_channel_);
      ar.sync_vector("WriteName", write_name_);
      ar.sync_vector("WriteData", write_data_);
      ar.sync("WriteReplace", write_replace_);
    }
  });
}

} // namespace vitrine::cores::cbm2