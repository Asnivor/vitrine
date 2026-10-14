// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/zxspectrum/tools/snapshot_to_disk.h"

#include "devices/storage/floppy/filesystems/plus3dos/plus3dos.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <map>
#include <optional>
#include <stdexcept>

namespace vitrine::cores::zx {

namespace {

using devices::plus3dos::FileType;

constexpr int kStage1 = 24576;            // S1's address (above RAMTOP after CLEAR 24575)
constexpr int kBank = 0x4000;
constexpr int kSector = 512;
constexpr int kLoaderSize = 2 * kSector;  // L, its tables and its stack: two sectors on one track
// Below the game's SP: the last few instructions (LDIR, the game's &7FFD, POP BC, POP DE, POP HL,
// POP AF, EI or DI, RET), then the words they pop (BC, DE, HL, AF, PC).
constexpr int kTail = 15;
constexpr int kBelowSp = kTail + 10;
// The banks come first on the disk, headerless, 16K (32 sectors) each, bank 2 first, after the two
// directory blocks: so where each one is doesn't depend on anything after them.
constexpr int kFirstSector = 4;

// A Z80 assembler just big enough for the loaders: bytes, words and labelled jumps.
class Asm {
public:
  explicit Asm(int origin) : origin_(origin) {}
  Asm& b(std::initializer_list<int> bytes) {
    for (const int x : bytes) {
      out_.push_back(static_cast<std::uint8_t>(x));
    }
    return *this;
  }
  Asm& bytes(const std::vector<std::uint8_t>& data) {
    out_.insert(out_.end(), data.begin(), data.end());
    return *this;
  }
  Asm& w(int word) { return b({word & 0xFF, (word >> 8) & 0xFF}); }
  Asm& label(const std::string& name) {
    labels_[name] = here();
    return *this;
  }
  // JR / JR cc to a label (opcode, then a displacement fixed up later)
  Asm& jr(int opcode, const std::string& target) {
    b({opcode, 0});
    rel_.push_back({out_.size() - 1, target});
    return *this;
  }
  // an absolute address of a label (fixed up later)
  Asm& addr(const std::string& target) {
    abs_.push_back({out_.size(), target});
    return w(0);
  }
  [[nodiscard]] int here() const { return origin_ + static_cast<int>(out_.size()); }
  [[nodiscard]] std::vector<std::uint8_t> finish() const {
    auto bytes = out_;
    for (const auto& [at, target] : rel_) {
      const int d = labels_.at(target) - (origin_ + static_cast<int>(at) + 1);
      if (d < -128 || d > 127) {
        throw std::logic_error("jump out of range: " + target);
      }
      bytes[at] = static_cast<std::uint8_t>(d & 0xFF);
    }
    for (const auto& [at, target] : abs_) {
      const int a = labels_.at(target);
      bytes[at] = static_cast<std::uint8_t>(a & 0xFF);
      bytes[at + 1] = static_cast<std::uint8_t>(a >> 8);
    }
    return bytes;
  }

  // a few instructions with operands
  Asm& ld_a(int n) { return b({0x3E, n & 0xFF}); }
  Asm& ld_bc(int nn) { return b({0x01}).w(nn); }
  Asm& ld_de(int nn) { return b({0x11}).w(nn); }
  Asm& ld_hl(int nn) { return b({0x21}).w(nn); }
  Asm& ld_sp(int nn) { return b({0x31}).w(nn); }
  Asm& out_c_a() { return b({0xED, 0x79}); }
  Asm& ldir() { return b({0xED, 0xB0}); }
  Asm& call(int nn) { return b({0xCD}).w(nn); }
  Asm& call(const std::string& target) { return b({0xCD}).addr(target); }
  Asm& jp(int nn) { return b({0xC3}).w(nn); }
  Asm& jp_p(const std::string& target) { return b({0xF2}).addr(target); }  // JP P: the FDC not ready
  Asm& jp_z(const std::string& target) { return b({0xCA}).addr(target); }
  // fill `count` bytes from `at` with `value`
  Asm& fill(int at, int count, int value) {
    ld_hl(at).b({0x36, value & 0xFF}).ld_de(at + 1).ld_bc(count - 1).ldir();
    return *this;
  }

