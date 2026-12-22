// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The .ptp layout is documented by MAME's reader of it (src/lib/formats/primoptp.cpp, BSD-3-Clause, Miodrag Milanovic);
// .pri's was read from the files. The records are described in the machine's manual, and the signal's lengths are those
// of the ROM's own routines (&3A81 on).

#include "cores/primo/tape_files.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <cstddef>

namespace vitrine::cores::primo {
namespace {

// A bit is a high half and a low half, in the deck's periods of 1/3.5 MHz.
constexpr int kOneHalf = 1092;  // 312 us
constexpr int kZeroHalf = 3283; // 938 us
constexpr int kSilence = 3 * 3'500'000;
constexpr int kEnd = 3'500'000 / 2;
constexpr int kFileLeaderBytes = 512;
constexpr int kRecordLeaderBytes = 96;
constexpr int kSyncBytes = 3;
constexpr std::uint8_t kFileLeader = 0xAA;
constexpr std::uint8_t kRecordLeader = 0xFF;
constexpr std::uint8_t kSync = 0xD3;

// Record types.
constexpr std::uint8_t kNameRecord = 0x83;
constexpr std::uint8_t kFirstDataRecord = 0xF0;
constexpr std::uint8_t kEndRecord = 0xB1;
constexpr std::uint8_t kScreenEndRecord = 0xB5;
constexpr std::uint8_t kStartRecord = 0xB9;

constexpr std::uint8_t kPtpFile = 0xFF;
constexpr std::size_t kPtpHeader = 3;
constexpr std::size_t kNameLength = 16;
constexpr std::size_t kMostData = 256;

// .pri: a program's parts, then how it ends.
constexpr std::uint8_t kPriBasic = 0xD1;
constexpr std::uint8_t kPriScreen = 0xD5;
constexpr std::uint8_t kPriCode = 0xD9;
constexpr std::uint8_t kPriStart = 0xC3;
constexpr std::uint8_t kPriReturn = 0xC9;
constexpr std::uint8_t kPriToTape = 0x20; // from a part's type to its record's

std::size_t word_at(std::span<const std::uint8_t> image, std::size_t at) {
  return static_cast<std::size_t>(image[at]) | (static_cast<std::size_t>(image[at + 1]) << 8);
}

std::uint8_t next_bcd(std::uint8_t value) {
  const int low = (value & 0x0F) + 1;
  return static_cast<std::uint8_t>(low < 10 ? value + 1 : ((value & 0xF0) + 0x10) % 0xA0);
}

void add_sum(std::vector<std::uint8_t>& record) {
  std::uint8_t sum = 0;
  for (std::size_t index = 1; index < record.size(); ++index) {
    sum = static_cast<std::uint8_t>(sum + record[index]);
  }
  record.push_back(sum);
}

std::string name_of(const TapeFile& file) {
  std::string name;
  if (!file.records.empty() && file.records[0].size() > kPtpHeader && (file.records[0][0] & 0xF0) == 0x80) {
    const auto& record = file.records[0];
    const std::size_t end = std::min<std::size_t>(record.size(), kPtpHeader + record[2]);
    for (std::size_t index = kPtpHeader; index < end; ++index) {
      const char character = static_cast<char>(record[index]);
      name += character >= ' ' && character < 0x7F ? character : '.';
    }
    name.erase(name.find_last_not_of(' ') + 1);
  }
  return name;
}

std::vector<TapeFile> read_ptp(std::span<const std::uint8_t> image) {
  std::vector<TapeFile> files;
  std::size_t at = 0;
  while (at + kPtpHeader <= image.size() && image[at] == kPtpFile) {
    const std::size_t end = std::min(at + word_at(image, at + 1), image.size());
    at += kPtpHeader;
    TapeFile file;
    while (at + kPtpHeader <= end) {
      const std::size_t size = word_at(image, at + 1);
      at += kPtpHeader;
      if (size == 0 || size > image.size() - at) {
        throw devices::TapeFormatError("The Primo tape file (.ptp) is cut short");
      }
      file.records.emplace_back(image.begin() + static_cast<std::ptrdiff_t>(at),
                                image.begin() + static_cast<std::ptrdiff_t>(at + size));
      at += size;
    }
    file.name = name_of(file);
    files.push_back(std::move(file));
  }
  if (files.empty()) {
    throw devices::TapeFormatError("Not a Primo tape file (.ptp)");
  }
  return files;
}

std::vector<TapeFile> read_pri(std::span<const std::uint8_t> image, std::string_view name) {
  TapeFile file;
  file.name = name.substr(0, std::min({name.rfind('.'), name.size(), kNameLength}));
  std::vector<std::uint8_t> title = {kNameRecord, 0, static_cast<std::uint8_t>(kNameLength)};
  for (std::size_t index = 0; index < kNameLength; ++index) {
    const char character = index < file.name.size() ? file.name[index] : ' ';
    title.push_back(static_cast<std::uint8_t>(character >= ' ' && character < 0x7F ? character : '.'));
  }
  add_sum(title);
  file.records.push_back(std::move(title));

  std::uint8_t number = 0;
  bool only_screen = true;
  std::size_t at = 0;
  while (at + 5 <= image.size() && (image[at] == kPriBasic || image[at] == kPriScreen || image[at] == kPriCode)) {
    const std::uint8_t type = image[at];
    const std::size_t size = word_at(image, at + 3);
    std::size_t address = word_at(image, at + 1);
    at += 5;
    if (size > image.size() - at) {
      throw devices::TapeFormatError("The Primo program (.pri) is cut short");
    }
    only_screen = only_screen && type == kPriScreen;
    const std::size_t end = at + size;
    while (at < end) {
      const std::size_t part = std::min(kMostData, end - at);
      number = next_bcd(number);
      std::vector<std::uint8_t> record = {
          static_cast<std::uint8_t>(type + kPriToTape), number, static_cast<std::uint8_t>(address & 0xFF),
          static_cast<std::uint8_t>((address >> 8) & 0xFF), static_cast<std::uint8_t>(part & 0xFF)};
      record.insert(record.end(), image.begin() + static_cast<std::ptrdiff_t>(at),
                    image.begin() + static_cast<std::ptrdiff_t>(at + part));
      add_sum(record);
      file.records.push_back(std::move(record));
      at += part;
      address += part;
    }
  }
  if (file.records.size() < 2 || at >= image.size()) {
    throw devices::TapeFormatError("Not a Primo program (.pri)");
  }
  number = next_bcd(number);
  std::vector<std::uint8_t> last;
  if (image[at] == kPriStart && at + 2 < image.size()) {
    last = {kStartRecord, number, image[at + 1], image[at + 2]};
  } else if (image[at] == kPriReturn) {
    last = {only_screen ? kScreenEndRecord : kEndRecord, number};
  } else {
    throw devices::TapeFormatError("Not a Primo program (.pri): it has no end");
  }
  add_sum(last);
  file.records.push_back(std::move(last));
  return {std::move(file)};
}

class SignalWriter {
public:
  explicit SignalWriter(devices::TapeBlock& block) : block_(block) {}

