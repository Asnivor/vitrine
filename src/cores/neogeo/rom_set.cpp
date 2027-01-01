// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The rules here are from MAME's list of the cartridges (hash/neogeo.xml, CC0-1.0, @ db241df3f0): they put all the sets
// of SNK's boards in it together as it does.

#include "cores/neogeo/rom_set.h"

#include "common/crc32.h"
#include "cores/neogeo/decryption.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>

namespace vitrine::cores::neogeo {
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kMegabyte = 0x100000;
constexpr std::size_t kNumberAt = 0x108;

// ---- the scrambled ones, by the checksum of their first program ROM, or of the SMA chip's ----
struct Scrambled {
  std::uint32_t checksum;
  ProgramCipher program = ProgramCipher::None;
  GraphicsChip chip = GraphicsChip::None;
  std::uint8_t key = 0;
  std::size_t characters = 0; // that are in the graphics; none if they have a ROM of their own
  std::size_t sample_block = 0;
  int sample_mix = -1;
};
constexpr std::size_t kSome = 0x20000;
constexpr std::size_t kMany = 0x80000;

constexpr auto k42 = GraphicsChip::Cmc42;
constexpr auto k50 = GraphicsChip::Cmc50;
using P = ProgramCipher;

constexpr std::array<Scrambled, 47> kScrambled = {{
    {0x8893DF89, P::Kof98},
    {0x5A96203E, P::None, k42, 0xBD, kSome}, // zupapa
    {0x4B8AC4FB, P::None, k42, 0x07, kSome}, // ganryu
    {0xFF8EFCFF, P::None, k42, 0x05, kSome}, // s1945p
    {0xDFA3C0F3, P::None, k42, 0x9F, kSome}, // preisle2
    {0x88A37F8B, P::None, k42, 0xF8, kSome}, // bangbead
    {0x61361082, P::None, k42, 0xFF, kSome}, // nitd
    {0xE0D4BC0A, P::None, k42, 0xFE, kSome}, // sengoku3
    {0x5B557201, P::None, k42, 0xFE, kSome},
    {0xF2C7DDFA, P::None, k42, 0x00, kSome}, // kof99ka
    {0x9C42CA85, P::None, k42, 0xAD, kMany}, // mslug3h
    {0x7766D09E, P::Kof99, k42, 0x00, kSome},
    {0x6C9D0647, P::Kof99, k42, 0x00, kSome},
    {0x9FCCC688, P::Kof99, k42, 0x00, kSome},
    {0x98BC93DC, P::Garou, k42, 0x06, kMany},
    {0x9AA450E6, P::Garou, k42, 0x06, kMany},
    {0x96C72233, P::GarouH, k42, 0x06, kMany},
    {0x9CD55736, P::Mslug3, k42, 0xAD, kMany},
    {0xC60D29B2, P::Mslug3a, k42, 0xAD, kMany},
    {0x71C6E6BB, P::Kof2000, k50, 0x00, kMany},
    {0x5F809DBE, P::None, k50, 0x00, kMany}, // kof2000n
    {0x9381750D, P::None, k50, 0x1E, kSome}, // kof2001
    {0x2AF7E741, P::None, k50, 0x1E, kSome},
    {0x2FB7F388, P::None, k50, 0xAC, kSome}, // jockeygp
    {0xB8F35532, P::None, k50, 0xAC, kSome},
    {0x27E4DEF3, P::None, k50, 0x31, kMany, 8}, // mslug4
    {0xC67F5C8D, P::None, k50, 0x31, kMany, 8},
    {0x806A6E04, P::None, k50, 0x31, 0, 8},      // ms4plus
    {0xB8CC969D, P::None, k50, 0x3F, kSome, 16}, // rotd
    {0xFF2FA719, P::None, k50, 0x3F, kSome, 16},
    {0xBF34E71C, P::None, k50, 0x2E, kSome, 4}, // pnyaa
    {0x112FE2C0, P::None, k50, 0x2E, kSome, 4},
    {0x9EDE7323, P::Kof2002, k50, 0xEC, kSome, 0, 0},
    {0x3AB03781, P::Kof2002, k50, 0xEC, 0, 0, 0}, // kf2k2pls
    {0x6A3A02F3, P::Kof2002, k50, 0xEC, 0, 0, 0},
    {0x5D4C2DC7, P::Kof2002, k50, 0x6A, kMany, 0, 1}, // matrim
    {0x4A2A09E6, P::Samsho5, k50, 0x0F, kSome, 0, 4},
    {0x7795FFFE, P::Samsho5, k50, 0x0F, kSome, 0, 4},
    {0xBF956089, P::Samsho5, k50, 0x0F, kSome, 0, 4},
    {0xFB7A6BBA, P::Samsho5Sp, k50, 0x0D, kSome, 0, 6},
    {0xC30A08DD, P::Samsho5Sp, k50, 0x0D, kSome, 0, 6},
    {0x9291794D, P::Samsho5Sp, k50, 0x0D, kSome, 0, 6},
    {0xD0466792, P::Mslug5, k50, 0x19, kSome, 0, 2},
    {0x3636690A, P::Mslug5, k50, 0x19, kSome, 0, 2},
    {0x38E2005E, P::Svc, k50, 0x57, kMany, 0, 3},
    {0x530ECC14, P::Kof2003, k50, 0x9D, kMany, 0, 5},
    {0xD0D0AE3E, P::Kof2003h, k50, 0x9D, kMany, 0, 5},
}};

// ---- which ROM a file is ----
struct Rom {
  char kind = 0; // p, s, m, v or c; "k" is an SMA chip's own program
  bool later = false;
  int number = 0;
  std::span<const std::uint8_t> data;
};

// "201-p1.p1", "045-pg2.sp2", "p1", "068-p1.bin": a letter for the kind and a number. The .ep1 and its like come after
// the .p1, or before a program ROM with a higher number than theirs ("red.ep2", "214-p5.p5").
std::optional<Rom> rom_from_name(const emu::NamedFile& file) {
  std::string name = file.name.substr(file.name.find_last_of('/') + 1);
  std::ranges::transform(name, name.begin(),
                         [](unsigned char letter) { return static_cast<char>(std::tolower(letter)); });
  if (name.ends_with("sma")) {
    return Rom{'k', false, 0, file.data};
  }
  std::string_view mark = name;
  const auto dot = mark.find_last_of('.');
  const auto end = dot == std::string_view::npos ? std::string_view{} : mark.substr(dot + 1);
  if (end == "bin" || end == "rom") {
    mark = mark.substr(0, dot);
    mark = mark.substr(mark.find_last_of("-_") + 1);
  } else if (!end.empty()) {
    mark = end;
  }
  const auto letters = mark.find_last_not_of("0123456789") + 1;
  if (letters == 0 || letters == mark.size() || mark.size() - letters > 3) {
    return std::nullopt;
  }
  const int number = std::stoi(std::string(mark.substr(letters)));
  mark = mark.substr(0, letters);
  if (mark.size() > 1 && mark.back() == 'g') {
    mark.remove_suffix(1);
  }
  if (std::string_view("psmvc").find(mark.back()) == std::string_view::npos ||
      !std::ranges::all_of(mark, [](char letter) { return letter >= 'a' && letter <= 'z'; })) {
    return std::nullopt;
  }
  return Rom{mark.back(), mark == "ep", number, file.data};
}

struct Set {
  std::array<std::vector<Rom>, 6> roms;
  std::vector<Rom>& of(char kind) { return roms[std::string_view("psmvck").find(kind)]; }
  [[nodiscard]] bool is_whole() { return !of('p').empty() && !of('m').empty() && !of('c').empty() && !of('v').empty(); }
};

// Those in the archive's root. An archive with a game's other versions has them in folders; if there is nothing in the
// root, a folder has the cartridge.
Set find_roms(std::span<const emu::NamedFile> files) {
  const auto folder = [](const emu::NamedFile& file) {
    const auto slash = file.name.find_last_of('/');
    return slash == std::string::npos ? std::string{} : file.name.substr(0, slash);
  };
  const auto from = [&](const std::string& wanted) {
    Set set;
    for (const emu::NamedFile& file : files) {
      if (file.data.empty() || folder(file) != wanted) {
        continue;
      }
      if (const auto rom = rom_from_name(file)) {
        set.of(rom->kind).push_back(*rom);
      }
    }
    auto& program = set.of('p');
    const auto later = [](const Rom& rom) { return rom.later; };
    const bool by_number = std::ranges::all_of(program, [&](const Rom& rom) {
      return rom.later ||
             std::ranges::all_of(program, [&](const Rom& other) { return !other.later || other.number < rom.number; });
    });
    if (by_number && std::ranges::any_of(program, later)) {
      for (Rom& rom : program) {
        rom.later = false;
      }
    }
    for (auto& kind : set.roms) {
      std::ranges::stable_sort(kind, {}, [](const Rom& rom) { return std::tuple(rom.later, rom.number); });
    }
    return set;
  };
  Set set = from("");
  for (auto file = files.begin(); file != files.end() && !set.is_whole(); ++file) {
    set = from(folder(*file));
  }
  return set;
}

// ---- putting them together ----
void put(Bytes& to, std::size_t at, std::size_t step, std::span<const std::uint8_t> from) {
  if (from.empty()) {
    return;
  }
  to.resize(std::max(to.size(), at + (from.size() - 1) * step + 1));
  for (std::size_t number = 0; number < from.size(); ++number) {
    to[at + number * step] = from[number];
  }
}

// The words have their low byte first, so that the text is in pairs.
bool has_title(std::span<const std::uint8_t> program, std::size_t at = 0) {
  constexpr std::string_view kTitle = "EN-OEG"; // NEO-GEO
  constexpr std::size_t kPlace = 0x100;
  return program.size() >= at + kPlace + kTitle.size() &&
         std::ranges::equal(program.subspan(at + kPlace, kTitle.size()), kTitle,
                            [](std::uint8_t byte, char letter) { return byte == static_cast<std::uint8_t>(letter); });
}

struct Program {
  Bytes bytes;
  bool by_bytes = false; // a prototype's: its ROMs have every second byte
};

Program put_program(Set& set, const Scrambled& known) {
  const auto& parts = set.of('p');
  Program program;
  Bytes& bytes = program.bytes;
  if (!set.of('k').empty()) {
    put(bytes, 0xC0000, 1, set.of('k').front().data);
    bytes.resize(kMegabyte);
  }
  if (known.program >= ProgramCipher::Mslug5 && parts.size() >= 2) {
    // The first two side by side, a word of each.
    for (std::size_t part = 0; part < 2; ++part) {
      const auto from = parts[part].data;
      bytes.resize(std::max(bytes.size(), from.size() * 2));
      for (std::size_t at = 0; at + 1 < from.size(); at += 2) {
        bytes[at * 2 + part * 2] = from[at];
        bytes[at * 2 + part * 2 + 1] = from[at + 1];
      }
    }
    if (parts.size() > 2) {
      put(bytes, 0x800000, 1, parts[2].data);
    }
  } else {
    for (const Rom& part : parts) {
      put(bytes, bytes.size(), 1, part.data);
    }
  }
  if (known.program != ProgramCipher::None) {
    if (!set.of('k').empty()) {
      bytes.resize(std::max(bytes.size(), 9 * kMegabyte));
    }
    decipher_program(bytes, known.program);
    return program;
  }
  if (bytes.size() == 2 * kMegabyte && parts.size() == 1) { // the board has its halves the other way round
    std::rotate(bytes.begin(), bytes.begin() + kMegabyte, bytes.end());
  }
  if (!has_title(bytes) && parts.size() == 2) {
    Bytes other;
    put(other, 1, 2, parts[0].data);
    put(other, 0, 2, parts[1].data);
    if (has_title(other)) {
      return {std::move(other), true};
    }
  }
  return program;
}

// The boards with 6M of graphics have half of these ROMs in another place.
bool is_folded(std::span<const std::uint8_t> first) {
  constexpr std::array<std::uint32_t, 8> kFirst = {0x6D1C4AA9, 0xFAA8EA99, 0xBAD2D67F, 0xDDAB98A7,
                                                   0xF72A939E, 0xD624C132, 0x53E1C002, 0x85EB5BCE};
  return first.size() == 2 * kMegabyte && std::ranges::find(kFirst, crc32(first)) != kFirst.end();
}

Bytes put_graphics(Set& set, bool by_fours) {
  constexpr std::size_t kLarge = 0x400000;
  const auto& parts = set.of('c');
  Bytes bytes;
  if (by_fours) {
    constexpr std::array<std::size_t, 4> kPlaces = {0, 2, 1, 3};
    for (std::size_t first = 0; first < parts.size(); first += 4) {
      const std::size_t at = (bytes.size() + 3) & ~std::size_t{3};
      for (std::size_t part = 0; part < 4 && first + part < parts.size(); ++part) {
        put(bytes, at + kPlaces[part], 4, parts[first + part].data);
      }
    }
    return bytes;
  }
  const bool folded = is_folded(parts.front().data);
  const bool large = std::ranges::any_of(parts, [](const Rom& part) { return part.data.size() >= kLarge; });
  for (std::size_t part = 0; part < parts.size(); ++part) {
    const auto data = parts[part].data;
    const std::size_t side = part & 1;
    if (folded) {
      const std::size_t half = std::min(data.size(), kMegabyte);
      const std::size_t at = part / 2 * 2 * kMegabyte + side;
      put(bytes, at, 2, data.first(half));
      put(bytes, at + 4 * kMegabyte, 2, data.subspan(half));
      continue;
    }
    if (side == 0) {
      const std::size_t unit = large ? 2 * kLarge : 2;
      bytes.resize((bytes.size() + unit - 1) / unit * unit);
    }
    const std::size_t at = side == 0 ? bytes.size() : bytes.size() + 1 - 2 * parts[part - 1].data.size();
    put(bytes, at, 2, data);
    if (side == 0) {
      bytes.resize(at + 2 * data.size());
    }
  }
  return bytes;
}

// The samples of the two parts of the sound chip. On most boards both have all of them.
std::array<Bytes, 2> put_samples(Set& set) {
  constexpr std::size_t kLarge = 0x400000;
  constexpr int kFirstOfB = 21;
  const auto& parts = set.of('v');
  const bool apart = std::ranges::any_of(parts, [](const Rom& part) { return part.number == kFirstOfB; });
  const bool large = std::ranges::any_of(parts, [](const Rom& part) { return part.data.size() >= kLarge; });
  std::array<Bytes, 2> samples;
  for (const Rom& part : parts) {
    Bytes& to = samples[apart && part.number >= kFirstOfB ? 1 : 0];
    const std::size_t unit = large ? kLarge : 1;
    put(to, (to.size() + unit - 1) / unit * unit, 1, part.data);
  }
  return samples;
}

std::uint32_t read_long(std::span<const std::uint8_t> from, std::size_t at) {
  return from[at] | static_cast<std::uint32_t>(from[at + 1]) << 8 | static_cast<std::uint32_t>(from[at + 2]) << 16 |
         static_cast<std::uint32_t>(from[at + 3]) << 24;
}

} // namespace

