// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/quickdisk/quickdisk.h"

#include <algorithm>
#include <array>
#include <cstring>

namespace vitrine::devices {

namespace {

// `.qdf`: a 16-byte header, then the recording window's data bytes.
constexpr std::array<std::uint8_t, 16> kQdfHeader = {'-', 'Q', 'D', ' ', 'f', 'o', 'r', 'm', 'a', 't', '-',
                                                     0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
constexpr std::size_t kQdfDataBytes = 81'920;
// Bits of spiral before and after a `.qdf`'s window (the drive isn't ready over them). The ROMs only need the
// window; a short lead-in keeps the head's start apart from the window's.
constexpr std::uint32_t kQdfLeadIn = 2'048;
constexpr std::uint32_t kQdfLeadOut = 2'048;

// `.qd` (FlashFloppy's src/image/qd.c): "QD" at offset 3 of an 8-byte signature; at 512, the track's header (byte
// offset of the raw cells, their length in bytes, and the read/write window's start and end in bytes, all
// little-endian); the cells least significant bit first, a 1 a flux reversal, 4.917 us apart (two to a data bit).
constexpr std::size_t kQdTrackHeader = 512;
// FlashFloppy's Blank.qd, which blank_quick_disk() rebuilds: its track is 203,417 bytes of cells at 1024, its
// window bytes 12,713 to 177,989.
constexpr std::uint32_t kBlankTrackOffset = 1024;
constexpr std::uint32_t kBlankTrackBytes = 203'417;
constexpr std::uint32_t kBlankWindowStart = 12'713;
constexpr std::uint32_t kBlankWindowEnd = 177'989;

// The MZ's recording, as `.qdf` images hold it: a gap of zero bytes, eight sync characters (&16), the &A5 mark, the
// block, its CRC, six sync characters, then the gap to the next block.
constexpr std::uint8_t kMzSync = 0x16;
constexpr std::uint8_t kMzMark = 0xA5;
constexpr std::size_t kMzLeadGap = 4'825;
constexpr std::size_t kMzBlockGap = 2'800;
// An image of many blocks has shorter gaps so that they all fit. The MZ-1E14's ROM lets 110 ms (1,396 bytes) go by
// after a block before it hunts for the next one's sync, so they can't be shorter than that.
constexpr std::size_t kMzShortestGap = 1'500;

std::uint32_t le32(std::span<const std::uint8_t> data, std::size_t at) {
  return static_cast<std::uint32_t>(data[at]) | (static_cast<std::uint32_t>(data[at + 1]) << 8) |
         (static_cast<std::uint32_t>(data[at + 2]) << 16) | (static_cast<std::uint32_t>(data[at + 3]) << 24);
}

void put_le32(std::vector<std::uint8_t>& data, std::size_t at, std::uint32_t value) {
  for (int i = 0; i < 4; ++i) {
    data[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(value >> (8 * i));
  }
}

// Bytes to bits, each byte least significant bit first (the order the SIO shifts).
std::vector<std::uint8_t> bytes_to_bits(std::span<const std::uint8_t> bytes) {
  std::vector<std::uint8_t> bits;
  bits.reserve(bytes.size() * 8);
  for (const auto byte : bytes) {
    for (int bit = 0; bit < 8; ++bit) {
      bits.push_back(static_cast<std::uint8_t>((byte >> bit) & 1));
    }
  }
  return bits;
}

// MFM: each data bit is a clock cell then a data cell; the clock cell is a 1 only between two zeros.
std::vector<std::uint8_t> mfm_cells(const std::vector<std::uint8_t>& bits) {
  std::vector<std::uint8_t> cells;
  cells.reserve(bits.size() * 2);
  std::uint8_t previous = 0;
  for (const auto bit : bits) {
    cells.push_back(static_cast<std::uint8_t>(previous == 0 && bit == 0 ? 1 : 0));
    cells.push_back(bit);
    previous = bit;
  }
  return cells;
}

// MFM cells to data bits: the phase (which cell of each pair is the data cell) is the one whose clock cells break
// the MFM rule least often over the first part of the track.
std::vector<std::uint8_t> mfm_bits(const std::vector<std::uint8_t>& cells, int& phase) {
  const std::size_t sample = std::min<std::size_t>(cells.size(), 40'000);
  std::array<std::size_t, 2> violations{};
  for (int p = 0; p < 2; ++p) {
    std::uint8_t previous = 0;
    for (std::size_t i = static_cast<std::size_t>(p); i + 1 < sample; i += 2) {
      const std::uint8_t clock = cells[i];
      const std::uint8_t data = cells[i + 1];
      const std::uint8_t expected = previous == 0 && data == 0 ? 1 : 0;
      if (clock != expected) {
        ++violations[static_cast<std::size_t>(p)];
      }
      previous = data;
    }
  }
  phase = violations[1] < violations[0] ? 1 : 0;
  std::vector<std::uint8_t> bits;
  bits.reserve(cells.size() / 2);
  for (std::size_t i = static_cast<std::size_t>(phase); i + 1 < cells.size(); i += 2) {
    bits.push_back(cells[i + 1]);
  }
  return bits;
}

std::optional<QuickDiskImage> read_qd(std::span<const std::uint8_t> data) {
  if (data.size() < kQdTrackHeader + 16) {
    return std::nullopt;
  }
  const std::uint32_t offset = le32(data, kQdTrackHeader);
  const std::uint32_t length = le32(data, kQdTrackHeader + 4);
  const std::uint32_t window_start = le32(data, kQdTrackHeader + 8);
  const std::uint32_t window_end = le32(data, kQdTrackHeader + 12);
  if (offset < kQdTrackHeader + 16 || static_cast<std::size_t>(offset) + length > data.size() || length == 0) {
    return std::nullopt;
  }
  std::vector<std::uint8_t> cells;
  cells.reserve(static_cast<std::size_t>(length) * 8);
  for (std::size_t i = 0; i < length; ++i) {
    for (int bit = 0; bit < 8; ++bit) {
      cells.push_back(static_cast<std::uint8_t>((data[offset + i] >> bit) & 1));
    }
  }
  QuickDiskImage image;
  int phase = 0;
  image.bits = mfm_bits(cells, phase);
  // A byte of cells is four data bits.
  image.window_start = std::min<std::uint32_t>(window_start * 4, static_cast<std::uint32_t>(image.bits.size()));
  image.window_end = std::min<std::uint32_t>(window_end * 4, static_cast<std::uint32_t>(image.bits.size()));
  image.format = QuickDiskImage::Format::kQd;
  image.qd_header.assign(data.begin(), data.begin() + offset);
  image.qd_phase = static_cast<std::uint8_t>(phase);
  return image;
}

QuickDiskImage window_image(std::span<const std::uint8_t> window_bytes, QuickDiskImage::Format format) {
  QuickDiskImage image;
  image.format = format;
  image.bits.assign(kQdfLeadIn, 0);
  const auto window = bytes_to_bits(window_bytes);
  image.bits.insert(image.bits.end(), window.begin(), window.end());
  image.window_start = kQdfLeadIn;
  image.window_end = static_cast<std::uint32_t>(image.bits.size());
  image.bits.insert(image.bits.end(), kQdfLeadOut, 0);
  return image;
}

std::optional<QuickDiskImage> read_qdf(std::span<const std::uint8_t> data) {
  if (data.size() < kQdfHeader.size() + 1024 || std::memcmp(data.data(), "-QD format-", 11) != 0) {
    return std::nullopt;
  }
  std::vector<std::uint8_t> window(data.begin() + static_cast<std::ptrdiff_t>(kQdfHeader.size()), data.end());
  window.resize(std::max(window.size(), kQdfDataBytes), 0);
  return window_image(window, QuickDiskImage::Format::kQdf);
}

// `.mzq`: blocks of 00 16 16 A5, the block, "CRC". The first block is one byte (the number of blocks that follow);
// the others a type byte, a little-endian length and that many bytes. After the last block the file runs on with
// the unused disk's filler; the last block may also lack its "CRC".
std::optional<QuickDiskImage> read_mzq(std::span<const std::uint8_t> data) {
  std::vector<std::vector<std::uint8_t>> recorded;
  std::size_t recorded_bytes = 0;
  std::size_t at = 0;
  bool first = true;
  while (at + 4 <= data.size()) {
    if (data[at] != 0x00 || data[at + 1] != kMzSync || data[at + 2] != kMzSync || data[at + 3] != kMzMark) {
      if (!recorded.empty()) {
        break;  // the rest of the file is the unused disk's filler (&55 &AA...)
      }
      return std::nullopt;
    }
    const std::size_t start = at + 4;
    std::size_t length = 0;
    if (first) {
      length = 1;
    } else {
      if (start + 3 > data.size()) {
        return std::nullopt;
      }
      length = 3 + (static_cast<std::size_t>(data[start + 1]) | (static_cast<std::size_t>(data[start + 2]) << 8));
    }
    if (start + length > data.size()) {
      return std::nullopt;
    }
    // Each block ends in the text "CRC"; the last may not, its file running on with padding instead.
    const bool trailer = start + length + 3 <= data.size() && data[start + length] == 'C' &&
                         data[start + length + 1] == 'R' && data[start + length + 2] == 'C';
    std::vector<std::uint8_t> block{kMzMark};
    block.insert(block.end(), data.begin() + static_cast<std::ptrdiff_t>(start),
                 data.begin() + static_cast<std::ptrdiff_t>(start + length));
    const std::uint16_t crc = quick_disk_crc(block);
    block.insert(block.begin(), 8, kMzSync);
    block.push_back(static_cast<std::uint8_t>(crc));
    block.push_back(static_cast<std::uint8_t>(crc >> 8));
    block.insert(block.end(), 6, kMzSync);
    recorded_bytes += block.size();
    recorded.push_back(std::move(block));
    at = start + length + (trailer ? 3 : 0);
    first = false;
    if (!trailer) {
      break;
    }
  }
  if (recorded.empty() || kMzLeadGap + recorded_bytes + kMzShortestGap * recorded.size() > kQdfDataBytes) {
    return std::nullopt;
  }
  const std::size_t gap = std::min(kMzBlockGap, (kQdfDataBytes - kMzLeadGap - recorded_bytes) / recorded.size());
  std::vector<std::uint8_t> window(kMzLeadGap, 0);
  for (const auto& block : recorded) {
    window.insert(window.end(), block.begin(), block.end());
    window.insert(window.end(), gap, 0);
  }
  window.resize(kQdfDataBytes, 0);
  return window_image(window, QuickDiskImage::Format::kMzq);
}

} // namespace

std::uint16_t quick_disk_crc(std::span<const std::uint8_t> bytes) {
  std::uint16_t crc = 0;
  for (const auto byte : bytes) {
    crc = static_cast<std::uint16_t>(crc ^ byte);
    for (int bit = 0; bit < 8; ++bit) {
      crc = (crc & 1) != 0 ? static_cast<std::uint16_t>((crc >> 1) ^ 0xA001) : static_cast<std::uint16_t>(crc >> 1);
    }
  }
  return crc;
}

std::optional<QuickDiskImage> read_quick_disk(std::span<const std::uint8_t> data, std::string_view extension) {
  if (data.size() >= 8 && data[3] == 'Q' && data[4] == 'D') {
    return read_qd(data);
  }
  if (data.size() >= 11 && std::memcmp(data.data(), "-QD format-", 11) == 0) {
    return read_qdf(data);
  }
  std::string ext(extension);
  std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (ext == "mzq") {
    return read_mzq(data);
  }
  return std::nullopt;
}

std::vector<std::uint8_t> write_quick_disk(const QuickDiskImage& image) {
  if (image.format == QuickDiskImage::Format::kQd && image.qd_header.size() >= kQdTrackHeader + 16) {
    std::vector<std::uint8_t> out = image.qd_header;
    const std::uint32_t offset = le32(out, kQdTrackHeader);
    const std::uint32_t length = le32(out, kQdTrackHeader + 4);
    auto cells = mfm_cells(image.bits);
    if (image.qd_phase == 1) {
      cells.insert(cells.begin(), 0);
    }
    cells.resize(static_cast<std::size_t>(length) * 8, 0);
    out.resize(static_cast<std::size_t>(offset) + length, 0);
    for (std::size_t i = 0; i < length; ++i) {
      std::uint8_t byte = 0;
      for (int bit = 0; bit < 8; ++bit) {
        byte = static_cast<std::uint8_t>(byte | (cells[i * 8 + static_cast<std::size_t>(bit)] << bit));
      }
      out[offset + i] = byte;
    }
    return out;
  }
  // `.qdf` (also for `.mzq` images): the window's bits packed back into bytes.
  std::vector<std::uint8_t> out(kQdfHeader.begin(), kQdfHeader.end());
  const std::size_t first = image.window_start;
  const std::size_t last = std::min<std::size_t>(image.window_end, image.bits.size());
  std::vector<std::uint8_t> window((last - first + 7) / 8, 0);
  for (std::size_t i = first; i < last; ++i) {
    if (image.bits[i] != 0) {
      window[(i - first) / 8] = static_cast<std::uint8_t>(window[(i - first) / 8] | (1 << ((i - first) % 8)));
    }
  }
  window.resize(std::max(window.size(), kQdfDataBytes), 0);
  out.insert(out.end(), window.begin(), window.end());
  return out;
}

std::string quick_disk_extension(const QuickDiskImage& image) {
  return image.format == QuickDiskImage::Format::kQd ? "qd" : "qdf";
}

QuickDiskImage blank_quick_disk() {
  // FlashFloppy's Blank.qd is a track of &11 bytes: a flux reversal every four cells, which reads as alternating
  // data bits. Rebuilt here so no file is needed.
  std::vector<std::uint8_t> raw(kBlankTrackOffset + kBlankTrackBytes, 0);
  raw[3] = 'Q';
  raw[4] = 'D';
  put_le32(raw, kQdTrackHeader, kBlankTrackOffset);
  put_le32(raw, kQdTrackHeader + 4, kBlankTrackBytes);
  put_le32(raw, kQdTrackHeader + 8, kBlankWindowStart);
  put_le32(raw, kQdTrackHeader + 12, kBlankWindowEnd);
  std::fill(raw.begin() + kBlankTrackOffset, raw.end(), 0x11);
  return *read_qd(raw);
}

void QuickDiskDrive::insert(QuickDiskImage image) {
  image_ = std::move(image);
  original_bits_ = image_.bits;
  inserted_ = true;
  dirty_ = false;
  position_ = 0;
}

void QuickDiskDrive::eject() {
  image_ = QuickDiskImage{};
  original_bits_.clear();
  inserted_ = false;
  dirty_ = false;
  position_ = 0;
}

void QuickDiskDrive::set_motor(bool on) {
  if (!on) {
    position_ = 0;
  }
  motor_ = on;
}

bool QuickDiskDrive::ready() const {
  return inserted_ && motor_ && position_ >= image_.window_start && position_ < image_.window_end;
}

bool QuickDiskDrive::step(bool write_gate, bool write_bit) {
  if (!running()) {
    return false;
  }
  const bool bit = image_.bits[position_] != 0;
  if (write_gate && !image_.write_protected) {
    image_.bits[position_] = write_bit ? 1 : 0;
    dirty_ = true;
  }
  ++position_;
  return bit;
}

void QuickDiskDrive::sync_state(emu::StateArchive& ar) {
  ar.section("quickdisk_drive", 1, [&] {
    ar.sync("motor", motor_);
    ar.sync("position", position_);
    ar.sync("dirty", dirty_);
    // A disk that's been written goes into the state, packed eight bits a byte; a clean one is the inserted
    // image's own bits.
    std::vector<std::uint8_t> packed;
    if (dirty_) {
      packed.assign((image_.bits.size() + 7) / 8, 0);
      for (std::size_t i = 0; i < image_.bits.size(); ++i) {
        if (image_.bits[i] != 0) {
          packed[i / 8] = static_cast<std::uint8_t>(packed[i / 8] | (1 << (i % 8)));
        }
      }
    }
    ar.sync_vector("bits", packed);
    if (ar.is_reading()) {
      if (dirty_ && packed.size() * 8 >= image_.bits.size()) {
        for (std::size_t i = 0; i < image_.bits.size(); ++i) {
          image_.bits[i] = static_cast<std::uint8_t>((packed[i / 8] >> (i % 8)) & 1);
        }
      } else if (!dirty_ && original_bits_.size() == image_.bits.size()) {
        image_.bits = original_bits_;
      }
    }
  });
}

void QuickDiskInterface::reset() {
  sio_.reset();
  drive_.set_motor(false);
  bit_clock_ = 0;
  update_lines();
}

void QuickDiskInterface::update_lines() {
  if (drive_.motor() != sio_.dtr(1)) {
    drive_.set_motor(sio_.dtr(1));
  }
  sio_.set_dcd(0, drive_.inserted());
  sio_.set_cts(0, drive_.inserted() && !drive_.write_protected());
  sio_.set_dcd(1, drive_.ready());
}

void QuickDiskInterface::advance(std::int64_t cycle) {
  const std::int64_t elapsed = cycle - last_cycle_;
  last_cycle_ = cycle;
  update_lines();
  if (elapsed <= 0 || !drive_.running()) {
    bit_clock_ = 0;
    return;
  }
  const std::int64_t period = kQuickDiskBitRateDenominator * cpu_hz_;
  bit_clock_ += elapsed * kQuickDiskBitRateNumerator;
  while (bit_clock_ >= period && drive_.running()) {
    bit_clock_ -= period;
    const bool write_bit = sio_.transmit_bit(0);
    const bool read_bit = drive_.step(sio_.rts(0), write_bit);
    sio_.receive_bit(0, read_bit);
    sio_.set_dcd(1, drive_.ready());
  }
}

std::uint8_t QuickDiskInterface::read(int offset, std::int64_t cycle) {
  advance(cycle);
  return sio_.read(offset & 1, (offset & 2) != 0);
}

void QuickDiskInterface::write(int offset, std::uint8_t value, std::int64_t cycle) {
  advance(cycle);
  sio_.write(offset & 1, (offset & 2) != 0, value);
  update_lines();
}

std::uint8_t QuickDiskInterface::peek(int offset) const {
  return sio_.peek(offset & 1, (offset & 2) != 0);
}

void QuickDiskInterface::sync_state(emu::StateArchive& ar) {
  ar.section("quickdisk", 1, [&] {
    sio_.sync_state(ar);
    drive_.sync_state(ar);
    ar.sync("last_cycle", last_cycle_);
    ar.sync("bit_clock", bit_clock_);
  });
}

} // namespace vitrine::devices
