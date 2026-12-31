// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/bally_prg/bally_prg.h"
#include "devices/storage/tape/formats/laser500_tape/laser500_tape.h"
#include "devices/storage/tape/formats/mc1000_tape/mc1000_tape.h"
#include "devices/storage/tape/formats/nascom_cas/nascom_cas.h"
#include "devices/storage/tape/formats/spc1000_tape/spc1000_tape.h"
#include "devices/storage/tape/formats/x1_tape/x1_tape.h"
#include "media/filesystems/tape/tape_list.h"

#include <algorithm>
#include <array>
#include <bit>
#include <numeric>
#include <optional>
#include <stdexcept>

// Tapes whose files' names say little (.cas, .tap, .k7) and which a machine's own ROM wrote: each is known by that
// ROM's marks. The layouts were worked out from the ROMs' loaders and the cores' tape readers, and checked against the
// TOSEC collections (docs/media-library.md has the counts).

namespace vitrine::media {
namespace {

using Bytes = std::vector<std::uint8_t>;
using View = std::span<const std::uint8_t>;

// Beyond the end everything is 0, so that a damaged file can be read as far as it goes.
unsigned byte(View d, std::size_t at) { return at < d.size() ? d[at] : 0u; }
unsigned word(View d, std::size_t at) { return byte(d, at) | byte(d, at + 1) << 8; }
unsigned big_word(View d, std::size_t at) { return byte(d, at) << 8 | byte(d, at + 1); }
View part(View d, std::size_t at, std::size_t count) {
  at = std::min(at, d.size());
  return d.subspan(at, std::min(count, d.size() - at));
}
std::size_t run_of(View d, std::size_t at, std::uint8_t value) {
  const auto rest = part(d, at, d.size());
  return static_cast<std::size_t>(std::ranges::find_if(rest, [&](std::uint8_t b) { return b != value; }) -
                                  rest.begin());
}
unsigned sum_of(View d) { return std::accumulate(d.begin(), d.end(), 0u); }
unsigned size_byte(unsigned b) { return b == 0 ? 256 : b; }

std::string at_address(std::string_view what, unsigned start, std::optional<unsigned> entry = {}) {
  return !entry || *entry == start ? std::format("{} &{:04X}", what, start)
                                   : std::format("{} &{:04X}, entry &{:04X}", what, start, *entry);
}

// A file as it is put together from its blocks.
struct File {
  std::string name = {}, kind = {};
  Bytes bytes = {};
  std::size_t expected = 0; // 0: not known
  bool bad_sum = false;
  bool cut = false; // it ends too soon, by how much can't be told

