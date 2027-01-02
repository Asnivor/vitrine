// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/compress.h"
#include "devices/storage/tape/formats/c64tap/cbm_tape.h"
#include "devices/storage/tape/formats/oric_tap/oric_tap.h"
#include "devices/storage/tape/formats/cuts_tape/cuts_tape.h"
#include "devices/storage/tape/formats/dai_tape/dai_tape.h"
#include "devices/storage/tape/formats/sorcerer_tape/sorcerer_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "media/filesystems/tape/tape_list.h"
#include "media/filesystems/tape/tape_signal.h"

#include <algorithm>
#include <array>
#include <format>
#include <functional>
#include <numeric>

// The files on a tape. Each machine's ROM saves a file as a header and its data, in one block or many; those are put
// together here. What has no header (a game's own loader reads it) is listed as a block. A tape is read in order, so a
// second file of the same name is a file of its own.

namespace vitrine::media {
namespace {

using devices::TapeBlock;
using Bytes = std::vector<std::uint8_t>;
using View = std::span<const std::uint8_t>;

std::string text(View name) { return tape_text(name); }

unsigned word(View d, std::size_t at) { return d[at] | static_cast<unsigned>(d[at + 1]) << 8; }
unsigned big_word(View d, std::size_t at) { return static_cast<unsigned>(d[at]) << 8 | d[at + 1]; }

std::uint16_t crc16(View data, std::uint16_t crc) { // CCITT's, high bit first
  for (const auto b : data) {
    crc = static_cast<std::uint16_t>(crc ^ b << 8);
    for (int i = 0; i < 8; ++i) {
      crc = static_cast<std::uint16_t>((crc & 0x8000) != 0 ? crc << 1 ^ 0x1021 : crc << 1);
    }
  }
  return crc;
}

void append(Bytes& to, View from) { to.insert(to.end(), from.begin(), from.end()); }

// The Spectrum's: its colour and position codes, which only dress up the loader's message, are left out.
std::string spectrum_text(View name) {
  std::string s;
  for (std::size_t i = 0; i < name.size(); ++i) {
    const auto c = name[i];
    if (c >= 0x10 && c <= 0x17) {
      i += c >= 0x16 ? 2 : 1;
    } else if (c == 0x60 || c == 0x7F) {
      s += c == 0x60 ? "\xC2\xA3" : "\xC2\xA9"; // the pound sign and the copyright sign
    } else {
      s += text(name.subspan(i, 1)).empty() ? " " : text(name.subspan(i, 1));
    }
  }
  s.erase(0, s.find_first_not_of(' '));
  s.erase(s.find_last_not_of(' ') + 1);
  return s;
}

// ---- the ZX Spectrum's and the CPC's, and the MSX's within a TZX ----

std::string spectrum_kind(View h) {
  const auto a = word(h, 14), b = word(h, 16);
  switch (h[1]) {
  case 0:
    return a < 0x8000 ? std::format("BASIC LINE {}", a) : "BASIC";
  case 1:
    return "number array";
  case 2:
    return "text array";
  default:
    return h[1] == 3 ? std::format("CODE {},{}", a, word(h, 12)) : std::format("type {}, {},{}", h[1], a, b);
  }
}

// A file of the CPC's: 2K at a time, each with a header.
struct CpcFile {
  bool open = false;
  int next = 1;
  FileEntry entry;
  FileData data;
};

std::string cpc_kind(View h) {
  static constexpr std::array<const char*, 8> kKinds = {"BASIC",  "binary", "picture", "ASCII",
                                                        "type 4", "type 5", "type 6",  "type 7"};
  std::string s = kKinds[h[18] >> 1 & 7];
  if (s == "binary") {
    s += std::format(" &{:04X}, entry &{:04X}", word(h, 21), word(h, 26));
  }
  return s;
}

// A record of the CPC's: 256 bytes at a time, each with its check, after a mark. False if a check is wrong.
bool cpc_record(View block, Bytes& out) {
  bool good = true;
  for (std::size_t at = 1; at + 258 <= block.size(); at += 258) {
    const auto part = block.subspan(at, 256);
    if (static_cast<std::uint16_t>(~crc16(part, 0xFFFF)) != big_word(block, at + 256)) {
      if (block.size() - at < 512) {
        break; // the tail after the last of them
      }
      good = false;
    }
    append(out, part);
  }
  return good && !out.empty();
}

using Msx = std::vector<View>;
void msx_files(const Msx& blocks, TapeFiles& out);

std::unique_ptr<TapeFiles> spectrum_or_cpc(const std::vector<TapeBlock>& blocks) {
  auto files = std::make_unique<TapeFiles>("ZX Spectrum tape");
  Bytes header;
  CpcFile cpc;
  bool any_cpc = false, any_spectrum = false;
  Msx msx;
  const auto end_cpc = [&](const char* why) {
    if (cpc.open) {
      if (why != nullptr && cpc.data.problem.empty()) {
        cpc.data.problem = why;
      }
      files->append(std::move(cpc.entry), std::move(cpc.data));
    }
    cpc = {};
  };
  const auto drop_header = [&] {
    if (!header.empty()) {
      FileEntry e;
      e.name = spectrum_text(View(header).subspan(2, 10));
      e.kind = "header alone, " + spectrum_kind(header);
      files->append(std::move(e), {Bytes(header.begin() + 1, header.end() - 1), {}, {}});
      header.clear();
    }
  };
  Bytes cpc_header;
  for (std::size_t n = 0; n < blocks.size(); ++n) {
    const auto& b = blocks[n];
    const View d = b.data;
    if (b.block_id == 0x4B) {
      msx.push_back(d);
      continue;
    }
    if (d.size() < 2) {
      continue;
    }
    if (d[0] == 0x2C && d.size() >= 259) {
      Bytes record;
      const bool good = cpc_record(d, record);
      if (good && record.size() == 256) {
        any_cpc = true;
        drop_header();
        cpc_header = std::move(record);
        continue;
      }
    }
    if (!cpc_header.empty() && d[0] == 0x16) {
      const View h = cpc_header;
      const auto name = text(h.first(16));
      if (cpc.open && (name != cpc.entry.name || h[16] != cpc.next)) {
        end_cpc("its last blocks are missing");
      }
      if (!cpc.open) {
        cpc.open = true;
        cpc.entry.name = name;
        cpc.entry.kind = cpc_kind(h);
        cpc.entry.attributes = (h[18] & 1) != 0 ? "protected" : "";
        cpc.next = h[16];
        if (h[23] == 0) {
          cpc.data.problem = "its first blocks are missing";
        }
      }
      Bytes record;
      if (!cpc_record(d, record)) {
        cpc.data.bad.push_back({cpc.data.bytes.size(), word(h, 19)});
      }
      record.resize(word(h, 19));
      append(cpc.data.bytes, record);
      ++cpc.next;
      if (h[17] != 0) {
        end_cpc(nullptr);
      }
      cpc_header.clear();
      continue;
    }
    const bool checks = std::accumulate(d.begin(), d.end(), 0, std::bit_xor<int>()) == 0;
    if (d[0] == 0 && d.size() == 19 && checks && d[1] < 4) {
      any_spectrum = true;
      drop_header();
      header.assign(d.begin(), d.end());
      continue;
    }
    FileEntry e;
    FileData data;
    if (!header.empty() && d[0] == 0xFF) {
      const auto length = word(header, 12);
      e.name = spectrum_text(View(header).subspan(2, 10));
      e.kind = spectrum_kind(header);
      append(data.bytes, d.subspan(1, d.size() - 2));
      if (data.bytes.size() < length) {
        data.problem = std::format("its header says {} bytes", length);
      } else if (!checks) {
        data.problem = "its check is wrong";
      }
      header.clear();
    } else {
      drop_header();
      e.name = std::format("block {:03}", n + 1);
      if (checks) {
        e.kind = std::format("no header, flag {}", d[0]);
        append(data.bytes, d.subspan(1, d.size() - 2));
      } else {
        e.kind = "no header"; // no check either, so all of it
        append(data.bytes, d);
      }
    }
    files->append(std::move(e), std::move(data));
  }
  drop_header();
  end_cpc("its last blocks are missing");
  if (!msx.empty()) {
    msx_files(msx, *files);
    files->set_name("MSX tape");
  } else if (any_cpc && !any_spectrum) {
    files->set_name("Amstrad CPC tape");
  } else if (!any_spectrum) {
    files->set_name("tape");
  }
  return files;
}

// ---- the MSX's and the Spectravideo's: a block with a name, then the data's ----

void msx_files(const Msx& blocks, TapeFiles& out) {
  FileEntry e;
  FileData data;
  bool open = false;
  std::uint8_t mark = 0;
  const auto close = [&] {
    if (open) {
      if (data.bytes.empty()) {
        data.problem = "its data is missing";
      }
      out.append(std::move(e), std::move(data));
    }
    e = {};
    data = {};
    open = false;
  };
  int n = 0;
  for (const auto b : blocks) {
    ++n;
    const bool named = b.size() >= 16 && (b[0] == 0xD0 || b[0] == 0xD3 || b[0] == 0xEA) &&
                       std::ranges::all_of(b.first(10), [&](std::uint8_t c) { return c == b[0]; });
    if (named) {
      close();
      open = true;
      mark = b[0];
      e.name = text(b.subspan(10, 6));
      e.kind = mark == 0xD0 ? "binary" : mark == 0xD3 ? "BASIC" : "ASCII";
      if (e.name.empty()) {
        e.name = std::format("block {:03}", n);
      }
      continue;
    }
    if (open && mark == 0xEA) { // 256 bytes at a time, up to an end-of-file mark
      const auto end = std::ranges::find(b, std::uint8_t{0x1A});
      data.bytes.insert(data.bytes.end(), b.begin(), end);
      if (end != b.end()) {
        close();
      }
      continue;
    }
    if (open) {
      if (mark == 0xD0 && b.size() >= 6) {
        const auto start = word(b, 0), end = word(b, 2);
        e.kind = std::format("binary &H{:04X}-&H{:04X}, run &H{:04X}", start, end, word(b, 4));
        const std::size_t length = end >= start ? end - start + 1u : 0;
        const auto body = b.subspan(6);
        append(data.bytes, body.first(std::min(length, body.size())));
        if (body.size() < length) {
          data.problem = std::format("its header says {} bytes", length);
        }
      } else {
        append(data.bytes, b);
      }
      close();
      continue;
    }
    if (!b.empty()) {
      e.name = std::format("block {:03}", n);
      e.kind = "no header";
      out.append(std::move(e), {Bytes(b.begin(), b.end()), {}, {}});
      e = {};
    }
  }
  close();
}

// ---- Acorn's ----

// The bytes a UEF's data chunks hold, as they come off the tape.
Bytes uef_bytes(View d) {
  Bytes out;
  for (std::size_t at = 12; at + 6 <= d.size();) {
    const auto type = word(d, at);
    const std::uint64_t length = le32(d, at + 2);
    at += 6;
    if (length > d.size() - at) {
      break;
    }
    const auto chunk = d.subspan(at, static_cast<std::size_t>(length));
    if (type == 0x100) {
      append(out, chunk);
    } else if (type == 0x104 && length > 3) {
      append(out, chunk.subspan(3));
    }
    at += static_cast<std::size_t>(length);
  }
  return out;
}

// Files made of numbered blocks, each block with the file's name.
class Numbered {
public:
  explicit Numbered(TapeFiles& out) : out_(out) {}
  [[nodiscard]] bool expects(const std::string& name, unsigned number) const {
    return open_ && name == entry_.name && number == next_;
  }
  void block(const std::string& name, const std::string& kind, unsigned number, bool last, View data, bool good,
             bool locked) {
    if (open_ && (name != entry_.name || number != next_)) {
      close("its last blocks are missing");
    }
    if (!open_) {
      open_ = true;
      entry_.name = name;
      entry_.kind = kind;
      entry_.attributes = locked ? "locked" : "";
      if (number != 0) {
        data_.problem = "its first blocks are missing";
      }
    }
    if (!good) {
      data_.bad.push_back({data_.bytes.size(), data.size()});
    }
    append(data_.bytes, data);
    next_ = number + 1;
    if (last) {
      close(nullptr);
    }
  }
  void close(const char* why) {
    if (open_) {
      if (why != nullptr && data_.problem.empty()) {
        data_.problem = why;
      }
      out_.append(std::move(entry_), std::move(data_));
    }
    open_ = false;
    entry_ = {};
    data_ = {};
  }

private:
  TapeFiles& out_;
  bool open_ = false;
  unsigned next_ = 0;
  FileEntry entry_;
  FileData data_;
};

std::unique_ptr<TapeFiles> acorn(View d) {
  auto files = std::make_unique<TapeFiles>("Acorn tape");
  Numbered numbered(*files);
  bool atom = false;
  for (std::size_t at = 0; at + 20 < d.size();) {
    if (d[at] != 0x2A) {
      ++at;
      continue;
    }
    if (d[at + 1] == 0x2A && d[at + 2] == 0x2A && d[at + 3] == 0x2A) { // an Atom's: its name ends with a return
      auto end = at + 4;
      while (end < d.size() && end - at < 20 && d[end] != 0x0D) {
        ++end;
      }
      if (end + 10 < d.size() && d[end] == 0x0D) {
        const auto h = d.subspan(end + 1);
        const std::size_t length = (h[0] & 0x40) != 0 ? h[3] + 1u : 0;
        if (8 + length < h.size()) {
          const auto sum = std::accumulate(d.begin() + static_cast<std::ptrdiff_t>(at),
                                           d.begin() + static_cast<std::ptrdiff_t>(end + 1 + 8 + length), 0u);
          const auto name = text(d.subspan(at + 4, end - at - 4));
          const bool good = (sum & 0xFF) == h[8 + length];
          if (good || numbered.expects(name, big_word(h, 1))) { // else a program that draws a row of stars
            atom = true;
            numbered.block(name, std::format("load #{:04X}, run #{:04X}", big_word(h, 6), big_word(h, 4)),
                           big_word(h, 1), (h[0] & 0x80) == 0, h.subspan(8, length), good, false);
            at = end + 1 + 8 + length + 1;
            continue;
          }
        }
      }
    }
    auto end = at + 1;
    while (end < d.size() && end - at <= 11 && d[end] != 0) {
      ++end;
    }
    if (end + 20 >= d.size() || end - at > 11 || d[end] != 0) {
      ++at;
      continue;
    }
    const auto h = d.subspan(end + 1);
    if (crc16(d.subspan(at + 1, end - at + 17), 0) != big_word(h, 17)) {
      ++at;
      continue;
    }
    const std::size_t length = word(h, 10);
    const auto have = std::min(length, h.size() - 19);
    const auto body = h.subspan(19, have);
    const bool good = length == 0 || (19 + length + 2 <= h.size() && crc16(body, 0) == big_word(h, 19 + length));
    numbered.block(text(d.subspan(at + 1, end - at - 1)),
                   std::format("load &{:06X}, run &{:06X}", le32(h, 0) & 0xFFFFFF, le32(h, 4) & 0xFFFFFF), word(h, 8),
                   (h[12] & 0x80) != 0, body, good, (h[12] & 1) != 0);
    at = end + 1 + 19 + have + (length != 0 ? 2 : 0);
  }
  numbered.close("its last blocks are missing");
  if (atom) {
    files->set_name("Acorn Atom tape");
  }
  return files;
}

// ---- the others ----

// The Atom's own .TAP: files one after another, each with a name of 16, where it goes, where it starts and how long it
// is.
std::unique_ptr<TapeFiles> atom(View d) {
  auto files = std::make_unique<TapeFiles>("Acorn Atom tape");
  for (std::size_t at = 0; at + 22 <= d.size();) {
    const auto h = d.subspan(at);
    const std::size_t length = word(h, 20), have = std::min(length, h.size() - 22);
    FileEntry e;
    e.name = text(h.first(16));
    e.kind = std::format("load #{:04X}, run #{:04X}", word(h, 16), word(h, 18));
    FileData data;
    append(data.bytes, h.subspan(22, have));
    if (have < length) {
      data.problem = std::format("its header says {} bytes", length);
    }
    files->append(std::move(e), std::move(data));
    at += 22 + have;
  }
  return files;
}

std::unique_ptr<TapeFiles> oric(View d) {
  auto files = std::make_unique<TapeFiles>("Oric tape");
  for (auto& f : devices::parse_oric_tap(d)) {
    FileEntry e;
    e.name = text(View(reinterpret_cast<const std::uint8_t*>(f.name.data()), f.name.size()));
    e.kind = f.machine_code()       ? std::format("machine code #{:04X}-#{:04X}", f.start, f.end)
             : (f.type & 0x40) != 0 ? "array"
                                    : "BASIC";
    e.attributes = f.autorun != 0 ? "starts by itself" : "";
    FileData data;
    const std::size_t length = f.end >= f.start ? f.end - f.start + 1u : 0;
    if (f.data.size() + 1 < length) { // some tools don't count the last byte
      data.problem = std::format("its header says {} bytes", length);
    }
    data.bytes = std::move(f.data);
    files->append(std::move(e), std::move(data));
  }
  return files;
}

// A tape's bits as an image packs them, the first in bit 0. Its bytes may start at any of them.
class BitStream {
public:
  explicit BitStream(View data) : data_(data) {}
  [[nodiscard]] std::size_t size() const { return data_.size() * 8; }
  [[nodiscard]] std::uint8_t byte(std::size_t at) const {
    const unsigned low = data_[at / 8], high = at / 8 + 1 < data_.size() ? data_[at / 8 + 1] : 0;
    return static_cast<std::uint8_t>((low | high << 8) >> (at % 8));
  }

private:
  View data_;
};

// The Dragon's and the Color Computer's: a leader, a mark, the block's type and length, its bytes and their sum.
std::unique_ptr<TapeFiles> dragon(View d) {
  auto files = std::make_unique<TapeFiles>("Dragon or Color Computer tape");
  FileEntry e;
  FileData data;
  bool open = false;
  std::size_t next = 0; // where a block straight after the last one starts
  const auto close = [&](const char* why) {
    if (open) {
      if (why != nullptr) {
        data.problem = why;
      }
      files->append(std::move(e), std::move(data));
    }
    e = {};
    data = {};
    open = false;
  };
  const BitStream bits(d);
  for (std::size_t at = 0; at + 40 <= bits.size();) {
    if (bits.byte(at) != 0x3C) {
      ++at;
      continue;
    }
    const auto type = bits.byte(at + 8);
    const std::size_t length = bits.byte(at + 16);
    if ((type > 1 && type != 0xFF) || at + 8 * (length + 4) > bits.size()) {
      ++at;
      continue;
    }
    Bytes body(length);
    unsigned sum = static_cast<unsigned>(type + length);
    for (std::size_t n = 0; n < length; ++n) {
      body[n] = bits.byte(at + 24 + 8 * n);
      sum += body[n];
    }
    const bool good = (sum & 0xFF) == bits.byte(at + 24 + 8 * length);
    if (!good && !(open && type == 1 && at == next)) {
      ++at;
      continue;
    }
    if (type == 0 && length >= 15) {
      close("its end is missing");
      open = true;
      static constexpr std::array<const char*, 3> kKinds = {"BASIC", "data", "machine code"};
      e.name = text(View(body).first(8));
      e.kind = body[8] < 3 ? kKinds[body[8]] : "";
      if (body[8] == 2) {
        e.kind += std::format(" &H{:04X}, run &H{:04X}", big_word(body, 13), big_word(body, 11));
      } else if (body[9] == 0xFF) {
        e.kind += ", ASCII";
      }
    } else if (type == 1) {
      if (!open) {
        open = true;
        e.kind = "no header";
      }
      if (!good) {
        data.bad.push_back({data.bytes.size(), length});
      }
      append(data.bytes, body);
    } else if (type == 0xFF) {
      close(nullptr);
    }
    at += 8 * (length + 4);
    next = at;
    if (at + 48 <= bits.size() && bits.byte(at) == 0x55) { // the byte after a block, and the one before the next
      next += bits.byte(at + 8) == 0x55 ? 16 : 8;
    }
  }
  close("its end is missing");
  return files;
}

// Commodore's own format, saved twice over; what a fast loader reads is not in it.
std::unique_ptr<TapeFiles> commodore(View d) {
  constexpr std::uint32_t kPal = 985'248;
  auto files = std::make_unique<TapeFiles>("Commodore tape");
  const auto pulses = devices::read_c64_tap_pulses(d, kPal);
  std::optional<devices::cbm_tape::Header> header;
  FileData held;
  bool have = false;
  const auto close = [&] {
    if (header) {
      FileEntry e;
      e.name = header->name;
      e.kind = header->type == devices::cbm_tape::FileType::Relocatable ? "PRG"
               : header->type == devices::cbm_tape::FileType::Program   ? std::format("PRG at ${:04X}", header->start)
                                                                        : "SEQ";
      if (header->type != devices::cbm_tape::FileType::SeqHeader) { // as on a disk: where it goes, then what it is
        held.bytes.insert(held.bytes.begin(),
                          {static_cast<std::uint8_t>(header->start), static_cast<std::uint8_t>(header->start >> 8)});
      }
      if (!have) {
        held.problem = "its data is missing, or in a fast loader's own format";
      }
      files->append(std::move(e), std::move(held));
    }
    header.reset();
    held = {};
    have = false;
  };
  bool last_good = false;
  for (auto& r : devices::cbm_tape::decode(pulses)) {
    if (const auto h = devices::cbm_tape::header(r.payload); h && r.payload.size() == 192) {
      if (r.repeat && header && !have) {
        continue;
      }
      close();
      if (h->type != devices::cbm_tape::FileType::EndOfTape) {
        header = h;
      }
      continue;
    }
    if (!header) {
      continue;
    }
    if (r.repeat && have) { // the second copy, for when the first is damaged
      if (!last_good && r.checksum_ok) {
        held.bytes = std::move(r.payload);
        held.problem.clear();
      }
      continue;
    }
    if (header->type == devices::cbm_tape::FileType::SeqHeader && !r.payload.empty() && r.payload[0] == 2) {
      append(held.bytes, View(r.payload).subspan(1));
    } else {
      held.bytes = std::move(r.payload);
    }
    held.problem = r.checksum_ok ? "" : "its check is wrong";
    last_good = r.checksum_ok;
    have = true;
  }
  close();
  return files;
}

// The Atari's CAS: chunks, those named "data" a record each of two bytes of 55, what it is, 128 bytes and their sum. A
// record of FE ends a file, FA says how many of its bytes count. A tape's files have no names.
std::unique_ptr<TapeFiles> atari(View d) {
  auto files = std::make_unique<TapeFiles>("Atari tape");
  FileData now;
  int records = 0, others = 0;
  const auto end = [&](const char* why) {
    if (records == 0) {
      return;
    }
    const View b = now.bytes;
    FileEntry e;
    e.name = std::format("file {:02}", files->list(nullptr).size() + 1);
    if (b.size() > 14 && b[0] == 0 && b[1] == 0) {
      e.kind = "BASIC";
    } else if (b.size() > 6 && b[1] != 0 && (b[1] == records || b[1] + 1 == records)) {
      e.kind = "starts the machine (hold START)";
      why = nullptr; // it needs no end mark
    } else if (std::ranges::count(b, std::uint8_t{0x9B}) > static_cast<std::ptrdiff_t>(b.size() / 80)) {
      e.kind = "text";
    }
    if (why != nullptr && now.problem.empty()) {
      now.problem = why;
    }
    files->append(std::move(e), std::move(now));
    now = {};
    records = 0;
  };
  constexpr int kNewFile = 5000; // milliseconds: the leader before a file, never within one
  for (std::size_t at = 0; at + 8 <= d.size();) {
    const auto chunk = d.subspan(at, 4);
    const std::size_t length = word(d, at + 4);
    const auto body = d.subspan(at + 8, std::min(length, d.size() - at - 8));
    if (std::ranges::equal(chunk, std::string_view("data"))) {
      if (word(d, at + 6) > kNewFile) {
        end("it has no end mark");
      }
      if (body.size() != 132 || body[0] != 0x55 || body[1] != 0x55 || (body[2] | 0x06) != 0xFE) {
        ++others; // a game's own records
      } else {
        int sum = 0;
        for (const auto b : body.first(131)) {
          sum += b;
          sum = (sum & 0xFF) + (sum >> 8);
        }
        const std::size_t count = body[2] == 0xFE ? 0 : body[2] == 0xFA ? std::min<std::size_t>(body[130], 127) : 128;
        if (sum != body[131]) {
          now.bad.push_back({now.bytes.size(), count});
        }
        ++records;
        append(now.bytes, body.subspan(3, count));
        if (body[2] == 0xFE) {
          end(nullptr);
        }
      }
    }
    at += 8 + length;
  }
  end("it has no end mark");
  if (others != 0) {
    FileEntry e;
    e.name = "other records";
    e.kind = std::format("{} that a game's own loader reads", others);
    files->append(std::move(e), {});
  }
  return files;
}

// What a file of a Level I TRS-80's holds: its first and its last address, high byte first, the bytes and their sum.
std::size_t level_1_size(View d) {
  if (d.size() < 6) {
    return 0;
  }
  const int from = d[0] << 8 | d[1], to = d[2] << 8 | d[3];
  const auto size = static_cast<std::size_t>(std::max(to - from, 0));
  return from >= 0x4000 && 5 + size <= d.size() ? size : 0;
}
} // namespace

bool is_level_1_tape(View d) { return level_1_size(d) != 0; }

namespace {
// The TRS-80's: a leader of zeros, A5, and then one file. SYSTEM's has a name of six letters and blocks with addresses;
// BASIC's three bytes of D3, one letter for a name and the program as it is in memory.
std::unique_ptr<TapeFiles> trs80(View d) {
  auto files = std::make_unique<TapeFiles>("TRS-80 tape");
  std::size_t at = 0;
  const auto leader = [&] {
    while (at < d.size() && d[at] == 0) {
      ++at;
    }
    return at < d.size() && d[at] == 0xA5;
  };
  while (leader()) {
    ++at;
    FileEntry e;
    FileData data;
    if (at + 7 <= d.size() && d[at] == 0x55) {
      e.name = text(d.subspan(at + 1, 6));
      at += 7;
      std::size_t first = 0, last = 0;
      bool any = false, done = false;
      while (at < d.size() && !done) {
        if (d[at] == 0x3C && at + 4 <= d.size()) {
          const std::size_t length = d[at + 1] == 0 ? 256 : d[at + 1];
          const std::size_t to = word(d, at + 2);
          if (at + 5 + length > d.size()) {
            break;
          }
          const auto body = d.subspan(at + 4, length);
          const int sum = std::accumulate(body.begin(), body.end(), d[at + 2] + d[at + 3]) & 0xFF;
          if (sum != d[at + 4 + length]) {
            data.bad.push_back({data.bytes.size(), length});
          }
          first = any ? std::min(first, to) : to;
          last = std::max(last, to + length);
          any = true;
          append(data.bytes, body);
          at += 5 + length;
        } else if (d[at] == 0x78 && at + 3 <= d.size()) {
          e.kind = std::format("SYSTEM {:04X}-{:04X}, entry {:04X}", first, last - 1, word(d, at + 1));
          at += 3;
          done = true;
        } else {
          break;
        }
      }
      if (!done) {
        e.kind = "SYSTEM";
        data.problem = "it stops before its end";
      }
    } else if (at + 4 <= d.size() && d[at] == 0xD3 && d[at + 1] == 0xD3 && d[at + 2] == 0xD3) {
      e.name = text(d.subspan(at + 3, 1));
      e.kind = "BASIC";
      at += 4;
      // lines, each its next one's address, its number and its text up to a zero; an address of zero ends them
      bool done = false;
      while (at + 2 <= d.size()) {
        if (d[at] == 0 && d[at + 1] == 0) {
          at += 2;
          done = true;
          break;
        }
        const auto end = std::find(d.begin() + static_cast<std::ptrdiff_t>(std::min(at + 4, d.size())), d.end(), 0);
        if (end == d.end()) {
          break;
        }
        const auto next = static_cast<std::size_t>(end - d.begin()) + 1;
        append(data.bytes, d.subspan(at, next - at));
        at = next;
      }
      if (!done) {
        data.problem = "it stops before its end";
      } else {
        data.bytes.insert(data.bytes.end(), 2, 0);
      }
    } else if (const auto size = level_1_size(d.subspan(at)); size != 0) {
      const unsigned load = static_cast<unsigned>(d[at] << 8 | d[at + 1]);
      e.name = std::format("block {:03}", files->list(nullptr).size() + 1);
      e.kind = load == 0x4200 ? "Level I BASIC" : std::format("Level I, {:04X}-{:04X}", load, load + size - 1);
      append(data.bytes, d.subspan(at + 4, size));
      at += 5 + size;
    } else {
      e.name = std::format("block {:03}", files->list(nullptr).size() + 1);
      e.kind = "data";
      append(data.bytes, d.subspan(at));
      at = d.size();
    }
    files->append(std::move(e), std::move(data));
  }
  return files;
}

// A sound recording of a tape: the Spectrum's or the CPC's, or Commodore's.
std::unique_ptr<TapeFiles> recording(const std::vector<TapeBlock>& sound) {
  const auto runs = devices::tape_signal(sound);
  std::vector<TapeBlock> blocks;
  for (auto& p : find_parts(runs, false)) {
    if (p.bytes.size() >= 2) {
      blocks.emplace_back().data = std::move(p.bytes);
    }
  }
  if (!blocks.empty()) {
    return spectrum_or_cpc(blocks);
  }
  constexpr std::uint32_t kPalC64 = 985248;
  return commodore(devices::write_c64_tap(sound, kPalC64));
}

} // namespace

bool is_dragon_tape(View data) {
  const BitStream bits(data.first(std::min<std::size_t>(data.size(), 4096)));
  for (std::size_t at = 0; at + 19 * 8 <= bits.size(); ++at) {
    if (bits.byte(at) != 0x3C || bits.byte(at + 8) != 0 || bits.byte(at + 16) != 15) {
      continue;
    }
    unsigned sum = 15;
    for (std::size_t n = 0; n < 15; ++n) {
      sum += bits.byte(at + 24 + 8 * n);
    }
    if ((sum & 0xFF) == bits.byte(at + 24 + 15 * 8)) {
      return true;
    }
  }
  return false;
}

bool is_atom_tap(View data) {
  std::size_t at = 0;
  while (at + 22 <= data.size()) {
    const auto name = data.subspan(at, 16);
    const auto end = std::ranges::find(name, std::uint8_t{0});
    if (end == name.begin() || std::any_of(name.begin(), end, [](auto c) { return c < 0x20 || c > 0x7E; }) ||
        std::any_of(end, name.end(), [](auto c) { return c != 0; })) {
      return false;
    }
    at += 22u + word(data, at + 20);
  }
  return at != 0 && at == data.size();
}

// ---- the Exidy Sorcerer's ----

namespace {

std::unique_ptr<TapeFiles> sorcerer(View data) {
  auto files = std::make_unique<TapeFiles>("Sorcerer tape");
  for (auto& f : devices::sorcerer_tape_files(data)) {
    FileEntry entry;
    entry.name = tape_text(std::span(reinterpret_cast<const std::uint8_t*>(f.name.data()), f.name.size()));
    entry.kind = f.basic()                           ? "BASIC"
                 : f.start == 0 || f.start == f.load ? std::format("code &{:04X}", f.load)
                                                     : std::format("code &{:04X}, entry &{:04X}", f.load, f.start);
    FileData file;
    file.problem = f.cut_short         ? "the tape ends before the file does"
                   : f.bad_blocks != 0 ? std::format("the check of {} of its blocks is wrong", f.bad_blocks)
                                       : "";
    file.bytes = std::move(f.data);
    files->append(std::move(entry), std::move(file));
  }
  return files;
}

std::unique_ptr<TapeFiles> sol20(View data) {
  std::vector<devices::CutsTapeFile> found;
  try {
    found = devices::svt_files(data);
  } catch (const devices::TapeFormatError&) {
    return nullptr;
  }
  auto files = std::make_unique<TapeFiles>("Sol-20 tape");
  for (auto& f : found) {
    FileEntry entry;
    entry.name = tape_text(std::span(reinterpret_cast<const std::uint8_t*>(f.name.data()), f.name.size()));
    entry.kind = f.start == f.load ? std::format("code &{:04X}", f.load)
                                   : std::format("code &{:04X}, entry &{:04X}", f.load, f.start);
    FileData file;
    file.problem = f.cut_short         ? "the tape ends before the file does"
                   : f.bad_blocks != 0 ? std::format("the check of {} of its blocks is wrong", f.bad_blocks)
                                       : "";
    file.bytes = std::move(f.data);
    files->append(std::move(entry), std::move(file));
  }
  return files;
}

// ---- the DAI's ----

std::unique_ptr<TapeFiles> dai(View data) {
  auto files = std::make_unique<TapeFiles>("DAI tape");
  for (devices::DaiFile& f : devices::dai_tape_files(data)) {
    FileEntry entry;
    entry.name = f.name;
    entry.kind = f.kind == devices::DaiFile::Kind::Basic   ? "BASIC"
                 : f.kind == devices::DaiFile::Kind::Array ? "array"
                                                           : std::format("code &{:04X}", f.address().value_or(0));
    FileData file;
    file.problem = f.cut_short           ? "the tape ends before the file does"
                   : f.bad_checks != 0 ? std::format("{} of its checks are wrong", f.bad_checks)
                                         : "";
    // a program is no use without its symbols, which follow it
    file.bytes = std::move(f.second);
    if (f.kind == devices::DaiFile::Kind::Basic) {
      file.bytes.insert(file.bytes.begin(), f.first.begin(), f.first.end());
    }
    files->append(std::move(entry), std::move(file));
  }
  return files;
}

} // namespace

std::unique_ptr<FilingSystem> open_tape(std::string_view format, View data) {
  std::unique_ptr<TapeFiles> files;
  if (format == "tap") {
    files = spectrum_or_cpc(devices::read_tap(data));
  } else if (format == "tzx") {
    files = spectrum_or_cpc(devices::read_tzx(data));
  } else if (format == "pzx") {
    files = spectrum_or_cpc(devices::read_pzx(data));
  } else if (is_sound(format)) {
    files = recording(tape_blocks(format, data));
  } else if (format == "uef") {
    const auto plain = is_gzip(data) ? gunzip(data) : std::optional<Bytes>(Bytes(data.begin(), data.end()));
    files = acorn(plain ? uef_bytes(*plain) : Bytes());
  } else if (format == "orictap") {
    files = oric(data);
  } else if (format == "msxcas" || format == "svicas") {
    const auto blocks = format == "msxcas" ? devices::read_msx_cas(data) : devices::read_svi_cas(data);
    Msx parts;
    for (const auto& b : blocks) {
      parts.emplace_back(b.data);
    }
    files = std::make_unique<TapeFiles>(format == "msxcas" ? "MSX tape" : "Spectravideo tape");
    msx_files(parts, *files);
  } else if (format == "cas") {
    files = dragon(data);
  } else if (format == "a8cas") {
    files = atari(data);
  } else if (format == "trs80cas") {
    files = trs80(data);
  } else if (format == "atomtap") {
    files = atom(data);
  } else if (format == "c64tap") {
    files = commodore(data);
  } else if (format == "daitape") {
    files = dai(data);
  } else if (format == "sorcerertape") {
    files = sorcerer(data);
  } else if (format == "svt") {
    files = sol20(data);
  } else if (format == "hti") {
    files = open_hp80_tape(data);
  } else {
    files = open_machine_tape(format, data);
    if (files == nullptr) {
      files = open_small_tape(format, data);
    }
  }
  return files != nullptr && !files->empty() ? std::move(files) : nullptr;
}

} // namespace vitrine::media
