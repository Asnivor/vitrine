// SPDX-License-Identifier: MIT AND BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// copyright-holders:Fabio Priuli
// Derived from: BizHawk @ b30494f03b src/BizHawk.Emulation.Cores/Consoles/Intellivision/Cartridge.cs, Intellicart.cs
// Derived from: MAME @ db241df3f0 src/devices/bus/intv/slot.cpp, ecs.cpp; the addresses in hash/intv.xml and
// intvecs.xml (CC0-1.0) Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew.

#include "cores/intellivision/cartridge.h"

#include <algorithm>
#include <cctype>
#include <initializer_list>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace vitrine::cores::intellivision {
namespace {

// Where the ROMs of a plain file go when nothing else says it, and the most that it can hold then.
constexpr std::string_view kUsual = "$0000-$1FFF=$5000\n$2000-$2FFF=$D000\n$3000-$3FFF=$F000\n";
constexpr std::size_t kUsualSize = 0x8000;
constexpr std::size_t kMostWords = 0x20000;

// The published cartridges that are otherwise, by the CRC-32 of their ROMs one after the other.
struct Known {
  std::uint32_t crc;
  std::string_view map;
};
constexpr std::string_view kImagic = "$0000-$1FFF=$4800\n";
constexpr std::string_view kNine = "$0000-$1FFF=$5000\n$2000-$3FFF=$9000\n";
constexpr std::string_view kDee = "$0000-$1FFF=$5000\n$2000-$3FFF=$D000\n";
constexpr std::string_view kLong = "$0000-$2FFF=$5000\n";
constexpr std::string_view kHover = "$0000-$1FFF=$5000\n$2000-$4FFF=$9000\n$5000-$5FFF=$D000\n";
constexpr std::string_view kFour = "$0000-$1FFF=$5000\n$2000-$3FFF=$9000\n$4000-$4FFF=$D000\n$5000-$5FFF=$F000\n";
constexpr Known kKnown[] = {
    {0x13FF363Cu, kImagic},
    {0xC047D487u, kImagic},
    {0x5E6A8CD8u, kImagic},
    {0xE806AD91u, kImagic},
    {0x515E1D7Eu, kNine},
    {0x0BF464C6u, kNine},
    {0x3289C8BAu, kNine},
    {0x13EE56F1u, kNine},
    {0xBB939881u, kNine},
    {0x800B572Fu, kNine},
    {0xA95021FCu, kNine},
    {0xB745C1CAu, kNine},
    {0x16BFB8EBu, kNine},
    {0x32076E9Du, kNine},
    {0x6802B191u, kNine},
    {0x23DC808Du, kNine},
    {0x59F5FA32u, kNine},
    {0x714ECD51u, kNine},
    {0x4CC46A04u, kDee},
    {0xA3ACD160u, kDee},
    {0x4422868Eu, kDee},
    {0xF3B0C759u, kDee},
    {0xE98B9163u, kDee},
    {0x4B23A757u, kLong},
    {0xD8F99AA2u, kLong},
    {0xA21C31C3u, kLong},
    {0xFF83FF80u, kHover},
    {0xB021ED7Bu, kHover},
    {0xD1D352A0u, kFour},
    {0xB472C719u, kFour},
    {0xEF1BEC41u, kFour},
    {0xD5363B8Cu, "$0000-$1FFF=$6000\n"},                                       // Centipede
    {0x159AF7F7u, "$0000-$1FFF=$5000\n$2000-$2FFF=$7000\n$3000-$3FFF=$9000\n"}, // Dig Dug
    {0x3B636837u, "$0000-$1FFF=$5000\n$2000-$4FFF=$8800\n$5000-$7FFF=$D000\n"}, // Ms. Pac-Man
    {0x47FDD8A8u, "$0000-$1FFF=$5000\n$2000-$37FF=$D000\n"},                    // Choplifter
    {0x869B4372u, "$0000-$0FFF=$5000\n$1000-$1FFF=$D000\n"},                    // Blow Out
    {0x7217CA7Bu, "$0000-$0FFF=$7000\n"},                                       // the test cartridges
    {0xBD8A6569u, "$0000-$0FFF=$5000\n$1000-$1FFF=$7000\n"},
    {0xB6589E67u, "$0000-$1FFF=$5000\n$2000-$4FFF=$D000\n"},                               // Super Chef
    {0x752FD927u, "$0000-$1FFF=$5000\n[memattr]\n$D000-$D3FF=RAM 8\n"},                    // Chess
    {0x3825C25Bu, "$0000-$1FFF=$5000\n[memattr]\n$D000-$D7FF=RAM 8\n"},                    // Land Battle
    {0x95F97C59u, "$0000-$1FFF=$5000\n$2000-$3FFF=$9000\n[memattr]\n$D000-$D3FF=RAM 8\n"}, // Triple Challenge
    {0xC2063C08u, "$0000-$1FFF=$5000\n$2000-$3FFF=$D000\n"
                  "$4000-$4FFF=$F000 PAGE 0\n$5000-$5FFF=$F000 PAGE 1\n"}, // World Series Baseball
    {0xCE8FC699u, "$0000-$1FFF=$5000\n$2000-$3FFF=$9000\n$4000-$4FFF=$D000\n$5000-$5FFF=$F000\n"
                  "[memattr]\n$8800-$8FFF=RAM 8\n"}, // Game Factory
};

// The programs for the Entertainment Computer System.
constexpr std::array<std::uint32_t, 9> kForComputer = {0xEE5F1BE2u, 0xFF68AA22u, 0x9D57498Fu, 0x0B50A367u, 0xE9E3F60Du,
                                                       0xC2063C08u, 0xCE8FC699u, 0xE5D1A8D2u, 0x30E2819Bu};

std::uint32_t crc32(std::span<const std::uint8_t> bytes) {
  std::uint32_t crc = ~0u;
  for (const std::uint8_t byte : bytes) {
    crc ^= byte;
    for (int bit = 0; bit < 8; ++bit) {
      crc = (crc & 1) != 0 ? crc >> 1 ^ 0xEDB88320u : crc >> 1;
    }
  }
  return ~crc;
}

[[noreturn]] void refuse(const std::string& why) {
  throw std::runtime_error("This isn't a cartridge for the Intellivision: " + why);
}

// ---- a file with its map (merge) ----
// The mark, the map's length in four bytes from the lowest, the map, and the ROMs.
constexpr std::string_view kMark = "INTVMAP1";
constexpr std::size_t kMarkedStart = kMark.size() + 4;

struct Marked {
  std::span<const std::uint8_t> map;
  std::span<const std::uint8_t> roms;
};
std::optional<Marked> marked(std::span<const std::uint8_t> image) {
  if (image.size() < kMarkedStart ||
      !std::equal(kMark.begin(), kMark.end(), image.begin(),
                  [](char letter, std::uint8_t byte) { return static_cast<std::uint8_t>(letter) == byte; })) {
    return std::nullopt;
  }
  std::size_t length = 0;
  for (std::size_t byte = 0; byte < 4; ++byte) {
    length |= static_cast<std::size_t>(image[kMark.size() + byte]) << (8 * byte);
  }
  if (length > image.size() - kMarkedStart) {
    return std::nullopt;
  }
  return Marked{image.subspan(kMarkedStart, length), image.subspan(kMarkedStart + length)};
}
std::span<const std::uint8_t> roms_of(std::span<const std::uint8_t> image) {
  const auto with_map = marked(image);
  return with_map ? with_map->roms : image;
}
std::vector<std::uint8_t> mark(std::string_view map, std::span<const std::uint8_t> roms) {
  std::vector<std::uint8_t> out(kMark.begin(), kMark.end());
  for (std::size_t byte = 0; byte < 4; ++byte) {
    out.push_back(static_cast<std::uint8_t>((map.size() >> (8 * byte)) & 0xFF));
  }
  out.insert(out.end(), map.begin(), map.end());
  out.insert(out.end(), roms.begin(), roms.end());
  return out;
}

// ---- the Intellicart's file ----
constexpr std::uint8_t kIntellicart = 0xA8;
constexpr std::size_t kAttributes = 16; // half a byte for each 2K
constexpr std::size_t kTables = 48;     // with a byte for each 2K after them

bool is_intellicart(std::span<const std::uint8_t> image) {
  constexpr std::size_t kLeast = 3 + kTables + 2;
  return image.size() > kLeast && image[0] == kIntellicart && image[2] == static_cast<std::uint8_t>(~image[1]);
}

// CCITT's, from the upper bit.
class Check {
public:
  void add(std::uint8_t byte) {
    value_ ^= static_cast<std::uint32_t>(byte) << 8;
    for (int bit = 0; bit < 8; ++bit) {
      value_ = ((value_ & 0x8000) != 0 ? value_ << 1 ^ 0x1021 : value_ << 1) & 0xFFFF;
    }
  }
  [[nodiscard]] bool matches(std::uint8_t upper, std::uint8_t lower) const {
    return value_ == static_cast<std::uint32_t>(upper << 8 | lower);
  }

private:
  std::uint32_t value_ = 0xFFFF;
};

struct Segment {
  std::uint32_t first = 0;
  std::uint32_t last = 0;
  std::span<const std::uint8_t> bytes;
};
struct Segments {
  std::vector<Segment> list;
  std::span<const std::uint8_t> tables;
};
Segments read_segments(std::span<const std::uint8_t> image) {
  Segments out;
  std::size_t at = 3;
  const auto take = [&](std::size_t count) {
    if (count > image.size() - at) {
      refuse("the file is cut short.");
    }
    const auto part = image.subspan(at, count);
    at += count;
    return part;
  };
  const auto check = [&](std::initializer_list<std::span<const std::uint8_t>> parts) {
    Check sum;
    for (const auto part : parts) {
      std::ranges::for_each(part, [&](std::uint8_t byte) { sum.add(byte); });
    }
    const auto wanted = take(2);
    if (!sum.matches(wanted[0], wanted[1])) {
      refuse("a checksum is wrong.");
    }
  };
  for (int left = image[1]; left > 0; --left) {
    const auto range = take(2);
    if (range[1] < range[0]) {
      refuse("a part of it ends before it begins.");
    }
    Segment segment{static_cast<std::uint32_t>(range[0]) << 8, static_cast<std::uint32_t>(range[1]) << 8 | 0xFF, {}};
    segment.bytes = take(2 * (std::size_t{segment.last} - segment.first + 1));
    check({range, segment.bytes});
    out.list.push_back(segment);
  }
  out.tables = take(kTables);
  check({out.tables});
  return out;
}

// ---- the text of a map ----
std::string lower(std::string_view text) {
  std::string out(text);
  std::ranges::transform(out, out.begin(), [](char letter) {
    return static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
  });
  return out;
}

// Reads "$5000 - $6FFF = $D000 PAGE 1" a piece at a time.
class Line {
public:
  explicit Line(std::string_view text) : text_(text) {}

