// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/music/ay/ay_file.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <utility>

namespace vitrine::devices::ay {

namespace {

constexpr std::size_t kHeaderSize = 20;

class Reader {
public:
  explicit Reader(std::span<const std::uint8_t> bytes) : b_(bytes) {}

  [[nodiscard]] bool has(std::size_t pos, std::size_t n) const { return pos <= b_.size() && n <= b_.size() - pos; }
  [[nodiscard]] std::uint8_t byte(std::size_t pos) const { return b_[pos]; }
  [[nodiscard]] std::uint16_t word(std::size_t pos) const {
    return static_cast<std::uint16_t>((b_[pos] << 8) | b_[pos + 1]);
  }
  // The target of the pointer at `pos`, or nullopt if the pointer or its target is outside the file.
  [[nodiscard]] std::optional<std::size_t> pointer(std::size_t pos) const {
    if (!has(pos, 2)) {
      return std::nullopt;
    }
    const auto offset = static_cast<std::int16_t>(word(pos));
    const auto target = static_cast<std::int64_t>(pos) + offset;
    if (target < 0 || target >= static_cast<std::int64_t>(b_.size())) {
      return std::nullopt;
    }
    return static_cast<std::size_t>(target);
  }
  // An ASCIIZ string (Latin-1 in practice), or nullopt if it has no terminator in the file.
  [[nodiscard]] std::optional<std::string> string(std::size_t pos) const {
    std::string s;
    for (std::size_t i = pos; i < b_.size(); ++i) {
      if (b_[i] == 0) {
        return s;
      }
      s.push_back(static_cast<char>(b_[i]));
    }
    return std::nullopt;
  }
  [[nodiscard]] std::size_t size() const { return b_.size(); }
  [[nodiscard]] std::span<const std::uint8_t> bytes(std::size_t pos, std::size_t n) const { return b_.subspan(pos, n); }

private:
  std::span<const std::uint8_t> b_;
};

bool fail(std::string* error, const char* why) {
  if (error != nullptr) {
    *error = why;
  }
  return false;
}

class Writer {
public:
  std::size_t here() const { return out.size(); }
  void byte(std::uint8_t v) { out.push_back(v); }
  void word(std::uint16_t v) {
    out.push_back(static_cast<std::uint8_t>(v >> 8));
    out.push_back(static_cast<std::uint8_t>(v & 0xFF));
  }
  void align() {
    if ((out.size() & 1) != 0) {
      out.push_back(0);
    }
  }
  // A pointer to be filled in once its target is placed.
  std::size_t placeholder() {
    const auto at = here();
    word(0);
    return at;
  }
  bool patch(std::size_t at, std::size_t target) {
    const auto offset = static_cast<std::int64_t>(target) - static_cast<std::int64_t>(at);
    if (offset < -32768 || offset > 32767) {
      return false;
    }
    const auto v = static_cast<std::uint16_t>(static_cast<std::int16_t>(offset));
    out[at] = static_cast<std::uint8_t>(v >> 8);
    out[at + 1] = static_cast<std::uint8_t>(v & 0xFF);
    return true;
  }
  std::size_t string(const std::string& s) {
    const auto at = here();
    out.insert(out.end(), s.begin(), s.end());
    out.push_back(0);
    return at;
  }