  void append(View d) { bytes.insert(bytes.end(), d.begin(), d.end()); }
};

void add(TapeFiles& out, File&& f) {
  FileEntry entry;
  entry.name = std::move(f.name);
  entry.kind = std::move(f.kind);
  std::string problem;
  if (f.bytes.size() < f.expected) {
    problem = std::format("cut short: {} bytes of {} are there", f.bytes.size(), f.expected);
  } else if (f.cut) {
    problem = "the tape ends before the file does";
  } else if (f.bad_sum) {
    problem = "a check on the tape is wrong";
  }
  if (f.expected != 0 && f.bytes.size() > f.expected) {
    f.bytes.resize(f.expected); // the last block's padding
  }
  out.append(std::move(entry), {std::move(f.bytes), {}, std::move(problem)});
}

// Each reader puts the files it finds in `out`, and says whether the tape has the machine's marks.

// Sord M5: after a heading of 16 bytes, blocks of a type, a length, the bytes and their sum: "H" has a file's heading
// and "D" its data.
bool sord_m5(View d, TapeFiles& out) {
  constexpr std::string_view kMark = "SORDM5";
  if (d.size() < 32 || !std::equal(kMark.begin(), kMark.end(), d.begin())) {
    return false;
  }
  std::optional<File> file;
  const auto finish = [&] {
    if (file) {
      add(out, std::move(*file));
      file.reset();
    }
  };
  for (std::size_t at = 16; at + 2 < d.size() && (d[at] == 'H' || d[at] == 'D');) {
    const std::size_t length = size_byte(d[at + 1]);
    const auto body = part(d, at + 2, length);
    const bool good = body.size() == length && (sum_of(body) & 0xFF) == byte(d, at + 2 + length);
    if (d[at] == 'H') {
      finish();
      file.emplace();
      file->name = tape_text(part(body, 1, 9));
      file->kind = at_address(std::format("type {},", byte(body, 0)), word(body, 10), word(body, 14));
      file->expected = word(body, 12);
      file->bad_sum = !good;
    } else if (file) {
      file->append(body);
      file->bad_sum |= !good;
    }
    at += 3 + length;
  }
  finish();
  return true;
}

// VTech Laser and VZ: a leader of 80, five of FE, a type, a name ended by 0, the start, the end, the bytes, the sum.
bool vtech(View d, TapeFiles& out) {
  const auto leader = run_of(d, 0, 0x80);
  const auto type = byte(d, leader + 5);
  if (leader < 16 || run_of(d, leader, 0xFE) != 5 || type < 0xF0 || type > 0xF2) {
    return false;
  }
  const auto name = part(d, leader + 6, 18);
  const auto length = static_cast<std::size_t>(std::ranges::find(name, std::uint8_t{0}) - name.begin());
  const auto at = leader + 6 + length + 1;
  const auto start = word(d, at), end = word(d, at + 2);
  if (length == name.size() || end <= start) { // the Laser 500 has a second leader here
    return false;
  }
  File file{tape_text(name.first(length)),
            at_address(type == 0xF0   ? "BASIC"
                       : type == 0xF1 ? "code"
                                      : "data",
                       start),
            {},
            end - start};
  file.append(part(d, at + 4, end - start));
  file.bad_sum = (sum_of(part(d, at, end - start + 4)) & 0xFFFF) != word(d, at + 4 + end - start);
  add(out, std::move(file));
  return true;
}

// EACA Colour Genie: 66 after an optional line of text and leader; then 55 and the SYSTEM command's blocks, or a letter
// and a BASIC program.
bool colour_genie(View d, TapeFiles& out) {
  constexpr std::string_view kText = "Colour Genie";
  std::size_t at = 0;
  if (d.size() > kText.size() && std::equal(kText.begin(), kText.end(), d.begin())) {
    const auto text = part(d, 0, 256);
    at = static_cast<std::size_t>(std::ranges::find(text, std::uint8_t{0}) - text.begin()) + 1;
  }
  at += run_of(d, at, 0xAA);
  if (byte(d, at) != 0x66 || d.size() < at + 8 || d.size() > 0x20000) { // twice what the machine can hold
    return false;
  }
  ++at;
  File file;
  if (d[at] == 0x55) {
    file.name = tape_text(part(d, at + 1, 6));
    at += 7;
    std::optional<unsigned> load;
    unsigned next = 0;
    std::size_t blocks = 0;
    while (byte(d, at) == 0x3C) {
      const std::size_t length = size_byte(byte(d, at + 1));
      const auto to = word(d, at + 2);
      const auto body = part(d, at + 4, length);
      file.bad_sum |= (sum_of(part(d, at + 2, length + 2)) & 0xFF) != byte(d, at + 4 + length);
      if (load && to != next) { // the program goes to several places
        file.kind = at_address("code", *load);
        add(out, std::exchange(file, File{file.name}));
        load.reset();
      }
      if (!load) {
        load = to;
      }
      file.append(body);
      next = to + static_cast<unsigned>(length);
      at += 5 + length;
      ++blocks;
    }
    if (blocks == 0) {
      return false;
    }
    const bool ended = byte(d, at) == 0x78;
    file.kind = at_address("code", *load, ended ? std::optional(word(d, at + 1)) : std::nullopt);
    file.cut = !ended;
    add(out, std::move(file));
    return true;
  }
  // lines: the next one's address, the number, the text and a 0
  file.name = tape_text(part(d, at, 1));
  const auto first = ++at;
  int lines = 0, astray = 0; // lines that aren't where the one before says
  const auto top = part(d, at + 4, 256);
  const auto begin =
      static_cast<std::ptrdiff_t>(word(d, at)) - 5 - (std::ranges::find(top, std::uint8_t{0}) - top.begin());
  for (int number = -1; word(d, at) != 0; ++lines) {
    const auto line = part(d, at + 4, 256);
    const auto length = static_cast<std::size_t>(std::ranges::find(line, std::uint8_t{0}) - line.begin());
    if (static_cast<int>(word(d, at + 2)) <= number || length == line.size()) {
      return false;
    }
    number = static_cast<int>(word(d, at + 2));
    astray += static_cast<std::ptrdiff_t>(word(d, at)) != begin + static_cast<std::ptrdiff_t>(at - first + 5 + length)
                  ? 1
                  : 0;
    at += 5 + length;
  }
  // text can pass for a line or two, but not for lines in the machine's memory that follow one another
  if (lines == 0 || begin < 0x4000 || begin > 0xBFFF || astray * 2 >= lines + (lines == 1 ? 1 : 0)) {
    return false;
  }
  file.kind = "BASIC";
  file.append(part(d, first, at + 2 - first));
  add(out, std::move(file));
  return true;
}

// Philips VG 5000: ten of D3 and a heading; ten of D6 and the bytes.
bool vg5000(View d, TapeFiles& out) {
  if (run_of(d, 0, 0xD3) != 10 || run_of(d, 32, 0xD6) < 10) {
    return false;
  }
  for (std::size_t at = 0; at + 42 < d.size();) {
    if (run_of(d, at, 0xD3) < 10) {
      ++at; // some tapes have bytes between the files
      continue;
    }
    const auto length = word(d, at + 28);
    File file{tape_text(part(d, at + 11, 6)),
              byte(d, at + 10) == ' ' ? "BASIC" : at_address("code", word(d, at + 26)),
              {},
              length};
    const auto body = run_of(d, at + 32, 0xD6) >= 10 ? at + 42 : at + 32;
    file.append(part(d, body, length));
    add(out, std::move(file));
    at = body + length;
  }
  return true;
}

// Videoton TVC: a heading of 128 bytes for the file on the PC, then the machine's own of 16.
bool videoton(View d, TapeFiles& out) {
  const auto blocks = std::size_t{word(d, 2)} * 128;
  if (d.size() <= 0x90 || d[0] != 0x11 || d[1] != 0 || blocks > d.size() + 128 || d.size() > blocks + 128) {
    return false;
  }
  const std::size_t length = word(d, 0x82);
  if (d[0x80] == 0 && d[0x81] <= 1 && length != 0 && length <= d.size() - 0x90) {
    File file{"program", d[0x81] == 1 ? "program" : "data", {}, length};
    if (d[0x84] == 0xFF) {
      file.kind += ", starts by itself";
    }
    file.append(part(d, 0x90, length));
    add(out, std::move(file));
  } else {
    File file{"program", "without the machine's heading", {}, 0};
    file.append(part(d, 0x80, d.size()));
    add(out, std::move(file));
  }
  return true;
}

// Philips P2000T: records of 256 bytes with the heading in them, and 1024 of data.
bool p2000(View d, TapeFiles& out) {
  constexpr std::size_t kRecord = 1280, kData = 1024;
  if (d.empty() || d.size() % kRecord != 0) {
    return false;
  }
  for (std::size_t at = 0; at + kRecord <= d.size();) {
    const auto r = part(d, at, kRecord);
    const std::size_t length = word(r, 0x32);
    const std::size_t records = r[0x4F];
    if (length == 0 || records != (length + kData - 1) / kData) {
      return at != 0; // what follows the last file
    }
    Bytes name(r.begin() + 0x36, r.begin() + 0x3E); // in two halves
    name.insert(name.end(), r.begin() + 0x47, r.begin() + 0x4F);
    File file{tape_text(name), at_address(tape_text(part(r, 0x3E, 3)), word(r, 0x30)), {}, length};
    for (std::size_t i = 0; i < records; ++i) {
      if (i != 0 && byte(d, at + i * kRecord + 0x4F) != records - i) {
        file.bad_sum = true;
      }
      file.append(part(d, at + i * kRecord + 0x100, kData));
    }
    add(out, std::move(file));
    at += records * kRecord;
  }
  return true;
}

// Mattel Aquarius: a tone of FF, 00 and a name; a BASIC program then has the tone again.
bool aquarius(View d, TapeFiles& out) {
  const auto tone = run_of(d, 0, 0xFF);
  if (tone < 11 || tone > 16 || d.size() < tone + 8 || d[tone] != 0) {
    return false;
  }
  const auto name = part(d, tone + 1, 6);
  if (!std::ranges::all_of(name, [](std::uint8_t b) { return b == 0 || b == 0xA0 || (b >= 0x20 && b < 0x7F); })) {
    return false;
  }
  std::size_t at = tone + 7;
  const bool array = std::ranges::all_of(name, [](std::uint8_t b) { return b == '#'; });
  File file{array ? "array" : tape_text(name), array ? "data" : "BASIC", {}, 0};
  if (!array) {
    const auto again = run_of(d, at, 0xFF);
    if (again >= 11 && byte(d, at + again) == 0) {
      at += again + 1;
    } else { // a program of a file's own: its name may be longer, and what follows only its loader knows
      const auto more = part(d, tone + 1, 16);
      file.name =
          tape_text(more.first(static_cast<std::size_t>(std::ranges::find(more, std::uint8_t{0}) - more.begin())));
      file.kind = "data";
      at = tone + 1;
    }
  }
  file.append(part(d, at, d.size()));
  add(out, std::move(file));
  return true;
}

// Micronique Hector: blocks of a length and bytes. A block of 5 says what the next ones are: where they go, how many
// bytes, and what to do with them (FF load, FE fill with one byte, FD start there).
bool hector(View d, TapeFiles& out) {
  enum : std::uint8_t { kStart = 0xFD, kFill, kLoad };
  std::size_t at = 0;
  const auto block = [&] {
    const auto length = size_byte(d[at]);
    const auto body = part(d, at + 1, length);
    at += 1 + std::size_t{length};
    return body;
  };
  std::optional<unsigned> entry;
  int loads = 0;
  while (at < d.size() && !entry) {
    const auto heading = block();
    if (heading.size() != 5 || heading[4] < kStart) {
      return false;
    }
    const auto address = word(heading, 0), count = word(heading, 2);
    if (heading[4] == kStart) {
      entry = address;
      break;
    }
    if (at >= d.size()) {
      return false;
    }
    if (heading[4] == kFill) {
      if (block().size() != 1) {
        return false;
      }
      continue;
    }
    File file{std::format("memory-{:04X}", address), at_address("code", address), {}, count};
    while (at < d.size() && file.bytes.size() < count) {
      file.append(block());
    }
    add(out, std::move(file));
    ++loads;
  }
  if (loads != 0 && at < d.size()) { // what the program itself loads
    File file{"rest", "blocks for the program's own loader", {}, 0};
    file.append(part(d, at, d.size()));
    add(out, std::move(file));
  }
  return loads != 0;
}

// The Hector's Forth screens: blocks of 822 bytes with no mark.
bool hector_forth(View d, TapeFiles& out) {
  constexpr std::size_t kBlock = 822;
  if (d.empty() || d.size() % kBlock != 0) {
    return false;
  }
  for (std::size_t at = 0, n = 1; at < d.size(); at += kBlock, ++n) {
    File file{std::format("screen {}", n), "Forth screen", {}, 0};
    file.append(part(d, at, kBlock));
    add(out, std::move(file));
  }
  return true;
}

// Microbee: a mark, zeros, then a heading from 01 on, and the bytes in blocks of 256 with a sum after each.
bool microbee(View d, TapeFiles& out) {
  std::size_t at = 0;
  for (const std::string_view mark : {std::string_view("MBEE"), std::string_view("TAP_DGOS_MBEE")}) {
    if (d.size() > mark.size() && std::equal(mark.begin(), mark.end(), d.begin())) {
      at = mark.size();
    }
  }
  if (at == 0) {
    return false;
  }
  while (true) {
    at += run_of(d, at, 0);
    if (byte(d, at) != 1 || at + 18 > d.size()) {
      break;
    }
    const auto h = part(d, at, 18);
    const std::size_t length = word(h, 8);
    File file{
        tape_text(part(h, 1, 6)), at_address(h[7] == 'B' ? "BASIC" : "code", word(h, 10), word(h, 12)), {}, length};
    at += 18;
    for (std::size_t left = length; left != 0;) {
      const auto body = part(d, at, std::min<std::size_t>(left, 256));
      file.append(body);
      if (body.size() < std::min<std::size_t>(left, 256)) {
        break;
      }
      at += body.size() + 1;
      left -= body.size();
    }
    add(out, std::move(file));
  }
  return true;
}

// Jupiter Ace: a length, then as many bytes whose exclusive-or is 0: a heading of 26, and the data.
bool jupiter_ace(View d, TapeFiles& out) {
  const auto good = [](View b) {
    return std::accumulate(b.begin(), b.end(), 0u, [](unsigned x, std::uint8_t v) { return x ^ v; }) == 0;
  };
  constexpr unsigned kHeading = 26;
  if (word(d, 0) != kHeading || d.size() < 32 || !good(part(d, 2, kHeading)) || word(d, 13) + 1 != word(d, 28)) {
    return false;
  }
  for (std::size_t at = 0; at + 2 < d.size();) {
    const std::size_t length = word(d, at);
    const auto h = part(d, at + 2, length);
    at += 2 + length;
    if (length != kHeading || at + 2 >= d.size()) {
      File file{"data", "without a heading", {}, 0};
      file.append(h.first(h.empty() ? 0 : h.size() - 1));
      add(out, std::move(file));
      continue;
    }
    const std::size_t count = word(h, 11);
    const auto body = part(d, at + 2, word(d, at));
    File file{tape_text(part(h, 1, 10)), h[0] == 0 ? "dictionary" : at_address("bytes", word(h, 13)), {}, count};
    file.append(part(body, 0, count));
    file.bad_sum = !good(h) || !good(body);
    add(out, std::move(file));
    at += 2 + std::size_t{word(d, at)};
  }
  return true;
}

// Camputers Lynx: a name between quotes, a leader, and what it is: B a BASIC program, M memory from an address, A a
// file that loads in pieces.
bool lynx(View d, TapeFiles& out) {
  constexpr std::uint8_t kLeader = 0xA5;
  const auto skip = [&](std::size_t at) {
    while (at < d.size() && (d[at] == kLeader || d[at] == 0)) {
      ++at;
    }
    return at;
  };
  int found = 0;
  bool sure = false;
  for (auto at = skip(0); at < d.size(); at = skip(at)) {
    File file;
    if (d[at] == '"') {
      const auto name = part(d, at + 1, 64);
      const auto length = static_cast<std::size_t>(std::ranges::find(name, std::uint8_t{'"'}) - name.begin());
      if (length == name.size()) {
        break;
      }
      file.name = tape_text(name.first(length));
      at = skip(at + length + 2);
    }
    const auto type = byte(d, at);
    if (type != 'A' && type != 'B' && type != 'M') {
      break;
    }
    const std::size_t head = type == 'A' ? 5 : 3, tail = type == 'A' ? 12 : type == 'B' ? 3 : 7;
    const std::size_t length = type == 'A' ? word(d, at + 3) : word(d, at + 1);
    file.kind = type == 'B' ? "BASIC" : at_address("code", type == 'A' ? word(d, at + 1) : word(d, at + 3));
    file.expected = length;
    file.append(part(d, at + head, length));
    sure |= found == 0 && !file.name.empty() && at + head + length <= d.size(); // a few tapes have no name
    add(out, std::move(file));
    ++found;
    at += head + length + tail;
  }
  return sure;
}

// Nascom: the monitor's blocks, each with its address and a number that counts down to 0.
bool nascom(View d, TapeFiles& out) {
  std::vector<devices::NascomCasBlock> blocks;
  try {
    blocks = devices::read_nascom_cas(d);
  } catch (const std::runtime_error&) {
    return false;
  }
  File file;
  unsigned next = 0;
  for (const auto& b : blocks) {
    if (!file.bytes.empty() && b.address != next) {
      add(out, std::exchange(file, {}));
    }
    if (file.bytes.empty()) {
      file.name = std::format("memory-{:04X}", b.address);
      file.kind = at_address("code", b.address);
    }
    file.append(b.data);
    next = b.address + static_cast<unsigned>(b.data.size());
    if (b.number == 0) {
      add(out, std::exchange(file, {}));
    }
  }
  if (!file.bytes.empty()) {
    file.cut = true; // the count didn't come to 0
    add(out, std::move(file));
  }
  return true;
}

// A BASIC program alone, as it lies in memory.
bool nascom_basic(View d, TapeFiles& out) {
  return devices::is_nascom_basic_tap(d) && nascom(devices::nascom_cas_from_basic_tap(d), out);
}

// Sharp X1: a long pulse is a 1. A tone of ones, zeros and ones start a heading or the file after it; each byte has a 1
// before it, and a count of the ones follows them.
void x1(const std::vector<devices::TapeBlock>& tape, TapeFiles& out) {
  constexpr int kLong = 656; // in T-states of 3.5 MHz: between a 0's 437 and a 1's 875
  std::vector<bool> bits;
  for (const auto& run : devices::tape_signal(tape)) {
    if (run.level) {
      bits.push_back(run.tstates > kLong);
    }
  }
  std::size_t at = 0;
  const auto count = [&](bool value) {
    const auto from = at;
    while (at < bits.size() && bits[at] == value) {
      ++at;
    }
    return at - from;
  };
  const auto record = [&](std::size_t length, bool& good) {
    Bytes bytes;
    while (bytes.size() < length + 2 && at + 9 <= bits.size() && bits[at]) {
      unsigned value = 0;
      for (std::size_t i = 1; i <= 8; ++i) {
        value = value << 1 | (bits[at + i] ? 1u : 0u);
      }
      bytes.push_back(static_cast<std::uint8_t>(value));
      at += 9;
    }
    good = bytes.size() == length + 2;
    if (good) {
      unsigned ones = 0;
      for (std::size_t i = 0; i < length; ++i) {
        ones += static_cast<unsigned>(std::popcount(bytes[i]));
      }
      good = (ones & 0xFFFF) == big_word(bytes, length);
      bytes.resize(length);
    }
    return bytes;
  };
  std::optional<File> file;
  while (at < bits.size()) {
    const auto tone = count(true);
    const auto zeros = count(false);
    if (tone < 100 || (zeros != 40 && zeros != 20)) {
      continue;
    }
    const auto ones = zeros + 1;
    const auto from = at;
    if (count(true) < ones) {
      continue;
    }
    at = from + ones; // the next 1 is the first byte's own
    bool good = false;
    if (zeros == 40) {
      const auto h = record(32, good);
      if (file) {
        add(out, std::move(*file));
      }
      file.reset();
      if (h.size() < 24) {
        continue;
      }
      file.emplace();
      const auto extension = tape_text(part(h, 14, 3));
      file->name = tape_text(part(h, 1, 13)) + (extension.empty() ? "" : "." + extension);
      file->kind = h[0] == 1   ? at_address("code", word(h, 20), word(h, 22))
                   : h[0] == 2 ? "BASIC"
                   : h[0] == 4 ? "text"
                               : std::format("type {}", h[0]);
      file->expected = word(h, 18);
      file->bad_sum = !good;
    } else if (file) {
      file->append(record(file->expected, good));
      file->bad_sum |= !good;
      add(out, std::move(*file));
      file.reset();
    }
  }
  if (file) {
    add(out, std::move(*file));
  }
}

bool x1_tap(View d, TapeFiles& out) {
  const bool modern = d.size() > 0x28 && d[0] == 'T' && d[1] == 'A' && d[2] == 'P' && d[3] == 'E';
  const auto rate = std::uint32_t{word(d, modern ? 0x1C : 0)} | std::uint32_t{word(d, modern ? 0x1E : 2)} << 16;
  if (d.size() < 64 || (modern ? rate < 1000 || rate > 192'000 : rate != 8000)) {
    return false;
  }
  x1(devices::read_x1_tape(d, ".tap"), out);
  return true;
}

// Runs of the signal, their level in bit 7, which changes from each to the next.
bool x1_cas(View d, TapeFiles& out) {
  const auto start = part(d, 0, 1024);
  std::size_t good = 0;
  for (std::size_t i = 1; i < start.size(); ++i) {
    const auto length = start[i] & 0x7F;
    good += ((start[i] ^ start[i - 1]) & 0x80) != 0 && length >= 4 && length <= 15 ? 1u : 0u;
  }
  if (start.size() < 1024 || good * 100 < start.size() * 95) {
    return false;
  }
  x1(devices::read_x1_tape(d, ".cas"), out);
  return true;
}

// Sega SC-3000: the bits as text. Each byte is a 0, eight bits from the lowest and two ones; a tone of ones is before
// each block.
bool sc3000_bits(View d, TapeFiles& out) {
  Bytes bits;
  for (const auto c : d) {
    if (c != '0' && c != '1' && c != ' ' && c != '\r' && c != '\n') {
      return false;
    }
    if (c == '0' || c == '1') {
      bits.push_back(c == '1' ? 1 : 0);
    }
  }
  if (bits.size() < 64) {
    return false;
  }
  std::optional<File> file;
  for (std::size_t at = 0; at < bits.size();) {
    const auto tone = run_of(bits, at, 1);
    at += tone;
    if (tone < 32) {
      at += std::max<std::size_t>(run_of(bits, at, 0), 1);
      continue;
    }
    Bytes block;
    while (at + 11 <= bits.size() && bits[at] == 0 && bits[at + 9] == 1 && bits[at + 10] == 1) {
      unsigned value = 0;
      for (std::size_t i = 0; i < 8; ++i) {
        value |= static_cast<unsigned>(bits[at + 1 + i]) << i;
      }
      block.push_back(static_cast<std::uint8_t>(value));
      at += 11;
      if (run_of(bits, at, 1) >= 32) {
        break;
      }
    }
    if (block.size() < 2) {
      continue;
    }
    if (block[0] == 0x16 || block[0] == 0x26) {
      if (file) {
        add(out, std::move(*file));
      }
      file.emplace();
      file->name = tape_text(part(block, 1, 16));
      file->expected = big_word(block, 17);
      file->kind = block[0] == 0x16 ? "BASIC" : at_address("code", big_word(block, 19));
    } else if ((block[0] == 0x17 || block[0] == 0x27) && file) {
      file->append(part(block, 1, block.size()));
      add(out, std::move(*file));
      file.reset();
    }
  }
  if (file) {
    add(out, std::move(*file));
  }
  if (out.empty()) {
    File raw{"bits.txt", "as they are", {}, 0};
    raw.append(d);
    add(out, std::move(raw));
  }
  return true;
}

// Exelvision EXL 100: the tape's bits as they were sent, from the leader on.
bool exelvision(View d, TapeFiles& out) {
  if (d.size() < 256 || run_of(d, 0, 0x55) < 33) {
    return false;
  }
  File raw{"tape.bin", "the bits as they were sent", {}, 0};
  raw.append(d);
  add(out, std::move(raw));
  return true;
}

// APF Imagination Machine: one block with the screen, the memory from A400h and a sum. An .apt has a leader before it.
bool apf(View d, TapeFiles& out) {
  constexpr std::size_t kScreen = 0x200;
  constexpr std::size_t kBlock8K = 0x1E00;
  constexpr std::size_t kBlock16K = 0x3E00;
  const auto leader = run_of(d, 0, 0xFF);
  if (leader != 0 && byte(d, leader) == 0xFE) {
    d = part(d, leader + 1, d.size() - leader - 1 >= kBlock16K ? kBlock16K : kBlock8K);
  }
  if (d.size() != kBlock8K && d.size() != kBlock16K) {
    return false;
  }
  const auto body = part(d, 0, d.size() - 1);
  const bool good = (sum_of(body) & 0xFF) == d.back() && run_of(d, 0, d.front()) < d.size();
  File screen{"screen", "the text screen", {}, 0};
  screen.append(part(body, 0, kScreen));
  add(out, std::move(screen));
  File memory{"memory-A400", "BASIC and its program, &A400", {}, 0};
  memory.append(part(body, kScreen, body.size()));
  memory.bad_sum = !good;
  add(out, std::move(memory));
  return good;
}

// Bally BASIC: the characters of a 300 baud tape.
bool bally(View d, TapeFiles& out) {
  const auto text = devices::bally_listing(d);
  File listing{"listing.txt", "BASIC as text", {text.begin(), text.end()}, 0};
  add(out, std::move(listing));
  return devices::is_bally_prg(d);
}

// Samsung SPC-1000: the tape's bits, as text or packed, or one program with the ROM's heading.
bool spc1000(View d, devices::Spc1000TapeForm form, TapeFiles& out) {
  if (devices::spc1000_tape_form(d) != form) {
    return false;
  }
  for (auto& found : devices::spc1000_tape_files(devices::spc1000_tape_bits(d))) {
    File file;
    file.name = tape_text(View(reinterpret_cast<const std::uint8_t*>(found.name.data()), found.name.size()));
    file.kind = found.type == devices::Spc1000TapeFile::kBasic ? "BASIC" : at_address("code", found.load, found.start);
    file.expected = found.size;
    file.bad_sum = !found.sum_right;
    file.append(found.data);
    add(out, std::move(file));
  }
  return true;
}
bool spc1000_tap(View d, TapeFiles& out) { return spc1000(d, devices::Spc1000TapeForm::Text, out); }
bool spc1000_cas(View d, TapeFiles& out) { return spc1000(d, devices::Spc1000TapeForm::Packed, out); }
bool spc1000_spc(View d, TapeFiles& out) { return spc1000(d, devices::Spc1000TapeForm::Program, out); }

// CCE MC-1000: one program.
bool mc1000(View d, TapeFiles& out) {
  if (!devices::is_mc1000_cas(d)) {
    return false;
  }
  const auto found = devices::read_mc1000_cas(d);
  File file;
  const std::string name = found.name();
  file.name = tape_text(View(reinterpret_cast<const std::uint8_t*>(name.data()), name.size()));
  file.kind = found.is_basic() ? "BASIC" : "code (TLOAD)";
  file.append(found.data);
  add(out, std::move(file));
  return true;
}

// VTech Laser 350, 500 and 700: the tape's bytes.
bool laser500(View d, TapeFiles& out) {
  if (!devices::is_laser500_cas(d)) {
    return false;
  }
  for (auto& found : devices::laser500_tape_files(d)) {
    File file;
    file.name = tape_text(View(reinterpret_cast<const std::uint8_t*>(found.name.data()), found.name.size()));
    file.kind = found.type == devices::Laser500TapeFile::kBasic ? "BASIC" : at_address("memory", found.start, found.start);
    if (!found.sum_right) {
      file.kind += ", damaged";
    }
    file.append(found.data);
    add(out, std::move(file));
  }
  return true;
}

struct Reader {
  std::string_view format;
  const char* name;
  bool (*read)(View, TapeFiles&);
};
constexpr auto kReaders = std::to_array<Reader>({
    {"m5cas", "Sord M5 tape", sord_m5},
    {"vtechcas", "VTech tape", vtech},
    {"cgeniecas", "Colour Genie tape", colour_genie},
    {"vg5000k7", "VG 5000 tape", vg5000},
    {"tvccas", "TVC tape", videoton},
    {"p2000cas", "P2000T tape", p2000},
    {"caq", "Aquarius tape", aquarius},
    {"hectork7", "Hector tape", hector},
    {"hectorforth", "Hector Forth tape", hector_forth},
    {"microbeetap", "Microbee tape", microbee},
    {"acetap", "Jupiter Ace tape", jupiter_ace},
    {"lynxtap", "Lynx tape", lynx},
    {"nascomcas", "Nascom tape", nascom},
    {"nascomtap", "Nascom BASIC program", nascom_basic},
    {"x1tap", "Sharp X1 tape", x1_tap},
    {"x1cas", "Sharp X1 tape", x1_cas},
    {"sc3000bit", "SC-3000 tape", sc3000_bits},
    {"exl100k7", "EXL 100 tape", exelvision},
    {"apfcas", "APF tape", apf},
    {"ballyprg", "Bally BASIC program", bally},
    {"spc1000tap", "SPC-1000 tape", spc1000_tap},
    {"spc1000cas", "SPC-1000 tape", spc1000_cas},
    {"spc", "SPC-1000 program", spc1000_spc},
    {"mc1000cas", "MC-1000 tape", mc1000},
    {"laser500cas", "Laser 500 tape", laser500},
});

const Reader* reader_for(std::string_view format) {
  for (const auto& r : kReaders) {
    if (r.format == format) {
      return &r;
    }
  }
  return nullptr;
}

} // namespace

bool is_small_tape(std::string_view format, View d) {
  const auto* reader = reader_for(format);
  TapeFiles files("");
  return reader != nullptr && reader->read(d, files);
}

std::unique_ptr<TapeFiles> open_small_tape(std::string_view format, View d) {
  const auto* reader = reader_for(format);
  if (reader == nullptr) {
    return nullptr;
  }
  auto files = std::make_unique<TapeFiles>(reader->name);
  reader->read(d, *files);
  return files;
}

} // namespace vitrine::media