  [[nodiscard]] std::optional<std::uint32_t> address() {
    skip();
    if (!accept('$')) {
      return std::nullopt;
    }
    return digits(16);
  }
  [[nodiscard]] std::optional<std::uint32_t> digits(std::uint32_t base) {
    skip();
    std::uint32_t value = 0;
    int count = 0;
    for (; !text_.empty() && count < 8; ++count, text_.remove_prefix(1)) {
      const char letter = text_.front();
      const int digit = letter >= '0' && letter <= '9'   ? letter - '0'
                        : letter >= 'a' && letter <= 'f' ? letter - 'a' + 10
                                                         : 16;
      if (digit >= static_cast<int>(base)) {
        break;
      }
      value = value * base + static_cast<std::uint32_t>(digit);
    }
    return count == 0 ? std::nullopt : std::optional(value);
  }
  [[nodiscard]] bool empty() const { return text_.empty(); }
  bool accept(char letter) {
    skip();
    if (text_.empty() || text_.front() != letter) {
      return false;
    }
    text_.remove_prefix(1);
    return true;
  }
  bool accept(std::string_view word) {
    skip();
    if (!text_.starts_with(word)) {
      return false;
    }
    text_.remove_prefix(word.size());
    return true;
  }

private:
  void skip() {
    while (!text_.empty() && (text_.front() == ' ' || text_.front() == '\t')) {
      text_.remove_prefix(1);
    }
  }
  std::string_view text_;
};

// What a cartridge may answer at: not the console's own registers, ROMs and memories below 4000h.
bool is_free(std::uint32_t address) {
  return (address >= 0x0400 && address < 0x1000) || (address >= 0x2000 && address < 0x3000) || address >= 0x4000;
}

// ---- files named by their addresses ----
struct Part {
  std::uint32_t address = 0;
  int page = -1;
  std::span<const std::uint8_t> bytes;
};
std::optional<Part> part_of(const emu::NamedFile& file) {
  const std::string name = lower(file.name);
  const auto dot = name.rfind('.');
  if (dot == std::string::npos || name.size() - dot != 3) {
    return std::nullopt;
  }
  Line extension(std::string_view(name).substr(dot + 1));
  const auto upper = extension.digits(16);
  if (!upper || !extension.empty() || !is_free(*upper << 8) || file.data.empty() || file.data.size() % 2 != 0) {
    return std::nullopt;
  }
  Part part{*upper << 8, -1, file.data};
  if (const auto page = name.find("(page "); page != std::string::npos) {
    part.page = name[page + 6] == '1' ? 1 : 0;
  }
  return part;
}

} // namespace

