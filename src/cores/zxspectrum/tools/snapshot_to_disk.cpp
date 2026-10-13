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

constexpr int kStage1 = 24576;         // S1's address (above RAMTOP after CLEAR 24575)
constexpr std::uint16_t kBankM = 23388;   // +3 BASIC's copy of port &7FFD
constexpr std::uint16_t kBank678 = 23399; // and of port &1FFD
constexpr std::uint16_t kDosOpen = 0x0106;
constexpr std::uint16_t kDosClose = 0x0109;
constexpr std::uint16_t kDosRead = 0x0112;
constexpr std::uint16_t kDosSet1346 = 0x013F;
constexpr int kStubSize = 23;

// A Z80 assembler just big enough for the two stages: bytes, words and labelled relative jumps.
class Asm {
public:
  explicit Asm(int origin) : origin_(origin) {}
  Asm& b(std::initializer_list<int> bytes) {
    for (const int x : bytes) {
      out_.push_back(static_cast<std::uint8_t>(x));
    }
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
  Asm& jp(int nn) { return b({0xC3}).w(nn); }
  // fill `count` bytes from `at` with `value`
  Asm& fill(int at, int count, int value) {
    ld_hl(at).b({0x36, value & 0xFF}).ld_de(at + 1).ld_bc(count - 1).ldir();
    return *this;
  }
  Asm& copy(int from, int to, int count) { return ld_hl(from).ld_de(to).ld_bc(count).ldir(); }
  // &1FFD: special (all-RAM) paging, configuration n
  Asm& all_ram(int config) { return ld_bc(0x1FFD).ld_a(1 | (config << 1)).out_c_a(); }

private:
  int origin_;
  std::vector<std::uint8_t> out_;
  std::map<std::string, int> labels_;
  std::vector<std::pair<std::size_t, std::string>> rel_;
  std::vector<std::pair<std::size_t, std::string>> abs_;
};

// A bank that is one value throughout (unused), and that value.
std::optional<std::uint8_t> blank(const std::optional<std::vector<std::uint8_t>>& bank) {
  if (!bank || bank->empty()) {
    return 0;
  }
  const auto v = bank->front();
  return std::ranges::all_of(*bank, [v](std::uint8_t x) { return x == v; }) ? std::optional(v) : std::nullopt;
}

struct Layout {
  std::array<std::vector<std::uint8_t>, 8> banks;  // every bank, 16K
  std::uint8_t p7ffd = 0;
  std::uint8_t p1ffd = 0;
  int stub = -1;
  std::vector<std::string> notes;
  bool ok = false;
};

// Writes `value` at `address` as the game will see memory (bank 5 at &4000, 2 at &8000, the paged
// bank at &C000).
void poke(Layout& l, int address, std::uint8_t value) {
  address &= 0xFFFF;
  const int bank = address < 0x8000 ? 5 : address < 0xC000 ? 2 : (l.p7ffd & 7);
  l.banks[static_cast<std::size_t>(bank)][static_cast<std::size_t>(address & 0x3FFF)] = value;
}

Layout lay_out(const Snapshot& s) {
  Layout l;
  for (std::size_t b = 0; b < 8; ++b) {
    l.banks[b] = s.banks[b] && s.banks[b]->size() == 0x4000 ? *s.banks[b] : std::vector<std::uint8_t>(0x4000, 0);
  }
  if (s.is_128()) {
    l.p7ffd = s.port_7ffd;
    // a 128's ROM 1 is 48 BASIC; on the +3 that is ROM 3, chosen by &1FFD's bit 2 as well
    l.p1ffd = static_cast<std::uint8_t>(s.port_1ffd ? (*s.port_1ffd & 0x17) : ((s.port_7ffd & 0x10) != 0 ? 0x04 : 0x00));
  } else {
    l.p7ffd = 0x30;  // RAM 0 at &C000, ROM 3 (48 BASIC), paging locked: the +3's 48K mode
    l.p1ffd = 0x04;
  }
  // the spare banks S1 and S2 need: 4 (S2), 6 (bank 5's image), and 3 (bank 7's, when it is used)
  const bool bank7_used = s.is_128() && !blank(s.banks[7]);
  for (const int b : {4, 6}) {
    if (s.is_128() && !blank(s.banks[static_cast<std::size_t>(b)])) {
      l.notes.push_back("The game uses bank " + std::to_string(b) +
                        " of its 128K, which the disk's loader needs: this one can't be done this way yet.");
      return l;
    }
  }
  if (bank7_used && !blank(s.banks[3])) {
    l.notes.push_back("The game uses banks 3 and 7 of its 128K; the loader needs one of them: this one can't be done "
                      "this way yet.");
    return l;
  }
  if (s.port_1ffd && (*s.port_1ffd & 0x01) != 0) {
    // the stub runs from bank 5, which two of the four all-RAM configurations page out
    l.notes.push_back("The game was using the +3's all-RAM paging when it was captured: capture it at another "
                      "moment.");
    return l;
  }
  if (s.sp < 0x4004) {
    l.notes.push_back("The game's stack is in ROM: not a snapshot that can be resumed.");
    return l;
  }
  // PC and AF onto the game's stack, where the stub's POP AF and RET take them
  poke(l, s.sp - 1, static_cast<std::uint8_t>(s.pc >> 8));
  poke(l, s.sp - 2, static_cast<std::uint8_t>(s.pc & 0xFF));
  poke(l, s.sp - 3, static_cast<std::uint8_t>(s.af >> 8));
  poke(l, s.sp - 4, static_cast<std::uint8_t>(s.af & 0xFF));
  // the stub: below the stack if that is in bank 5, else the longest run of one value there
  const int below = s.sp - 4 - kStubSize - 16;
  if (s.sp - 4 <= 0x8000 && below >= 0x5B00) {
    l.stub = below;
    l.notes.push_back("The loader's last few bytes go just below the game's stack, where they are never read.");
  } else {
    const auto& b5 = l.banks[5];
    int best = -1;
    int best_length = 0;
    for (int i = 0x1B00; i < 0x4000;) {
      int j = i;
      while (j < 0x4000 && b5[static_cast<std::size_t>(j)] == b5[static_cast<std::size_t>(i)]) {
        ++j;
      }
      if (j - i > best_length) {
        best_length = j - i;
        best = i;
      }
      i = j;
    }
    if (best_length < kStubSize) {
      l.notes.push_back("No room in the game's memory for the loader's last few bytes.");
      return l;
    }
    l.stub = 0x4000 + best;
    l.notes.push_back("The loader's last few bytes go into an unused run of the game's memory.");
  }
  // the stub itself, at its place in bank 5
  const std::uint16_t af_sp = static_cast<std::uint16_t>(s.sp - 4);
  const std::vector<int> stub{
      0x01, 0xFD, 0x1F, 0x3E, l.p1ffd, 0xED, 0x79,                 // LD BC,&1FFD : LD A,1ffd : OUT (C),A
      0x01, 0xFD, 0x7F, 0x3E, l.p7ffd, 0xED, 0x79,                 // LD BC,&7FFD : LD A,7ffd : OUT (C),A
      0x01, s.bc & 0xFF, s.bc >> 8,                                // LD BC,bc
      0x31, af_sp & 0xFF, af_sp >> 8,                              // LD SP,sp-4
      0xF1,                                                        // POP AF
      s.iff1 ? 0xFB : 0xF3,                                        // EI / DI
      0xC9};                                                       // RET (to PC)
  static_assert(kStubSize == 23);
  for (std::size_t i = 0; i < stub.size(); ++i) {
    l.banks[5][static_cast<std::size_t>(l.stub - 0x4000) + i] = static_cast<std::uint8_t>(stub[i]);
  }
  l.ok = true;
  return l;
}

// The file names on the disk: "BANK0".."BANK7", "S1", "S2", "SCREEN" (and DISK).
std::string bank_file(int b) { return "BANK" + std::to_string(b); }

} // namespace

