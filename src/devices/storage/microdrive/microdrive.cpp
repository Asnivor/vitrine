// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Curt Coder, Sylvain Glaize
// Derived from: MAME @ db241df3f0 src/devices/imagedev/microdrv.cpp and microdrv.h
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/storage/microdrive/microdrive.h"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <string>
#include <utility>

namespace vitrine::devices {
namespace {

using Bytes = std::span<const std::uint8_t>;

// A QLAY sector: the bytes as recorded, preambles included, and a filler for the gap.
constexpr std::size_t kSectorLength = 686;
constexpr std::size_t kImageLength = MicrodriveTape::kSectors * kSectorLength;
constexpr std::size_t kHeaderSync = 10;
constexpr std::size_t kHeader = 12; // flag, number, name (10), random (2), checksum (2)
constexpr std::size_t kBlockPreamble = 28;
constexpr std::size_t kBlockSync = 38;
constexpr std::size_t kBlockHeader = 40; // file, block, checksum (2)
constexpr std::size_t kDataSync = 50;
constexpr std::size_t kData = 52; // 512 bytes, checksum (2)
constexpr std::size_t kFiller = 566;
constexpr std::size_t kHeaderLength = 16;
constexpr std::size_t kBlockHeaderLength = 4;
constexpr std::size_t kDataLength = 514;

constexpr std::size_t kMdiSector = kHeaderLength + kBlockHeaderLength + kDataLength;
constexpr std::size_t kMdiLength = MicrodriveTape::kSectors * kMdiSector;

// Mdump: a big-endian header, then sectors without preambles and, but for version 2's data, without checksums.
constexpr std::string_view kMdumpId = "Mdv*Dump";
constexpr std::size_t kMdumpHeader = 46;
constexpr std::size_t kMdumpSector = 528;
constexpr std::size_t kMdumpBlock = 14;

std::uint32_t big_endian(Bytes d, std::size_t at, int bytes) {
  std::uint32_t value = 0;
  for (int i = 0; i < bytes; ++i) {
    value = (value << 8) | d[at + static_cast<std::size_t>(i)];
  }
  return value;
}

std::uint16_t checksum(const std::uint8_t* record, std::size_t length) {
  std::uint16_t sum = 0x0f0f;
  for (std::size_t i = 0; i < length; ++i) {
    sum = static_cast<std::uint16_t>(sum + record[i]);
  }
  return sum;
}

std::uint16_t stored_checksum(const std::uint8_t* record, std::size_t length) {
  return static_cast<std::uint16_t>(record[length] | record[length + 1] << 8);
}

void put_checksum(std::uint8_t* record, std::size_t length) {
  const auto sum = checksum(record, length);
  record[length] = static_cast<std::uint8_t>(sum);
  record[length + 1] = static_cast<std::uint8_t>(sum >> 8);
}

void put_header_sync(std::uint8_t* sector) { std::fill_n(sector + kHeaderSync, 2, std::uint8_t{0xff}); }

void put_block_syncs(std::uint8_t* sector) {
  std::fill_n(sector + kBlockSync, 2, std::uint8_t{0xff});
  std::fill_n(sector + kDataSync, 2, std::uint8_t{0xff});
}

void put_filler(std::uint8_t* sector) { std::fill_n(sector + kFiller, kSectorLength - kFiller, std::uint8_t{0x5a}); }

// The PC tools that made many QLAY images never read a checksum, and left old ones behind: a block's from when the
// sector was unused or held the map's first copy, and every header's from before the cartridge was renamed. A QL can't
// read such a sector, so those are put right. Any other wrong checksum is the cartridge's own and stays.
void repair_stale_checksums(std::vector<std::uint8_t>& image) {
  constexpr std::array<std::uint8_t, 2> kUnused{0xfd, 0};
  constexpr std::array<std::uint8_t, 2> kMap{0xf8, 0};
  const auto stale_block = [&](const std::uint8_t* record) {
    const auto sum = stored_checksum(record, kBlockHeaderLength - 2);
    return sum == checksum(kUnused.data(), kUnused.size()) || sum == checksum(kMap.data(), kMap.size());
  };
  int headers = 0;
  int wrong = 0;
  for (std::size_t at = 0; at < image.size(); at += kSectorLength) {
    const auto* header = image.data() + at + kHeader;
    if (header[0] == 0xff) {
      ++headers;
      wrong += checksum(header, kHeaderLength - 2) != stored_checksum(header, kHeaderLength - 2) ? 1 : 0;
    }
  }
  for (std::size_t at = 0; at < image.size(); at += kSectorLength) {
    auto* header = image.data() + at + kHeader;
    if (header[0] != 0xff) {
      continue;
    }
    if (wrong == headers) {
      put_checksum(header, kHeaderLength - 2);
    }
    if (auto* block = image.data() + at + kBlockHeader; stale_block(block)) {
      put_checksum(block, kBlockHeaderLength - 2);
    }
  }
}

std::vector<std::uint8_t> qlay_from_mdi(Bytes image) {
  std::vector<std::uint8_t> out(kImageLength);
  for (int i = 0; i < MicrodriveTape::kSectors; ++i) {
    // The file counts up. FORMAT numbers a tape downwards, which the ROM's block spacing relies on.
    const int number = (MicrodriveTape::kSectors - i) % MicrodriveTape::kSectors;
    const auto* in = image.data() + static_cast<std::size_t>(number) * kMdiSector;
    auto* sector = out.data() + static_cast<std::size_t>(i) * kSectorLength;
    put_filler(sector);
    if (in[0] != 0xff) {
      continue;
    }
    put_header_sync(sector);
    put_block_syncs(sector);
    std::copy_n(in, kHeaderLength, sector + kHeader);
    std::copy_n(in + kHeaderLength, kBlockHeaderLength, sector + kBlockHeader);
    std::copy_n(in + kHeaderLength + kBlockHeaderLength, kDataLength, sector + kData);
  }
  return out;
}

std::vector<std::uint8_t> qlay_from_mdump(Bytes image) {
  const std::size_t start = big_endian(image, 0x0c, 4);
  const std::size_t length = big_endian(image, 0x10, 2);
  const std::size_t count = image[0x12];
  if (length < kMdumpSector || start < kMdumpHeader || start + count * length > image.size()) {
    throw std::runtime_error("This Mdump microdrive image is cut short.");
  }
  std::vector<std::uint8_t> out(kImageLength);
  for (std::size_t i = 0; i < count; ++i) {
    const auto* in = image.data() + start + i * length;
    auto* sector = out.data() + i * kSectorLength;
    put_filler(sector);
    put_header_sync(sector);
    put_block_syncs(sector);
    std::copy_n(in, kHeaderLength - 2, sector + kHeader);
    put_checksum(sector + kHeader, kHeaderLength - 2);
    std::copy_n(in + kMdumpBlock, kBlockHeaderLength - 2, sector + kBlockHeader);
    put_checksum(sector + kBlockHeader, kBlockHeaderLength - 2);
    std::copy_n(in + kMdumpBlock + 2, kDataLength - 2, sector + kData);
    put_checksum(sector + kData, kDataLength - 2);
  }
  return out;
}

// Puts records found on the tape into a QLAY image, sector by sector.
class ImageWriter {
public:
  ImageWriter() : image_(kImageLength) {
    for (int i = 0; i < MicrodriveTape::kSectors; ++i) {
      put_filler(sector(i));
    }
  }