void Pages::write(std::uint16_t address, std::uint16_t value) {
  constexpr std::uint16_t kLast = 0xFFF;
  constexpr std::uint16_t kChoose = 0xA50;
  const int segment = address >> 12;
  if ((address & kLast) == kLast && (value & 0xFFF0) == (segment << 12 | kChoose)) {
    pages_[static_cast<std::size_t>(segment)] = static_cast<std::uint8_t>(value & 0xF);
  }
}

// ---- what a file is ----

Cartridge::Map Cartridge::parse_map(std::span<const std::uint8_t> text) {
  enum class Under { Roms, Memory, Other } under = Under::Roms;
  Map map;
  for (std::size_t at = 0; at < text.size();) {
    std::string line;
    for (; at < text.size() && text[at] != '\n'; ++at) {
      line += static_cast<char>(text[at]);
    }
    ++at;
    line = lower(std::string_view(line).substr(0, line.find(';')));
    Line words(line);
    if (words.accept('[')) {
      under = words.accept("mapping") ? Under::Roms : words.accept("memattr") ? Under::Memory : Under::Other;
      continue;
    }
    if (under == Under::Other) {
      continue;
    }
    const auto first = words.address();
    if (!first || !words.accept('-')) {
      continue;
    }
    const auto last = words.address();
    if (!last || *last < *first || !words.accept('=')) {
      refuse("its .cfg has a line that can't be read: " + line);
    }
    if (under == Under::Roms) {
      const auto to = words.address();
      if (!to) {
        refuse("its .cfg has a line that can't be read: " + line);
      }
      const int page = words.accept("page") ? static_cast<int>(words.digits(16).value_or(0)) : -1;
      map.roms.push_back({*first, {*to, *to + (*last - *first), page}});
    } else if (words.accept("ram")) {
      map.rams.push_back({{*first, *last, -1}, words.digits(10).value_or(16) == 8});
    }
  }
  return map;
}