Snapshot read_any_snapshot(const std::vector<std::uint8_t>& data, const std::string& name) {
  if (is_szx(data)) {
    return read_szx(data);
  }
  std::string ext = name.substr(name.find_last_of('.') == std::string::npos ? name.size() : name.find_last_of('.'));
  std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return ext == ".sna" ? read_sna(data) : read_z80(data);
}

SnapshotDiskPlan plan_snapshot_disk(const Snapshot& snapshot) {
  const auto l = lay_out(snapshot);
  SnapshotDiskPlan plan;
  plan.possible = l.ok;
  plan.notes = l.notes;
  plan.is_128 = snapshot.is_128();
  plan.stub_address = l.stub;
  if (l.ok) {
    plan.files = {"DISK", "SCREEN", "S1"};
    for (const int b : {0, 1, 2}) {
      if (!blank(std::optional(l.banks[static_cast<std::size_t>(b)]))) {
        plan.files.push_back(bank_file(b));
      }
    }
    plan.files.push_back(bank_file(5));
    if (snapshot.is_128() && !blank(snapshot.banks[7])) {
      plan.files.push_back(bank_file(7));
    }
    plan.files.push_back("S2");
    plan.listing = "10 LOAD \"SCREEN\" SCREEN$ : CLEAR 24575 : LOAD \"S1\" CODE 24576 : RANDOMIZE USR 24576";
    plan.notes.insert(plan.notes.begin(), snapshot.is_128() ? "A 128K game: restored with its paging, on a +3."
                                                            : "A 48K game: restored in the +3's 48K mode.");
  }
  return plan;
}

