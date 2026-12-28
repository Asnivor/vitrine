// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/tape/tape_list.h"

#include "devices/storage/tape/formats/a5105_tape/a5105_tape.h"
#include "devices/storage/tape/formats/ct2_tape/ct2_tape.h"
#include "devices/storage/tape/formats/iq151_tape/iq151_tape.h"
#include "devices/storage/tape/formats/ondra_tap/ondra_tap.h"
#include "devices/storage/tape/formats/orao_tap/orao_tap.h"
#include "devices/storage/tape/formats/homelab_htp/homelab_htp.h"
#include "devices/storage/tape/formats/bmjr_tape/bmjr_tape.h"
#include "devices/storage/tape/formats/cjr/cjr.h"
#include "devices/storage/tape/formats/jr100_prg/jr100_prg.h"
#include "devices/storage/tape/formats/l3_tape/l3_tape.h"
#include "devices/storage/tape/formats/pmd85_tape/pmd85_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <optional>

// The tape and program files of the machines with a format of their own. Most hold the bytes that the machine's ROM
// writes, so the files are found by the ROM's own headers. The layouts are those the cores' tape readers play (each
// says where it has them from), and were checked against the TOSEC collections.

namespace vitrine::media {
namespace {

using Bytes = std::vector<std::uint8_t>;
using View = std::span<const std::uint8_t>;

unsigned word(View d, std::size_t at) { return d[at] | static_cast<unsigned>(d[at + 1]) << 8; }
unsigned big_word(View d, std::size_t at) { return static_cast<unsigned>(d[at]) << 8 | d[at + 1]; }
std::uint32_t dword(View d, std::size_t at) { return word(d, at) | static_cast<std::uint32_t>(word(d, at + 2)) << 16; }
bool starts(View d, std::string_view text, std::size_t at = 0) {
  return d.size() >= at + text.size() &&
         std::equal(text.begin(), text.end(), d.begin() + static_cast<std::ptrdiff_t>(at),
                    [](char a, std::uint8_t b) { return static_cast<std::uint8_t>(a) == b; });
}
Bytes copy(View d) { return {d.begin(), d.end()}; }

// As many bytes as were promised from `at`, or as many as there are, which is said.
FileData take(View d, std::size_t at, std::size_t count) {
  const auto there = at < d.size() ? std::min(count, d.size() - at) : 0;
  FileData f{copy(d.subspan(std::min(at, d.size()), there)), {}, {}};
  if (there < count) {
    f.problem = std::format("cut short: {} bytes of {} are there", there, count);
  }
  return f;
}

std::string at_address(std::string_view what, unsigned start, unsigned entry) {
  return entry == start ? std::format("{} &{:04X}", what, start)
                        : std::format("{} &{:04X}, entry &{:04X}", what, start, entry);
}

// ---- Commodore's T64 and P00 ----

std::string cbm_text(View name) {
  Bytes plain;
  for (const auto c : name) {
    plain.push_back(c == 0xA0 ? 0x20 : c >= 0xC1 && c <= 0xDA ? static_cast<std::uint8_t>(c - 0x80) : c);
  }
  return tape_text(plain);
}

void t64(View d, TapeFiles& out) {
  struct Entry {
    std::size_t at, end;
    std::size_t offset;
  };
  std::vector<Entry> found;
  std::vector<std::size_t> offsets;
  for (std::size_t at = 64; at + 32 <= d.size() && at < 64 + 32 * std::size_t{std::max(word(d, 34), 1u)}; at += 32) {
    if (d[at] != 0 && dword(d, at + 8) < d.size() && dword(d, at + 8) >= 96) {
      found.push_back({at, 0, dword(d, at + 8)});
      offsets.push_back(dword(d, at + 8));
    }
  }
  offsets.push_back(d.size());
  std::ranges::sort(offsets);
  for (const auto& e : found) {
    // the end addresses in many of these files are wrong: no file reaches past the next one
    const auto start = word(d, e.at + 2), end = word(d, e.at + 4);
    const auto room = *std::ranges::upper_bound(offsets, e.offset) - e.offset;
    const auto length = end > start ? std::min<std::size_t>(end - start, room) : room;
    FileData data{{static_cast<std::uint8_t>(start), static_cast<std::uint8_t>(start >> 8)}, {}, {}};
    const auto body = d.subspan(e.offset, length);
    data.bytes.insert(data.bytes.end(), body.begin(), body.end());
    FileEntry entry;
    entry.name = cbm_text(d.subspan(e.at + 16, 16));
    entry.kind = std::format("PRG ${:04X}", start);
    out.append(std::move(entry), std::move(data));
  }
}

void p00(View d, TapeFiles& out) {
  FileEntry entry;
  const auto name = d.subspan(8, 16);
  entry.name = cbm_text(name.first(static_cast<std::size_t>(std::ranges::find(name, 0) - name.begin())));
  entry.kind = d.size() >= 28 ? std::format("PRG ${:04X}", word(d, 26)) : "PRG";
  out.append(std::move(entry), {copy(d.subspan(26)), {}, {}});
}

// ---- Robotron's KC 85: records of 128 bytes ----

void kc_file(View records, TapeFiles& out) {
  FileEntry entry;
  if (records.size() < 128) {
    return;
  }
  const bool basic = records[0] >= 0xD3 && records[0] <= 0xD5 && records[1] == records[0] && records[2] == records[0];
  if (basic) { // BASIC's own heading: its kind three times, a name, a length; the program follows at once
    entry.name = tape_text(records.subspan(3, 8));
    entry.kind = records[0] == 0xD3 ? "BASIC" : records[0] == 0xD4 ? "BASIC data" : "BASIC listing";
    out.append(std::move(entry), take(records, 13, records[0] == 0xD3 ? word(records, 11) : records.size() - 13));
    return;
  }
  const auto kind = tape_text(records.subspan(8, 3));
  entry.name = tape_text(records.first(8)) + (kind.empty() ? "" : "." + kind);
  const auto start = word(records, 17), end = word(records, 19);
  const bool runs = records[16] >= 3;
  entry.kind = runs ? at_address("code", start, word(records, 21)) : std::format("code &{:04X}", start);
  const auto length = end > start ? static_cast<std::size_t>(end - start) : records.size() - 128;
  out.append(std::move(entry), take(records, 128, length));
}

// `sums`: each record has a sum after it.
void kc_tape(View d, TapeFiles& out, bool sums) {
  // files, each after a heading of 16 bytes, their records each with a number before (and in a TP2 a sum after)
  const std::size_t each = sums ? 130 : 129;
  Bytes records;
  const auto finish = [&] {
    kc_file(records, out);
    records.clear();
  };
  for (std::size_t at = 0; at + 16 <= d.size();) {
    if (starts(d, "KC-TAPE by AF", at + 1) || starts(d, "KC85", at)) {
      finish();
      at += 16;
    } else if (at + 129 <= d.size()) {
      const auto r = d.subspan(at + 1, 128);
      records.insert(records.end(), r.begin(), r.end());
      at += each;
    } else {
      break;
    }
  }
  finish();
}

// ---- Thomson's K7 ----

void thomson(View d, TapeFiles& out) {
  // blocks after a leader: 3C 5A (MO) or 01 3C (TO), a type, a length, the bytes and their sum
  std::optional<FileEntry> entry;
  FileData data;
  const auto finish = [&] {
    if (entry) {
      out.append(std::move(*entry), std::move(data));
    }
    entry.reset();
    data = {};
  };
  for (std::size_t at = 0; at + 4 < d.size();) {
    const bool mo = d[at] == 0x3C && d[at + 1] == 0x5A;
    const bool to = d[at] == 0x01 && d[at + 1] == 0x3C && d[at + 2] != 0x5A;
    const auto type = d[at + 2];
    if ((!mo && !to) || (type > 1 && type != 0xFF)) {
      ++at;
      continue;
    }
    // the MO counts the length and the sum in the length; the TO only the bytes
    const std::size_t length = mo ? static_cast<std::uint8_t>(d[at + 3] - 2) : d[at + 3];
    const auto body = d.subspan(at + 4, std::min(length, d.size() - at - 4));
    if (type == 0 && body.size() >= 12) {
      finish();
      entry.emplace();
      const auto kind = tape_text(body.subspan(8, 3));
      entry->name = tape_text(body.first(8)) + (kind.empty() ? "" : "." + kind);
      static constexpr std::array<const char*, 3> kKinds = {"BASIC", "data", "code"};
      entry->kind = body[11] < 3 ? kKinds[body[11]] : std::format("type {}", body[11]);
    } else if (type == 1) {
      if (!entry) {
        entry.emplace();
        entry->kind = "without a heading";
      }
      std::uint8_t sum = 0;
      for (const auto b : body) {
        sum = static_cast<std::uint8_t>(sum + b);
      }
      const auto check = at + 4 + body.size() < d.size() ? d[at + 4 + body.size()] : 0;
      if (static_cast<std::uint8_t>(sum + check) != 0 && data.problem.empty()) {
        data.problem = "a block's sum is wrong";
      }
      data.bytes.insert(data.bytes.end(), body.begin(), body.end());
    } else if (type == 0xFF) {
      finish();
    }
    at += 5 + body.size();
  }
  finish();
}

// ---- Sharp's MZF and MZT ----

void sharp(View d, TapeFiles& out) {
  for (std::size_t at = 0; at + 128 <= d.size();) {
    const auto h = d.subspan(at, 128);
    const auto name = h.subspan(1, 17);
    FileEntry entry;
    entry.name = tape_text(name.first(static_cast<std::size_t>(std::ranges::find(name, 0x0D) - name.begin())));
    const auto size = word(h, 18), start = word(h, 20);
    switch (h[0]) {
    case 1:
      entry.kind = at_address("code", start, word(h, 22));
      break;
    case 2:
    case 5:
      entry.kind = "BASIC";
      break;
    case 3:
      entry.kind = "BASIC data";
      break;
    case 4:
      entry.kind = "text";
      break;
    default:
      entry.kind = std::format("type {:02X}h", h[0]);
    }
    out.append(std::move(entry), take(d, at + 128, size));
    at += 128 + std::size_t{size};
  }
}

// ---- Microkey's Primo ----

void primo_ptp(View d, TapeFiles& out) {
  // recordings: FF and their length, then the ROM's records, each after 55 or AA and its length
  for (std::size_t at = 0; at + 3 <= d.size() && d[at] == 0xFF;) {
    const auto end = std::min<std::size_t>(at + std::max(word(d, at + 1), 3u), d.size());
    FileEntry entry;
    FileData data;
    for (std::size_t r = at + 3; r + 3 < end;) {
      const auto record = d.subspan(r + 3, std::min<std::size_t>(word(d, r + 1), end - r - 3));
      r += 3 + record.size();
      if (record.size() < 4) {
        break;
      }
      const auto type = record[0];
      if ((type & 0xF0) == 0x80) {
        entry.name = tape_text(record.subspan(3, std::min<std::size_t>(record[2], record.size() - 4)));
      } else if ((type & 0xF0) == 0xF0 && record.size() >= 6) {
        const auto start = word(record, 2);
        if (entry.kind.empty()) {
          entry.kind = type == 0xF1 ? "BASIC" : type == 0xF5 ? "screen" : std::format("code &{:04X}", start);
        }
        const auto count = std::min<std::size_t>(record[4] == 0 ? 256 : record[4], record.size() - 5);
        data.bytes.insert(data.bytes.end(), record.begin() + 5,
                          record.begin() + 5 + static_cast<std::ptrdiff_t>(count));
      }
    }
    out.append(std::move(entry), std::move(data));
    at = end;
  }
}

void primo_pri(View d, TapeFiles& out) {
  // parts, each a kind, an address, a length and its bytes; then where to start
  int parts = 0;
  for (std::size_t at = 0; at + 5 <= d.size();) {
    const auto type = d[at];
    if (type != 0xD1 && type != 0xD5 && type != 0xD9) {
      return;
    }
    const auto start = word(d, at + 1), size = word(d, at + 3);
    FileEntry entry;
    entry.name = std::format("part {}", ++parts);
    entry.kind = type == 0xD1 ? "BASIC" : type == 0xD5 ? "screen" : std::format("code &{:04X}", start);
    out.append(std::move(entry), take(d, at + 5, size));
    at += 5 + std::size_t{size};
  }
}

// ---- the Galaksija's GTP ----

void galaksija(View d, TapeFiles& out) {
  std::string name;
  for (std::size_t at = 0; at + 5 <= d.size();) {
    const auto type = d[at];
    const auto size = dword(d, at + 1);
    const auto body = d.subspan(at + 5, std::min<std::size_t>(size, d.size() - at - 5));
    if (type == 0x10) {
      name = tape_text(body.first(static_cast<std::size_t>(std::ranges::find(body, 0) - body.begin())));
    } else if (type <= 1 && body.size() >= 6 && body[0] == 0xA5) {
      const auto start = word(body, 1), end = word(body, 3);
      FileEntry entry;
      entry.name = std::exchange(name, {});
      entry.kind = start == 0x2C36 ? "BASIC" : std::format("memory &{:04X}", start);
      out.append(std::move(entry), take(body, 5, end > start ? end - start : 0));
    }
    at += 5 + std::size_t{body.size()};
  }
}

// ---- NEC's PC-8801 and PC-6001: BASIC programs, and machine code in lines as a hexadecimal file has them ----

// The end of the BASIC program at `at`: past the link of 0 after its last line.
std::size_t basic_end(View d, std::size_t at) {
  while (at + 2 <= d.size()) {
    if (word(d, at) == 0) {
      return at + 2;
    }
    if (at + 4 > d.size()) {
      break;
    }
    // Lines end with a 0, which a number within one may hold as well: the links say how far apart lines are, except
    // in programs that a tool wrote.
    const auto rest = d.subspan(at + 4);
    auto line = at + 4 + static_cast<std::size_t>(std::ranges::find(rest, 0) - rest.begin()) + 1;
    for (std::size_t guess = line; guess + 2 <= d.size() && guess < at + 260; ++guess) {
      if (d[guess - 1] == 0 && word(d, at) != 0xFFFF && word(d, guess) > word(d, at) &&
          word(d, guess) - word(d, at) < 260) {
        const auto after = guess + word(d, guess) - word(d, at);
        if (after <= d.size() && d[after - 1] == 0) {
          line = guess;
          break;
        }
      }
    }
    at = line;
  }
  return d.size();
}

void nec(View d, TapeFiles& out, bool pc6001) {
  std::size_t rest = 0; // the start of what no heading has claimed
  const auto unclaimed = [&](std::size_t end) {
    const auto part = d.subspan(rest, end - rest);
    if (std::ranges::any_of(part, [](std::uint8_t b) { return b != 0; }) && part.size() > 16) {
      FileEntry entry;
      entry.name = "data";
      entry.kind = "without a heading";
      out.append(std::move(entry), {copy(part), {}, {}});
    }
  };
  for (std::size_t at = 0; at + 16 < d.size();) {
    const auto left = d.subspan(at);
    const auto marks = std::ranges::find_if(left, [&](std::uint8_t b) { return b != d[at]; }) - left.begin();
    if ((d[at] == 0xD3 || d[at] == 0x9C) && marks >= 9 && marks <= 12) {
      unclaimed(at);
      const auto body = at + static_cast<std::size_t>(marks) + 6;
      FileEntry entry;
      const auto name = d.subspan(body - 6, 6);
      entry.name = tape_text(name.first(static_cast<std::size_t>(std::ranges::find(name, 0) - name.begin())));
      const bool program = d[at] == 0xD3;
      entry.kind = program ? "BASIC" : "BASIC listing";
      auto end = program ? basic_end(d, std::min(body, d.size())) : body;
      if (!program) {
        while (end < d.size() && d[end] != 0x1A) {
          ++end;
        }
      }
      out.append(std::move(entry), {copy(d.subspan(std::min(body, end), end - std::min(body, end))), {}, {}});
      at = end;
      while (at < d.size() && (d[at] == 0 || (!program && d[at] == 0x1A))) {
        ++at;
      }
      rest = at;
      continue;
    }
    // the PC-8801's monitor: 3A, the address and its sum; then 3A, a count, the bytes and their sum
    const auto sum = [&](std::size_t from, std::size_t count) {
      std::uint8_t s = 0;
      for (std::size_t i = 0; i < count; ++i) {
        s = static_cast<std::uint8_t>(s + d[from + i]);
      }
      return s;
    };
    if (!pc6001 && d[at] == 0x3A && at + 5 < d.size() && d[at + 4] == 0x3A && sum(at + 1, 3) == 0) {
      unclaimed(at);
      FileEntry entry;
      FileData data;
      entry.kind = std::format("code &{:04X}", big_word(d, at + 1));
      at += 4;
      while (at + 2 < d.size() && d[at] == 0x3A && d[at + 1] != 0) {
        const std::size_t count = d[at + 1];
        if (at + 3 + count > d.size()) {
          data.problem = "cut short";
          at = d.size();
          break;
        }
        if (sum(at + 1, count + 2) != 0 && data.problem.empty()) {
          data.problem = "a block's sum is wrong";
        }
        data.bytes.insert(data.bytes.end(), d.begin() + static_cast<std::ptrdiff_t>(at + 2),
                          d.begin() + static_cast<std::ptrdiff_t>(at + 2 + count));
        at += 3 + count;
      }
      at = std::min(at + 3, d.size());
      out.append(std::move(entry), std::move(data));
      rest = at;
      continue;
    }
    ++at;
  }
  unclaimed(d.size());
}

// A P6T is a P6 with a directory for the emulator after it, and where that is in its last four bytes.
std::size_t p6_tape_end(View d) {
  const std::size_t at = d.size() < 8 ? 0 : dword(d, d.size() - 4);
  return at != 0 && at + 6 <= d.size() && d[at] == 'P' && d[at + 1] == '6' ? at : d.size();
}

bool is_pc6001_code(View d) { return d.size() > 24 && d[0] == 0x9C && starts(d, "\r\n:", 6); }

// Machine code for the PC-6001 as text, in the lines of an Intel HEX file: how many bytes, where they go, a type, the
// bytes and their sum. What that program loads may follow the end mark.
void pc6001_code(View d, TapeFiles& out) {
  FileEntry entry;
  FileData data;
  const auto digit = [](std::uint8_t c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
  };
  std::size_t at = 6;
  for (; at < d.size() && d[at] != 0x1A; ++at) {
    if (d[at] != ':') {
      continue;
    }
    std::vector<std::uint8_t> line;
    for (++at; at + 1 < d.size() && digit(d[at]) >= 0 && digit(d[at + 1]) >= 0; at += 2) {
      line.push_back(static_cast<std::uint8_t>(digit(d[at]) * 16 + digit(d[at + 1])));
    }
    --at;
    if (!line.empty() && line[0] == 0) { // the last line
      continue;
    }
    if (line.size() < 5 || line.size() != line[0] + std::size_t{5}) {
      data.problem = "a line of it is damaged";
      continue;
    }
    std::uint8_t sum = 0;
    for (const auto b : line) {
      sum = static_cast<std::uint8_t>(sum + b);
    }
    if (sum != 0 && data.problem.empty()) {
      data.problem = "a line's sum is wrong";
    }
    if (entry.kind.empty()) {
      entry.kind = std::format("code &{:04X}", big_word(line, 1));
    }
    data.bytes.insert(data.bytes.end(), line.begin() + 4, line.end() - 1);
  }
  out.append(std::move(entry), std::move(data));
  if (at + 16 < d.size()) {
    FileEntry rest;
    rest.name = "data";
    rest.kind = "without a heading";
    out.append(std::move(rest), {copy(d.subspan(at + 1)), {}, {}});
  }
}

// A T88's data, without its times.
Bytes t88_bytes(View d) {
  Bytes out;
  for (std::size_t at = 24; at + 4 <= d.size();) {
    const auto tag = word(d, at);
    const std::size_t size = word(d, at + 2);
    if (tag == 0 || at + 4 + size > d.size()) {
      break;
    }
    if (tag == 0x101 && size >= 12) {
      const auto body = d.subspan(at + 16, std::min<std::size_t>(size - 12, word(d, at + 12)));
      out.insert(out.end(), body.begin(), body.end());
    }
    at += 4 + size;
  }
  return out;
}

// ---- one program in a file ----

bool rk_fits(unsigned start, unsigned end, std::size_t size) {
  return end > start && std::size_t{end} - start + 5 <= size && size <= std::size_t{end} - start + 5 + 512;
}

// Some files keep the byte that ends the tape's leader in front of the addresses (the UT-88's PKI).
View after_rk_sync(View d) {
  constexpr std::uint8_t kSync = 0xE6;
  const bool has_sync = d.size() > 9 && d[0] == kSync && rk_fits(big_word(d, 1), big_word(d, 3), d.size() - 1);
  return has_sync ? d.subspan(1) : d;
}

void orion_tape(View d, TapeFiles& out) {
  // a name and zeros, then E6 and the program as the Radio-86RK has it, itself with a name and its addresses in front
  const auto start = d.first(std::min<std::size_t>(d.size(), 256));
  const auto at = static_cast<std::size_t>(std::ranges::find(start, 0xE6) - start.begin()) + 1;
  if (at + 4 > d.size()) {
    return;
  }
  FileEntry entry;
  entry.name = tape_text(d.first(8));
  entry.kind = "program";
  out.append(std::move(entry), take(d, at + 4, std::size_t{big_word(d, at + 2)} - big_word(d, at) + 1));
}

void kc_basic(View d, TapeFiles& out) {
  FileEntry entry;
  entry.name = "program";
  entry.kind = "BASIC";
  out.append(std::move(entry), take(d, 2, word(d, 0)));
}

void zx80(View d, TapeFiles& out) {
  FileEntry entry;
  entry.name = "program";
  entry.kind = "BASIC";
  out.append(std::move(entry), take(d, 0, static_cast<std::size_t>(word(d, 10)) - 0x4000));
}

void rk(View d, TapeFiles& out) {
  d = after_rk_sync(d);
  // the first and last addresses and the bytes; then a sum. The Specialist's have the addresses' low bytes first.
  const bool low_first =
      !rk_fits(big_word(d, 0), big_word(d, 2), d.size()) && rk_fits(word(d, 0), word(d, 2), d.size());
  const auto start = low_first ? word(d, 0) : big_word(d, 0), end = low_first ? word(d, 2) : big_word(d, 2);
  FileEntry entry;
  entry.name = "program";
  entry.kind = std::format("code &{:04X}", start);
  out.append(std::move(entry), take(d, 4, static_cast<std::size_t>(end) - start + 1));
}

void lviv(View d, TapeFiles& out) {
  FileEntry entry;
  entry.name = tape_text(d.subspan(10, 6));
  FileData data;
  if (d[9] == 0xD0 && d.size() >= 22) {
    const auto start = word(d, 16), end = word(d, 18);
    entry.kind = at_address("code", start, word(d, 20));
    data = take(d, 22, end >= start ? std::size_t{end} - start + 1 : 0);
  } else {
    entry.kind = d[9] == 0xD3 ? "BASIC" : "text";
    data = take(d, 16, d.size() - 16);
  }
  out.append(std::move(entry), std::move(data));
}

void phc25(View d, TapeFiles& out) {
  // ten bytes of the file's kind, six of its name
  FileEntry entry;
  entry.name = tape_text(d.subspan(10, 6));
  entry.kind = d[0] == 0xA5 ? "BASIC" : d[0] == 0xEA ? "screen or array" : "data";
  const auto contents = d.subspan(16);
  out.append(std::move(entry), take(contents, 0, contents.size() - (contents.back() == 0xFF ? 1 : 0)));
}

// A PMD 85's: a heading with the number the program is loaded by, its type, its start, its length less one and its name,
// then its bytes and their sum.
void pmd85(View d, TapeFiles& out) {
  std::vector<devices::Pmd85TapeBlock> blocks;
  try {
    blocks = devices::read_pmd85_tape(d);
  } catch (const devices::TapeFormatError&) {
    return;
  }
  for (std::size_t i = 0; i < blocks.size(); ++i) {
    FileEntry entry;
    if (!blocks[i].header) {
      entry.name = std::format("part {}", i + 1);
      entry.kind = "read by the program itself";
      out.append(std::move(entry), {blocks[i].data, {}, {}});
      continue;
    }
    const View header = blocks[i].data;
    const auto type = header[49];
    entry.name = tape_text(header.subspan(54, 8));
    entry.kind = type == '?'   ? at_address("code", word(header, 50), word(header, 50))
                 : type == '>' ? std::string("BASIC")
                               : std::string("data");
    entry.kind += std::format(", number {:02X}", header[48]);
    const bool body = i + 1 < blocks.size() && !blocks[i + 1].header;
    out.append(std::move(entry), take(body ? View(blocks[i + 1].data) : View{}, 0, std::size_t{word(header, 52)} + 1));
    i += body ? 1 : 0;
  }
}

void ondra_program(View d, TapeFiles& out) {
  const auto program = devices::read_ondra_program(d);
  if (!program) {
    return;
  }
  for (const auto& piece : program->pieces) {
    FileEntry entry;
    entry.name = std::format("{:04X}", piece.address);
    entry.kind = at_address("code", piece.address, program->entry.value_or(piece.address));
    out.append(std::move(entry), {piece.bytes, {}, {}});
  }
}

void ondra_tape(View d, TapeFiles& out) {
  const auto files = devices::read_ondra_tap_files(d);
  if (!files) {
    return;
  }
  for (const auto& file : *files) {
    FileEntry entry;
    entry.name = file.name;
    const auto program = devices::read_ondra_program(file.bytes);
    entry.kind = program ? at_address("program", program->pieces.front().address,
                                      program->entry.value_or(program->pieces.front().address))
                         : "data";
    out.append(std::move(entry), {file.bytes, {}, file.complete ? "" : "its last block isn't on the tape"});
  }
}

void iq151(View d, TapeFiles& out) {
  const auto code = devices::read_iq151_code(d);
  if (!code) {
    return;
  }
  FileEntry entry;
  entry.name = "program";
  entry.kind = at_address("code", code->start, code->entry);
  out.append(std::move(entry), {code->bytes, {}, {}});
}

void a5105(View d, TapeFiles& out) {
  const auto length = devices::a5105_program_length(d);
  if (!length) {
    return;
  }
  FileEntry entry;
  entry.name = "program";
  entry.kind = "RBASIC program";
  out.append(std::move(entry), {copy(d.first(*length + 1)), {}, {}});
}

void jr100(View d, TapeFiles& out) {
  try {
    auto program = devices::read_jr100_prg(d);
    FileEntry entry;
    entry.name = program.name;
    entry.kind = program.machine_code ? at_address("code", program.address, program.address) : std::string("BASIC");
    out.append(std::move(entry), {std::move(program.data), {}, {}});
  } catch (const devices::TapeFormatError&) { // it stays without files
  }
}

void homelab(View d, TapeFiles& out) {
  constexpr std::uint16_t kBasicStart = 0x4016;
  try {
    for (auto& file : devices::read_homelab_htp(d)) {
      FileEntry entry;
      entry.name = file.name;
      entry.kind = file.address == kBasicStart ? std::string("BASIC") : at_address("code", file.address, file.address);
      const std::string problem = file.whole ? "" : "its bytes don't add up to its sum";
      out.append(std::move(entry), {std::move(file.data), {}, problem});
    }
  } catch (const devices::TapeFormatError&) { // it stays without files
  }
}

void ct2(View d, TapeFiles& out) {
  constexpr std::uint16_t kBasicStart = 0x801;
  for (auto& file : devices::ct2_files(d)) {
    FileEntry entry;
    entry.name = file.name;
    entry.kind = file.start == kBasicStart ? std::string("BASIC") : at_address("code", file.start, file.start);
    const bool whole = file.data.size() == static_cast<std::size_t>(file.end - file.start + 1);
    out.append(std::move(entry), {std::move(file.data), {}, whole ? "" : "part of it is missing"});
  }
}

// The files as the tape has them, with their leaders and headings: a BASIC program is in pieces.
void orao(View d, TapeFiles& out) {
  try {
    const auto blocks = devices::orao_tape_blocks(d);
    const auto files = devices::read_orao_tap(d);
    for (std::size_t index = 0; index < files.size(); ++index) {
      FileEntry entry;
      entry.name = files[index].name;
      const auto start = static_cast<unsigned>(files[index].address);
      entry.kind = files[index].basic ? std::string("BASIC")
                                      : at_address("code", start, start);
      out.append(std::move(entry), {blocks[index].data, {}, {}});
    }
  } catch (const devices::TapeFormatError&) { // it stays without files
  }
}

void basic_master(View d, TapeFiles& out) {
  for (auto& found : devices::bmjr_tape_files(d)) {
    FileEntry entry;
    entry.name = found.file.name;
    entry.kind = found.file.type == 'B' ? at_address("code", found.file.address, found.start) : std::string("BASIC");
    out.append(std::move(entry), {std::move(found.data), {}, std::move(found.problem)});
  }
}

void s_records(View d, TapeFiles& out) {
  try {
    auto program = devices::read_s_record_program(d);
    FileEntry entry;
    entry.name = "program";
    entry.kind = at_address("code", program.address, program.start);
    out.append(std::move(entry), {std::move(program.data), {}, {}});
  } catch (const devices::TapeFormatError&) { // it stays without files
  }
}

void jr200(View d, TapeFiles& out) {
  for (auto& found : devices::cjr_files(d)) {
    FileEntry entry;
    entry.name = found.name.empty() ? "part" : found.name;
    entry.kind = found.machine_code ? at_address("code", found.address, found.address) : std::string("BASIC");
    out.append(std::move(entry), {std::move(found.data), {}, std::move(found.problem)});
  }
}

// A Basic Master Level 3's: machine code has its size and address before its bytes and its start behind them.
void basic_master_level_3(View d, TapeFiles& out) {
  constexpr std::size_t kBefore = 5, kBehind = 5;
  for (auto& found : devices::l3_tape_files(d)) {
    FileEntry entry;
    entry.name = found.name;
    entry.kind = found.kind == 0 ? "BASIC" : found.kind == 1 ? "data" : found.kind == 2 ? "code" : "unknown";
    FileData data{std::move(found.data), {}, std::move(found.problem)};
    const View all = data.bytes;
    if (found.kind == 2 && all.size() >= kBefore + kBehind && all[0] == 0 &&
        all.size() == kBefore + big_word(all, 1) + kBehind) {
      entry.kind = at_address("code", big_word(all, 3), big_word(all, all.size() - 2));
      data.bytes = copy(all.subspan(kBefore, all.size() - kBefore - kBehind));
    }
    out.append(std::move(entry), std::move(data));
  }
}

void memotech(View d, TapeFiles& out) {
  FileEntry entry;
  entry.name = tape_text(d.subspan(1, 15));
  entry.kind = std::format("memory &{:04X}", word(d, 16));
  out.append(std::move(entry), {copy(d.subspan(18)), {}, {}});
}

// Sinclair's ZX81 characters.
std::string zx81_text(View name) {
  static constexpr std::string_view kSigns = "\"$:?()><=+-*/;,.0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
  std::string s;
  for (const auto c : name) {
    const auto plain = c & 0x7F;
    s += plain == 0                       ? " "
         : plain == 0x0C                  ? "\xC2\xA3"
         : plain >= 0x0B && plain <= 0x3F ? std::string(1, kSigns[plain == 0x0B ? 0 : plain - 0x0C])
                                          : "?";
  }
  return s;
}

void zx81(View d, TapeFiles& out, bool named) {
  FileEntry entry;
  std::size_t at = 0;
  entry.name = "program";
  if (named) {
    while (at < d.size() && at < 127 && (d[at] & 0x80) == 0) {
      ++at;
    }
    entry.name = zx81_text(d.first(++at));
  }
  const auto body = d.subspan(at);
  // the system variables from 4009h on begin it: E_LINE says where it ends
  entry.kind = "BASIC";
  out.append(std::move(entry), take(body, 0, static_cast<std::size_t>(word(body, 11)) - 0x4009));
}

} // namespace

bool is_machine_tape(std::string_view format, View d) {
  const auto size = d.size();
  const auto near = [&](std::size_t length, std::size_t over) { return length <= size && size <= length + over; };
  if (format == "kcc") {
    const auto basic = size >= 128 && d[0] >= 0xD3 && d[0] <= 0xD5 && d[1] == d[0] && d[2] == d[0];
    return basic || (size > 128 && d[16] >= 1 && d[16] <= 10 && word(d, 19) > word(d, 17) &&
                     near(128 + std::size_t{word(d, 19)} - word(d, 17), 256));
  }
  if (format == "ondratap") {
    return devices::read_ondra_tap_files(d).has_value();
  }
  if (format == "ondrabin") {
    return devices::read_ondra_program(d).has_value();
  }
  if (format == "iq151hex") {
    return devices::read_iq151_code(d).has_value();
  }
  if (format == "a5105bas") {
    return devices::a5105_program_length(d).has_value();
  }
  if (format == "pmdtape") {
    return devices::is_pmd85_tape(d);
  }
  if (format == "htp") {
    return devices::is_homelab_htp(d);
  }
  if (format == "ct2") {
    return devices::is_ct2(d);
  }
  if (format == "oraotap") {
    return devices::is_orao_tap(d);
  }
  if (format == "jr100prg") {
    return devices::is_jr100_prg(d);
  }
  if (format == "bmjrtape") {
    return devices::is_bmjr_tape(d);
  }
  if (format == "bmjrsrec") {
    return devices::is_s_record_program(d);
  }
  if (format == "cjr") {
    return devices::is_cjr(d);
  }
  if (format == "l3") {
    return devices::is_l3_tape(d);
  }
  if (format == "sss") {
    return size > 16 && word(d, 0) > 8 && near(2 + std::size_t{word(d, 0)}, 256);
  }
  if (format == "kctap") {
    return size > 144 && (starts(d, "KC-TAPE by AF", 1) || starts(d, "KC85"));
  }
  if (format == "kcm") { // the records alone
    const auto sum = [&](std::size_t at) {
      std::uint8_t s = 0;
      for (const auto b : d.subspan(at + 1, 128)) {
        s = static_cast<std::uint8_t>(s + b);
      }
      return s == d[at + 129];
    };
    return size >= 260 && size % 130 == 0 && sum(0) && sum(130) && d[130] == static_cast<std::uint8_t>(d[0] + 1);
  }
  if (format == "k7") {
    for (std::size_t at = 0; at + 16 < std::min<std::size_t>(size, 4096); ++at) {
      const bool mo = d[at] == 0x3C && d[at + 1] == 0x5A && d[at + 2] == 0 && d[at + 3] >= 13 && d[at + 3] <= 26;
      const bool to = d[at] == 0x01 && d[at + 1] == 0x3C && d[at + 2] == 0 && d[at + 3] >= 11 && d[at + 3] <= 24;
      if (mo || to) {
        return true;
      }
    }
    return false;
  }
  if (format == "mzf") {
    int files = 0;
    std::size_t at = 0;
    for (; at + 128 <= size && files < 64; ++files) {
      const auto name = d.subspan(at + 1, 17);
      const bool named = std::ranges::find(name, 0x0D) != name.end() || // or it fills its place
                         std::ranges::all_of(name, [](auto b) { return b >= 0x20; });
      if (d[at] == 0 || (d[at] > 0x0F && d[at] < 0x90) || !named) {
        return false;
      }
      at += 128 + std::size_t{word(d, at + 18)};
    }
    return files > 0 && at + 128 > size && at <= size + 256;
  }
  if (format == "ptp") {
    std::size_t at = 0;
    while (at + 6 < size && d[at] == 0xFF && word(d, at + 1) > 6 && (d[at + 3] == 0x55 || d[at + 3] == 0xAA)) {
      at += word(d, at + 1);
    }
    return at > 0 && at + 6 >= size;
  }
  if (format == "pri") {
    std::size_t at = 0;
    while (at + 5 < size && (d[at] == 0xD1 || d[at] == 0xD5 || d[at] == 0xD9)) {
      at += 5 + std::size_t{word(d, at + 3)};
    }
    return at > 0 && at < size && (d[at] == 0xC3 || d[at] == 0xC9);
  }
  if (format == "gtp") {
    std::size_t at = 0;
    while (at + 5 <= size && (d[at] == 0x10 || d[at] <= 1) && dword(d, at + 1) > 0 && dword(d, at + 1) < 0x20000) {
      at += 5 + std::size_t{dword(d, at + 1)};
    }
    return at > 5 && near(at, 16);
  }
  if (format == "p6" || format == "cmt") {
    return size > 32 &&
           (std::ranges::count(d.first(10), 0xD3) >= 9 || (format == "p6" && is_pc6001_code(d)) ||
            (format == "cmt" && d[0] == 0x3A && d[4] == 0x3A && static_cast<std::uint8_t>(d[1] + d[2] + d[3]) == 0));
  }
  if (format == "phc") {
    return size > 16 && (d[0] == 0xA5 || d[0] == 0xEA) && // a third kind, D3, is how NEC's tapes start too
           std::ranges::all_of(d.first(10), [&](auto b) { return b == d[0]; });
  }
  if (format == "rk") {
    const View file = after_rk_sync(d);
    return file.size() > 8 && (rk_fits(big_word(file, 0), big_word(file, 2), file.size()) ||
                               rk_fits(word(file, 0), word(file, 2), file.size()));
  }
  if (format == "rko") {
    return size > 80 && d[72] == 0xE6 && std::ranges::all_of(d.subspan(8, 64), [](auto b) { return b == 0; });
  }
  if (format == "mtx") {
    return size > 20 && d[0] == 0xFF &&
           std::ranges::all_of(d.subspan(1, 15), [](auto b) { return b >= 0x20 && b < 0x7F; });
  }
  if (format == "zx81p" || format == "zx81n") {
    std::size_t at = 0;
    if (format == "zx81n") {
      while (at < std::min<std::size_t>(size, 127) && (d[at] & 0x80) == 0) {
        ++at;
      }
      ++at;
    }
    return size > at + 116 && word(d, at + 11) > 0x407D && near(at + word(d, at + 11) - 0x4009, 512);
  }
  if (format == "zx80o") {
    return size > 40 && word(d, 10) > 0x4028 && near(std::size_t{word(d, 10)} - 0x4000, 256);
  }
  return false;
}

std::unique_ptr<TapeFiles> open_machine_tape(std::string_view format, View d) {
  // a file may be known only by its name: the readers count on what the checks have seen
  const bool by_heading = format == "t64" || format == "p00" || format == "t88" || format == "lvt";
  if (by_heading ? d.size() < (format == "t64" ? 96u : 32u) : !is_machine_tape(format, d)) {
    return nullptr;
  }
  std::unique_ptr<TapeFiles> files;
  const auto make = [&](const char* name) -> TapeFiles& {
    files = std::make_unique<TapeFiles>(name);
    return *files;
  };
  if (format == "t64") {
    t64(d, make("Commodore tape"));
  } else if (format == "p00") {
    p00(d, make("Commodore program"));
  } else if (format == "kcc") {
    kc_file(d, make("KC 85 program"));
  } else if (format == "kctap") {
    kc_tape(d, make("KC 85 tape"), starts(d, "KC85"));
  } else if (format == "kcm") {
    kc_tape(d, make("KC 85 tape"), true);
  } else if (format == "k7") {
    thomson(d, make("Thomson tape"));
  } else if (format == "mzf") {
    sharp(d, make("Sharp MZ tape"));
  } else if (format == "ptp") {
    primo_ptp(d, make("Primo tape"));
  } else if (format == "pri") {
    primo_pri(d, make("Primo program"));
  } else if (format == "gtp") {
    galaksija(d, make("Galaksija tape"));
  } else if (format == "cmt") {
    nec(d, make("PC-8801 tape"), false);
  } else if (format == "t88") {
    nec(t88_bytes(d), make("PC-8801 tape"), false);
  } else if (format == "p6") {
    auto& tape = make("PC-6001 tape");
    d = d.first(p6_tape_end(d));
    if (is_pc6001_code(d)) {
      pc6001_code(d, tape);
    } else {
      nec(d, tape, true);
    }
  } else if (format == "rk") {
    rk(d, make("Radio-86RK program"));
  } else if (format == "rko") {
    orion_tape(d, make("Orion-128 tape"));
  } else if (format == "sss") {
    kc_basic(d, make("KC 85 BASIC program"));
  } else if (format == "zx80o") {
    zx80(d, make("ZX80 program"));
  } else if (format == "lvt") {
    lviv(d, make("PK-01 Lviv tape"));
  } else if (format == "ondratap") {
    ondra_tape(d, make("Ondra tape"));
  } else if (format == "ondrabin") {
    ondra_program(d, make("Ondra program"));
  } else if (format == "iq151hex") {
    iq151(d, make("IQ 151 program"));
  } else if (format == "a5105bas") {
    a5105(d, make("A 5105 program"));
  } else if (format == "phc") {
    phc25(d, make("PHC-25 tape"));
  } else if (format == "pmdtape") {
    pmd85(d, make("PMD 85 tape"));
  } else if (format == "htp") {
    homelab(d, make("HomeLab tape"));
  } else if (format == "ct2") {
    ct2(d, make("TK2000 tape"));
  } else if (format == "oraotap") {
    orao(d, make("Orao tape"));
  } else if (format == "jr100prg") {
    jr100(d, make("JR-100 program"));
  } else if (format == "bmjrtape") {
    basic_master(d, make("Basic Master tape"));
  } else if (format == "bmjrsrec") {
    s_records(d, make("S-records"));
  } else if (format == "cjr") {
    jr200(d, make("JR-200 tape"));
  } else if (format == "l3") {
    basic_master_level_3(d, make("Basic Master Level 3 tape"));
  } else if (format == "mtx") {
    memotech(d, make("MTX tape"));
  } else if (format == "zx81p") {
    zx81(d, make("ZX81 program"), false);
  } else if (format == "zx81n") {
    zx81(d, make("ZX81 program"), true);
  }
  return files;
}

} // namespace vitrine::media