NeoFile NeoFile::parse(std::span<const std::uint8_t> image) {
  constexpr std::array<std::uint8_t, 4> kMagic = {'N', 'E', 'O', 1};
  constexpr std::size_t kSizes = 4;
  constexpr std::size_t kNumber = 40;
  if (image.size() < kHeadSize || !std::ranges::equal(image.first(kMagic.size()), kMagic)) {
    throw std::runtime_error("not a .neo file, or a cartridge's ROMs from MAME in an archive");
  }
  NeoFile file;
  file.number = read_long(image, kNumber);
  std::size_t at = kHeadSize;
  std::size_t kind = kSizes;
  for (auto* part :
       {&file.program, &file.characters, &file.sound_program, &file.samples_a, &file.samples_b, &file.graphics}) {
    const std::size_t size = read_long(image, kind);
    if (size > image.size() - at) {
      throw std::runtime_error("the .neo file isn't whole");
    }
    *part = image.subspan(at, size);
    at += size;
    kind += 4;
  }
  if (file.samples_b.empty()) {
    file.samples_b = file.samples_a;
  }
  if (file.program.size() < kNumberAt + 2 || file.sound_program.empty()) {
    throw std::runtime_error("the .neo file has no program");
  }
  return file;
}

std::optional<Bytes> neo_from_set(std::span<const emu::NamedFile> files) {
  Set set = find_roms(files);
  if (!set.is_whole()) {
    return std::nullopt;
  }
  const auto& first = set.of('k').empty() ? set.of('p').front() : set.of('k').front();
  const auto found = std::ranges::find(kScrambled, crc32(first.data), &Scrambled::checksum);
  const Scrambled known = found != kScrambled.end() ? *found : Scrambled{0};

  const Program program = put_program(set, known);
  if (!has_title(program.bytes)) {
    return std::nullopt;
  }
  Bytes graphics = put_graphics(set, program.by_bytes);
  decipher_graphics(graphics, known.chip, known.key);
  const auto& own = set.of('s');
  const Bytes characters = known.characters != 0 ? characters_in(graphics, known.characters)
                           : own.empty()         ? Bytes{}
                                                 : Bytes(own.front().data.begin(), own.front().data.end());
  Bytes sound(set.of('m').front().data.begin(), set.of('m').front().data.end());
  if (known.chip == GraphicsChip::Cmc50) {
    decipher_sound_program(sound);
  }
  auto samples = put_samples(set);
  if (known.sample_block != 0) {
    swap_samples(samples[0], known.sample_block);
  }
  if (known.sample_mix >= 0) {
    unmix_samples(samples[0], known.sample_mix);
  }

  Bytes image(NeoFile::kHeadSize);
  const auto put_long = [&image](std::size_t at, std::size_t value) {
    for (std::size_t byte = 0; byte < 4; ++byte) {
      image[at + byte] = static_cast<std::uint8_t>(value >> byte * 8 & 0xFF);
    }
  };
  image[0] = 'N';
  image[1] = 'E';
  image[2] = 'O';
  image[3] = 1;
  std::size_t at = 4;
  const std::array<const Bytes*, 6> parts = {&program.bytes, &characters, &sound, &samples[0], &samples[1], &graphics};
  for (const Bytes* part : parts) {
    put_long(at, part->size());
    at += 4;
    image.insert(image.end(), part->begin(), part->end());
  }
  put_long(40, program.bytes[kNumberAt] | std::size_t{program.bytes[kNumberAt + 1]} << 8);
  return image;
}

} // namespace vitrine::cores::neogeo
