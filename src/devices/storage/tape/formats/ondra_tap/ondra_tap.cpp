// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The blocks' layout was read off TAPs and off the ViLi ROM's own routine (&2352), and the lengths of the leader and
// the gaps are those of the Ondra emulator by omikron88 (src/tape.cpp, GPL-3.0-or-later).

#include "devices/storage/tape/formats/ondra_tap/ondra_tap.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <numeric>
#include <utility>

namespace vitrine::devices {
namespace {

using View = std::span<const std::uint8_t>;

// A block's header: 'H', the name in twelve characters, ".K", its kind (&EF), then what follows: 'D', the block's
// number as text, whether it is the last, its length and the sum of all but the 'H'.
constexpr std::size_t kHeaderSize = 25;
constexpr std::size_t kNameAt = 1;
constexpr std::size_t kNameSize = 12;
constexpr std::size_t kTypeAt = 13;
constexpr std::size_t kKindAt = 15;
constexpr std::size_t kDataMarkAt = 16;
constexpr std::size_t kNumberAt = 17;
constexpr std::size_t kNumberSize = 3;
constexpr std::size_t kLastAt = 20;
constexpr std::size_t kSizeAt = 21;
constexpr std::size_t kSumAt = 24;
constexpr std::uint8_t kProgramKind = 0xEF;
constexpr std::uint8_t kLastBlock = 0xFF;
constexpr std::size_t kBlockSize = 1024;

constexpr std::uint8_t kPieceMark = 1;
constexpr std::uint8_t kEntryMark = 2;

constexpr int kHalfBit = 700; // 1/5000 s in the deck's periods of 1/3.5 MHz
constexpr int kGapBits = 800;
constexpr int kLeaderBits = 1607;
constexpr int kTrailerBits = 16;

std::uint16_t word(View file, std::size_t at) { return static_cast<std::uint16_t>(file[at] | file[at + 1] << 8); }

std::uint8_t sum_of(View bytes) { return static_cast<std::uint8_t>(std::accumulate(bytes.begin(), bytes.end(), 0)); }

struct Block {
  View header;
  View data;
};

// Some writers put a line's end after each of the two parts.
void skip_line_end(View& file) {
  if (file.size() >= 2 && file[0] == 0x0A && file[1] == 0x0D) {
    file = file.subspan(2);
  }
}

bool begins_with_header(View file) {
  return file.size() >= kHeaderSize && file[0] == 'H' && file[kDataMarkAt] == 'D' &&
         sum_of(file.subspan(1, kSumAt - 1)) == file[kSumAt];
}

std::optional<Block> take_block(View& file) {
  if (!begins_with_header(file)) {
    return std::nullopt;
  }
  Block block;
  block.header = file.first(kHeaderSize);
  const std::size_t size = word(block.header, kSizeAt);
  file = file.subspan(kHeaderSize);
  skip_line_end(file);
  if (file.size() < size + 2 || file[0] != 'D') {
    return std::nullopt;
  }
  block.data = file.subspan(1, size);
  if (sum_of(block.data) != file[size + 1]) {
    return std::nullopt;
  }
  file = file.subspan(size + 2);
  skip_line_end(file);
  return block;
}

std::string name_of(const Block& block) {
  std::string name(block.header.begin() + kNameAt, block.header.begin() + kNameAt + kNameSize);
  name.erase(name.find_last_not_of(' ') + 1);
  for (std::size_t at = kTypeAt; at < kKindAt; ++at) {
    name.push_back(static_cast<char>(block.header[at]));
  }
  for (char& character : name) {
    character = character >= ' ' && character < 0x7F ? character : '?';
  }
  return name;
}

// A bit is a half wave of its own level and one of the other.
class SignalWriter {
public:
  explicit SignalWriter(TapeBlock& block) : block_(block) {}

  void bits(bool level, int count) {
    for (int bit = 0; bit < count; ++bit) {
      write_bit(level);
    }
  }
  void leader() {
    bits(true, kLeaderBits);
    write_bit(false);
  }
  void byte(std::uint8_t value) {
    write_bit((value & 1) == 0); // always an edge before the lowest bit
    for (int bit = 0; bit < 8; ++bit) {
      write_bit(((value >> bit) & 1) != 0);
    }
  }
  void bytes(View values) {
    for (const std::uint8_t value : values) {
      byte(value);
    }
  }

private:
  void write_bit(bool level) {
    block_.add_period(kHalfBit, level);
    block_.add_period(kHalfBit, !level);
  }