  // The uPD765's execution phase, reading into (HL) until it stops sending, then its seven result
  // bytes. Polled from uncontended memory: 78 T-states a byte, inside the 112 the drive allows.
  Asm& fdc_read(const std::string& tag) {
    b({0x0E, 0xFD});                                                     // LD C,&FD
    label(tag + "x").b({0x06, 0x2F});                                    // LD B,&2F (status)
    label(tag + "w").b({0xED, 0x78}).jp_p(tag + "w");                    // IN A,(C) : JP P (not ready)
    b({0xE6, 0x20}).jr(0x28, tag + "r");                                 // AND &20 : JR Z (execution over)
    b({0x06, 0x3F, 0xED, 0xA2}).jr(0x18, tag + "x");                     // LD B,&3F : INI : JR
    label(tag + "r").b({0x1E, 0x07});                                    // LD E,7
    label(tag + "y").b({0x06, 0x2F});
    label(tag + "v").b({0xED, 0x78}).jp_p(tag + "v");
    b({0x06, 0x3F, 0xED, 0x78, 0x1D}).jr(0x20, tag + "y");               // LD B,&3F : IN A,(C) : DEC E : JR NZ
    return *this;
  }

private:
  int origin_;
  std::vector<std::uint8_t> out_;
  std::map<std::string, int> labels_;
  std::vector<std::pair<std::size_t, std::string>> rel_;
  std::vector<std::pair<std::size_t, std::string>> abs_;
};

// A bank that is one value throughout (unused), and that value.
std::optional<std::uint8_t> blank(const std::vector<std::uint8_t>& bank) {
  if (bank.empty()) {
    return 0;
  }
  const auto v = bank.front();
  return std::ranges::all_of(bank, [v](std::uint8_t x) { return x == v; }) ? std::optional(v) : std::nullopt;
}

std::string bank_file(int b) { return "BANK" + std::to_string(b); }

// What goes where.
struct Layout {
  std::array<std::vector<std::uint8_t>, 8> banks;  // every bank, 16K, with the tail written in
  std::vector<int> present;                        // the banks the game has (5, 2, 0 on a 48K)
  std::uint8_t p7ffd = 0;
  std::uint8_t p1ffd = 0;
  int loader = -1;      // L: the two sectors of bank 2 the loader runs in (and reads last)
  int last = -1;        // T: where the last stage goes, a run of one value it leaves as it found it
  int last_bank = 2;    // T's bank: 2 at &8000, or 0, 1 or 3 paged in at &C000 (all uncontended)
  std::uint8_t last_fill = 0;
  int tail = -1;        // the last few instructions, below the game's SP
  std::vector<std::string> notes;
  bool ok = false;
};

// The bank the game sees at `address` (bank 5 at &4000, 2 at &8000, the paged bank at &C000).
int bank_at(const Layout& l, int address) {
  return address < 0x8000 ? 5 : address < 0xC000 ? 2 : (l.p7ffd & 7);
}

void poke(Layout& l, int address, std::uint8_t value) {
  address &= 0xFFFF;
  l.banks[static_cast<std::size_t>(bank_at(l, address))][static_cast<std::size_t>(address & 0x3FFF)] = value;
}

bool overlaps(int a, int a_size, int b, int b_size) { return a < b + b_size && b < a + a_size; }

Layout lay_out(const Snapshot& s, int last_size) {
  Layout l;
  for (std::size_t b = 0; b < 8; ++b) {
    l.banks[b] = s.banks[b] && s.banks[b]->size() == kBank ? *s.banks[b] : std::vector<std::uint8_t>(kBank, 0);
  }
  l.present = s.is_128() ? std::vector<int>{0, 1, 2, 3, 4, 5, 6, 7} : std::vector<int>{0, 2, 5};
  if (s.is_128()) {
    l.p7ffd = s.port_7ffd;
    // a 128's ROM 1 is 48 BASIC; on the +3 that is ROM 3, chosen by &1FFD's bit 2 as well
    l.p1ffd = static_cast<std::uint8_t>(s.port_1ffd ? (*s.port_1ffd & 0x1E) : ((s.port_7ffd & 0x10) != 0 ? 0x04 : 0x00));
  } else {
    l.p7ffd = 0x30;  // RAM 0 at &C000, ROM 3 (48 BASIC), paging locked: the +3's 48K mode
    l.p1ffd = 0x04;
  }
  if (s.port_1ffd && (*s.port_1ffd & 0x01) != 0) {
    l.notes.push_back("The game was using the +3's all-RAM paging when it was captured: capture it at another "
                      "moment.");
    return l;
  }
  if (s.sp < 0x4000 + kBelowSp) {
    l.notes.push_back("The game's stack is in ROM: not a snapshot that can be resumed.");
    return l;
  }
  // the tail, and what it pops, below the game's SP: memory there is free by the Z80's own rules
  l.tail = s.sp - kBelowSp;
  const std::array<int, kBelowSp> tail{
      0xED, 0xB0,                                     // LDIR (wipes T)
      0x01, 0xFD, 0x7F, 0x3E, l.p7ffd, 0xED, 0x79,    // LD BC,&7FFD : LD A,7ffd : OUT (C),A
      0xC1, 0xD1, 0xE1, 0xF1, s.iff1 ? 0xFB : 0xF3, 0xC9,  // POP BC/DE/HL/AF, EI|DI, RET
      s.bc & 0xFF, s.bc >> 8, s.de & 0xFF, s.de >> 8, s.hl & 0xFF, s.hl >> 8,
      s.af & 0xFF, s.af >> 8, s.pc & 0xFF, s.pc >> 8};
  for (int i = 0; i < kBelowSp; ++i) {
    poke(l, l.tail + i, static_cast<std::uint8_t>(tail[static_cast<std::size_t>(i)]));
  }
  // T: a run of one value in uncontended memory, so it can keep up with the drive, clear of the
  // tail: bank 2 at &8000 first, then 0, 1 or 3 paged in at &C000. If the tail is at &C000 itself,
  // T must leave the game's own bank there (the tail runs before the paging changes).
  const int game_c000 = l.p7ffd & 7;
  const bool tail_at_c000 = l.tail + kBelowSp > 0xC000;
  std::vector<int> candidates{2};
  for (const int b : {game_c000, 0, 1, 3}) {
    if (b <= 3 && b != 2 && std::ranges::find(candidates, b) == candidates.end() && (!tail_at_c000 || b == game_c000)) {
      candidates.push_back(b);
    }
  }
  for (const int bank : candidates) {
    const int base = bank == 2 ? 0x8000 : 0xC000;
    const bool tail_here = bank == 2 ? overlaps(0x8000, kBank, l.tail, kBelowSp) : tail_at_c000;
    const auto& data = l.banks[static_cast<std::size_t>(bank)];
    int best = -1;
    int best_length = 0;
    for (int i = 0; i < kBank;) {
      int j = i;
      while (j < kBank && data[static_cast<std::size_t>(j)] == data[static_cast<std::size_t>(i)]) {
        ++j;
      }
      // trim the run where it meets the tail
      int start = i;
      int end = j;
      if (tail_here && overlaps(base + start, end - start, l.tail, kBelowSp)) {
        const int t0 = l.tail - base;
        if (t0 - start >= end - (t0 + kBelowSp)) {
          end = t0;
        } else {
          start = t0 + kBelowSp;
        }
      }
      if (end - start > best_length) {
        best_length = end - start;
        best = start;
      }
      i = j;
    }
    if (best_length >= last_size) {
      l.last = base + best;
      l.last_bank = bank;
      l.last_fill = data[static_cast<std::size_t>(best)];
      break;
    }
  }
  if (l.last < 0) {
    l.notes.push_back("No room in the game's memory for the loader's last stage (" + std::to_string(last_size) +
                      " bytes of one value in banks 0 to 3).");
    return l;
  }
  // L: two sectors of bank 2 on one track (bank 2's file is first on the disk), clear of T and the
  // tail
  for (int at = 0x8000; at + kLoaderSize <= 0xC000; at += kSector) {
    const int n = kFirstSector + (at - 0x8000) / kSector;
    if (n % 9 != 8 && !(l.last_bank == 2 && overlaps(at, kLoaderSize, l.last, last_size)) &&
        !overlaps(at, kLoaderSize, l.tail, kBelowSp)) {
      l.loader = at;
      break;
    }
  }
  if (l.loader < 0) {
    l.notes.push_back("No room for the loader in the game's bank 2.");
    return l;
  }
  l.ok = true;
  return l;
}

// The banks on the disk, in disk order: 2 and 5 always, then the others the game uses (the rest
// are one value throughout, and S1 fills them).
std::vector<int> disk_banks(const Layout& l) {
  std::vector<int> out{2, 5};
  for (const int b : l.present) {
    if (b != 2 && b != 5 && !blank(l.banks[static_cast<std::size_t>(b)])) {
      out.push_back(b);
    }
  }
  return out;
}

int first_sector(const std::vector<int>& files, int bank) {
  const auto at = std::ranges::find(files, bank);
  return kFirstSector + 32 * static_cast<int>(at - files.begin());
}

// T: reads L's two sectors back, sets the game's paging, and leaves through the tail, which wipes T.
std::vector<std::uint8_t> assemble_last(const Snapshot& s, const Layout& l, int origin, int size, int cylinder,
                                        int id) {
  Asm a(origin);
  a.b({0x21}).addr("cmd").b({0x1E, 0x09});                      // LD HL,cmd : LD E,9
  a.label("send").ld_bc(0x2FFD);
  a.label("ready").b({0xED, 0x78}).jp_p("ready");
  a.b({0x06, 0x3F, 0x7E, 0xED, 0x79, 0x23, 0x1D}).jr(0x20, "send");  // LD B,&3F : LD A,(HL) : OUT : INC HL : DEC E
  a.ld_hl(l.loader).fdc_read("t");
  a.ld_bc(0x1FFD).ld_a(l.p1ffd).out_c_a();  // (&7FFD last, in the tail: T may be at &C000)
  a.ld_sp(s.sp - 10);
  a.ld_hl(origin).ld_de(origin + 1).ld_bc(size - 1).ld_a(l.last_fill).b({0x77}).jp(l.tail);
  a.label("cmd").b({0x46, 0x00, cylinder, 0x00, id, 0x02, id + 1, 0x2A, 0xFF});  // READ DATA, L's two sectors
  return a.finish();
}

} // namespace

Snapshot read_any_snapshot(const std::vector<std::uint8_t>& data, const std::string& name) {
  if (is_szx(data)) {
    return read_szx(data);
  }
  std::string ext = name.substr(name.find_last_of('.') == std::string::npos ? name.size() : name.find_last_of('.'));
  std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return ext == ".sna" ? read_sna(data) : read_z80(data);
}

namespace {

// T's size doesn't depend on where it goes.
int last_size(const Snapshot& s) {
  Layout dummy;
  dummy.loader = 0x8000;
  dummy.tail = 0x8000;
  return static_cast<int>(assemble_last(s, dummy, 0x8000, 100, 0, 1).size());
}

} // namespace

SnapshotDiskPlan plan_snapshot_disk(const Snapshot& snapshot) {
  const auto l = lay_out(snapshot, last_size(snapshot));
  SnapshotDiskPlan plan;
  plan.possible = l.ok;
  plan.notes = l.notes;
  plan.is_128 = snapshot.is_128();
  plan.stub_address = l.last;
  if (l.ok) {
    plan.files = {"DISK", "SCREEN", "S1"};
    for (const int b : disk_banks(l)) {
      plan.files.push_back(bank_file(b));
    }
    plan.listing = "10 LOAD \"SCREEN\" SCREEN$ : CLEAR 24575 : LOAD \"S1\" CODE 24576 : RANDOMIZE USR 24576";
    plan.notes.insert(plan.notes.begin(), snapshot.is_128() ? "A 128K game: restored with its paging, on a +3."
                                                            : "A 48K game: restored in the +3's 48K mode.");
  }
  return plan;
}

std::vector<std::uint8_t> make_snapshot_disk(const Snapshot& s) {
  const int t_size = last_size(s);
  auto l = lay_out(s, t_size);
  if (!l.ok) {
    throw std::runtime_error(l.notes.empty() ? "this snapshot can't be put on a disk" : l.notes.back());
  }
  const auto files_on_disk = disk_banks(l);

  // ---- T, at its run in bank 2: reads L's two sectors (of bank 2's file) back ----
  const int l_sector = first_sector(files_on_disk, 2) + (l.loader - 0x8000) / kSector;
  const int l_cylinder = 1 + l_sector / 9;
  const int l_id = l_sector % 9 + 1;
  const auto last = assemble_last(s, l, l.last, t_size, l_cylinder, l_id);

  // ---- L, in bank 2: every bank through the FDC, the registers, then T ----
  Asm al(l.loader);
  al.ld_sp(l.loader + kLoaderSize);
  al.ld_bc(0x1FFD).ld_a(0x08).out_c_a();             // motor on, ordinary paging
  al.b({0xDD, 0x21}).addr("segments");               // LD IX,segments
  al.label("segment").b({0xDD, 0x7E, 0x00, 0xFE, 0xFF}).jp_z("loaded");    // LD A,(IX+0) : CP &FF : JP Z
  al.ld_bc(0x7FFD).b({0xDD, 0x7E, 0x04}).out_c_a();  // the bank at &C000: LD A,(IX+4) : OUT
  al.b({0xDD, 0x7E, 0x00}).call("seek");
  al.ld_a(0x46).call("out").b({0xAF}).call("out");                          // READ DATA, drive 0
  al.b({0xDD, 0x7E, 0x00}).call("out").b({0xAF}).call("out");               // C, H
  al.b({0xDD, 0x7E, 0x01}).call("out").ld_a(2).call("out");                 // R, N
  al.b({0xDD, 0x7E, 0x02}).call("out").ld_a(0x2A).call("out").ld_a(0xFF).call("out");  // EOT, GPL, DTL
  al.b({0xDD, 0x66, 0x03, 0x2E, 0x00});                                     // LD H,(IX+3) : LD L,0
  al.fdc_read("l");
  al.ld_de(5).b({0xDD, 0x19}).jr(0x18, "segment");                          // ADD IX,DE : JR
  al.label("loaded");
  if (s.ay_registers) {
    al.b({0x21}).addr("ay");                                                // LD HL,ay
    al.b({0xAF});                                                           // XOR A
    al.label("ayl").ld_bc(0xFFFD).out_c_a().b({0x57, 0x7E, 0x06, 0xBF}).out_c_a();  // LD D,A : LD A,(HL) : LD B,&BF
    al.b({0x23, 0x7A, 0x3C, 0xFE, 0x10}).jr(0x20, "ayl");                   // INC HL : LD A,D : INC A : CP 16 : JR NZ
    al.ld_bc(0xFFFD).ld_a(s.ay_selected & 0x0F).out_c_a();
  }
  al.ld_a(s.border & 7).b({0xD3, 0xFE});                                    // OUT (&FE),A
  al.b({0x31}).addr("af_alt").b({0xF1, 0x08}).ld_sp(l.loader + kLoaderSize);  // LD SP,af_alt : POP AF : EX AF,AF'
  al.ld_bc(s.bc_).ld_de(s.de_).ld_hl(s.hl_).b({0xD9});                      // EXX
  al.b({0xDD, 0x21}).w(s.ix).b({0xFD, 0x21}).w(s.iy);
  al.ld_a(s.i).b({0xED, 0x47});                                             // LD I,A
  al.b({0xED, s.im == 2 ? 0x5E : s.im == 0 ? 0x46 : 0x56});                 // IM n
  // at &C000: T's bank, or the game's own when T is in bank 2 (the tail may be there)
  al.ld_bc(0x7FFD).ld_a(l.last_bank == 2 ? (l.p7ffd & 7) : l.last_bank).out_c_a();
  al.b({0x21}).addr("last").ld_de(l.last).ld_bc(t_size).ldir();             // T into place
  al.ld_a(l_cylinder).call("seek");
  al.ld_a(s.r).b({0xED, 0x4F});                                             // LD R,A
  al.jp(l.last);
  // seek to cylinder A, and wait until the FDC says it is there
  al.label("seek").b({0xF5}).ld_a(0x0F).call("out").b({0xAF}).call("out").b({0xF1}).call("out");
  al.label("sense").ld_a(0x08).call("out").call("in").b({0xFE, 0x80}).jr(0x28, "sense");  // CP &80: nothing yet
  al.b({0x5F}).call("in").b({0xCB, 0x6B}).jr(0x28, "sense").b({0xC9});      // LD E,A : BIT 5,E : JR Z : RET
  al.label("out").b({0xF5});
  al.label("outw").ld_bc(0x2FFD).b({0xED, 0x78}).jp_p("outw");
  al.b({0xF1, 0x06, 0x3F}).out_c_a().b({0xC9});
  al.label("in").ld_bc(0x2FFD).b({0xED, 0x78}).jp_p("in");
  al.b({0x06, 0x3F, 0xED, 0x78, 0xC9});
  al.label("af_alt").w(s.af_);
  if (s.ay_registers) {
    al.label("ay");
    for (const auto r : *s.ay_registers) {
      al.b({r});
    }
  }
  // the sectors to read, a run of them on one track at a time: cylinder, first id, last id, where,
  // the bank at &C000; all but L's own two sectors, which T reads last
  al.label("segments");
  const int l_index = (l.loader - 0x8000) / kSector;
  const auto is_loader = [&](int b, int j) { return b == 2 && (j == l_index || j == l_index + 1); };
  for (const int b : files_on_disk) {
    const int first = first_sector(files_on_disk, b);
    const int base = b == 5 ? 0x40 : b == 2 ? 0x80 : 0xC0;
    for (int j = 0; j < 32;) {
      if (is_loader(b, j)) {
        ++j;
        continue;
      }
      const int n = first + j;
      const int track = 1 + n / 9;
      int k = j;
      while (k + 1 < 32 && 1 + (first + k + 1) / 9 == track && !is_loader(b, k + 1)) {
        ++k;
      }
      al.b({track, n % 9 + 1, (first + k) % 9 + 1, base + 2 * j, b == 2 || b == 5 ? 0 : b});
      j = k + 1;
    }
  }
  al.b({0xFF});
  al.label("last").bytes(last);
  const auto loader = al.finish();
  if (static_cast<int>(loader.size()) > kLoaderSize - 32) {
    throw std::logic_error("the loader is too big for its sector");
  }

  // ---- S1, at 24576, from +3 BASIC: the banks that are one value filled, then L into place ----
  Asm a1(kStage1);
  a1.b({0xF3});                                                                    // DI
  for (const int b : l.present) {
    const auto v = blank(l.banks[static_cast<std::size_t>(b)]);
    if (v && std::ranges::find(files_on_disk, b) == files_on_disk.end()) {
      a1.ld_bc(0x7FFD).ld_a(0x10 | b).out_c_a().fill(0xC000, kBank, *v);
    }
  }
  a1.b({0x21}).addr("loader").ld_de(l.loader).ld_bc(static_cast<int>(loader.size())).ldir();
  a1.jp(l.loader);
  a1.label("loader").bytes(loader);
  const auto s1 = a1.finish();

  // ---- DISK: show the captured screen, then CLEAR 24575 : LOAD "S1" CODE 24576 : RANDOMIZE USR 24576
  const auto number = [](int v, std::vector<std::uint8_t>& out) {
    for (const char c : std::to_string(v)) {
      out.push_back(static_cast<std::uint8_t>(c));
    }
    out.insert(out.end(), {0x0E, 0x00, 0x00, static_cast<std::uint8_t>(v & 0xFF), static_cast<std::uint8_t>(v >> 8), 0x00});
  };
  std::vector<std::uint8_t> line{0xEF, '"', 'S', 'C', 'R', 'E', 'E', 'N', '"', 0xAA, ':', 0xFD};  // LOAD "SCREEN" SCREEN$ : CLEAR
  number(kStage1 - 1, line);
  line.insert(line.end(), {':', 0xEF, '"', 'S', '1', '"', 0xAF});  // : LOAD "S1" CODE
  number(kStage1, line);
  line.insert(line.end(), {':', 0xF9, 0xC0});  // : RANDOMIZE USR
  number(kStage1, line);
  line.push_back(0x0D);
  std::vector<std::uint8_t> basic{0x00, 0x0A, static_cast<std::uint8_t>(line.size() & 0xFF), static_cast<std::uint8_t>(line.size() >> 8)};
  basic.insert(basic.end(), line.begin(), line.end());

  // the banks first (headerless, so each starts on a sector), then the rest
  std::vector<devices::plus3dos::File> files;
  for (const int b : files_on_disk) {
    files.push_back({bank_file(b), FileType::Code, l.banks[static_cast<std::size_t>(b)], 0, 0, false});
  }
  files.push_back({"DISK", FileType::Basic, basic, 10, static_cast<std::uint16_t>(basic.size())});
  files.push_back({"SCREEN", FileType::Code, std::vector<std::uint8_t>(l.banks[5].begin(), l.banks[5].begin() + 6912), 16384, 32768});
  files.push_back({"S1", FileType::Code, s1, static_cast<std::uint16_t>(kStage1), 32768});
  std::vector<devices::plus3dos::Placement> placements;
  auto image = devices::plus3dos::make_disk(files, placements);
  for (std::size_t i = 0; i < files_on_disk.size(); ++i) {
    if (placements[i].first_sector != first_sector(files_on_disk, files_on_disk[i])) {
      throw std::logic_error("the bank files are not where the loader expects them");
    }
  }
  return image;
}

} // namespace vitrine::cores::zx
