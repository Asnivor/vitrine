// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The records and the signal are those of the Basic Master Jr's monitor ROM (its P command): see the README.

#include "devices/storage/tape/formats/bmjr_tape/bmjr_tape.h"

#include "devices/storage/tape/formats/fsk_writer.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <utility>

namespace vitrine::devices {

namespace {

constexpr std::uint8_t kLeaderByte = 0xFF;
constexpr std::uint8_t kRecordMark = 0x01;
constexpr std::size_t kLeader = 65;      // as the ROM writes it
constexpr std::size_t kLeastLeader = 5; // as the ROM looks for it

// A record's header, behind its mark, and the sum that follows it.
constexpr std::size_t kMoreAt = 0; // zero in a file's last record
constexpr std::size_t kVersionAt = 1;
constexpr std::size_t kNameAt = 2;
constexpr std::size_t kNameSize = 6;
constexpr std::size_t kDotAt = 8;
constexpr std::size_t kTypeAt = 9;
constexpr std::size_t kNumberAt = 10;
constexpr std::size_t kLengthAt = 11; // 0 stands for 256
constexpr std::size_t kAddressAt = 12;
constexpr std::size_t kHeaderSize = 14;
constexpr std::size_t kRecordData = 256;
constexpr std::uint8_t kMachineCodeMark = 0x01;

// The monitor counts its cycles for 300 baud: a one is eight waves of 2400 Hz, a zero four of 1200 Hz.
constexpr int kTicksPerSecond = 3'500'000;
constexpr FskWriter::Tone kOne{kTicksPerSecond / 4800, 16};
constexpr FskWriter::Tone kZero{kTicksPerSecond / 2400, 8};
constexpr int kStopBits = 2;
constexpr int kCarrier = 300; // ones before the first record, a second of them, and after the last

std::uint8_t sum_of(std::span<const std::uint8_t> bytes) {
  int sum = 0;
  for (const std::uint8_t value : bytes) {
    sum += value;
  }
  return static_cast<std::uint8_t>(-sum & 0xFF);
}

struct Record {
  std::size_t begin = 0; // its leader
  std::size_t end = 0;
  std::span<const std::uint8_t> header;
};

// The record whose leader begins at `at`, if one does.
std::optional<Record> record_at(std::span<const std::uint8_t> image, std::size_t at) {
  std::size_t mark = at;
  while (mark < image.size() && image[mark] == kLeaderByte) {
    ++mark;
  }
  if (mark - at < kLeastLeader || image.size() - mark < kHeaderSize + 2 || image[mark] != kRecordMark) {
    return std::nullopt;
  }
  const auto header = image.subspan(mark + 1, kHeaderSize);
  if (image[mark + 1 + kHeaderSize] != sum_of(header) || header[kDotAt] != '.') {
    return std::nullopt;
  }
  const std::size_t data = mark + 1 + kHeaderSize + 1;
  std::size_t end = image.size();
  if (header[kMoreAt] != 0) {
    end = data + (header[kLengthAt] == 0 ? kRecordData : header[kLengthAt]) + 1; // with its sum
    if (end > image.size()) {
      return std::nullopt;
    }
  } else {
    // The last record has a byte and its sum, but the tools that make these files may leave them out: it reaches to
    // the next leader.
    const std::array<std::uint8_t, kLeastLeader> leader = {kLeaderByte, kLeaderByte, kLeaderByte, kLeaderByte,
                                                           kLeaderByte};
    const auto rest = image.subspan(data);
    const auto next = std::search(rest.begin(), rest.end(), leader.begin(), leader.end());
    end = data + static_cast<std::size_t>(next - rest.begin());
  }
  return Record{at, end, header};
}

std::string name_of(std::span<const std::uint8_t> header) {
  std::string name;
  for (const std::uint8_t character : header.subspan(kNameAt, kNameSize)) {
    if (character > 0x20 && character < 0x7F) {
      name += static_cast<char>(character);
    }
  }
  return name;
}

BmjrFile file_of(std::span<const std::uint8_t> header) {
  BmjrFile file;
  file.name = name_of(header);
  file.type = static_cast<char>(header[kTypeAt]);
  file.address = static_cast<std::uint16_t>((header[kAddressAt] << 8) | header[kAddressAt + 1]);
  return file;
}

int hex_digit(std::uint8_t character) {
  if (character >= '0' && character <= '9') {
    return character - '0';
  }
  const int letter = std::toupper(character);
  return letter >= 'A' && letter <= 'F' ? letter - 'A' + 10 : -1;
}

// The bytes of an S-record's line from its count to its sum, or none if it is not one. The sum isn't looked at: the tool
// that made the programs in TOSEC gets it wrong by one in every line.
std::vector<std::uint8_t> s_record_bytes(std::span<const std::uint8_t> line) {
  constexpr std::size_t kFirstDigit = 2;
  std::vector<std::uint8_t> bytes;
  if (line.size() < kFirstDigit + 2 || line[0] != 'S' || line.size() % 2 != 0) {
    return bytes;
  }
  for (std::size_t at = kFirstDigit; at < line.size(); at += 2) {
    const int high = hex_digit(line[at]);
    const int low = hex_digit(line[at + 1]);
    if (high < 0 || low < 0) {
      return {};
    }
    bytes.push_back(static_cast<std::uint8_t>(high * 16 + low));
  }
  constexpr std::size_t kLeast = 4; // the count, an address and the sum
  const bool whole = bytes.size() >= kLeast && bytes[0] == bytes.size() - 1;
  return whole ? bytes : std::vector<std::uint8_t>{};
}

void append_record(std::vector<std::uint8_t>& tape, std::array<std::uint8_t, kHeaderSize> header,
                   std::span<const std::uint8_t> data) {
  tape.insert(tape.end(), kLeader, kLeaderByte);
  tape.push_back(kRecordMark);
  tape.insert(tape.end(), header.begin(), header.end());
  tape.push_back(sum_of(header));
  tape.insert(tape.end(), data.begin(), data.end());
  tape.push_back(sum_of(data));
}

} // namespace

bool is_bmjr_tape(std::span<const std::uint8_t> image) { return record_at(image, 0).has_value(); }

std::vector<TapeBlock> read_bmjr_tape(std::span<const std::uint8_t> image) {
  if (!is_bmjr_tape(image)) {
    throw TapeFormatError("Not a Basic Master tape: it doesn't begin with FFh bytes and a record's header");
  }
  std::vector<TapeBlock> blocks;
  std::size_t at = 0;
  while (at < image.size()) {
    const auto record = record_at(image, at);
    if (!record) {
      throw TapeFormatError("Basic Master tape: the record at " + std::to_string(at) + " is damaged");
    }
    TapeBlock block;
    block.type = TapeBlockType::PureData;
    const std::string name = name_of(record->header) + "." + static_cast<char>(record->header[kTypeAt]);
    block.add_info(TapeInfo::Title, record->header[kMoreAt] == 0
                                        ? name + ", the end"
                                        : name + ", record " + std::to_string(record->header[kNumberAt]));
    FskWriter signal(block, kZero, kOne, kStopBits);
    if (blocks.empty()) {
      signal.ones(kCarrier);
    }
    const auto bytes = image.subspan(record->begin, record->end - record->begin);
    for (const std::uint8_t value : bytes) {
      signal.byte(value);
    }
    if (record->end == image.size()) {
      signal.ones(kCarrier);
    }
    block.data.assign(bytes.begin(), bytes.end());
    blocks.push_back(std::move(block));
    at = record->end;
  }
  return blocks;
}

std::optional<BmjrFile> bmjr_tape_file(std::span<const std::uint8_t> image) {
  const auto record = record_at(image, 0);
  if (!record) {
    return std::nullopt;
  }
  return file_of(record->header);
}

std::vector<BmjrTapeFile> bmjr_tape_files(std::span<const std::uint8_t> image) {
  std::vector<BmjrTapeFile> files;
  bool open = false;
  std::size_t at = 0;
  while (at < image.size()) {
    const auto record = record_at(image, at);
    if (!record) {
      if (open) {
        files.back().problem = "a record is damaged";
      }
      return files;
    }
    const BmjrFile said = file_of(record->header);
    if (!open) {
      files.push_back({said, said.address, {}, {}});
      open = true;
    }
    BmjrTapeFile& file = files.back();
    if (record->header[kMoreAt] == 0) {
      file.start = said.address;
      open = false;
    } else {
      const std::size_t length = record->header[kLengthAt] == 0 ? kRecordData : record->header[kLengthAt];
      const auto data = image.subspan(record->end - 1 - length, length);
      file.data.insert(file.data.end(), data.begin(), data.end());
      if (image[record->end - 1] != sum_of(data)) {
        file.problem = "a record's sum is wrong";
      }
    }
    at = record->end;
  }
  if (open) {
    files.back().problem = "its last record is missing";
  }
  return files;
}

bool is_s_record_program(std::span<const std::uint8_t> image) {
  const auto end = std::find_if(image.begin(), image.end(), [](std::uint8_t c) { return c == '\r' || c == '\n'; });
  const auto line = image.first(static_cast<std::size_t>(end - image.begin()));
  return line.size() > 1 && (line[1] == '1' || line[1] == '0') && !s_record_bytes(line).empty();
}

SRecordProgram read_s_record_program(std::span<const std::uint8_t> image) {
  constexpr std::size_t kAddressBytes = 3; // with the count
  std::vector<std::uint8_t> memory(0x10000);
  std::size_t lowest = memory.size();
  std::size_t highest = 0;
  std::optional<std::uint16_t> start;
  std::size_t at = 0;
  while (at < image.size()) {
    std::size_t end = at;
    while (end < image.size() && image[end] != '\r' && image[end] != '\n') {
      ++end;
    }
    const auto line = image.subspan(at, end - at);
    at = end + 1;
    if (line.empty()) {
      continue;
    }
    const auto bytes = s_record_bytes(line);
    if (bytes.empty()) {
      throw TapeFormatError("S-records: a line is damaged");
    }
    const std::size_t address = static_cast<std::size_t>((bytes[1] << 8) | bytes[2]);
    const std::size_t length = bytes.size() - kAddressBytes - 1;
    if (line[1] == '9') {
      start = static_cast<std::uint16_t>(address);
    } else if (line[1] == '1' && length != 0 && address + length <= memory.size()) {
      std::copy_n(bytes.begin() + kAddressBytes, length, memory.begin() + static_cast<std::ptrdiff_t>(address));
      lowest = std::min(lowest, address);
      highest = std::max(highest, address + length);
    }
  }
  if (lowest >= highest) {
    throw TapeFormatError("S-records: there are no bytes in the file");
  }
  SRecordProgram program;
  program.address = static_cast<std::uint16_t>(lowest);
  program.start = start.value_or(program.address);
  program.data.assign(memory.begin() + static_cast<std::ptrdiff_t>(lowest),
                      memory.begin() + static_cast<std::ptrdiff_t>(highest));
  return program;
}

std::vector<std::uint8_t> bmjr_tape_of(const SRecordProgram& program, std::string_view name) {
  std::array<std::uint8_t, kHeaderSize> header{};
  header[kVersionAt] = kMachineCodeMark;
  std::fill_n(header.begin() + kNameAt, kNameSize, std::uint8_t{' '});
  std::size_t length = 0;
  for (const char character : name) {
    if (length < kNameSize && std::isalnum(static_cast<unsigned char>(character)) != 0) {
      header[kNameAt + length] = static_cast<std::uint8_t>(std::toupper(static_cast<unsigned char>(character)));
      ++length;
    }
  }
  header[kDotAt] = '.';
  header[kTypeAt] = 'B';

  std::vector<std::uint8_t> tape;
  const std::span<const std::uint8_t> data(program.data);
  std::uint8_t number = 0;
  header[kMoreAt] = 1;
  for (std::size_t at = 0; at < data.size(); at += kRecordData) {
    const auto part = data.subspan(at, std::min(kRecordData, data.size() - at));
    const std::size_t address = program.address + at;
    ++number;
    header[kNumberAt] = number;
    header[kLengthAt] = static_cast<std::uint8_t>(part.size() & 0xFF);
    header[kAddressAt] = static_cast<std::uint8_t>(address >> 8);
    header[kAddressAt + 1] = static_cast<std::uint8_t>(address & 0xFF);
    append_record(tape, header, part);
  }
  header[kMoreAt] = 0;
  header[kNumberAt] = static_cast<std::uint8_t>(number + 1);
  header[kLengthAt] = 1;
  header[kAddressAt] = static_cast<std::uint8_t>(program.start >> 8);
  header[kAddressAt + 1] = static_cast<std::uint8_t>(program.start & 0xFF);
  const std::size_t offset = static_cast<std::size_t>(program.start) - program.address;
  append_record(tape, header, data.subspan(offset < data.size() ? offset : 0, 1));
  return tape;
}

} // namespace vitrine::devices