Cartridge::Map Cartridge::map_of(std::span<const std::uint8_t> image) {
  const auto as_bytes = [](std::string_view text) { return std::vector<std::uint8_t>(text.begin(), text.end()); };
  if (const auto with_map = marked(image)) {
    return parse_map(with_map->map);
  }
  const auto known = std::ranges::find(kKnown, crc32(image), &Known::crc);
  if (known != std::end(kKnown)) {
    return parse_map(as_bytes(known->map));
  }
  if (image.size() > kUsualSize) {
    refuse("it is too large for the usual addresses. Put its .cfg beside it, with the same name.");
  }
  return parse_map(as_bytes(kUsual));
}

void Cartridge::check(std::span<const std::uint8_t> image) {
  if (is_intellicart(image)) {
    static_cast<void>(read_segments(image));
    return;
  }
  const auto roms = roms_of(image);
  if (roms.empty() || roms.size() % 2 != 0) {
    refuse("its words are two bytes each.");
  }
  if (roms.size() > 2 * kMostWords) {
    refuse("it is too large.");
  }
  if (map_of(image).roms.empty()) {
    refuse("its .cfg places nothing.");
  }
}

bool Cartridge::needs_computer(std::span<const std::uint8_t> image) {
  return std::ranges::find(kForComputer, crc32(roms_of(image))) != kForComputer.end();
}

