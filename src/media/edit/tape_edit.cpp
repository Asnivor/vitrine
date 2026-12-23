// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/edit/tape_edit.h"

#include "common/compress.h"
#include "media/filesystems/tape/tape_list.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <format>
#include <functional>
#include <iterator>
#include <numeric>
#include <stdexcept>
#include <utility>

namespace vitrine::media {
namespace {

using Bytes = std::vector<std::uint8_t>;
using View = std::span<const std::uint8_t>;

constexpr auto kFormats = std::to_array<std::string_view>({"tap", "tzx", "pzx", "uef", "msxcas", "mzf"});
constexpr std::array<std::uint8_t, 8> kMsxMark = {0x1F, 0xA6, 0xDE, 0xBA, 0xCC, 0x13, 0x7D, 0x74};
constexpr std::size_t kMzHeader = 128;
constexpr int kRomPause = 1000; // milliseconds between two blocks the Spectrum's ROM saves

void put(Bytes& to, std::uint64_t value, int count) {
  for (int i = 0; i < count; ++i) {
    to.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
  }
}
void set(Bytes& in, std::size_t at, std::uint64_t value, int count) {
  for (int i = 0; i < count; ++i) {
    in.at(at + static_cast<std::size_t>(i)) = static_cast<std::uint8_t>(value >> (8 * i));
  }
}
void append(Bytes& to, View from) { to.insert(to.end(), from.begin(), from.end()); }

std::uint32_t le24(View d, std::size_t at) {
  return at + 3 <= d.size() ? le16(d, at) | static_cast<std::uint32_t>(d[at + 2]) << 16 : 0;
}

[[noreturn]] void cut_short() {
  throw std::runtime_error("the tape is damaged or cut short, so it can't be changed safely");
}

int exclusive_or(View d) { return std::accumulate(d.begin(), d.end(), 0, std::bit_xor<int>()); }

// ---- where each format's blocks end ----

// A TZX block's length, its number's byte included. The specification's rule for a block not known here is that its
// length comes first, in four bytes.
std::uint64_t tzx_length(View d) {
  switch (d[0]) {
  case 0x10:
    return 5u + le16(d, 3);
  case 0x11:
    return 19u + le24(d, 16);
  case 0x12:
    return 5;
  case 0x13:
    return d.size() > 1 ? 2u + 2u * d[1] : 0;
  case 0x14:
    return 11u + le24(d, 8);
  case 0x15:
    return 9u + le24(d, 6);
  case 0x20:
  case 0x23:
  case 0x24:
    return 3;
  case 0x21:
  case 0x30:
    return d.size() > 1 ? 2u + d[1] : 0;
  case 0x22:
  case 0x25:
  case 0x27:
    return 1;
  case 0x26:
    return 3u + 2u * le16(d, 1);
  case 0x28:
  case 0x32:
    return 3u + le16(d, 1);
  case 0x31:
    return d.size() > 2 ? 3u + d[2] : 0;
  case 0x33:
    return d.size() > 1 ? 2u + 3u * d[1] : 0;
  case 0x34:
    return 9;
  case 0x35:
    return 21ull + le32(d, 17);
  case 0x40:
    return 5u + le24(d, 2);
  case 0x5A:
    return 10;
  default:
    return 5ull + le32(d, 1);
  }
}

struct Split {
  Bytes head;
  std::vector<Bytes> pieces;
};

bool msx_mark_at(View d, std::size_t at) {
  return at + 8 <= d.size() &&
         std::equal(kMsxMark.begin(), kMsxMark.end(), d.begin() + static_cast<std::ptrdiff_t>(at));
}

Split split(std::string_view format, View d) {
  Split out;
  std::size_t at = 0;
  const auto head = [&](std::size_t size) {
    if (size > d.size()) {
      cut_short();
    }
    out.head.assign(d.begin(), d.begin() + static_cast<std::ptrdiff_t>(size));
    at = size;
  };
  const auto take = [&](std::uint64_t size) {
    if (size == 0 || size > d.size() - at) {
      cut_short();
    }
    const auto part = d.subspan(at, static_cast<std::size_t>(size));
    out.pieces.emplace_back(part.begin(), part.end());
    at += static_cast<std::size_t>(size);
  };
  if (format == "tzx") {
    head(10);
    while (at < d.size()) {
      take(tzx_length(d.subspan(at)));
    }
  } else if (format == "tap") {
    while (at < d.size()) {
      take(at + 2 <= d.size() ? 2u + le16(d, at) : 0);
    }
  } else if (format == "pzx") {
    head(8 + static_cast<std::size_t>(std::min<std::uint64_t>(le32(d, 4), d.size())));
    while (at < d.size()) {
      take(at + 8 <= d.size() ? 8ull + le32(d, at + 4) : 0);
    }
  } else if (format == "uef") {
    head(12);
    while (at < d.size()) {
      take(at + 6 <= d.size() ? 6ull + le32(d, at + 2) : 0);
    }
  } else if (format == "msxcas") {
    std::size_t first = 0;
    while (first < d.size() && !msx_mark_at(d, first)) {
      first += 8;
    }
    head(std::min(first, d.size()));
    while (at < d.size()) {
      auto end = at + 8;
      while (end < d.size() && !msx_mark_at(d, end)) {
        end += 8;
      }
      take(std::min(end, d.size()) - at);
    }
  } else if (format == "mzf") {
    while (at < d.size()) {
      take(at + kMzHeader <= d.size() ? kMzHeader + le16(d, at + 0x12) : 0);
    }
  } else {
    throw std::runtime_error("the blocks of this kind of tape can't be changed yet");
  }
  return out;
}

// ---- what a block is ----

// Whether these are the bytes of a header of the Spectrum's: its flag, its kind, a name, three numbers and the check.
bool spectrum_header(View d) { return d.size() == 19 && d[0] == 0 && d[1] < 4; }

std::string spectrum_about(View d) {
  switch (d[1]) {
  case 0:
    return le16(d, 14) < 0x8000 ? std::format("BASIC LINE {}, {} bytes", le16(d, 14), le16(d, 12))
                                : std::format("BASIC, {} bytes", le16(d, 12));
  case 1:
    return "number array";
  case 2:
    return "text array";
  default:
    return std::format("CODE {},{}", le16(d, 14), le16(d, 12));
  }
}

// The Spectrum's and the CPC's blocks of bytes.
void describe_data(PieceInfo& info, View d) {
  info.checked = d.size() >= 2 && (d[0] == 0 || d[0] == 0xFF);
  info.good = !info.checked || exclusive_or(d) == 0;
  if (spectrum_header(d)) {
    info.title = tape_text(d.subspan(2, 10));
    info.name = "Header: " + info.title;
    info.about = spectrum_about(d);
  } else {
    info.name = "Data";
    info.about = std::format("{} bytes{}", info.checked ? d.size() - 2 : d.size(),
                             d.empty() || info.checked ? "" : std::format(", flag {}", d[0]));
  }
}

std::string seconds(std::uint32_t ms) { return std::format("{}.{:03} s", ms / 1000, ms % 1000); }

void describe_tzx(PieceInfo& info, View d) {
  const auto text = [&](std::size_t from) { return from < d.size() ? tape_text(d.subspan(from)) : std::string{}; };
  const auto contents = [&](std::size_t at, std::size_t pause) {
    info.at = std::min(at, d.size());
    info.size = d.size() - info.at;
    if (pause != 0) {
      info.pause_ms = static_cast<int>(le16(d, pause));
    }
  };
  switch (d[0]) {
  case 0x10:
    contents(5, 1);
    describe_data(info, d.subspan(info.at));
    break;
  case 0x11:
    contents(19, 14);
    describe_data(info, d.subspan(info.at));
    info.about += ", at its own speed";
    break;
  case 0x14:
    contents(11, 6);
    describe_data(info, d.subspan(info.at));
    info.about += ", without a tone before it";
    break;
  case 0x15:
    contents(9, 3);
    info.name = "Direct recording";
    info.about = std::format("{} bytes of samples", info.size);
    break;
  case 0x12:
    info.name = "Tone";
    info.about = std::format("{} pulses of {} T-states", le16(d, 3), le16(d, 1));
    break;
  case 0x13:
    info.name = "Pulses";
    info.about = std::format("{} of them", d.size() > 1 ? d[1] : 0);
    break;
  case 0x18:
  case 0x19:
    info.name = d[0] == 0x18 ? "CSW recording" : "Generalized data";
    info.about = std::format("{} bytes", d.size() - 5);
    info.pause_ms = static_cast<int>(le16(d, 5));
    break;
  case 0x20: {
    const auto ms = le16(d, 1);
    info.name = ms == 0 ? "Stop the tape" : "Silence";
    info.about = ms == 0 ? "" : seconds(ms);
    info.pause_ms = static_cast<int>(ms);
    break;
  }
  case 0x21:
    info.name = "Group: " + text(2);
    break;
  case 0x22:
    info.name = "End of the group";
    break;
  case 0x23:
    info.name = "Jump";
    info.about = std::format("{:+} blocks", static_cast<std::int16_t>(le16(d, 1)));
    info.jumps = true;
    break;
  case 0x24:
    info.name = "Loop";
    info.about = std::format("{} times", le16(d, 1));
    break;
  case 0x25:
    info.name = "End of the loop";
    break;
  case 0x26:
  case 0x28:
    info.name = d[0] == 0x26 ? "Calls" : "Choice of blocks";
    info.jumps = true;
    break;
  case 0x27:
    info.name = "Return from a call";
    break;
  case 0x2A:
    info.name = "Stop the tape on a 48K";
    break;
  case 0x2B:
    info.name = "Signal level";
    info.about = d.size() > 5 && d[5] != 0 ? "high" : "low";
    break;
  case 0x30:
    info.name = "Text";
    info.about = text(2);
    break;
  case 0x31:
    info.name = "Message";
    info.about = text(3);
    break;
  case 0x32:
    info.name = "About the tape";
    if (d.size() > 6 && d[4] == 0) { // the first entry, when that is the title
      info.about = tape_text(d.subspan(6, std::min<std::size_t>(d[5], d.size() - 6)));
    }
    break;
  case 0x33:
    info.name = "Machines it is for";
    break;
  case 0x35:
    info.name = "Custom: " + tape_text(d.subspan(1, std::min<std::size_t>(16, d.size() - 1)));
    break;
  case 0x4B:
    info.name = "MSX or other Kansas City data";
    info.at = std::min<std::size_t>(17, d.size());
    info.size = d.size() - info.at;
    info.about = std::format("{} bytes", info.size);
    info.pause_ms = static_cast<int>(le16(d, 5));
    break;
  case 0x5A:
    info.name = "Another tape's start";
    break;
  default:
    info.name = std::format("Block of type {:02X}h", d[0]);
    info.about = std::format("{} bytes", d.size());
    break;
  }
}

// A PZX data block's bytes come after its count of bits, its tail and the pulses of a 0 and of a 1.
std::size_t pzx_contents(View d) { return d.size() < 16 ? d.size() : 16u + 2u * (d[14] + std::size_t{d[15]}); }

void describe_pzx(PieceInfo& info, View d) {
  const std::string_view tag(reinterpret_cast<const char*>(d.data()), 4);
  if (tag == "DATA") {
    info.at = std::min(pzx_contents(d), d.size());
    info.size = d.size() - info.at;
    describe_data(info, d.subspan(info.at));
  } else if (tag == "PULS") {
    info.name = "Pulses";
    info.about = std::format("{} bytes of them", d.size() - 8);
  } else if (tag == "PAUS") {
    const auto ms = static_cast<std::uint32_t>((le32(d, 8) & 0x7FFFFFFF) / 3500);
    info.name = "Silence";
    info.about = seconds(ms);
    info.pause_ms = static_cast<int>(ms);
  } else if (tag == "BRWS") {
    info.name = "Text";
    info.about = tape_text(d.subspan(8));
  } else if (tag == "STOP") {
    info.name = "Stop the tape";
  } else {
    info.name = "Block " + tape_text(d.first(4));
    info.about = std::format("{} bytes", d.size() - 8);
  }
}

std::uint16_t acorn_crc(View data) {
  std::uint16_t crc = 0;
  for (const auto b : data) {
    crc = static_cast<std::uint16_t>(crc ^ b << 8);
    for (int i = 0; i < 8; ++i) {
      crc = static_cast<std::uint16_t>((crc & 0x8000) != 0 ? crc << 1 ^ 0x1021 : crc << 1);
    }
  }
  return crc;
}

void describe_uef(PieceInfo& info, View d) {
  const auto type = le16(d, 0);
  const auto body = d.subspan(6);
  if (type == 0x100 || (type == 0x104 && body.size() > 3)) {
    info.at = type == 0x100 ? 6 : 9;
    info.size = d.size() - info.at;
    info.name = "Data";
    info.about = std::format("{} bytes", info.size);
    const auto block = d.subspan(info.at);
    const auto start = block.first(std::min<std::size_t>(12, block.size()));
    const auto end = std::ranges::find(start, std::uint8_t{0});
    if (!block.empty() && block[0] == 0x2A) {
      const auto name = static_cast<std::size_t>(end - start.begin());
      if (name < 12 && block.size() >= name + 20) { // a block as the MOS saves it
        const auto h = block.subspan(name + 1);
        info.name = std::format("{} {:02X}", tape_text(block.subspan(1, name - 1)), le16(h, 8));
        info.about = std::format("load &{:06X}, run &{:06X}, {} bytes", le32(h, 0) & 0xFFFFFF, le32(h, 4) & 0xFFFFFF,
                                 le16(h, 10));
        const std::size_t length = le16(h, 10);
        const auto big = [](View v, std::size_t at) { return v[at] << 8 | v[at + 1]; };
        info.checked = true;
        info.good =
            acorn_crc(block.subspan(1, name + 17)) == big(h, 17) &&
            (length == 0 || (h.size() >= 19 + length + 2 && acorn_crc(h.subspan(19, length)) == big(h, 19 + length)));
      }
    }
  } else if (type == 0x110 || type == 0x111) {
    info.name = "Tone";
    info.about = std::format("{} cycles", le16(body, 0));
  } else if (type == 0x112 || type == 0x116) {
    info.name = "Silence";
  } else if (type < 0x100) {
    info.name = type == 0 ? "Made by" : "Text";
    info.about = tape_text(body.first(std::min<std::size_t>(body.size(), 200)));
  } else {
    info.name = std::format("Chunk &{:04X}", type);
    info.about = std::format("{} bytes", body.size());
  }
}

void describe_msx(PieceInfo& info, View d) {
  const auto body = d.subspan(8);
  info.at = 8;
  info.size = body.size();
  if (body.size() >= 16 && (body[0] == 0xD0 || body[0] == 0xD3 || body[0] == 0xEA) &&
      std::ranges::all_of(body.first(10), [&](std::uint8_t c) { return c == body[0]; })) {
    info.title = tape_text(body.subspan(10, 6));
    info.name = "Header: " + info.title;
    info.about = body[0] == 0xD0 ? "binary" : body[0] == 0xD3 ? "BASIC" : "ASCII";
  } else {
    info.name = "Data";
    info.about = std::format("{} bytes", body.size());
  }
}

void describe_mz(PieceInfo& info, View d) {
  info.at = kMzHeader;
  info.size = d.size() - kMzHeader;
  const auto name = d.subspan(1, 17);
  const auto end = std::ranges::find(name, std::uint8_t{0x0D});
  info.title = tape_text(name.first(static_cast<std::size_t>(end - name.begin())));
  info.name = info.title;
  info.about =
      std::format("type {:02X}h, load &{:04X}, run &{:04X}, {} bytes", d[0], le16(d, 0x14), le16(d, 0x16), info.size);
}

// ---- making blocks ----

// The flag, the bytes and their check, as the Spectrum's ROM saves them.
Bytes checked_block(std::uint8_t flag, View bytes) {
  Bytes b{flag};
  append(b, bytes);
  b.push_back(static_cast<std::uint8_t>(exclusive_or(b)));
  return b;
}

// Bytes at the Spectrum ROM's speed, in each of the formats that has them.
TapePiece rom_block(std::string_view format, View bytes, int pause_ms) {
  if (bytes.size() > 65535) {
    throw std::runtime_error("a block of the ROM's is 65,535 bytes at most");
  }
  TapePiece p{std::string(format), {}};
  if (format == "tap") {
    put(p.raw, bytes.size(), 2);
  } else if (format == "tzx") {
    p.raw = {0x10};
    put(p.raw, static_cast<std::uint64_t>(pause_ms), 2);
    put(p.raw, bytes.size(), 2);
  } else { // PZX: the pulses before it, the data, and the silence, joined: split() takes them apart again
    const auto text = [&](std::string_view s) { p.raw.insert(p.raw.end(), s.begin(), s.end()); };
    text("PULS");
    put(p.raw, 8, 4);
    put(p.raw, 0x8000u + (!bytes.empty() && bytes[0] < 128 ? 8063u : 3223u), 2);
    put(p.raw, 2168, 2);
    put(p.raw, 667, 2);
    put(p.raw, 735, 2);
    text("DATA");
    put(p.raw, 16 + bytes.size(), 4);
    put(p.raw, 0x80000000u | static_cast<std::uint32_t>(bytes.size() * 8), 4);
    put(p.raw, 945, 2);
    p.raw.push_back(2);
    p.raw.push_back(2);
    for (const int pulse : {855, 855, 1710, 1710}) {
      put(p.raw, static_cast<std::uint64_t>(pulse), 2);
    }
    append(p.raw, bytes);
    text("PAUS");
    put(p.raw, 4, 4);
    put(p.raw, static_cast<std::uint64_t>(pause_ms) * 3500, 4);
    return p;
  }
  append(p.raw, bytes);
  return p;
}

// A name as a tape can have it: plain letters, but with its spaces, which plain_letters() makes into '_'.
std::string tape_name(std::string_view name) {
  std::string out;
  while (!name.empty()) {
    const auto word = name.substr(0, name.find(' '));
    out += plain_letters(word, "");
    name.remove_prefix(word.size());
    if (!name.empty()) {
      out += ' ';
      name.remove_prefix(1);
    }
  }
  return out;
}

Bytes padded_name(std::string_view name, std::size_t size) {
  Bytes out;
  for (const char c : tape_name(name).substr(0, size)) {
    out.push_back(static_cast<std::uint8_t>(c));
  }
  out.resize(size, ' ');
  return out;
}

unsigned number_after(const std::string& kind, const char* format, unsigned otherwise) {
  unsigned value = 0;
  return std::sscanf(kind.c_str(), format, &value) == 1 ? value : otherwise;
}

std::vector<TapePiece> spectrum_file(std::string_view format, const NewFile& file) {
  if (file.bytes.size() > 65533) {
    throw std::runtime_error("it is too large for a Spectrum tape's block");
  }
  const bool basic = file.kind.starts_with("BASIC");
  Bytes header;
  header.push_back(static_cast<std::uint8_t>(basic ? 0 : 3));
  append(header, padded_name(file.name, 10));
  put(header, file.bytes.size(), 2);
  put(header, basic ? number_after(file.kind, "BASIC LINE %u", 0x8000) : number_after(file.kind, "CODE %u", 32768), 2);
  put(header, basic ? file.bytes.size() : 32768, 2);
  return {rom_block(format, checked_block(0, header), kRomPause),
          rom_block(format, checked_block(0xFF, file.bytes), kRomPause)};
}

std::vector<TapePiece> acorn_file(const NewFile& file) {
  const auto chunk = [](unsigned type, View body) {
    TapePiece p{"uef", {}};
    put(p.raw, type, 2);
    put(p.raw, body.size(), 4);
    append(p.raw, body);
    return p;
  };
  const auto tone = [&](unsigned cycles) {
    Bytes b;
    put(b, cycles, 2);
    return chunk(0x110, b);
  };
  unsigned load = 0, run = 0;
  (void)std::sscanf(file.kind.c_str(), "load &%X, run &%X", &load, &run);
  auto name = upper(plain_letters(file.name, "."));
  name.resize(std::min<std::size_t>(name.size(), 10));
  std::vector<TapePiece> out{tone(12000)}; // five seconds of 2,400 Hz, as the MOS starts a file with
  const auto blocks = std::max<std::size_t>(1, (file.bytes.size() + 255) / 256);
  for (std::size_t n = 0; n < blocks; ++n) {
    const auto body = View(file.bytes).subspan(n * 256, std::min<std::size_t>(256, file.bytes.size() - n * 256));
    Bytes b;
    b.insert(b.end(), name.begin(), name.end());
    b.push_back(0);
    put(b, load, 4);
    put(b, run, 4);
    put(b, n, 2);
    put(b, body.size(), 2);
    b.push_back(static_cast<std::uint8_t>((n + 1 == blocks ? 0x80 : 0) | (body.empty() ? 0x40 : 0)));
    put(b, 0, 4);
    const auto seal = [&](View over) {
      const auto crc = acorn_crc(over);
      b.push_back(static_cast<std::uint8_t>(crc >> 8));
      b.push_back(static_cast<std::uint8_t>(crc));
    };
    seal(b);
    if (!body.empty()) {
      append(b, body);
      seal(body);
    }
    b.insert(b.begin(), 0x2A);
    out.push_back(chunk(0x100, b));
    out.push_back(tone(n + 1 == blocks ? 12000 : 1440));
  }
  return out;
}

std::vector<TapePiece> msx_file(const NewFile& file) {
  const auto block = [](View body) {
    TapePiece p{"msxcas", Bytes(kMsxMark.begin(), kMsxMark.end())};
    append(p.raw, body);
    p.raw.resize((p.raw.size() + 7) / 8 * 8); // the next mark is on a multiple of eight
    return p;
  };
  const bool basic = file.kind.starts_with("BASIC");
  unsigned load = 0, end = 0, run = 0;
  const bool binary = std::sscanf(file.kind.c_str(), "binary &H%X-&H%X, run &H%X", &load, &end, &run) == 3;
  if (!basic && !binary && !file.kind.empty() && file.kind != "ASCII") {
    throw std::runtime_error("an MSX's tape has no file of this type");
  }
  Bytes header(10, static_cast<std::uint8_t>(basic ? 0xD3 : binary ? 0xD0 : 0xEA));
  append(header, padded_name(split_name(file.name).first, 6));
  std::vector<TapePiece> out{block(header)};
  if (basic || binary) {
    Bytes body;
    if (binary) {
      if (file.bytes.empty() || load + file.bytes.size() > 65536) {
        throw std::runtime_error("it doesn't fit the MSX's memory where it loads");
      }
      put(body, load, 2);
      put(body, load + file.bytes.size() - 1, 2);
      put(body, run, 2);
    }
    append(body, file.bytes);
    out.push_back(block(body));
    return out;
  }
  for (std::size_t at = 0; at <= file.bytes.size(); at += 256) { // a text ends with an end-of-file mark, and padding
    auto body = Bytes(file.bytes.begin() + static_cast<std::ptrdiff_t>(at),
                      file.bytes.begin() + static_cast<std::ptrdiff_t>(std::min(at + 256, file.bytes.size())));
    body.resize(256, 0x1A);
    out.push_back(block(body));
  }
  return out;
}

std::vector<TapePiece> mz_file(const NewFile& file) {
  if (file.bytes.size() > 65535) {
    throw std::runtime_error("it is too large for a file of this machine's");
  }
  unsigned load = 0x1200, run = 0x1200;
  (void)std::sscanf(file.kind.c_str(), "load &%X, run &%X", &load, &run);
  TapePiece p{"mzf", Bytes(kMzHeader)};
  p.raw[0] = 1; // machine code
  auto name = upper(tape_name(split_name(file.name).first));
  name.resize(std::min<std::size_t>(name.size(), 16));
  std::ranges::copy(name, p.raw.begin() + 1);
  p.raw[1 + name.size()] = 0x0D;
  set(p.raw, 0x12, file.bytes.size(), 2);
  set(p.raw, 0x14, load, 2);
  set(p.raw, 0x16, run, 2);
  append(p.raw, file.bytes);
  return {p};
}

} // namespace

PieceInfo describe(const TapePiece& piece) {
  PieceInfo info;
  const View d = piece.raw;
  if (piece.format == "tzx") {
    describe_tzx(info, d);
  } else if (piece.format == "tap") {
    info.at = 2;
    info.size = d.size() - 2;
    describe_data(info, d.subspan(2));
  } else if (piece.format == "pzx") {
    describe_pzx(info, d);
  } else if (piece.format == "uef") {
    describe_uef(info, d);
  } else if (piece.format == "msxcas") {
    describe_msx(info, d);
  } else {
    describe_mz(info, d);
  }
  return info;
}

bool TapeEdit::can_edit(std::string_view format) { return std::ranges::find(kFormats, format) != kFormats.end(); }

TapeEdit::TapeEdit(const Medium& medium) {
  const auto* f = medium.format();
  if (f == nullptr || medium.data == nullptr || !can_edit(f->id)) {
    throw std::runtime_error("the blocks of this kind of tape can't be changed yet");
  }
  format_ = f->id;
  name_ = medium.name;
  original_ = *medium.data;
  auto plain = original_;
  if (is_gzip(plain)) {
    squeezed_ = true;
    auto out = gunzip(plain);
    if (!out) {
      cut_short();
    }
    plain = std::move(*out);
  }
  auto parts = split(format_, plain);
  head_ = std::move(parts.head);
  for (auto& raw : parts.pieces) {
    pieces_.push_back(std::make_shared<const TapePiece>(TapePiece{format_, std::move(raw)}));
  }
  states_.push_back({{}, 0, pieces_});
  look_again();
}

Bytes TapeEdit::joined(const Pieces& pieces) const {
  auto out = head_;
  for (const auto& p : pieces) {
    append(out, p->raw);
  }
  return out;
}

void TapeEdit::look_again() {
  medium_ = std::make_shared<const Medium>(open_medium(at_ == 0 ? original_ : joined(pieces_), name_));
}

void TapeEdit::change(std::string name, const std::function<void(Pieces&)>& work) {
  auto pieces = pieces_;
  work(pieces);
  pieces_ = std::move(pieces);
  if (inside_) {
    return;
  }
  states_.resize(at_ + 1);
  states_.push_back({std::move(name), ++last_, pieces_});
  ++at_;
  look_again();
}

void TapeEdit::step(std::string name, const std::function<void()>& work) {
  if (inside_) {
    work();
    return;
  }
  const auto before = pieces_;
  inside_ = true;
  try {
    work();
  } catch (...) {
    inside_ = false;
    pieces_ = before;
    throw;
  }
  inside_ = false;
  if (pieces_ != before) { // else nothing came of it
    change(std::move(name), [](Pieces&) {});
  }
}

void TapeEdit::undo() {
  if (at_ > 0) {
    pieces_ = states_[--at_].pieces;
    look_again();
  }
}

void TapeEdit::redo() {
  if (at_ + 1 < states_.size()) {
    pieces_ = states_[++at_].pieces;
    look_again();
  }
}

void TapeEdit::insert(std::size_t at, const std::vector<TapePiece>& pieces) {
  change(pieces.size() == 1 ? "Insert a block" : std::format("Insert {} blocks", pieces.size()), [&](Pieces& all) {
    auto to = std::min(at, all.size());
    for (const auto& p : pieces) {
      if (p.format != format_) {
        throw std::runtime_error("the block is of another kind of tape");
      }
      auto whole = head_;
      append(whole, p.raw);
      auto parts = split(format_, whole); // one that is several comes apart, and one that isn't whole is refused
      for (auto& raw : parts.pieces) {
        all.insert(all.begin() + static_cast<std::ptrdiff_t>(to++),
                   std::make_shared<const TapePiece>(TapePiece{format_, std::move(raw)}));
      }
    }
  });
}

void TapeEdit::remove(std::vector<std::size_t> which) {
  std::ranges::sort(which, std::greater{});
  const auto twice = std::ranges::unique(which);
  which.erase(twice.begin(), twice.end());
  change(which.size() == 1 ? "Delete a block" : std::format("Delete {} blocks", which.size()), [&](Pieces& all) {
    for (const auto n : which) {
      if (n >= all.size()) {
        throw std::runtime_error("there is no such block on the tape");
      }
      all.erase(all.begin() + static_cast<std::ptrdiff_t>(n));
    }
  });
}

std::size_t TapeEdit::move(std::vector<std::size_t> which, std::size_t to) {
  std::ranges::sort(which);
  const auto twice = std::ranges::unique(which);
  which.erase(twice.begin(), twice.end());
  std::size_t place = 0;
  change(which.size() == 1 ? "Move a block" : std::format("Move {} blocks", which.size()), [&](Pieces& all) {
    Pieces moved, before, after;
    for (std::size_t n = 0; n < all.size(); ++n) {
      const bool chosen = std::ranges::binary_search(which, n);
      (chosen ? moved : n < to ? before : after).push_back(all[n]);
    }
    if (moved.size() != which.size()) {
      throw std::runtime_error("there is no such block on the tape");
    }
    place = before.size();
    before.insert(before.end(), moved.begin(), moved.end());
    before.insert(before.end(), after.begin(), after.end());
    all = std::move(before);
  });
  return place;
}

namespace {

const TapePiece& at_place(const std::vector<std::shared_ptr<const TapePiece>>& all, std::size_t n) {
  if (n >= all.size()) {
    throw std::runtime_error("there is no such block on the tape");
  }
  return *all[n];
}

// The same block with other contents, its lengths put right.
TapePiece with_contents(const TapePiece& piece, View bytes) {
  const auto info = describe(piece);
  if (info.at == 0) {
    throw std::runtime_error("this block has no bytes that can be changed");
  }
  auto p = piece;
  p.raw.resize(info.at);
  append(p.raw, bytes);
  const auto fits = [&](std::size_t most) {
    if (bytes.size() > most) {
      throw std::runtime_error("that is too many bytes for this block");
    }
  };
  if (p.format == "tap") {
    fits(65535);
    set(p.raw, 0, bytes.size(), 2);
  } else if (p.format == "tzx") {
    const auto type = p.raw[0];
    if (type == 0x10) {
      fits(65535);
      set(p.raw, 3, bytes.size(), 2);
    } else if (type == 0x4B) {
      fits(0xFFFFFF);
      set(p.raw, 1, bytes.size() + 12, 4);
    } else {
      fits(0xFFFFFF);
      set(p.raw, type == 0x11 ? 16 : type == 0x14 ? 8 : 6, bytes.size(), 3);
    }
  } else if (p.format == "pzx") {
    fits(1u << 26);
    set(p.raw, 4, p.raw.size() - 8, 4);
    const auto level = le32(p.raw, 8) & 0x80000000;
    set(p.raw, 8, level | static_cast<std::uint32_t>(bytes.size() * 8), 4);
  } else if (p.format == "uef") {
    set(p.raw, 2, p.raw.size() - 6, 4);
  } else if (p.format == "msxcas") {
    p.raw.resize((p.raw.size() + 7) / 8 * 8);
  } else {
    fits(65535);
    set(p.raw, 0x12, bytes.size(), 2);
  }
  return p;
}

Bytes contents_of(const TapePiece& piece) {
  const auto info = describe(piece);
  const auto part = View(piece.raw).subspan(info.at, info.size);
  return {part.begin(), part.end()};
}

TapePiece checked(const TapePiece& piece) {
  const auto info = describe(piece);
  auto bytes = contents_of(piece);
  if (!info.checked || bytes.size() < 2) {
    throw std::runtime_error("this block has no check");
  }
  if (piece.format == "uef") {
    const auto name = static_cast<std::size_t>(std::ranges::find(bytes, std::uint8_t{0}) - bytes.begin());
    const auto seal = [&](std::size_t from, std::size_t size) {
      if (from + size + 2 <= bytes.size()) {
        const auto crc = acorn_crc(View(bytes).subspan(from, size));
        bytes[from + size] = static_cast<std::uint8_t>(crc >> 8);
        bytes[from + size + 1] = static_cast<std::uint8_t>(crc);
      }
    };
    const std::size_t length = le16(bytes, name + 11);
    seal(1, name + 17);
    if (length != 0) {
      seal(name + 20, length);
    }
  } else {
    bytes.back() = 0;
    bytes.back() = static_cast<std::uint8_t>(exclusive_or(bytes));
  }
  return with_contents(piece, bytes);
}

} // namespace

void TapeEdit::set_contents(std::size_t n, View bytes) {
  change("Change a block",
         [&](Pieces& all) { all[n] = std::make_shared<const TapePiece>(with_contents(at_place(all, n), bytes)); });
}

void TapeEdit::fix_check(std::size_t n) {
  change("Put a check right",
         [&](Pieces& all) { all[n] = std::make_shared<const TapePiece>(checked(at_place(all, n))); });
}

void TapeEdit::set_pause(std::size_t n, int ms) {
  change("Change a silence", [&](Pieces& all) {
    auto p = at_place(all, n);
    if (describe(p).pause_ms < 0) {
      throw std::runtime_error("this block doesn't say how long the silence after it is");
    }
    if (ms < 0 || ms > 65535) {
      throw std::runtime_error("a silence is 0 to 65,535 milliseconds long");
    }
    if (p.format == "pzx") {
      set(p.raw, 8, (le32(p.raw, 8) & 0x80000000) | static_cast<std::uint32_t>(ms) * 3500, 4);
    } else {
      const auto type = p.raw[0];
      set(p.raw,
          type == 0x10 || type == 0x20 ? 1
          : type == 0x11               ? 14
          : type == 0x14               ? 6
          : type == 0x15               ? 3
                                       : 5,
          static_cast<std::uint64_t>(ms), 2);
    }
    all[n] = std::make_shared<const TapePiece>(std::move(p));
  });
}

void TapeEdit::set_title(std::size_t n, std::string_view title) {
  change("Rename a block", [&](Pieces& all) {
    const auto& old = at_place(all, n);
    const auto info = describe(old);
    if (info.title.empty() && !info.name.starts_with("Header")) {
      throw std::runtime_error("this block has no name");
    }
    if (old.format == "mzf") {
      auto p = old;
      auto name = upper(tape_name(title));
      name.resize(std::min<std::size_t>(name.size(), 16));
      std::fill_n(p.raw.begin() + 1, 17, std::uint8_t{0x0D});
      std::ranges::copy(name, p.raw.begin() + 1);
      all[n] = std::make_shared<const TapePiece>(std::move(p));
      return;
    }
    auto bytes = contents_of(old);
    const bool msx = old.format == "msxcas";
    std::ranges::copy(padded_name(title, msx ? 6 : 10), bytes.begin() + (msx ? 10 : 2));
    auto p = with_contents(old, bytes);
    all[n] = std::make_shared<const TapePiece>(msx ? std::move(p) : checked(p));
  });
}

bool TapeEdit::can_add_files() const {
  // a CDT is a CPC's, whose ROM cuts its files up in a way of its own
  return format_ != "tzx" || !upper(name_).ends_with(".CDT");
}

std::size_t TapeEdit::add_file(std::size_t at, const NewFile& file) {
  if (!can_add_files()) {
    throw std::runtime_error("files can't be put on a CPC's tape yet; its blocks can be copied from another");
  }
  const auto pieces = format_ == "uef"      ? acorn_file(file)
                      : format_ == "msxcas" ? msx_file(file)
                      : format_ == "mzf"    ? mz_file(file)
                                            : spectrum_file(format_, file);
  const auto before = pieces_.size();
  step("Add " + file.name, [&] { insert(at, pieces); });
  return pieces_.size() - before;
}

Bytes TapeEdit::image() const {
  if (at_ == 0) {
    return original_;
  }
  auto out = joined(pieces_);
  const auto again = split(format_, out);
  const auto same = [](const Bytes& a, const std::shared_ptr<const TapePiece>& b) { return a == b->raw; };
  if (again.head != head_ || !std::ranges::equal(again.pieces, pieces_, same)) {
    throw std::runtime_error("the changed tape didn't read back as it should, so it is not to be used");
  }
  if (squeezed_) {
    auto small = gzip(out);
    if (!small || gunzip(*small) != out) {
      throw std::runtime_error("the tape couldn't be compressed again");
    }
    return std::move(*small);
  }
  return out;
}

TapePiece convert_piece(const TapePiece& piece, std::string_view format, std::vector<std::string>& lost) {
  if (piece.format == format) {
    return piece;
  }
  const auto spectrum = [](std::string_view f) { return f == "tap" || f == "tzx" || f == "pzx"; };
  if (!spectrum(piece.format) || !spectrum(format)) {
    throw std::runtime_error("the two tapes are of different kinds: copy its files instead");
  }
  const auto info = describe(piece);
  if (info.size < 2 || info.name.starts_with("Direct") || info.name.starts_with("MSX")) {
    throw std::runtime_error("this kind of block has no place in the other's format");
  }
  if (piece.format == "tzx" && piece.raw[0] != 0x10) {
    lost.emplace_back("its own speed: it becomes a block of the ROM's");
  }
  return rom_block(format, contents_of(piece), info.pause_ms > 0 ? info.pause_ms : kRomPause);
}

} // namespace vitrine::media
