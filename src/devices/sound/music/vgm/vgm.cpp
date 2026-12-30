// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Written from the VGM file format specification (vgmrips.net, version 1.71).

#include "devices/sound/music/vgm/vgm.h"

#include "common/compress.h"

#include <algorithm>
#include <cstring>

namespace vitrine::devices::vgm {

namespace {

std::uint32_t le32(std::span<const std::uint8_t> d, std::size_t at) {
  return at + 4 <= d.size()
             ? static_cast<std::uint32_t>(d[at]) | (static_cast<std::uint32_t>(d[at + 1]) << 8) |
                   (static_cast<std::uint32_t>(d[at + 2]) << 16) | (static_cast<std::uint32_t>(d[at + 3]) << 24)
             : 0;
}

// A GD3 string: UTF-16LE to its terminating 0, as UTF-8; `at` moves past it.
std::string gd3_string(std::span<const std::uint8_t> d, std::size_t& at) {
  std::string out;
  while (at + 2 <= d.size()) {
    const unsigned c = d[at] | (d[at + 1] << 8);
    at += 2;
    if (c == 0) {
      break;
    }
    if (c < 0x80) {
      out.push_back(static_cast<char>(c));
    } else if (c < 0x800) {
      out.push_back(static_cast<char>(0xC0 | (c >> 6)));
      out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
    } else {  // (surrogate pairs come out as two characters: titles rarely need them)
      out.push_back(static_cast<char>(0xE0 | (c >> 12)));
      out.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
    }
  }
  return out;
}

// The bytes a command takes after its own (the specification's table), or -1 for one it doesn't
// define. &67 (a data block) has its own length.
int operands(std::uint8_t op) {
  if (op >= 0x30 && op <= 0x3F) return 1;
  if (op >= 0x40 && op <= 0x4E) return 2;
  if (op == 0x4F || op == 0x50) return 1;
  if (op >= 0x51 && op <= 0x5F) return 2;
  if (op == 0x61) return 2;
  if (op == 0x62 || op == 0x63 || op == 0x66) return 0;
  if (op >= 0x70 && op <= 0x8F) return 0;
  if (op == 0x90 || op == 0x91 || op == 0x95) return 4;
  if (op == 0x92) return 5;
  if (op == 0x93) return 10;
  if (op == 0x94) return 1;
  if (op >= 0xA0 && op <= 0xBF) return 2;
  if (op >= 0xC0 && op <= 0xDF) return 3;
  if (op >= 0xE0) return 4;
  return -1;
}

} // namespace

bool looks_like_vgm(std::span<const std::uint8_t> b) {
  return (b.size() >= 4 && std::memcmp(b.data(), "Vgm ", 4) == 0) || is_gzip(b);
}

std::optional<File> parse(std::span<const std::uint8_t> bytes, std::string* error) {
  const auto fail = [&](const char* why) -> std::optional<File> {
    if (error != nullptr) {
      *error = why;
    }
    return std::nullopt;
  };
  File f;
  if (is_gzip(bytes)) {
    auto unpacked = gunzip(bytes);
    if (!unpacked) {
      return fail("a .vgz that doesn't unpack");
    }
    f.bytes = std::move(*unpacked);
  } else {
    f.bytes.assign(bytes.begin(), bytes.end());
  }
  const std::span<const std::uint8_t> d(f.bytes);
  if (d.size() < 0x40 || std::memcmp(d.data(), "Vgm ", 4) != 0) {
    return fail("not a VGM file");
  }
  f.version = le32(d, 0x08);
  f.total_samples = le32(d, 0x18);
  // offsets are relative to where they sit; a header shorter than a field reads it as 0
  const auto data_offset = f.version >= 0x150 ? le32(d, 0x34) : 0;
  f.data_start = data_offset != 0 ? 0x34 + data_offset : 0x40;
  const auto header_end = std::min<std::size_t>(f.data_start, d.size());
  const auto header = [&](std::size_t at) { return at + 4 <= header_end ? le32(d, at) : 0u; };
  const auto eof = le32(d, 0x04);
  f.data_end = eof != 0 ? std::min<std::size_t>(0x04 + eof, d.size()) : d.size();
  if (const auto loop = le32(d, 0x1C); loop != 0 && 0x1C + loop < f.data_end) {
    f.loop_at = 0x1C + loop;
    f.loop_samples = le32(d, 0x20);
  }
  f.sn_clock = header(0x0C) & 0x3FFFFFFF;  // (bit 31: a second chip; bit 30: the T6W28)
  if (f.version >= 0x110 && 0x2B < header_end) {
    if (const int fb = d[0x28] | (d[0x29] << 8); fb != 0) {
      f.sn_feedback = static_cast<std::uint16_t>(fb);
    }
    if (d[0x2A] != 0) {
      f.sn_width = d[0x2A];
    }
  }
  if (f.version >= 0x151 && 0x2B < header_end) {
    f.sn_flags = d[0x2B];
  }
  if (f.version >= 0x151) {
    f.ay_clock = header(0x74) & 0x3FFFFFFF;
    f.ay_type = 0x78 < header_end ? d[0x78] : 0;
  }
  if (f.version >= 0x171) {
    f.saa_clock = header(0xC8) & 0x3FFFFFFF;
  }
  if (f.data_start >= f.data_end) {
    return fail("a VGM file with no data");
  }
  if (f.ay_clock == 0 && f.saa_clock == 0 && f.sn_clock == 0) {
    return fail("a VGM log for chips the jukebox doesn't have (it plays the AY, the SAA 1099 and the SN76489)");
  }
  // the GD3 tag: "Gd3 ", version, length, then eleven strings
  if (const auto gd3 = le32(d, 0x14); gd3 != 0 && 0x14 + gd3 + 12 <= d.size() &&
                                       std::memcmp(d.data() + 0x14 + gd3, "Gd3 ", 4) == 0) {
    std::size_t at = 0x14 + gd3 + 12;
    std::string s[11];
    for (auto& x : s) {
      x = gd3_string(d, at);
    }
    f.title = s[0];
    f.game = s[2];
    f.system = s[4];
    f.author = s[6];
    f.date = s[8];
    f.ripper = s[9];
    f.notes = s[10];
  }
  return f;
}

void Player::next(std::uint32_t samples, std::vector<Write>& out) {
  out.clear();
  const auto& d = file_->bytes;
  std::uint32_t at = 0;
  int jumps = 0;  // back to the loop point without time passing: a loop of nothing but writes
  while (!ended_) {
    if (wait_ > 0) {
      jumps = 0;
      const auto step = std::min(wait_, samples - at);
      wait_ -= step;
      at += step;
      if (at >= samples) {
        return;
      }
      continue;
    }
    if (pos_ >= file_->data_end) {
      if (file_->loop_at == 0) {
        ended_ = true;
        return;
      }
      pos_ = file_->loop_at;
      ++loops_;
      if (++jumps > 1) {
        ended_ = true;
      }
      continue;
    }
    const std::uint8_t op = d[pos_];
    if (op == 0x66) {  // the end: back to the loop point, if there is one
      if (file_->loop_at == 0) {
        ended_ = true;
        return;
      }
      pos_ = file_->loop_at;
      ++loops_;
      if (++jumps > 1) {
        ended_ = true;
      }
      continue;
    }
    if (op == 0x67) {  // a data block: &67 &66 type, a 32-bit size, the data
      if (pos_ + 7 > file_->data_end) {
        ended_ = true;
        return;
      }
      pos_ += 7 + (d[pos_ + 3] | (d[pos_ + 4] << 8) | (d[pos_ + 5] << 16) | (static_cast<std::size_t>(d[pos_ + 6]) << 24));
      continue;
    }
    const int n = operands(op);
    if (n < 0 || pos_ + 1 + static_cast<std::size_t>(n) > file_->data_end) {
      ended_ = true;  // a command the specification doesn't define: nothing after it can be trusted
      return;
    }
    const std::uint8_t a = n >= 1 ? d[pos_ + 1] : 0, b = n >= 2 ? d[pos_ + 2] : 0;
    pos_ += 1 + static_cast<std::size_t>(n);
    if (op == 0x61) {
      wait_ = a | (b << 8);
    } else if (op == 0x62) {
      wait_ = 735;  // a 60 Hz frame
    } else if (op == 0x63) {
      wait_ = 882;  // a 50 Hz frame
    } else if (op >= 0x70 && op <= 0x7F) {
      wait_ = (op & 0x0F) + 1u;
    } else if (op >= 0x80 && op <= 0x8F) {
      wait_ = op & 0x0Fu;  // (a YM2612 DAC write, then a wait)
    } else if (op == 0x50 && file_->sn_clock != 0) {
      out.push_back({at, Chip::Sn, 0, a});
    } else if (op == 0xA0 && (a & 0x80) == 0 && file_->ay_clock != 0) {
      out.push_back({at, Chip::Ay, static_cast<std::uint8_t>(a & 0x0F), b});  // (bit 7: a second AY)
    } else if (op == 0xBD && (a & 0x80) == 0 && file_->saa_clock != 0) {
      out.push_back({at, Chip::Saa, static_cast<std::uint8_t>(a & 0x1F), b});  // (bit 7: a second SAA)
    }
  }
}

void Player::sync_state(emu::StateArchive& ar) {
  auto pos = static_cast<std::uint64_t>(pos_);
  ar.sync("pos", pos);
  ar.sync("wait", wait_);
  ar.sync("loops", loops_);
  ar.sync("ended", ended_);
  if (ar.is_reading()) {
    pos_ = static_cast<std::size_t>(pos);
  }
}

namespace {

void put32(std::vector<std::uint8_t>& d, std::size_t at, std::uint32_t v) {
  for (std::size_t i = 0; i < 4; ++i) {
    d[at + i] = static_cast<std::uint8_t>(v >> (8 * i));
  }
}

// UTF-8 to a GD3 string: UTF-16LE and its terminating 0 (characters past the BMP become '?').
void put_gd3_string(std::vector<std::uint8_t>& out, const std::string& s) {
  for (std::size_t i = 0; i < s.size();) {
    const auto c = static_cast<unsigned char>(s[i]);
    unsigned u = '?';
    std::size_t n = 1;
    if (c < 0x80) {
      u = c;
    } else if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) {
      u = ((c & 0x1Fu) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3Fu);
      n = 2;
    } else if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) {
      u = ((c & 0x0Fu) << 12) | ((static_cast<unsigned char>(s[i + 1]) & 0x3Fu) << 6) |
          (static_cast<unsigned char>(s[i + 2]) & 0x3Fu);
      n = 3;
    } else if ((c & 0xF8) == 0xF0) {
      n = 4;
    }
    out.push_back(static_cast<std::uint8_t>(u));
    out.push_back(static_cast<std::uint8_t>(u >> 8));
    i += n;
  }
  out.push_back(0);
  out.push_back(0);
}

} // namespace