  // One recorded stretch between two gaps.
  void stretch(Bytes data) {
    std::size_t at = 0;
    while (at + 2 < data.size()) {
      if (data[at] != 0 || data[at + 1] != 0xff || data[at + 2] != 0xff) {
        ++at;
        continue;
      }
      at += 3;
      if (at >= data.size()) {
        return;
      }
      if (data.size() <= std::size_t{2} * MicrodriveTape::kHeaderPairs && data[at] != 0xff) {
        // A sector's header that isn't one: the sector was never formatted, and its block isn't the last header's.
        stray_ = true;
        return;
      }
      at = data[at] == 0xff ? header(data, at) : block(data, at);
    }
  }

  std::vector<std::uint8_t> finish() {
    // The loop can begin inside a sector: its block belongs to the last header.
    if (!orphan_.empty() && slot_ >= 0 && !stray_) {
      put_block(orphan_, slot_);
    }
    return std::move(image_);
  }

private:
  std::uint8_t* sector(int slot) { return image_.data() + static_cast<std::size_t>(slot) * kSectorLength; }

  std::size_t header(Bytes data, std::size_t at) {
    if (at + kHeaderLength > data.size() || slot_ + 1 >= MicrodriveTape::kSectors) {
      return data.size();
    }
    stray_ = false;
    auto* out = sector(++slot_);
    put_header_sync(out);
    std::copy_n(data.data() + at, kHeaderLength, out + kHeader);
    return at + kHeaderLength;
  }