  std::vector<std::uint8_t> out;
};

// Songs that share most of their memory (a game's tunes, each ripped with the memory as it stood) share it in the
// file: every block is cut at 256-byte pages, and each run of pages that the same songs hold alike becomes a block
// of its own, placed once. Blocks keep their order (a later block overwrites an earlier one), and a song that
// started at its first block's address still does.
File share_pages(const File& in) {
  if (in.songs.size() < 2) {
    return in;
  }
  using Key = std::pair<std::uint16_t, std::vector<std::uint8_t>>;
  struct Piece {
    std::uint16_t address;
    std::vector<std::uint8_t> data;
    std::size_t block;  // the block it was cut from
  };
  const std::size_t songs = in.songs.size();
  std::vector<std::vector<Piece>> pieces(songs);
  std::map<Key, std::vector<bool>> owners;
  for (std::size_t si = 0; si < songs; ++si) {
    const auto& blocks = in.songs[si].blocks;
    for (std::size_t bi = 0; bi < blocks.size(); ++bi) {
      const auto& b = blocks[bi];
      for (std::size_t at = 0; at < b.data.size() && b.address + at <= 0xFFFF;) {
        const std::size_t address = b.address + at;
        const std::size_t length = std::min(b.data.size() - at, 0x100 - (address & 0xFF));
        Piece p{static_cast<std::uint16_t>(address),
                {b.data.begin() + static_cast<std::ptrdiff_t>(at),
                 b.data.begin() + static_cast<std::ptrdiff_t>(at + length)},
                bi};
        auto& o = owners[Key{p.address, p.data}];
        o.resize(songs);
        o[si] = true;
        pieces[si].push_back(std::move(p));
        at += length;
      }
    }
  }
  File out = in;
  for (std::size_t si = 0; si < songs; ++si) {
    auto& song = out.songs[si];
    if (song.init == 0 && !song.blocks.empty()) {
      song.init = song.blocks.front().address;
    }
    song.blocks.clear();
    const std::vector<bool>* last_owners = nullptr;
    std::size_t last_block = 0;
    for (auto& p : pieces[si]) {
      const auto* o = &owners.at(Key{p.address, p.data});
      auto* last = song.blocks.empty() ? nullptr : &song.blocks.back();
      if (last != nullptr && last_block == p.block && *last_owners == *o &&
          last->address + last->data.size() == p.address) {
        last->data.insert(last->data.end(), p.data.begin(), p.data.end());
      } else {
        song.blocks.push_back({p.address, std::move(p.data)});
      }
      last_owners = o;
      last_block = p.block;
    }
  }
  return out;
}

} // namespace

std::optional<File> parse(std::span<const std::uint8_t> bytes, std::string* error) {
  const Reader r(bytes);
  if (!r.has(0, kHeaderSize) || std::memcmp(bytes.data(), "ZXAYEMUL", 8) != 0) {
    fail(error, "not a ZXAYEMUL .ay file");
    return std::nullopt;
  }
  File f;
  f.file_version = r.byte(8);
  f.player_version = r.byte(9);
  const auto author = r.pointer(12);
  const auto misc = r.pointer(14);
  const auto author_s = author ? r.string(*author) : std::nullopt;
  const auto misc_s = misc ? r.string(*misc) : std::nullopt;
  if (!author_s || !misc_s) {
    fail(error, "the author or misc text is outside the file");
    return std::nullopt;
  }
  f.author = *author_s;
  f.misc = *misc_s;
  const int count = r.byte(16) + 1;
  f.first_song = r.byte(17);
  const auto table = r.pointer(18);
  if (!table || !r.has(*table, static_cast<std::size_t>(count) * 4)) {
    fail(error, "the song table is outside the file");
    return std::nullopt;
  }
  for (int i = 0; i < count; ++i) {
    const auto entry = *table + static_cast<std::size_t>(i) * 4;
    const auto name = r.pointer(entry);
    const auto data = r.pointer(entry + 2);
    const auto name_s = name ? r.string(*name) : std::nullopt;
    if (!name_s || !data || !r.has(*data, 14)) {
      fail(error, "a song's name or data is outside the file");
      return std::nullopt;
    }
    Song s;
    s.name = *name_s;
    s.length_frames = r.word(*data + 4);
    s.fade_frames = r.word(*data + 6);
    s.hi_reg = r.byte(*data + 8);
    s.lo_reg = r.byte(*data + 9);
    const auto points = r.pointer(*data + 10);
    const auto blocks = r.pointer(*data + 12);
    if (!points || !blocks) {
      fail(error, "a song's points or blocks are outside the file");
      return std::nullopt;
    }
    // Some files end the points early (no INTERRUPT): read what is there.
    if (r.has(*points, 2)) {
      s.stack = r.word(*points);
    }
    if (r.has(*points + 2, 2)) {
      s.init = r.word(*points + 2);
    }
    if (r.has(*points + 4, 2)) {
      s.interrupt = r.word(*points + 4);
    }
    for (std::size_t at = *blocks; r.has(at, 2) && r.word(at) != 0; at += 6) {
      if (!r.has(at, 6)) {
        break;
      }
      const std::uint16_t address = r.word(at);
      std::size_t length = r.word(at + 2);
      const auto source = r.pointer(at + 4);
      if (!source) {
        continue;  // skipped, as aylet does
      }
      length = std::min({length, r.size() - *source, static_cast<std::size_t>(0x10000 - address)});
      const auto span = r.bytes(*source, length);
      s.blocks.push_back({address, {span.begin(), span.end()}});
    }
    f.songs.push_back(std::move(s));
  }
  return f;
}

std::optional<std::vector<std::uint8_t>> write(const File& in, std::string* error) {
  if (in.songs.empty() || in.songs.size() > 256) {
    fail(error, "an .ay file holds 1 to 256 songs");
    return std::nullopt;
  }
  const File file = share_pages(in);
  Writer w;
  for (const char c : std::string_view("ZXAYEMUL")) {
    w.byte(static_cast<std::uint8_t>(c));
  }
  w.byte(file.file_version);
  w.byte(file.player_version);
  w.word(0);  // no special player
  const auto p_author = w.placeholder();
  const auto p_misc = w.placeholder();
  w.byte(static_cast<std::uint8_t>(file.songs.size() - 1));
  w.byte(file.first_song);
  const auto p_table = w.placeholder();

  bool ok = true;
  // Every pointer is a signed 16-bit offset, so block data is placed on both sides of the tables
  // that point at it: the larger blocks between the header and the tables (reached backwards, up
  // to 32K), the rest after the strings (reached forwards), smallest first. That lays out up to
  // about 64K, which a ripped 48K or 128K tune needs. Each block's bytes are placed once however
  // many songs use it.
  using Key = std::pair<std::uint16_t, std::vector<std::uint8_t>>;
  std::vector<const Block*> unique;
  {
    std::map<Key, bool> seen;
    for (const auto& s : file.songs) {
      for (const auto& b : s.blocks) {
        if (!b.data.empty() && b.data.size() <= 0xFFFF && seen.emplace(Key{b.address, b.data}, true).second) {
          unique.push_back(&b);
        }
      }
    }
  }
  std::vector<const Block*> before, after;
  {
    auto by_size = unique;
    std::stable_sort(by_size.begin(), by_size.end(),
                     [](const Block* a, const Block* b) { return a->data.size() > b->data.size(); });
    std::size_t before_total = 0;
    for (const auto* b : by_size) {
      if (before_total + b->data.size() + 1 <= 32000) {
        before.push_back(b);
        before_total += b->data.size() + (b->data.size() & 1);
      } else {
        after.push_back(b);
      }
    }
    std::reverse(after.begin(), after.end());  // smallest first: the largest starts last
  }
  std::map<Key, std::size_t> placed;
  auto place = [&](const Block* b) {
    placed.emplace(Key{b->address, b->data}, w.here());
    w.out.insert(w.out.end(), b->data.begin(), b->data.end());
    w.align();
  };
  for (const auto* b : before) {
    place(b);
  }

  // The song table, then each song's data, points and block table, then the strings.
  ok &= w.patch(p_table, w.here());
  std::vector<std::pair<std::size_t, std::size_t>> table;  // name and data pointers
  for (std::size_t i = 0; i < file.songs.size(); ++i) {
    const auto name = w.placeholder();  // in this order: arguments' order is unspecified
    table.emplace_back(name, w.placeholder());
  }
  struct Pending {
    std::size_t pointer;
    const Block* block;
  };
  std::vector<Pending> block_pointers;
  for (std::size_t i = 0; i < file.songs.size(); ++i) {
    const auto& s = file.songs[i];
    ok &= w.patch(table[i].second, w.here());
    w.byte(0), w.byte(1), w.byte(2), w.byte(3);  // the Amiga's channel map: A, B, C, noise
    w.word(s.length_frames);
    w.word(s.fade_frames);
    w.byte(s.hi_reg);
    w.byte(s.lo_reg);
    const auto p_points = w.placeholder();
    const auto p_blocks = w.placeholder();
    ok &= w.patch(p_points, w.here());
    w.word(s.stack);
    w.word(s.init);
    w.word(s.interrupt);
    ok &= w.patch(p_blocks, w.here());
    for (const auto& b : s.blocks) {
      if (b.data.empty() || b.data.size() > 0xFFFF) {
        continue;
      }
      w.word(b.address);
      w.word(static_cast<std::uint16_t>(b.data.size()));
      block_pointers.push_back({w.placeholder(), &b});
    }
    w.word(0);
  }
  ok &= w.patch(p_author, w.string(file.author));
  ok &= w.patch(p_misc, w.string(file.misc));
  for (std::size_t i = 0; i < file.songs.size(); ++i) {
    ok &= w.patch(table[i].first, w.string(file.songs[i].name));
  }
  w.align();
  for (const auto* b : after) {
    place(b);
  }
  for (const auto& p : block_pointers) {
    ok &= w.patch(p.pointer, placed.at(Key{p.block->address, p.block->data}));
  }
  if (!ok) {
    fail(error, "the blocks are too big to lay out: an .ay file's pointers reach 32K either way");
    return std::nullopt;
  }
  return std::move(w.out);
}

void prepare_memory(const Song& song, std::span<std::uint8_t> memory) {
  std::fill(memory.begin(), memory.begin() + 0x100, std::uint8_t{0xC9});  // RET
  std::fill(memory.begin() + 0x100, memory.begin() + 0x4000, std::uint8_t{0xFF});
  std::fill(memory.begin() + 0x4000, memory.end(), std::uint8_t{0});
  memory[0x38] = 0xFB;  // EI: an IM 1 interrupt returns at once
  const std::uint16_t init = song.init != 0 ? song.init : (song.blocks.empty() ? 0 : song.blocks.front().address);
  std::vector<std::uint8_t> stub;
  if (song.interrupt == 0) {
    // DI; CALL init; loop: IM 2; EI; HALT; JR loop  (INIT installed its own handler)
    stub = {0xF3, 0xCD, 0, 0, 0xED, 0x5E, 0xFB, 0x76, 0x18, 0xFA};
  } else {
    // DI; CALL init; loop: IM 1; EI; HALT; CALL interrupt; JR loop
    stub = {0xF3, 0xCD, 0, 0, 0xED, 0x56, 0xFB, 0x76, 0xCD, 0, 0, 0x18, 0xF7};
    stub[9] = static_cast<std::uint8_t>(song.interrupt & 0xFF);
    stub[10] = static_cast<std::uint8_t>(song.interrupt >> 8);
  }
  stub[2] = static_cast<std::uint8_t>(init & 0xFF);
  stub[3] = static_cast<std::uint8_t>(init >> 8);
  std::copy(stub.begin(), stub.end(), memory.begin());
  for (const auto& b : song.blocks) {
    const auto n = std::min(b.data.size(), static_cast<std::size_t>(0x10000 - b.address));
    std::copy_n(b.data.begin(), n, memory.begin() + b.address);
  }
}

} // namespace vitrine::devices::ay