  // With no signal the machine's input is high.
  void silence(int period) { block_.add_period(period, true); }

  void write(std::uint8_t value, int times = 1) {
    for (int time = 0; time < times; ++time) {
      for (int bit = 7; bit >= 0; --bit) {
        const int half = ((value >> bit) & 1) != 0 ? kOneHalf : kZeroHalf;
        block_.add_period(half, true);
        block_.add_period(half, false);
      }
    }
  }

private:
  devices::TapeBlock& block_;
};

std::string kind_of(const TapeFile& file) {
  bool code = false;
  bool basic = false;
  bool screen = false;
  for (const auto& record : file.records) {
    const int type = record[0] >= kFirstDataRecord ? record[0] & 0x0F : 0;
    code = code || type == 9;
    basic = basic || type == 1;
    screen = screen || type == 5;
  }
  return basic ? "BASIC" : code ? "machine code" : screen ? "screen" : "data";
}

} // namespace

std::vector<TapeFile> read_tape_files(std::span<const std::uint8_t> image, std::string_view name) {
  if (!image.empty() && image[0] == kPtpFile) {
    return read_ptp(image);
  }
  return read_pri(image, name);
}

std::vector<devices::TapeBlock> tape_blocks(const std::vector<TapeFile>& files) {
  std::vector<devices::TapeBlock> blocks;
  for (const TapeFile& file : files) {
    devices::TapeBlock& block = blocks.emplace_back();
    block.type = devices::TapeBlockType::PureData;
    block.add_info(devices::TapeInfo::Title,
                   file.name + ", " + kind_of(file) + ", " + std::to_string(file.records.size()) + " records");
    SignalWriter signal(block);
    signal.silence(kSilence);
    signal.write(kFileLeader, kFileLeaderBytes);
    for (const auto& record : file.records) {
      signal.write(kRecordLeader, kRecordLeaderBytes);
      signal.write(kSync, kSyncBytes);
      for (const std::uint8_t value : record) {
        signal.write(value);
      }
    }
    signal.silence(kEnd);
  }
  return blocks;
}

} // namespace vitrine::cores::primo