std::optional<std::vector<std::uint8_t>> Cartridge::merge(std::span<const emu::NamedFile> files) {
  const emu::NamedFile* binary = nullptr;
  const emu::NamedFile* map = nullptr;
  std::vector<Part> parts;
  std::string set; // of the parts: their name up to the page and the address
  // An archive with a game's other versions has those in folders
  const auto in_folder = [](const emu::NamedFile& file) { return file.name.find('/') != std::string::npos; };
  const bool any_outside = !std::ranges::all_of(files, in_folder);
  for (const emu::NamedFile& file : files) {
    if (any_outside && in_folder(file)) {
      continue;
    }
    const std::string name = lower(file.name);
    if (name.ends_with(".cfg")) {
      map = &file;
    } else if (name.ends_with(".bin") || name.ends_with(".int") || name.ends_with(".itv")) {
      if (binary != nullptr) { // several games
        return std::nullopt;
      }
      binary = &file;
    } else if (auto part = part_of(file)) {
      std::string stem = name.substr(0, name.rfind('.'));
      stem = stem.substr(0, stem.find(" (page "));
      if (!parts.empty() && stem != set) { // several games
        return std::nullopt;
      }
      set = std::move(stem);
      parts.push_back(*part);
    }
  }
  if (binary != nullptr) {
    if (map == nullptr) {
      return std::nullopt;
    }
    const std::string text(map->data.begin(), map->data.end());
    return mark(text, binary->data);
  }
  if (parts.empty()) {
    return std::nullopt;
  }

  std::ranges::sort(parts, {}, [](const Part& part) { return std::pair(part.address, part.page); });
  constexpr std::string_view kDigits = "0123456789ABCDEF";
  const auto hex = [&](std::size_t value) {
    std::string out = "$";
    for (int shift = 16; shift >= 0; shift -= 4) {
      out += kDigits[(value >> shift) & 15];
    }
    return out;
  };
  std::string text;
  std::vector<std::uint8_t> roms;
  for (const Part& part : parts) {
    const std::size_t from = roms.size() / 2;
    text += hex(from) + "-" + hex(from + part.bytes.size() / 2 - 1) + "=" + hex(part.address);
    text += part.page >= 0 ? " PAGE " + std::to_string(part.page) + "\n" : "\n";
    roms.insert(roms.end(), part.bytes.begin(), part.bytes.end());
  }
  // The names don't say whether there is memory too
  const auto known = std::ranges::find(kKnown, crc32(roms), &Known::crc);
  return mark(known != std::end(kKnown) ? std::string(known->map) : text, roms);
}

// ---- in the slot ----

void Cartridge::remove() {
  words_.assign(kWords, 0xFFFF);
  uses_.fill(0);
  filled_.fill(false);
  pages_.clear();
}

void Cartridge::insert(std::span<const std::uint8_t> image) {
  remove();
  if (is_intellicart(image)) {
    insert_segments(image);
  } else {
    insert_mapped(roms_of(image), map_of(image));
  }
  clear_ram();
}

void Cartridge::insert_mapped(std::span<const std::uint8_t> image, const Map& map) {
  for (const Map::Rom& rom : map.roms) {
    const std::size_t from = 2 * std::size_t{rom.offset};
    if (from < image.size()) {
      Region at = rom.at;
      const auto words = static_cast<std::uint32_t>((image.size() - from) / 2);
      at.last = std::min(at.last, at.first + words - 1);
      place(at, image.subspan(from));
      if (at.page < 0) {
        allow(at, kRead);
      }
    }
  }
  for (const Map::Ram& ram : map.rams) {
    allow(ram.at, static_cast<std::uint8_t>(kRead | kWrite | (ram.narrow ? kNarrow : 0)));
  }
}