  std::size_t block(Bytes data, std::size_t at) {
    if (at + kBlockHeaderLength > data.size()) {
      return data.size();
    }
    std::size_t body = at + kBlockHeaderLength;
    while (body + 1 < data.size() && data[body] == 0) {
      ++body;
    }
    if (body + 2 + kDataLength > data.size() || data[body] != 0xff || data[body + 1] != 0xff) {
      return at + kBlockHeaderLength;
    }
    body += 2;
    std::vector<std::uint8_t> record(data.begin() + static_cast<std::ptrdiff_t>(at),
                                     data.begin() + static_cast<std::ptrdiff_t>(at + kBlockHeaderLength));
    record.insert(record.end(), data.begin() + static_cast<std::ptrdiff_t>(body),
                  data.begin() + static_cast<std::ptrdiff_t>(body + kDataLength));
    if (std::exchange(stray_, false)) {
      return body + kDataLength;
    }
    if (slot_ >= 0) {
      put_block(record, slot_);
    } else if (orphan_.empty()) {
      orphan_ = std::move(record);
    }
    return body + kDataLength;
  }

  void put_block(const std::vector<std::uint8_t>& record, int slot) {
    auto* out = sector(slot);
    put_block_syncs(out);
    std::copy_n(record.data(), kBlockHeaderLength, out + kBlockHeader);
    std::copy_n(record.data() + kBlockHeaderLength, kDataLength, out + kData);
  }

