// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/pet/media.h"

#include "devices/storage/tape/formats/c64tap/cbm_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <utility>

namespace vitrine::cores::pet {
namespace {

constexpr std::uint32_t kClock = 1'000'000;

std::uint16_t word(std::span<const std::uint8_t> bytes, std::size_t index) {
  return static_cast<std::uint16_t>(bytes[index] | bytes[index + 1] << 8);
}

std::uint32_t long_word(std::span<const std::uint8_t> bytes, std::size_t index) {
  return word(bytes, index) | (static_cast<std::uint32_t>(word(bytes, index + 2)) << 16);
}

std::string extension(std::string_view name) {
  const auto dot = name.rfind('.');
  std::string ext(dot == std::string_view::npos ? "" : name.substr(dot + 1));
  for (auto& c : ext) {
    if (c >= 'A' && c <= 'Z')
      c = static_cast<char>(c + ('a' - 'A'));
  }
  return ext;
}

std::vector<std::uint32_t> t64_pulses(std::span<const std::uint8_t> bytes) {
  if (bytes.size() < 64 || std::memcmp(bytes.data(), "C64", 3) != 0) {
    throw std::runtime_error("Invalid PET T64 header");
  }
  std::vector<std::uint32_t> output;
  const auto count = std::min<std::size_t>(word(bytes, 34), (bytes.size() - 64) / 32);
  for (std::size_t n = 0; n < count; ++n) {
    const auto entry = bytes.subspan(64 + n * 32, 32);
    if (entry[0] != 1)
      continue;
    const auto address = word(entry, 2);
    const auto end = word(entry, 4);
    const auto offset = long_word(entry, 8);
    if (offset >= bytes.size() || end <= address || end - address > bytes.size() - offset) {
      throw std::runtime_error("Invalid PET T64 file extent");
    }
    const std::string_view name(reinterpret_cast<const char*>(entry.data() + 16), 16);
    if (!output.empty())
      output.push_back(2 * kClock);
    const auto pulses = tape_program(name, address, bytes.subspan(offset, end - address));
    output.insert(output.end(), pulses.begin(), pulses.end());
  }
  return output;
}

std::vector<std::uint32_t> pet_tap_pulses(std::span<const std::uint8_t> bytes) {
  // PET TAPs share the Commodore TAP pulse encoding, but use the PET's 1 MHz clock.
  if (bytes.size() < 20 || bytes[12] > 2 || long_word(bytes, 16) > bytes.size() - 20) {
    throw std::runtime_error("Invalid PET TAP header");
  }
  std::vector<std::uint32_t> output;
  const auto end = static_cast<std::size_t>(long_word(bytes, 16)) + 20;
  std::uint32_t first_half = 0;
  for (std::size_t i = 20; i < end;) {
    std::uint32_t length = bytes[i++] * 8;
    if (length == 0 && bytes[12] == 0)
      length = 2048;
    if (length == 0) {
      if (end - i < 3)
        throw std::runtime_error("Truncated PET TAP pulse");
      length = word(bytes, i) | static_cast<std::uint32_t>(bytes[i + 2]) << 16;
      i += 3;
      if (length == 0)
        throw std::runtime_error("Zero-length PET TAP pulse");
    }
    if (bytes[12] == 2 && first_half == 0) {
      first_half = length;
    } else {
      output.push_back(first_half + length);
      first_half = 0;
    }
  }
  if (first_half != 0)
    throw std::runtime_error("Incomplete PET TAP pulse");
  return output;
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
      throw std::runtime_error("Truncated PET disk image");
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

} // namespace

Program read_prg(std::span<const std::uint8_t> bytes, std::string name) {
  if (bytes.size() < 3)
    throw std::runtime_error("PET PRG needs an address and data");
  return {std::move(name), word(bytes, 0), {bytes.begin() + 2, bytes.end()}};
}

static std::vector<devices::TapeBlock> tape_blocks(std::span<const std::uint8_t> bytes, std::string_view name) {
  if (devices::is_wav(bytes))
    return devices::read_wav(bytes);
  if (devices::is_csw(bytes))
    return devices::read_csw(bytes);
  if (extension(name) == "t64")
    return devices::c64_tape_blocks(t64_pulses(bytes), kClock);
  if (bytes.size() >= 20 &&
      (std::memcmp(bytes.data(), "PET-TAPE-RAW", 12) == 0 || (devices::is_c64_tap(bytes) && bytes[13] == 3))) {
    return devices::c64_tape_blocks(pet_tap_pulses(bytes), kClock);
  }
  return devices::read_c64_tap(bytes, kClock);
}

std::vector<std::uint32_t> tape_program(std::string_view name, std::uint16_t address,
                                        std::span<const std::uint8_t> data) {
  namespace cbm = devices::cbm_tape;
  const auto kind = address == 0x0401 ? cbm::FileType::Relocatable : cbm::FileType::Program;
  auto pulses = cbm::encode_file(name, kind, address, data, kClock / 2);
  // Timing centres from the PET BASIC 2 KERNAL's SAVE routine, at 1 MHz.
  for (auto& pulse : pulses) {
    if (pulse == cbm::kShort)
      pulse = 352;
    else if (pulse == cbm::kMedium)
      pulse = 512;
    else if (pulse == cbm::kLong)
      pulse = 680;
  }
  return pulses;
}

static std::uint32_t pulse_cycles(int tstates) {
  return static_cast<std::uint32_t>(std::max<std::int64_t>(1, std::int64_t(tstates) * 2 / 7));
}

TapeImage read_tape(std::span<const std::uint8_t> bytes, std::string_view name, bool accelerated) {
  auto blocks = tape_blocks(bytes, name);
  std::erase_if(blocks, [](const auto& block) { return block.periods.empty(); });
  TapeImage image{std::move(blocks), {0}};
  for (auto& block : image.blocks) {
    // Keep at least 4096 full pilot pulses before the ROM's first countdown. Only recognised
    // Commodore ROM records with explicit alternating edges qualify. All data and gaps are intact.
    constexpr std::size_t keep_periods = 8192;
    if (accelerated && block.type == devices::TapeBlockType::C64RomData && block.periods.size() > keep_periods &&
        block.levels.size() == block.periods.size()) {
      std::size_t pilot = 0;
      while (pilot + 1 < block.periods.size() && !block.levels[pilot] && block.levels[pilot + 1]) {
        const auto cycles = pulse_cycles(block.periods[pilot]) + pulse_cycles(block.periods[pilot + 1]);
        if (cycles < 324 || cycles > 410)
          break;
        pilot += 2;
      }
      if (pilot > keep_periods) {
        const auto skip = static_cast<std::ptrdiff_t>(pilot - keep_periods);
        block.periods.erase(block.periods.begin(), block.periods.begin() + skip);
        block.levels.erase(block.levels.begin(), block.levels.begin() + skip);
      }
    }
    auto end = image.starts.back();
    for (const int period : block.periods)
      end += pulse_cycles(period);
    image.starts.push_back(end);
  }
  return image;
}

void Datasette::seek(std::uint32_t block) {
  block_ = block;
  pulse_ = remaining_ = 0;
  elapsed_ = image_ ? image_->starts[block] : 0;
  level_ = true;
}

bool Datasette::clock() {
  if (remaining_ == 0) {
    if (block_ >= blocks().size())
      return false;
    if (pulse_ == blocks()[block_].periods.size()) {
      seek(block_ + 1);
      if (block_ >= blocks().size())
        return false;
    }
    const auto& block = blocks()[block_];
    level_ = pulse_ < block.levels.size() ? block.levels[pulse_] != 0 : pulse_ == 0 ? !block.initial_level : !level_;
    remaining_ = pulse_cycles(block.periods[pulse_++]);
  }
  --remaining_;
  ++elapsed_;
  return true;
}

void Datasette::sync_state(emu::StateArchive& ar) {
  ar.sync("Block", block_);
  ar.sync("Pulse", pulse_);
  ar.sync("Remaining", remaining_);
  ar.sync("Elapsed", elapsed_);
  ar.sync("Level", level_);
  if (elapsed_ > length() || block_ > blocks().size() ||
      (block_ < blocks().size() && pulse_ > blocks()[block_].periods.size())) {
    throw emu::StateError("Invalid PET tape position");
  }
}

Disk read_disk(std::span<const std::uint8_t> bytes, std::string_view name) {
  const auto ext = extension(name);
  if (ext != "d64" && ext != "d80" && ext != "d82")
    throw std::runtime_error("Unsupported PET disk format");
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
      throw std::runtime_error("Invalid PET disk directory link");
    for (std::size_t at = 0; at < block.size(); at += 32) {
      if ((block[at + 2] & 0x87) != 0x82)
        continue;
      Disk::File file;
      std::copy_n(block.begin() + at + 5, 16, file.name.begin());
      file.bytes = sectors.chain(block[at + 3], block[at + 4]);
      if (file.bytes.empty())
        continue;
      std::array<std::uint8_t, 23> line{};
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
  return disk;
}

void IeeeDrive::mount(const Disk* disk) {
  *this = {};
  disk_ = disk;
}

void IeeeDrive::command(std::uint8_t byte) {
  if (byte == 0x28 || byte == 0x48) {
    listening_ = byte == 0x28;
    talking_ = !listening_;
  } else if (byte == 0x3f) {
    listening_ = opening_ = false;
  } else if (byte == 0x5f) {
    talking_ = false;
  } else if ((listening_ || talking_) && (byte & 0xf0) >= 0x60) {
    channel_ = byte & 15;
    if (listening_) {
      opening_ = (byte & 0xf0) == 0xf0;
      if (opening_ || (byte & 0xf0) == 0xe0)
        channels_[channel_].length = 0;
    }
  }
}

void IeeeDrive::start_talk() {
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
  const auto status = write_protect_error_ ? kProtected : file_missing_ ? kMissing : kSuccess;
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
  ar.section("ieee488", 1, [&] {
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
        throw emu::StateError("Invalid PET drive channel name");
    }
    ar.sync("Channel", channel_);
    if (channel_ >= channels_.size())
      throw emu::StateError("Invalid PET drive channel");
    ar.sync("Listening", listening_);
    ar.sync("Talking", talking_);
    ar.sync("Opening", opening_);
    ar.sync("Latched", latched_);
    ar.sync("Sending", sending_);
    ar.sync("Offset", offset_);
    ar.sync("File", file_);
    ar.sync("FileMissing", file_missing_);
    ar.sync("WriteProtected", write_protect_error_);
  });
}

} // namespace vitrine::cores::pet