void Cartridge::insert_segments(std::span<const std::uint8_t> image) {
  const Segments segments = read_segments(image);
  for (const Segment& segment : segments.list) {
    place({segment.first, segment.last, -1}, segment.bytes);
  }
  constexpr std::uint32_t kPiece = 0x800;
  for (std::uint32_t piece = 0; piece < kWords / kPiece; ++piece) {
    const auto use = static_cast<std::uint8_t>((segments.tables[piece / 2] >> (piece % 2 * 4)) & 7);
    // The lower halves of each 4K have their limits first
    const std::uint8_t limits = segments.tables[kAttributes + piece % 2 * kAttributes + piece / 2];
    const std::uint32_t start = piece * kPiece;
    const std::uint32_t first = start + ((limits >> 4) & 7u) * kBlockWords;
    const std::uint32_t last = start + (limits & 7u) * kBlockWords + kBlockWords - 1;
    if (use != 0 && first < last) {
      allow({first, last, -1}, use);
    }
  }
}

void Cartridge::place(const Region& at, std::span<const std::uint8_t> bytes) {
  constexpr std::uint32_t kSegmentWords = 0x1000;
  for (std::uint32_t address = at.first; address <= at.last && address < kWords; ++address) {
    const std::size_t from = 2 * std::size_t{address - at.first};
    if (from + 1 >= bytes.size() || !is_free(address)) {
      continue;
    }
    const auto word = static_cast<std::uint16_t>(bytes[from] << 8 | bytes[from + 1]);
    if (at.page < 0) {
      words_[address] = word;
      filled_[address / kBlockWords] = true;
      continue;
    }
    const int segment = static_cast<int>(address / kSegmentWords);
    auto page =
        std::ranges::find_if(pages_, [&](const Page& one) { return one.segment == segment && one.number == at.page; });
    if (page == pages_.end()) {
      pages_.push_back({segment, at.page, {}, std::vector<std::uint16_t>(kSegmentWords, 0xFFFF)});
      page = std::prev(pages_.end());
    }
    const std::uint32_t inside = address % kSegmentWords;
    page->words[inside] = word;
    page->present[inside / kBlockWords] = 1;
    auto& there = uses_[address / kBlockWords];
    there = static_cast<std::uint8_t>(there | kPaged);
  }
}

void Cartridge::allow(const Region& at, std::uint8_t use) {
  for (std::uint32_t address = at.first; address <= at.last && address < kWords; address += kBlockWords) {
    if (is_free(address)) {
      auto& there = uses_[address / kBlockWords];
      there = static_cast<std::uint8_t>(there | use);
    }
  }
}

const std::uint16_t* Cartridge::paged(std::uint16_t address, const Pages& pages) const {
  const int segment = address >> 12;
  const std::size_t inside = address & 0xFFF;
  for (const Page& page : pages_) {
    if (page.segment == segment && page.number == pages.of(address) && page.present[inside / kBlockWords] != 0) {
      return &page.words[inside];
    }
  }
  return nullptr;
}

void Cartridge::clear_ram() {
  for (std::size_t block = 0; block < kBlocks; ++block) {
    if ((uses_[block] & kWrite) != 0 && !filled_[block]) {
      std::fill_n(words_.begin() + static_cast<std::ptrdiff_t>(block * kBlockWords), kBlockWords, std::uint16_t{0});
    }
  }
}

void Cartridge::sync_state(emu::StateArchive& archive) {
  archive.section("cartridge", 1, [&] {
    for (std::size_t block = 0; block < kBlocks; ++block) {
      if ((uses_[block] & kWrite) != 0) {
        archive.sync_array("ram_" + std::to_string(block), std::span(words_).subspan(block * kBlockWords, kBlockWords));
      }
    }
  });
}

} // namespace vitrine::cores::intellivision