  std::vector<std::uint8_t> image_;
  std::vector<std::uint8_t> orphan_;
  int slot_ = -1;
  bool stray_ = false;
};

} // namespace

MicrodriveTape::MicrodriveTape() : tape_(kLongest) {}

MicrodriveTape::MicrodriveTape(std::span<const std::uint8_t> image) {
  if (image.size() == kImageLength) {
    original_.assign(image.begin(), image.end());
    repair_stale_checksums(original_);
  } else if (image.size() == kMdiLength) {
    original_ = qlay_from_mdi(image);
  } else if (image.size() > kMdumpHeader && std::equal(kMdumpId.begin(), kMdumpId.end(), image.begin())) {
    original_ = qlay_from_mdump(image);
  } else {
    throw std::runtime_error("This isn't a QL microdrive image: QLAY, MDI and Mdump cartridges are read.");
  }
  load_qlay(original_);
}

void MicrodriveTape::load_qlay(std::span<const std::uint8_t> image) {
  // Sectors that were never formatted aren't on the tape at all; an image with none is a blank tape.
  std::vector<const std::uint8_t*> sectors;
  for (std::size_t i = 0; i < kSectors && !image.empty(); ++i) {
    const auto* sector = image.data() + i * kSectorLength;
    if (sector[kHeaderSync] == 0xff && sector[kHeaderSync + 1] == 0xff) {
      sectors.push_back(sector);
    }
  }
  tape_.assign(sectors.empty() ? kLongest : sectors.size() * kSectorPairs, Pair{});
  const auto put = [&](std::size_t at, const std::uint8_t* bytes, int pairs) {
    for (int i = 0; i < pairs; ++i) {
      tape_[at + static_cast<std::size_t>(i)] = {bytes[2 * i], bytes[2 * i + 1], 1};
    }
  };
  for (std::size_t i = 0; i < sectors.size(); ++i) {
    const auto* sector = sectors[i];
    const std::size_t base = i * kSectorPairs;
    put(base, sector, kHeaderPairs);
    if (sector[kBlockSync] == 0xff && sector[kBlockSync + 1] == 0xff) {
      put(base + kHeaderPairs + kHeaderGapPairs, sector + kBlockPreamble, kBlockPairs);
    }
  }
}

std::vector<std::uint8_t> MicrodriveTape::image() const {
  // Start the loop where it isn't cutting through a recorded stretch.
  std::size_t origin = 0;
  if (tape_.back().recorded != 0) {
    const auto gap = std::ranges::find(tape_, 0, &Pair::recorded);
    origin = gap == tape_.end() ? 0 : static_cast<std::size_t>(gap - tape_.begin());
  }
  ImageWriter writer;
  std::vector<std::uint8_t> data;
  for (std::size_t i = 0; i < tape_.size(); ++i) {
    const auto& pair = tape_[(origin + i) % tape_.size()];
    if (pair.recorded != 0) {
      data.push_back(pair.left);
      data.push_back(pair.right);
    } else if (!data.empty()) {
      writer.stretch(data);
      data.clear();
    }
  }
  writer.stretch(data);
  return writer.finish();
}

std::string MicrodriveTape::name() const {
  const auto qlay = image();
  for (std::size_t i = 0; i < kSectors; ++i) {
    const auto* sector = qlay.data() + i * kSectorLength;
    if (sector[kHeaderSync] == 0xff) {
      std::string text(reinterpret_cast<const char*>(sector + kHeader + 2), 10);
      text.erase(text.find_last_not_of(' ') + 1);
      return text;
    }
  }
  return {};
}

void MicrodriveTape::sync_state(emu::StateArchive& archive) {
  archive.section("MicrodriveTape", 1, [&] {
    const bool had_written = written_;
    archive.sync("Written", written_);
    archive.sync("WriteProtected", write_protected);
    if (written_) {
      std::vector<std::uint8_t> bytes(tape_.size() * 3);
      for (std::size_t i = 0; i < tape_.size(); ++i) {
        bytes[3 * i] = tape_[i].left;
        bytes[3 * i + 1] = tape_[i].right;
        bytes[3 * i + 2] = tape_[i].recorded;
      }
      archive.sync_array("Tape", std::span(bytes));
      if (archive.is_reading()) {
        for (std::size_t i = 0; i < tape_.size(); ++i) {
          tape_[i] = {bytes[3 * i], bytes[3 * i + 1], bytes[3 * i + 2]};
        }
      }
    } else if (archive.is_reading() && had_written) {
      load_qlay(original_);
    }
  });
}

void MicrodriveChain::reset() {
  selected_ = {};
  select_data_ = false;
  select_clock_ = false;
  write_ = false;
  erase_ = false;
  bit_ = 0;
}

void MicrodriveChain::set_select_clock(bool level) {
  if (select_clock_ && !level) {
    for (std::size_t i = kDrives - 1; i > 0; --i) {
      selected_[i] = selected_[i - 1];
    }
    selected_[0] = select_data_;
  }
  select_clock_ = level;
}

MicrodriveChain::Bit MicrodriveChain::tick(std::uint16_t pair) {
  Bit result;
  const bool last = bit_ == 7;
  for (std::size_t i = 0; i < kDrives; ++i) {
    auto* tape = tapes[i].get();
    if (!selected_[i] || tape == nullptr) {
      continue;
    }
    position_[i] %= tape->pairs(); // another cartridge may be longer
    // The cartridge's tab feeds the erase head and holds the drive in read mode when it is missing.
    const bool can_write = !tape->write_protected;
    if (write_ && can_write) {
      if (bit_ == 0) {
        tape->record(position_[i], {static_cast<std::uint8_t>(pair >> 8), static_cast<std::uint8_t>(pair), 1});
      }
    } else if (erase_ && can_write) {
      if (tape->at(position_[i]).recorded != 0) {
        tape->record(position_[i], {});
      }
    } else {
      const auto& under = tape->at(position_[i]);
      if (under.recorded != 0) {
        result = {false, ((under.left >> (7 - bit_)) & 1) != 0, ((under.right >> (7 - bit_)) & 1) != 0};
      }
    }
    if (last) {
      position_[i] = (position_[i] + 1) % tape->pairs();
    }
  }
  bit_ = (bit_ + 1) & 7;
  return result;
}

void MicrodriveChain::sync_state(emu::StateArchive& archive) {
  archive.section("Microdrives", 1, [&] {
    archive.sync("SelectData", select_data_);
    archive.sync("SelectClock", select_clock_);
    archive.sync("Write", write_);
    archive.sync("Erase", erase_);
    archive.sync("Bit", bit_);
    for (std::size_t i = 0; i < kDrives; ++i) {
      archive.sync("Selected", selected_[i]);
      archive.sync("Position", position_[i]);
    }
  });
}

} // namespace vitrine::devices