std::vector<std::uint8_t> make_snapshot_disk(const Snapshot& s) {
  auto l = lay_out(s);
  if (!l.ok) {
    throw std::runtime_error(l.notes.empty() ? "this snapshot can't be put on a disk" : l.notes.back());
  }
  const bool bank7_used = s.is_128() && !blank(s.banks[7]);
  // what S1 reads, and where: (page at &C000, address, file); bank 2 straight to &8000
  struct Load {
    int page;
    int address;
    std::string file;
  };
  std::vector<Load> loads;
  std::vector<std::pair<int, std::uint8_t>> fill_c000;  // banks 0, 1 to fill at &C000 (bank, value)
  std::optional<std::uint8_t> fill_8000;               // bank 2, if blank
  for (const int b : {0, 1, 2}) {
    const auto v = blank(std::optional(l.banks[static_cast<std::size_t>(b)]));
    if (v) {
      if (b == 2) {
        fill_8000 = v;
      } else {
        fill_c000.emplace_back(b, *v);
      }
    } else {
      loads.push_back({b == 2 ? 0 : b, b == 2 ? 0x8000 : 0xC000, bank_file(b)});
    }
  }
  loads.push_back({6, 0xC000, bank_file(5)});  // bank 5's image, into spare bank 6
  if (bank7_used) {
    loads.push_back({3, 0xC000, bank_file(7)});  // bank 7's, into spare bank 3
  }
  loads.push_back({4, 0xC000, "S2"});  // the second stage, into spare bank 4

  // ---- S2, in bank 4, at 0 under all-RAM paging configuration 1 (4, 5, 6, 7) ----
  Asm a2(0x0000);
  a2.b({0xF3}).ld_sp(0x3FF0);
  a2.copy(0x8000, 0x4000, 0x4000);  // bank 5's image (in bank 6) into bank 5
  const auto fill6 = blank(s.banks[6]).value_or(0);
  if (bank7_used) {
    a2.all_ram(3);                     // 7, 6, 3 at &4000, &8000, &C000
    a2.copy(0xC000, 0x4000, 0x4000);   // bank 7's image (in bank 3) into bank 7
    a2.fill(0xC000, 0x4000, blank(s.banks[3]).value_or(0));  // bank 3 back as it was
    a2.all_ram(1);
  } else {
    const auto fill7 = blank(std::optional(l.banks[7])).value_or(0);
    a2.fill(0xC000, 0x4000, fill7);   // bank 7 (unused) as the game had it
    a2.all_ram(2);                    // 4, 5, 6, 3: bank 3 as the game had it
    a2.fill(0xC000, 0x4000, blank(std::optional(l.banks[3])).value_or(0));
    a2.all_ram(1);
  }
  a2.fill(0x8000, 0x4000, fill6);     // bank 6 back as it was
  if (s.ay_registers) {
    for (int r = 0; r < 16; ++r) {
      a2.ld_bc(0xFFFD).ld_a(r).out_c_a().b({0x06, 0xBF}).ld_a((*s.ay_registers)[static_cast<std::size_t>(r)]).out_c_a();
    }
    a2.ld_bc(0xFFFD).ld_a(s.ay_selected & 0x0F).out_c_a();
  }
  a2.ld_a(s.border & 7).b({0xD3, 0xFE});                                           // OUT (&FE),A
  // the registers: AF' from a word below, then the alternates, then the rest
  a2.b({0x31}).addr("af_alt").b({0xF1, 0x08});                                      // LD SP,af_alt : POP AF : EX AF,AF'
  a2.ld_bc(s.bc_).ld_de(s.de_).ld_hl(s.hl_).b({0xD9});                             // EXX
  a2.b({0xDD, 0x21}).w(s.ix).b({0xFD, 0x21}).w(s.iy);
  a2.ld_de(s.de).ld_hl(s.hl);
  a2.ld_a(s.i).b({0xED, 0x47});                                                    // LD I,A
  a2.b({0xED, s.im == 2 ? 0x5E : s.im == 0 ? 0x46 : 0x56});                        // IM n
  a2.ld_a(s.r).b({0xED, 0x4F});                                                    // LD R,A
  a2.jp(l.stub);
  a2.label("af_alt").w(s.af_);
  const auto s2 = a2.finish();

  // ---- S1, at 24576, from +3 BASIC ----
  Asm a1(kStage1);
  a1.b({0xF3});                                                                    // DI
  // +3DOS in: ROM 2 and RAM 7, as the +3 manual pages them (BANKM, BANK678 kept in step)
  a1.b({0x3A}).w(kBankM).b({0xCB, 0xA7, 0xF6, 0x07}).ld_bc(0x7FFD).b({0x32}).w(kBankM).out_c_a();
  a1.b({0x3A}).w(kBank678).b({0xCB, 0xD7}).b({0x06, 0x1F}).b({0x32}).w(kBank678).out_c_a();
  a1.b({0xFB});                                                                    // EI
  // no RAM disk and no cache: they live in banks 1, 3, 4 and 6, which the game's banks go into
  a1.b({0x11, 0x00, 0x00, 0x21, 0x00, 0x00}).call(kDosSet1346);                    // LD DE,0 : LD HL,0
  // the table pointer lives in memory: +3DOS corrupts IX
  a1.b({0x21}).addr("table").b({0x22}).addr("ptr");                                // LD HL,table : LD (ptr),HL
  a1.label("next");
  a1.b({0xDD, 0x2A}).addr("ptr");                                                  // LD IX,(ptr)
  a1.b({0xDD, 0x7E, 0x00, 0xFE, 0xFF}).jr(0x28, "loaded");                         // LD A,(IX+0) : CP &FF : JR Z
  // DOS_OPEN file 0, exclusive read, open (reading its +3DOS header): name at IX+5
  a1.b({0xDD, 0xE5, 0xE1, 0x11, 0x05, 0x00, 0x19});                                // PUSH IX : POP HL : LD DE,5 : ADD HL,DE
  a1.b({0x06, 0x00, 0x0E, 0x01, 0x16, 0x00, 0x1E, 0x01}).call(kDosOpen).jr(0x30, "fail");
  // DOS_READ file 0: page (IX+0), address (IX+1), length (IX+3)
  a1.b({0xDD, 0x2A}).addr("ptr");
  a1.b({0x06, 0x00, 0xDD, 0x4E, 0x00, 0xDD, 0x6E, 0x01, 0xDD, 0x66, 0x02, 0xDD, 0x5E, 0x03, 0xDD, 0x56, 0x04});
  a1.call(kDosRead).jr(0x30, "fail");
  a1.b({0x06, 0x00}).call(kDosClose).jr(0x30, "fail");
  // past this entry's name (to after its &FF)
  a1.b({0x2A}).addr("ptr").b({0x11, 0x05, 0x00, 0x19});                            // LD HL,(ptr) : LD DE,5 : ADD HL,DE
  a1.label("skip").b({0x7E, 0x23, 0xFE, 0xFF}).jr(0x20, "skip");                    // LD A,(HL) : INC HL : CP &FF : JR NZ
  a1.b({0x22}).addr("ptr").jr(0x18, "next");                                       // LD (ptr),HL : JR next
  a1.label("fail");
  a1.ld_a(2).b({0xD3, 0xFE, 0xF3, 0x76});                                          // red border, DI, HALT
  a1.label("loaded");
  a1.b({0xF3});                                                                    // DI: +3DOS is done with
  for (const auto& [bank, value] : fill_c000) {
    a1.ld_bc(0x7FFD).ld_a(0x10 | bank).out_c_a().fill(0xC000, 0x4000, value);
  }
  if (fill_8000) {
    a1.fill(0x8000, 0x4000, *fill_8000);
  }
  a1.all_ram(1).jp(0x0000);                                                        // banks 4,5,6,7; S2 at 0
  a1.label("ptr").w(0);
  a1.label("table");
  for (const auto& ld : loads) {
    const int length = ld.file == "S2" ? static_cast<int>(s2.size()) : 0x4000;
    a1.b({ld.page, ld.address & 0xFF, ld.address >> 8, length & 0xFF, length >> 8});
    for (const char c : ld.file) {
      a1.b({c});
    }
    a1.b({0xFF});
  }
  a1.b({0xFF});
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

  std::vector<devices::plus3dos::File> files;
  files.push_back({"DISK", FileType::Basic, basic, 10, static_cast<std::uint16_t>(basic.size())});
  files.push_back({"SCREEN", FileType::Code, std::vector<std::uint8_t>(l.banks[5].begin(), l.banks[5].begin() + 6912), 16384, 32768});
  files.push_back({"S1", FileType::Code, s1, static_cast<std::uint16_t>(kStage1), 32768});
  files.push_back({"S2", FileType::Code, s2, 0xC000, 32768});
  for (const auto& ld : loads) {
    if (ld.file.starts_with("BANK")) {
      const int b = ld.file[4] - '0';
      files.push_back({ld.file, FileType::Code, l.banks[static_cast<std::size_t>(b)], static_cast<std::uint16_t>(ld.address), 32768});
    }
  }
  return devices::plus3dos::make_disk(files);
}

} // namespace vitrine::cores::zx