  TapeBlock& block_;
};

TapeBlock signal_of(const Block& block) {
  TapeBlock out;
  out.type = TapeBlockType::PureData;
  const std::string number(block.header.begin() + kNumberAt, block.header.begin() + kNumberAt + kNumberSize);
  out.add_info(TapeInfo::Title, name_of(block) + " block " +
                                    number.substr(std::min(number.find_first_not_of(' '), number.size())) + ", " +
                                    std::to_string(block.data.size()) + " bytes");
  SignalWriter signal(out);
  signal.bits(false, kGapBits);
  signal.leader();
  signal.bytes(block.header);
  signal.byte(0);
  signal.bits(false, kTrailerBits);
  signal.leader();
  signal.byte('D');
  signal.bytes(block.data);
  signal.byte(sum_of(block.data));
  signal.byte(0);
  signal.bits(false, kTrailerBits);
  return out;
}

} // namespace

std::optional<std::vector<OndraTapFile>> read_ondra_tap_files(View file) {
  std::vector<OndraTapFile> files;
  while (!file.empty()) {
    const auto block = take_block(file);
    if (!block) {
      return std::nullopt;
    }
    const std::string name = name_of(*block);
    if (files.empty() || files.back().complete || files.back().name != name) {
      files.push_back({name, {}, false});
    }
    OndraTapFile& current = files.back();
    current.bytes.insert(current.bytes.end(), block->data.begin(), block->data.end());
    current.complete = block->header[kLastAt] == kLastBlock;
  }
  return files.empty() ? std::nullopt : std::optional(std::move(files));
}

std::optional<OndraProgram> read_ondra_program(View file) {
  OndraProgram program;
  while (file.size() >= 3) {
    const std::uint8_t mark = file[0];
    const std::uint16_t address = word(file, 1);
    file = file.subspan(3);
    if (mark == kEntryMark && !program.pieces.empty()) {
      program.entry = address;
      break;
    }
    if (mark != kPieceMark || file.size() < 2) {
      return std::nullopt;
    }
    const std::size_t size = word(file, 0);
    file = file.subspan(2);
    if (size == 0 || size > file.size() || address + size > 0x10000) {
      return std::nullopt;
    }
    program.pieces.push_back({address, {file.begin(), file.begin() + static_cast<std::ptrdiff_t>(size)}});
    file = file.subspan(size);
  }
  return file.empty() && !program.pieces.empty() ? std::optional(std::move(program)) : std::nullopt;
}

bool begins_as_ondra_tap(View start) { return begins_with_header(start); }

bool begins_as_ondra_program(View start, std::uint64_t size) {
  if (start.size() >= size) {
    return read_ondra_program(start).has_value();
  }
  // The usual one: a single piece, and where it starts.
  constexpr std::size_t kPieceHeader = 5;
  constexpr std::size_t kEntrySize = 3;
  if (start.size() < kPieceHeader || start[0] != kPieceMark) {
    return false;
  }
  const std::size_t address = word(start, 1);
  const std::size_t bytes = word(start, 3);
  return address + bytes <= 0x10000 && kPieceHeader + bytes + kEntrySize == size;
}

std::vector<std::uint8_t> ondra_tap_of_program(View program, std::string_view name) {
  std::string title;
  for (const char character : name.substr(0, name.find('.'))) {
    if (title.size() < 8 && std::isalnum(static_cast<unsigned char>(character)) != 0) {
      title.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(character))));
    }
  }
  title.resize(kNameSize, ' ');
  std::vector<std::uint8_t> out;
  int number = 0;
  while (!program.empty()) {
    const std::size_t size = std::min(program.size(), kBlockSize);
    const View data = program.first(size);
    program = program.subspan(size);
    std::vector<std::uint8_t> header(kHeaderSize, 0);
    header[0] = 'H';
    std::ranges::copy(title, header.begin() + kNameAt);
    header[kTypeAt] = '.';
    header[kTypeAt + 1] = 'K';
    header[kKindAt] = kProgramKind;
    header[kDataMarkAt] = 'D';
    ++number;
    const std::string digits = std::to_string(number); // to the right, or ViLi loads the program and doesn't start it
    std::ranges::fill_n(header.begin() + kNumberAt, kNumberSize, std::uint8_t{' '});
    std::ranges::copy(digits, header.begin() + kNumberAt + static_cast<std::ptrdiff_t>(kNumberSize - digits.size()));
    header[kLastAt] = program.empty() ? kLastBlock : std::uint8_t{0};
    header[kSizeAt] = static_cast<std::uint8_t>(size);
    header[kSizeAt + 1] = static_cast<std::uint8_t>(size >> 8);
    header[kSumAt] = sum_of(View(header).subspan(1, kSumAt - 1));
    out.insert(out.end(), header.begin(), header.end());
    out.push_back('D');
    out.insert(out.end(), data.begin(), data.end());
    out.push_back(sum_of(data));
  }
  return out;
}

std::vector<TapeBlock> read_ondra_tap(View file, std::string_view name) {
  std::vector<std::uint8_t> made;
  if (read_ondra_program(file)) {
    made = ondra_tap_of_program(file, name);
    file = made;
  }
  std::vector<TapeBlock> blocks;
  while (!file.empty()) {
    const auto block = take_block(file);
    if (!block) {
      throw TapeFormatError("Not an Ondra tape: a block's mark or sum is wrong, or it is cut short");
    }
    blocks.push_back(signal_of(*block));
  }
  if (blocks.empty()) {
    throw TapeFormatError("Not an Ondra tape: it is empty");
  }
  return blocks;
}

} // namespace vitrine::devices