void put_wait(std::vector<std::uint8_t>& out, std::uint64_t samples) {
  while (samples > 0) {
    if (samples <= 16) {
      out.push_back(static_cast<std::uint8_t>(0x70 + samples - 1));
      return;
    }
    if (samples == 882) {
      out.push_back(0x63);
      return;
    }
    const auto n = static_cast<std::uint32_t>(std::min<std::uint64_t>(samples, 0xFFFF));
    out.insert(out.end(), {0x61, static_cast<std::uint8_t>(n), static_cast<std::uint8_t>(n >> 8)});
    samples -= n;
  }
}

void put_write(std::vector<std::uint8_t>& out, Chip chip, std::uint8_t reg, std::uint8_t value) {
  if (chip == Chip::Sn) {
    out.insert(out.end(), {std::uint8_t{0x50}, value});
    return;
  }
  out.insert(out.end(), {static_cast<std::uint8_t>(chip == Chip::Ay ? 0xA0 : 0xBD), reg, value});
}

std::vector<std::uint8_t> build(const Build& b) {
  std::vector<std::uint8_t> d(0x100, 0);
  std::memcpy(d.data(), "Vgm ", 4);
  put32(d, 0x08, 0x171);
  put32(d, 0x18, b.total_samples);
  put32(d, 0x0C, b.sn_clock);
  if (b.sn_clock != 0) {
    d[0x28] = static_cast<std::uint8_t>(b.sn_feedback);
    d[0x29] = static_cast<std::uint8_t>(b.sn_feedback >> 8);
    d[0x2A] = b.sn_width;
    d[0x2B] = b.sn_flags;
  }
  put32(d, 0x24, 50);  // the rate: a 50 Hz machine
  put32(d, 0x34, 0x100 - 0x34);
  put32(d, 0x74, b.ay_clock);
  d[0x78] = b.ay_type;
  put32(d, 0xC8, b.saa_clock);
  d.insert(d.end(), b.commands.begin(), b.commands.end());
  d.push_back(0x66);
  if (b.loop_command && *b.loop_command < b.commands.size()) {
    put32(d, 0x1C, static_cast<std::uint32_t>(0x100 + *b.loop_command - 0x1C));
    put32(d, 0x20, b.loop_samples);
  }
  // the GD3 tag: each field in English, then (empty) Japanese, for title, game, system and author
  std::vector<std::uint8_t> strings;
  for (const auto* f : {&b.tag.title, &b.tag.game, &b.tag.system, &b.tag.author}) {
    put_gd3_string(strings, *f);
    put_gd3_string(strings, {});
  }
  for (const auto* f : {&b.tag.date, &b.tag.ripper, &b.tag.notes}) {
    put_gd3_string(strings, *f);
  }
  const auto gd3 = d.size();
  put32(d, 0x14, static_cast<std::uint32_t>(gd3 - 0x14));
  d.resize(gd3 + 12);
  std::memcpy(d.data() + gd3, "Gd3 ", 4);
  put32(d, gd3 + 4, 0x100);
  put32(d, gd3 + 8, static_cast<std::uint32_t>(strings.size()));
  d.insert(d.end(), strings.begin(), strings.end());
  put32(d, 0x04, static_cast<std::uint32_t>(d.size() - 4));
  return d;
}

} // namespace vitrine::devices::vgm
