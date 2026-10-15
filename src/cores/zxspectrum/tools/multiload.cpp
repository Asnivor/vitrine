// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/zxspectrum/tools/multiload.h"

#include "cores/zxspectrum/tools/snapshot_to_disk.h"
#include "cores/zxspectrum/tools/z80_asm.h"
#include "devices/storage/floppy/filesystems/plus3dos/plus3dos.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <optional>
#include <stdexcept>

namespace vitrine::cores::zx {

namespace {

using tools::Asm;

constexpr int kBank = 0x4000;
constexpr int kSector = 512;
constexpr int kDataSectors = 350;  // a +3 disk's data area: 175 blocks of 1K
constexpr std::uint16_t kLdBytes = 0x0556;
// LD-BYTES past its preamble: the caller has done the INC D : EX AF,AF' : DEC D : DI itself (the flag
// and the load/verify carry are in AF'), and it returns with interrupts still off and the border as
// the loading left it.
constexpr std::uint16_t kLdBytesInside = 0x0562;
// The ROM's other tape-loading entry points: a game calling these has its own loader built on the
// ROM's, which the routine can't stand in for.
constexpr std::array<std::uint16_t, 5> kOtherRomTape{0x05A9, 0x05CA, 0x05E3, 0x05E7, 0x0802};

// One stretch of the virtual tape on a disk: `sectors` from logical sector `n0` of `head`
// (track n0 / 9, sector id n0 % 9 + 1), on side `side` (1 on, a 3" disk side each).
struct Extent {
  int side = 1;
  int head = 0;
  int n0 = 0;
  int sectors = 0;
  std::vector<std::uint8_t> data;  // what goes there
  // where it goes on its disk: a +3DOS file, or a raw area of a 3.5" disk
  bool raw = false;
  int raw_cylinder = 0;
};

struct Side {
  int head = 0;
  int label = 0;  // the label sector's logical number
};

struct Layout {
  std::vector<Extent> extents;
  std::vector<Side> sides;  // side 1 first
  std::vector<std::pair<int, int>> block_at;  // each ROM block's (extent, sector offset)
  std::vector<std::uint8_t> side1_label;      // side 1's label sector (it opens TAPE1)
  bool ok = false;
  std::string why;
};

struct TapeScan {
  std::vector<std::vector<std::uint8_t>> blocks;  // each ROM block: flag, data, checksum
  std::vector<int> rom_index;                     // the tape's block list -> ROM block index (or -1)
  std::vector<bool> custom_at;                    // the tape's block list -> a turbo or custom block
  bool custom = false;                            // turbo or headerless-pulse blocks too
};

TapeScan scan_tape(std::span<const std::uint8_t> tape) {
  using devices::TapeBlockType;
  TapeScan out;
  for (const auto& b : devices::read_tape(tape)) {
    const bool rom_block = b.type == TapeBlockType::StandardSpeedData || (b.block_id < 0 && !b.data.empty());
    if (rom_block) {
      out.rom_index.push_back(static_cast<int>(out.blocks.size()));
      out.custom_at.push_back(false);
      out.blocks.push_back(b.data);
      continue;
    }
    out.rom_index.push_back(-1);
    const bool custom = b.type == TapeBlockType::TurboSpeedData || b.type == TapeBlockType::PureData ||
                        b.type == TapeBlockType::DirectRecording || b.type == TapeBlockType::GeneralizedData ||
                        b.type == TapeBlockType::CswRecording || b.type == TapeBlockType::PzxData;
    out.custom_at.push_back(custom);
    out.custom = out.custom || custom;
  }
  return out;
}

struct CallSite {
  int bank = 0;
  int offset = 0;
  bool inside = false;  // to &0562
};

// A `CALL &0556` or `JP &0556` with an SCF (load) shortly before it: the ROM's LD-BYTES, as games
// call it; or `CALL`/`JP &0562` with an EX AF,AF' shortly before it, as games that do LD-BYTES's
// preamble themselves call it. (The SCF and EX AF,AF' keep graphics that happen to hold the bytes
// out.)
// The calls in one stretch of code: (offset, to &0562), and the count of calls to the ROM's other
// tape-loading entry points.
std::vector<std::pair<int, bool>> calls_in(std::span<const std::uint8_t> d, int& others) {
  std::vector<std::pair<int, bool>> out;
  for (int i = 0; i + 2 < static_cast<int>(d.size()); ++i) {
    if (d[static_cast<std::size_t>(i)] != 0xCD && d[static_cast<std::size_t>(i)] != 0xC3) {
      continue;
    }
    const int target = d[static_cast<std::size_t>(i + 1)] | (d[static_cast<std::size_t>(i + 2)] << 8);
    bool scf = false;
    bool ex_af = false;
    for (int k = std::max(0, i - 16); k < i; ++k) {
      scf = scf || (k >= i - 12 && d[static_cast<std::size_t>(k)] == 0x37);
      ex_af = ex_af || d[static_cast<std::size_t>(k)] == 0x08;
    }
    if (target == kLdBytes && scf) {
      out.emplace_back(i, false);
    } else if (target == kLdBytesInside && ex_af) {
      out.emplace_back(i, true);
    } else if ((scf || ex_af) && std::ranges::find(kOtherRomTape, target) != kOtherRomTape.end()) {
      ++others;
    }
  }
  return out;
}

std::vector<CallSite> find_calls(const Snapshot& s, int& others) {
  std::vector<CallSite> out;
  others = 0;
  for (int b = 0; b < 8; ++b) {
    if (!s.banks[static_cast<std::size_t>(b)]) {
      continue;
    }
    for (const auto& [offset, inside] : calls_in(*s.banks[static_cast<std::size_t>(b)], others)) {
      out.push_back({b, offset, inside});
    }
  }
  return out;
}

// Code that a later load brings in calls LD-BYTES too: those calls, in the tape's blocks (their data,
// between the flag and the checksum), pointed at the routine as well, the checksum kept right.
int patch_block_calls(std::vector<std::vector<std::uint8_t>>& blocks, int entry, int entry_inside) {
  int patched = 0;
  for (auto& block : blocks) {
    if (block.size() < 5) {
      continue;
    }
    int others = 0;
    const std::span<const std::uint8_t> data(block.data() + 1, block.size() - 2);
    for (const auto& [offset, inside] : calls_in(data, others)) {
      const int target = inside ? entry_inside : entry;
      block[static_cast<std::size_t>(offset + 2)] = static_cast<std::uint8_t>(target & 0xFF);
      block[static_cast<std::size_t>(offset + 3)] = static_cast<std::uint8_t>(target >> 8);
      ++patched;
    }
    std::uint8_t x = 0;
    for (std::size_t i = 0; i + 1 < block.size(); ++i) {
      x ^= block[i];
    }
    block.back() = x;
  }
  return patched;
}

std::vector<std::uint8_t> label_sector(int side) {
  std::vector<std::uint8_t> l(kSector, 0);
  l[0] = 'V';
  l[1] = static_cast<std::uint8_t>(side);
  const std::string text = "VITRINE TAPE, SIDE " + std::to_string(side);
  std::copy(text.begin(), text.end(), l.begin() + 16);
  return l;
}

// The virtual tape across the disks: side 1's TAPE1 file after the game, then (3") more sides, one
// TAPEn file each, or (3.5") the rest of side 0 and all of side 1 of the one disk, raw.
Layout lay_out_tape(const TapeScan& tape, int first_free, bool three_and_a_half) {
  Layout l;
  // side 1, after the game's banks (and room for DISK, SCREEN and S1)
  int avail = (kDataSectors - first_free - kSnapshotDiskOverhead) & ~1;
  std::vector<Extent> pending;
  if (avail >= 4) {
    pending.push_back({1, 0, 9 + first_free + 1, avail - 1, {}, false, 0});
    l.sides.push_back({0, 9 + first_free});
  } else if (!three_and_a_half) {
    l.sides.push_back({0, 0});  // side 1 holds only the game: the tape starts on side 2
  }
  if (three_and_a_half) {
    if (l.sides.empty()) {
      l.sides.push_back({0, 40 * 9});
      pending.push_back({1, 0, 40 * 9 + 1, 40 * 9 - 1, {}, true, 40});
    } else {
      pending.push_back({1, 0, 40 * 9, 40 * 9, {}, true, 40});
    }
    pending.push_back({1, 1, 0, 80 * 9, {}, true, 0});
  }
  std::size_t next = 0;
  int extent = 0;
  int offset = 0;
  const auto new_side = [&] {
    // 3": another disk side, all one TAPEn file after the directory
    const int side = static_cast<int>(l.sides.size()) + 1;
    l.sides.push_back({0, 9 + 4});
    pending.push_back({side, 0, 9 + 5, kDataSectors - 4 - 1, {}, false, 0});
  };
  if (pending.empty()) {
    new_side();
  }
  while (next < tape.blocks.size()) {
    if (extent >= static_cast<int>(pending.size())) {
      if (three_and_a_half) {
        l.why = "The tape is too long even for a 3.5\" disk.";
        return l;
      }
      new_side();
    }
    auto& e = pending[static_cast<std::size_t>(extent)];
    const auto& block = tape.blocks[next];
    const int bytes = static_cast<int>(block.size()) + 2;
    const int sectors = (bytes + kSector - 1) / kSector;
    if (sectors > e.sectors && offset == 0) {
      l.why = "A block on the tape is bigger than a whole disk side.";
      return l;
    }
    if (offset + sectors > e.sectors) {
      // doesn't fit: an end mark (a zero length) if there is room for one, then the next extent
      ++extent;
      offset = 0;
      continue;
    }
    e.data.resize(static_cast<std::size_t>((offset + sectors) * kSector), 0);
    auto* at = e.data.data() + static_cast<std::ptrdiff_t>(offset) * kSector;
    at[0] = static_cast<std::uint8_t>(block.size() & 0xFF);
    at[1] = static_cast<std::uint8_t>(block.size() >> 8);
    std::copy(block.begin(), block.end(), at + 2);
    l.block_at.emplace_back(extent, offset);
    offset += sectors;
    ++next;
  }
  // only the extents in use; each ends with its data (the rest of it reads as zero: an end mark)
  pending.resize(static_cast<std::size_t>(extent + 1));
  while (static_cast<int>(l.sides.size()) > pending.back().side) {
    l.sides.pop_back();
  }
  for (auto& e : pending) {
    e.sectors = std::max(e.sectors, 0);
    // a zero sector after the last block marks the end, unless the extent is full
    if (static_cast<int>(e.data.size()) / kSector < e.sectors) {
      e.data.resize(e.data.size() + kSector, 0);
    }
  }
  l.extents = std::move(pending);
  l.ok = true;
  return l;
}

// The routine: LD-BYTES from the virtual tape. `origin` is where it goes; `spots` the two places in
// bank 2 its byte loop is copied to for a read (none: it is in bank 2 and runs in place).
struct Routine {
  std::vector<std::uint8_t> code;
  int entry = 0;
  int entry_inside = 0;  // for calls to &0562
};

// The routine in a bank of its own (one the game leaves empty), paged in at &C000 while it runs,
// for a game with no room for it in its own memory. A small resident part in the game's memory holds
// what must stay visible whichever bank is in: the two entries, which page the routine in (its
// stack in its own bank: the game's may be at &C000 too) and the game's bank back; and the 3-byte
// copies to and from the game's memory, with their buffer; and the byte loop, which runs there in
// place (the game's loads never land on the resident part, and they may cover the whole of bank 2,
// where the in-memory routine copies its loop). Nothing it does while the game's bank is in uses
// the stack. In bank 5 (when bank 2 has no room) the loop is contended during the display: fine in
// Vitrine, whose uPD765 waits 256 us for a byte, but on a real +3 it could overrun.
struct Banked {
  int resident = 0;              // where the resident part goes (banks 2 or 5)
  std::uint8_t game_7ffd = 0;    // the game's paging (its bank at &C000)
  std::uint8_t routine_7ffd = 0; // the same with the routine's bank at &C000
  // the resident part's addresses, from resident_part
  int entry = 0, entry_inside = 0, game_copy3 = 0, save3 = 0, ei_slot = 0, hot = 0, size = 0;
};
constexpr int kEi = 0xFB;
constexpr int kNop = 0x00;

// The resident part, at b.resident; `dispatch` is the routine's (at &C000), which goes on to its
// LD-BYTES or &0562 entry by the EI slot (an EI for LD-BYTES, which returns with interrupts on).
std::vector<std::uint8_t> hot_loop(bool banked);
std::vector<std::uint8_t> banked_hot(const Banked& b);
std::vector<std::uint8_t> resident_part(Banked& b, int dispatch) {
  Asm r(b.resident);
  const auto page = [&](std::uint8_t v) { r.ld_bc(0x7FFD).ld_a(v).out_c_a(); };
  r.label("entry").b({0xF3, 0x32}).addr("v_a");                  // DI : LD (v_a),A
  r.ld_a(kEi).b({0x32}).addr("ei_slot").jr(0x18, "common");      // (none of these touch F)
  r.label("entry_inside").b({0x32}).addr("v_a");
  r.ld_a(kNop).b({0x32}).addr("ei_slot");
  r.label("common").b({0xED, 0x73}).addr("v_sp");               // LD (v_sp),SP
  r.ld_sp(0x0000);                                               // the stack at the top of the routine's bank
  r.b({0xED, 0x43}).addr("v_bc");                                // LD (v_bc),BC
  page(b.routine_7ffd);
  r.b({0xED, 0x4B}).addr("v_bc");                                // LD BC,(v_bc)
  r.call(dispatch);
  r.b({0x32}).addr("v_a");                                       // the result kept, F (its carry) too
  page(b.game_7ffd);
  r.b({0x3A}).addr("v_a").b({0xED, 0x7B}).addr("v_sp");          // LD A,(v_a) : LD SP,(v_sp)
  r.label("ei_slot").b({kEi, 0xC9});                             // EI or NOP : RET
  // three bytes HL -> DE with the game's bank in (the bytes before a load's place, kept and put back)
  r.label("game_copy3");
  page(b.game_7ffd);
  r.ld_bc(3).ldir();
  page(b.routine_7ffd);
  r.b({0xC9});
  r.label("save3").b({0, 0, 0});
  r.label("v_sp").w(0);
  r.label("v_bc").w(0);
  r.label("v_a").b({0});
  r.label("hot").bytes(banked_hot(b));
  auto code = r.finish();
  b.entry = r.address_of("entry");
  b.entry_inside = r.address_of("entry_inside");
  b.game_copy3 = r.address_of("game_copy3");
  b.save3 = r.address_of("save3");
  b.ei_slot = r.address_of("ei_slot");
  b.hot = r.address_of("hot");
  b.size = static_cast<int>(code.size());
  return code;
}

std::vector<std::uint8_t> hot_loop(bool banked) {
  // Reads the sectors the FDC sends: the first DE bytes to (HL) on, the rest dropped, then the seven
  // result bytes. Position-independent (it is copied about), 93 T-states a stored byte.
  Asm h(0);
  h.b({0x0E, 0xFD});                                            // LD C,&FD
  h.b({0x7A, 0xB3}).jr(0x28, "drop");                           // LD A,D : OR E : JR Z (all stored)
  h.label("store").b({0x06, 0x2F});
  h.label("sw").b({0xED, 0x78, 0x17}).jr(0x30, "sw");           // IN A,(C) : RLA : JR NC (not ready)
  h.b({0xE6, 0x40}).jr(0x28, "result");                         // AND &40 (execution): JR Z
  h.b({0x06, 0x3F, 0xED, 0xA2, 0x1B, 0x7A, 0xB3}).jr(0x20, "store");  // LD B,&3F : INI : DEC DE : LD A,D : OR E
  h.label("drop").b({0x06, 0x2F});
  h.label("dw").b({0xED, 0x78, 0x17}).jr(0x30, "dw");
  h.b({0xE6, 0x40}).jr(0x28, "result");
  h.b({0x06, 0x3F, 0xED, 0x78}).jr(0x18, "drop");               // LD B,&3F : IN A,(C) : JR
  h.label("result");
  if (banked) {
    h.b({0xDD, 0x6B, 0xDD, 0x62});                              // LD IXL,E : LD IXH,D (no stack: the game's bank is in)
  } else {
    h.b({0xD5});                                                // PUSH DE
  }
  h.b({0x1E, 0x07});                                            // LD E,7
  h.label("ry").b({0x06, 0x2F});
  h.label("rw").b({0xED, 0x78, 0x17}).jr(0x30, "rw");
  h.b({0x06, 0x3F, 0xED, 0x78, 0x1D}).jr(0x20, "ry");           // LD B,&3F : IN A,(C) : DEC E : JR NZ
  if (banked) {
    h.b({0xDD, 0x5D, 0xDD, 0x54, 0xC9});                        // LD E,IXL : LD D,IXH : RET
  } else {
    h.b({0xD1, 0xC9});                                          // POP DE : RET
  }
  return h.finish();
}

// The banked byte loop (in the resident part): it pages in the bank the read is for (its LD A,n's
// operand at kHotPage: the game's for a load, the routine's for its own reads), and the routine's
// back before it returns.
constexpr int kHotPage = 4;  // LD BC,&7FFD : LD A,n
std::vector<std::uint8_t> banked_hot(const Banked& b) {
  const auto hot = hot_loop(true);
  std::vector<std::uint8_t> h{0x01, 0xFD, 0x7F, 0x3E, b.game_7ffd, 0xED, 0x79};
  h.insert(h.end(), hot.begin(), hot.end() - 1);                               // (less its RET)
  h.insert(h.end(), {0x01, 0xFD, 0x7F, 0x3E, b.routine_7ffd, 0xED, 0x79, 0xC9});
  return h;
}

// Banked (`banked` set): the routine is at &C000 in its own bank, and its byte loop is the resident
// part's (no `spots`).
Routine assemble(int origin, const Layout& tape, std::pair<int, int> start, std::uint8_t p1ffd,
                 std::optional<std::pair<int, int>> spots, const Banked* banked = nullptr) {
  const auto hot = hot_loop(false);
  const int hot_len = static_cast<int>(hot.size());
  Asm a(origin);
  const auto ld_a_from = [&](const std::string& v) { a.b({0x3A}).addr(v); };
  const auto ld_to_a = [&](const std::string& v) { a.b({0x32}).addr(v); };
  const auto ld_hl_from = [&](const std::string& v) { a.b({0x2A}).addr(v); };
  const auto ld_to_hl = [&](const std::string& v) { a.b({0x22}).addr(v); };
  const auto ld_de_from = [&](const std::string& v) { a.b({0xED, 0x5B}).addr(v); };
  const auto ld_to_de = [&](const std::string& v) { a.b({0xED, 0x53}).addr(v); };
  const auto ld_hl_label = [&](const std::string& v) { a.b({0x21}).addr(v); };
  const auto jp = [&](int opcode, const std::string& v) { a.b({opcode}).addr(v); };

  if (banked != nullptr) {
    // dispatch (the resident part calls it with A in its v_a and F as the caller left it)
    a.label("dispatch").b({0xF5, 0x3A}).w(banked->ei_slot);      // PUSH AF : LD A,(ei_slot)
    a.b({0xB7}).jr(0x28, "to_inside");                           // OR A : JR Z (a NOP: from &0562)
    a.b({0xF1, 0x3A}).w(banked->save3 + 7).jr(0x18, "entry");    // POP AF : LD A,(v_a)
    a.label("to_inside").b({0xF1, 0x3A}).w(banked->save3 + 7).jr(0x18, "entry_inside");
  }
  // ---- LD-BYTES: A flag, DE length, IX where; carry out set when it loaded ----
  a.label("entry").b({0xF3, 0xF5, 0xAF});                        // DI : PUSH AF : XOR A
  ld_to_a("v_mode");
  a.b({0xF1}).jr(0x18, "common");                                // POP AF
  // ---- &0562: the same, with the flag and carry in AF', and none of the ROM's tidying after ----
  a.label("entry_inside").b({0xF3, 0x08, 0xF5, 0x3E, 0x01});     // DI : EX AF,AF' : PUSH AF : LD A,1
  ld_to_a("v_mode");
  a.b({0xF1});                                                   // POP AF
  a.label("common");
  ld_to_a("v_flag");
  ld_to_de("v_want");
  a.b({0xDD, 0x22}).addr("v_dest");                              // LD (v_dest),IX
  a.ld_bc(0x1FFD).ld_a(p1ffd | 0x08).out_c_a();                  // the motor on
  a.label("block").call("here");
  // the block's prefix: its length and flag
  ld_hl_label("v_prefix");
  a.ld_de(3).b({0x0E, 0x01}).call("span_at");                    // LD C,1
  ld_hl_from("v_prefix");
  a.b({0x7C, 0xB5}).jr(0x20, "have");                            // LD A,H : OR L : JR NZ
  a.call("next_extent").jr(0x18, "block");                       // an end mark: on to the next stretch
  a.label("have").b({0x23, 0x23}).ld_de(kSector - 1).b({0x19, 0x7C, 0xCB, 0x3F});  // sectors: (len+2+511)/512
  ld_to_a("v_nsect");
  a.b({0x3A}).addr("v_prefix", 2).b({0x47});                     // LD A,(v_prefix+2) : LD B,A
  ld_a_from("v_flag");
  a.b({0xB8}).jr(0x28, "load");                                  // CP B : JR Z
  a.call("advance").b({0xAF});                                   // another block: passed over, failed
  ld_to_a("v_ok");
  jp(0xC3, "finish");
  a.label("load");
  ld_hl_from("v_prefix");
  a.b({0x2B, 0x2B});                                             // the data bytes (less flag and checksum)
  ld_de_from("v_want");
  a.b({0xA7, 0xED, 0x52, 0x3E, 0x00}).jr(0x20, "uneven").b({0x3C});  // AND A : SBC HL,DE : LD A,0 : JR NZ : INC A
  a.label("uneven");
  ld_to_a("v_ok");                                               // loaded only if the lengths agree
  a.jr(0x38, "short");                                           // JR C: the block is the shorter
  ld_de_from("v_want");
  a.jr(0x18, "count");
  a.label("short");
  ld_hl_from("v_prefix");
  a.b({0x2B, 0x2B, 0xEB});                                       // DE = its data bytes
  a.label("count");
  // read from 3 bytes before the place (length and flag land there), keeping what was there
  ld_hl_from("v_dest");
  a.b({0x2B, 0x2B, 0x2B});
  ld_to_hl("v_dm3");
  a.b({0xE5, 0xD5});                                             // PUSH HL : PUSH DE
  if (banked != nullptr) {
    a.ld_de(banked->save3).call(banked->game_copy3);
  } else {
    a.b({0x11}).addr("v_save3").ld_bc(3).ldir();
  }
  a.b({0xD1, 0xE1, 0x13, 0x13, 0x13});                           // POP DE : POP HL : INC DE x3
  if (banked != nullptr) {
    a.ld_a(banked->game_7ffd);                                   // the read is for the game's memory
    ld_to_a("v_page");
  }
  ld_a_from("v_nsect");
  a.b({0x4F}).call("span_at");                                   // LD C,A
  if (banked != nullptr) {
    a.ld_a(banked->routine_7ffd);
    ld_to_a("v_page");
    a.ld_hl(banked->save3);
    ld_de_from("v_dm3");
    a.call(banked->game_copy3);
  } else {
    a.b({0x21}).addr("v_save3");
    ld_de_from("v_dm3");
    a.ld_bc(3).ldir();
  }
  a.call("advance");
  a.label("finish");
  a.b({0xDD, 0x2A}).addr("v_dest");                              // IX after the block, DE 0, as LD-BYTES
  ld_de_from("v_want");
  a.b({0xDD, 0x19}).ld_de(0);
  ld_a_from("v_mode");
  a.b({0xB7}).jr(0x20, "plain");                                 // OR A: from &0562, the border as it is
  a.b({0x3A, 0x48, 0x5C, 0xE6, 0x38, 0x0F, 0x0F, 0x0F, 0xD3, 0xFE});  // the border from BORDCR, as the ROM
  a.label("plain");
  ld_a_from("v_ok");
  a.b({0xB7}).jr(0x28, "keep");                                  // OR A: failed, the motor stays on
  ld_a_from("v_flag");
  a.b({0xB7}).jr(0x28, "keep");                                  // a header: more will follow soon
  a.ld_bc(0x1FFD).ld_a(p1ffd).out_c_a();                         // data loaded: the motor off
  a.label("keep");
  ld_a_from("v_mode");
  a.b({0xB7}).jr(0x20, "di_out");                                // OR A
  ld_a_from("v_ok");
  if (banked != nullptr) {
    a.b({0x0F, 0xC9});                                           // RRCA : RET (the resident part does the EI)
  } else {
    a.b({0x0F, 0xFB, 0xC9});                                     // RRCA (carry: loaded) : EI : RET
  }
  a.label("di_out");
  ld_a_from("v_ok");
  a.b({0x0F, 0xC9});                                             // RRCA : RET (interrupts stay off)

  // ---- `here`: on a block's start in the stretch the tape is at, the right side in ----
  a.label("here").call("ext_ptr");
  ld_hl_from("v_off");
  a.b({0xDD, 0x5E, 0x04, 0xDD, 0x56, 0x05, 0xA7, 0xED, 0x52}).jr(0x38, "in");  // LD E,(IX+4) : LD D,(IX+5) : SBC
  a.call("next_extent").jr(0x18, "here");
  a.label("in").b({0xDD, 0x7E, 0x00, 0x47});                     // LD A,(IX+0) : LD B,A
  ld_a_from("v_side");
  a.b({0xB8, 0xC8, 0x78}).call("want_side").jr(0x18, "here");    // CP B : RET Z : LD A,B

  a.label("next_extent");
  ld_a_from("v_ext");
  a.b({0x3C, 0xFE, static_cast<int>(tape.extents.size())}).jr(0x38, "nx").b({0xAF});  // INC A : CP n : JR C : XOR A
  a.label("nx");
  ld_to_a("v_ext");
  a.ld_hl(0);
  ld_to_hl("v_off");
  a.b({0xC9});

  a.label("advance");
  ld_a_from("v_nsect");
  a.b({0x5F, 0x16, 0x00});                                       // LD E,A : LD D,0
  ld_hl_from("v_off");
  a.b({0x19});
  ld_to_hl("v_off");
  a.b({0xC9});

  // IX = the stretch's entry: side, head, n0, length
  a.label("ext_ptr");
  ld_a_from("v_ext");
  a.b({0x6F, 0x26, 0x00, 0x29, 0x5D, 0x54, 0x29, 0x19});         // HL = A * 6
  a.b({0x11}).addr("extents").b({0x19, 0xE5, 0xDD, 0xE1, 0xC9}); // ADD HL,DE : PUSH HL : POP IX : RET

  // ---- span_at: C sectors from the tape's place (v_ext, v_off), DE bytes of them to (HL) ----
  a.label("span_at").b({0xE5, 0xD5, 0xC5}).call("ext_ptr");
  a.b({0xDD, 0x7E, 0x01});
  ld_to_a("v_head");
  a.b({0xDD, 0x6E, 0x02, 0xDD, 0x66, 0x03});                     // LD L,(IX+2) : LD H,(IX+3)
  ld_de_from("v_off");
  a.b({0x19});
  ld_to_hl("v_n");
  a.b({0xC1, 0xD1, 0xE1});
  // ---- span: C sectors from logical sector v_n of side v_head, DE bytes of them to (HL) ----
  a.label("span");
  ld_to_hl("v_ptr");
  ld_to_de("v_cnt");
  a.b({0x79});
  ld_to_a("v_rem");
  if (spots) {
    a.call("hot_in");
  }
  a.label("track");
  ld_hl_from("v_n");
  a.call("div9").b({0x3C});                                      // INC A: the sector id
  ld_to_a("v_id");
  a.b({0x79});
  ld_to_a("v_cyl");
  // as many as are left on this track
  ld_a_from("v_id");
  a.b({0x47, 0x3E, 0x0A, 0x90, 0x47});                           // LD B,A : LD A,10 : SUB B : LD B,A
  ld_a_from("v_rem");
  a.b({0xB8}).jr(0x38, "few").b({0x78});                         // CP B : JR C : LD A,B
  a.label("few");
  ld_to_a("v_seg");
  a.b({0x47});
  ld_a_from("v_id");
  a.b({0x80, 0x3D});                                             // ADD A,B : DEC A
  ld_to_a("v_eot");
  a.call("seek");
  a.ld_a(0x46).call("fout");                                     // READ DATA
  ld_a_from("v_head");
  a.b({0x87, 0x87}).call("fout");                                // the head, drive 0
  ld_a_from("v_cyl");
  a.call("fout");
  ld_a_from("v_head");
  a.call("fout");
  ld_a_from("v_id");
  a.call("fout").ld_a(2).call("fout");
  ld_a_from("v_eot");
  a.call("fout").ld_a(0x2A).call("fout").ld_a(0xFF).call("fout");
  ld_hl_from("v_ptr");
  ld_de_from("v_cnt");
  a.b({0xDD, 0x2A}).addr("v_spot");
  if (banked != nullptr) {
    ld_a_from("v_page");
    a.b({0xDD, 0x77, kHotPage});                                 // LD (IX+4),A
  }
  a.call("jp_ix");
  ld_to_hl("v_ptr");
  ld_to_de("v_cnt");
  ld_a_from("v_seg");
  a.b({0x5F, 0x16, 0x00});
  ld_hl_from("v_n");
  a.b({0x19});
  ld_to_hl("v_n");
  ld_a_from("v_seg");
  a.b({0x47});
  ld_a_from("v_rem");
  a.b({0x90});
  ld_to_a("v_rem");
  jp(0xC2, "track");                                             // JP NZ
  if (spots) {
    a.call("hot_out");
  }
  a.b({0xC9});
  a.label("jp_ix").b({0xDD, 0xE9});                              // JP (IX)

  // HL / 9: C the quotient, A the remainder
  a.label("div9").b({0x0E, 0x00}).ld_de(9);
  a.label("d9").b({0xA7, 0xED, 0x52}).jr(0x38, "d9r").b({0x0C}).jr(0x18, "d9");
  a.label("d9r").b({0x19, 0x7D, 0xC9});

  a.label("seek").ld_a(0x0F).call("fout");
  ld_a_from("v_head");
  a.b({0x87, 0x87}).call("fout");
  ld_a_from("v_cyl");
  a.call("fout");
  // Sense Interrupt until the seek's own end (SE): the drives are polled, so a ready change (the motor
  // coming up, a disk going in) may be reported first, as &C0 with its cylinder
  a.label("sense").ld_a(0x08).call("fout").call("fin").b({0xFE, 0x80}).jr(0x28, "sense");
  a.b({0x5F}).call("fin").b({0xCB, 0x6B}).jr(0x28, "sense");     // LD E,A : (its cylinder) : BIT 5,E : JR Z
  a.b({0xC9});
  a.label("fout").b({0xF5});
  a.label("fo").ld_bc(0x2FFD).b({0xED, 0x78, 0x87}).jr(0x30, "fo");  // IN A,(C) : ADD A,A : JR NC
  a.b({0xF1, 0x06, 0x3F}).out_c_a().b({0xC9});
  a.label("fin").ld_bc(0x2FFD).b({0xED, 0x78, 0x87}).jr(0x30, "fin");
  a.b({0x06, 0x3F, 0xED, 0x78, 0xC9});

  // ---- want_side: until side A's label is read, flash the border in its colour ----
  a.label("want_side");
  ld_to_a("v_wside");
  a.label("ws");
  a.ld_hl(0);
  ld_to_hl("v_label");
  ld_a_from("v_wside");
  a.b({0x3D, 0x6F, 0x26, 0x00, 0x5D, 0x54, 0x29, 0x19});         // HL = (side-1) * 3
  a.b({0x11}).addr("sides").b({0x19, 0x7E});                     // LD A,(HL): its head
  ld_to_a("v_head");
  a.b({0x23, 0x5E, 0x23, 0x56});                                 // LD E,(HL) : LD D,(HL)
  ld_to_de("v_n");
  ld_hl_label("v_label");
  a.ld_de(2).b({0x0E, 0x01}).call("span");
  ld_a_from("v_label");
  a.b({0xFE, 'V'}).jr(0x20, "wrong");
  a.b({0x3A}).addr("v_label", 1).b({0x47});
  ld_a_from("v_wside");
  a.b({0xB8}).jr(0x20, "wrong");
  ld_to_a("v_side");
  a.b({0xC9});
  a.label("wrong");
  ld_a_from("v_wside");
  a.b({0xE6, 0x07, 0xD3, 0xFE}).call("pause").b({0xAF, 0xD3, 0xFE}).call("pause").jr(0x18, "ws");
  a.label("pause").ld_bc(0);
  a.label("pw").b({0x0B, 0x78, 0xB1}).jr(0x20, "pw").b({0xC9});

  if (spots) {
    // the byte loop into bank 2 for the read, where it can keep up: the first place unless the read
    // lands on it; what was there kept, and put back after
    const auto [one, two] = *spots;
    a.label("hot_in");
    ld_hl_from("v_ptr");
    a.ld_de(one + hot_len).b({0xA7, 0xED, 0x52}).jr(0x30, "first");   // ptr >= one+len: clear of it
    ld_hl_from("v_ptr");
    ld_de_from("v_cnt");
    a.b({0x19}).ld_de(one).b({0xA7, 0xED, 0x52}).jr(0x38, "first").jr(0x28, "first");  // ptr+cnt <= one
    a.ld_hl(two).jr(0x18, "spot");
    a.label("first").ld_hl(one);
    a.label("spot");
    ld_to_hl("v_spot");
    a.b({0x11}).addr("v_keep").ld_bc(hot_len).ldir();
    a.b({0x21}).addr("hot");
    ld_de_from("v_spot");
    a.ld_bc(hot_len).ldir().b({0xC9});
    a.label("hot_out").b({0x21}).addr("v_keep");
    ld_de_from("v_spot");
    a.ld_bc(hot_len).ldir().b({0xC9});
  }

  // ---- the byte loop, the tables and the variables ----
  a.label("hot").bytes(hot);
  a.label("extents");
  for (const auto& e : tape.extents) {
    a.b({e.side, e.head}).w(e.n0).w(e.sectors);
  }
  a.label("sides");
  for (const auto& s : tape.sides) {
    a.b({s.head}).w(s.label);
  }
  a.label("v_ext").b({start.first});
  a.label("v_off").w(start.second);
  a.label("v_side").b({1});                                      // the boot disk is side 1
  a.label("v_spot");
  if (banked != nullptr) {
    a.w(banked->hot);                                            // the resident part's
  } else {
    a.addr("hot");                                               // (in place, unless copied about)
  }
  for (const auto* v : {"v_mode", "v_flag", "v_ok", "v_nsect", "v_wside", "v_head", "v_cyl", "v_id", "v_eot", "v_rem", "v_seg"}) {
    a.label(v).b({0});
  }
  for (const auto* v : {"v_want", "v_dest", "v_dm3", "v_n", "v_ptr", "v_cnt", "v_label"}) {
    a.label(v).w(0);
  }
  a.label("v_prefix").b({0, 0, 0});
  a.label("v_page").b({banked != nullptr ? banked->routine_7ffd : 0});
  a.label("v_save3").b({0, 0, 0});
  if (spots) {
    a.label("v_keep");
    for (int i = 0; i < hot_len; ++i) {
      a.b({0});
    }
  }
  Routine r;
  r.code = a.finish();
  r.entry = banked != nullptr ? a.address_of("dispatch") : origin;
  r.entry_inside = a.address_of("entry_inside");
  return r;
}

// Whether the BASIC program still has a LOAD to come, after the statement it is running (PPC,
// SUBPPC): a loader in BASIC that loads the later parts itself, through the ROM's LOAD, which the
// routine can't stand in for. Read from the snapshot's system variables and program area.
bool basic_loads_later(const Snapshot& s) {
  const auto& b5 = s.banks[5];
  if (!b5) {
    return false;
  }
  const auto peek = [&](int address) -> int {
    return address >= 0x4000 && address < 0x8000 ? (*b5)[static_cast<std::size_t>(address - 0x4000)] : -1;
  };
  const auto peek2 = [&](int address) { return peek(address) | (peek(address + 1) << 8); };
  const int prog = peek2(0x5C53);
  const int vars = peek2(0x5C4B);
  const int ppc = peek2(0x5C45);
  const int subppc = peek(0x5C47);
  if (prog < 0x5C00 || vars <= prog || vars > 0x8000 || ppc >= 0xFF00) {
    return false;  // no program, or not running one
  }
  constexpr int kLoad = 0xEF;
  constexpr int kNumber = 0x0E;
  for (int at = prog; at + 4 <= vars;) {
    const int line = (peek(at) << 8) | peek(at + 1);
    const int length = peek2(at + 2);
    if (line > 9999 || length <= 0) {
      break;
    }
    int statement = 1;
    bool in_string = false;
    for (int i = at + 4; i < at + 4 + length && i < vars; ++i) {
      const int c = peek(i);
      if (c == '"') {
        in_string = !in_string;
      } else if (!in_string && c == kNumber) {
        i += 5;  // a number's five bytes
      } else if (!in_string && c == ':') {
        ++statement;
      } else if (!in_string && c == kLoad && (line > ppc || (line == ppc && statement > subppc))) {
        return true;
      }
    }
    at += 4 + length;
  }
  return false;
}

// Where the game's later loads will write (&4000-&BFFF; the bank at &C000 changes), so the routine
// keeps out of it: from the code before each call (LD IX,nn and LD DE,nn: a headerless load) and
// from the tape's CODE headers.
std::vector<bool> load_targets(const Snapshot& s, const std::vector<CallSite>& calls, const TapeScan& tape) {
  std::vector<bool> target(0x10000, false);
  const auto mark = [&](int from, int length) {
    for (int a = std::max(from, 0); a < std::min(from + length, 0x10000); ++a) {
      target[static_cast<std::size_t>(a)] = true;
    }
  };
  for (const auto& c : calls) {
    const auto& d = *s.banks[static_cast<std::size_t>(c.bank)];
    std::optional<int> ix;
    std::optional<int> de;
    for (int k = std::max(0, c.offset - 24); k + 3 <= c.offset; ++k) {
      const auto at = [&](int i) { return d[static_cast<std::size_t>(i)]; };
      if (at(k) == 0xDD && at(k + 1) == 0x21 && k + 4 <= c.offset) {
        ix = at(k + 2) | (at(k + 3) << 8);
      } else if (at(k) == 0x11) {
        de = at(k + 1) | (at(k + 2) << 8);
      }
    }
    if (ix && de) {
      mark(*ix - 3, *de + 3);  // (the routine writes three bytes before, too)
    }
  }
  for (const auto& b : tape.blocks) {
    if (b.size() == 19 && b[0] == 0x00 && b[1] == 3) {
      mark((b[14] | (b[15] << 8)) - 3, (b[12] | (b[13] << 8)) + 3);
    }
  }
  return target;
}

struct Prepared {
  MultiloadPlan plan;
  Snapshot patched;
  Layout tape;
  int layout_first_free = 0;  // where the tape was laid out from
  std::vector<CallSite> calls;
};

Prepared prepare(const Snapshot& s, std::span<const std::uint8_t> tape_image, const MultiloadOptions& options) {
  Prepared p;
  auto& plan = p.plan;
  TapeScan tape;
  int tape_block_offset = 0;
  try {
    tape = scan_tape(tape_image);
    // the other sides, on the end; the capture's position counted in the side that was in
    int offset = 0;
    for (std::size_t side = 0; side < options.more_sides.size(); ++side) {
      auto more = scan_tape(options.more_sides[side]);
      if (static_cast<int>(side) + 1 == options.tape_side) {
        offset = static_cast<int>(tape.rom_index.size());
      }
      const int base = static_cast<int>(tape.blocks.size());
      for (auto& i : more.rom_index) {
        tape.rom_index.push_back(i < 0 ? -1 : i + base);
      }
      tape.custom_at.insert(tape.custom_at.end(), more.custom_at.begin(), more.custom_at.end());
      for (auto& b : more.blocks) {
        tape.blocks.push_back(std::move(b));
      }
      tape.custom = tape.custom || more.custom;
    }
    tape_block_offset = offset;
  } catch (const std::exception& e) {
    plan.notes.push_back(std::string("The tape could not be read: ") + e.what());
    return p;
  }
  plan.blocks = static_cast<int>(tape.blocks.size());
  if (tape.blocks.empty()) {
    plan.notes.push_back("No ROM-loadable blocks on the tape.");
    return p;
  }
  p.calls = find_calls(s, plan.other_rom_calls);
  plan.call_sites = static_cast<int>(p.calls.size());
  if (p.calls.empty()) {
    plan.notes.push_back("The game never calls the ROM's loader (LD-BYTES, &0556): nothing to redirect. It may load "
                         "everything at once (the snapshot route is enough), or with its own loader.");
    return p;
  }
  if (basic_loads_later(s)) {
    plan.notes.push_back("Its loader in BASIC loads the later parts itself (a LOAD still to come in the program): "
                         "those go through the ROM, which can't be pointed at the disk.");
    return p;
  }
  plan.notes.push_back(std::to_string(plan.call_sites) + " call" + (plan.call_sites == 1 ? "" : "s") +
                       " to the ROM's loader, redirected to the disk.");
  // turbo or custom blocks still to come: the game will load them with its own loader, from a tape
  const int here = options.tape_block + tape_block_offset;
  const auto later = std::count(tape.custom_at.begin() + std::min<std::ptrdiff_t>(here + 1, static_cast<std::ptrdiff_t>(tape.custom_at.size())),
                                tape.custom_at.end(), true);
  if (later > 0) {
    plan.notes.push_back("Further on, the tape has " + std::to_string(later) + " turbo or custom block" +
                         (later == 1 ? "" : "s") + ", which the game loads with its own loader: they can't come from "
                         "a disk. If there was an official +3 version, that is the one to use.");
    return p;
  }
  if (tape.custom) {
    plan.notes.push_back("The tape's turbo or custom blocks are all behind it (the game loaded them before the "
                         "capture): only its ROM blocks go on the disk.");
  }
  if (plan.other_rom_calls > 0) {
    plan.notes.push_back("It also calls other parts of the ROM's tape loader (" + std::to_string(plan.other_rom_calls) +
                         "): those loads won't come from the disk.");
  }

  // the virtual tape, and where the tape was when the game was captured
  p.patched = s;
  const int first_free = snapshot_disk_first_free(s);
  p.layout_first_free = first_free;
  p.tape = lay_out_tape(tape, first_free, options.three_and_a_half);
  if (!p.tape.ok) {
    plan.notes.push_back(p.tape.why);
    return p;
  }
  int rom_start = 0;
  const int position = options.tape_block + tape_block_offset;
  if (position > 0 && position < static_cast<int>(tape.rom_index.size())) {
    for (int i = position; i < static_cast<int>(tape.rom_index.size()); ++i) {
      if (tape.rom_index[static_cast<std::size_t>(i)] >= 0) {
        rom_start = tape.rom_index[static_cast<std::size_t>(i)];
        break;
      }
    }
  }
  auto start = p.tape.block_at[static_cast<std::size_t>(rom_start)];
  plan.disks = options.three_and_a_half ? 1 : static_cast<int>(p.tape.sides.size());

  // where the routine goes: the longest run of one value in bank 2, else bank 5 (past the screen),
  // clear of the stack
  std::uint8_t p1ffd = 0;
  if (s.is_128()) {
    p1ffd = static_cast<std::uint8_t>(s.port_1ffd ? (*s.port_1ffd & 0x16) : ((s.port_7ffd & 0x10) != 0 ? 0x04 : 0x00));
  } else {
    p1ffd = 0x04;
  }
  const auto targets = load_targets(s, p.calls, tape);
  const auto longest = [&](int bank, int from) {
    const auto& d = p.patched.banks[static_cast<std::size_t>(bank)];
    std::pair<int, int> best{-1, 0};
    if (!d) {
      return best;
    }
    const int base = bank == 5 ? 0x4000 : 0x8000;
    for (int i = from; i < kBank;) {
      if (targets[static_cast<std::size_t>(base + i)]) {
        ++i;
        continue;
      }
      int j = i;
      while (j < kBank && (*d)[static_cast<std::size_t>(j)] == (*d)[static_cast<std::size_t>(i)] &&
             !targets[static_cast<std::size_t>(base + j)]) {
        ++j;
      }
      int a0 = base + i;
      int a1 = base + j;
      // keep clear of the stack: 512 bytes below SP, 64 above
      const int sp = stack_top(s.sp);
      if (a0 < sp + 64 && sp - 512 < a1) {
        if (sp - 512 - a0 >= a1 - (sp + 64)) {
          a1 = sp - 512;
        } else {
          a0 = sp + 64;
        }
      }
      if (a1 - a0 > best.second) {
        best = {a0, a1 - a0};
      }
      i = j;
    }
    return best;
  };
  const int in_place_size = static_cast<int>(assemble(0x8000, p.tape, start, p1ffd, std::nullopt).code.size());
  const int copied_size = static_cast<int>(assemble(0x4000, p.tape, start, p1ffd, std::pair{0x8000, 0x9000}).code.size());
  const auto in2 = longest(2, 0);
  const auto in5 = longest(5, 0x1B00);
  std::optional<std::pair<int, int>> spots;
  int origin = -1;
  if (in2.second >= in_place_size + 64) {
    origin = in2.first + (in2.second - in_place_size) / 2;
  } else if (in5.second >= copied_size + 64) {
    origin = in5.first + (in5.second - copied_size) / 2;
    // the byte loop's two places in bank 2, away from the stack
    std::vector<int> places;
    for (const int at : {0x8040, 0x9800, 0xA800, 0xBF00}) {
      if (std::abs(at - stack_top(s.sp)) > 0x200) {
        places.push_back(at);
      }
    }
    spots = std::pair{places.front(), places.back()};  // far apart: a long read can't cover both
  }
  // banked: the routine in a bank the game leaves empty, a small part resident. Only for a 128K
  // capture whose paging is free, of a game that uses no bank beyond the 48K's (4 and 6 unused, and
  // 3 or 1, which takes the routine: uncontended on the +3). Captured on a +3, its RAM disk has them.
  std::optional<Banked> banked;
  int banked_bank = -1;
  if (origin < 0 && s.is_128() && (s.port_7ffd & 0x20) == 0) {
    // unused: one value throughout (0, or &E5 where the +3's empty RAM disk is)
    const auto empty = [&](int b) {
      const auto& d = s.banks[static_cast<std::size_t>(b)];
      return !d || d->empty() || std::ranges::all_of(*d, [&](std::uint8_t x) { return x == d->front(); });
    };
    banked_bank = empty(3) ? 3 : empty(1) ? 1 : -1;
    if (banked_bank >= 0 && empty(4) && empty(6)) {
      Banked probe;
      probe.resident = 0x8000;
      resident_part(probe, 0xC000);
      // bank 2 first (bank 5's free-looking stretches are often BASIC's and the game's workspace),
      // near a stretch's end (a game's variables tend to sit at the start of a zeroed area)
      const auto& room = in2.second >= probe.size + 32 ? in2 : in5;
      if (room.second >= probe.size + 32) {
        Banked b;
        b.resident = room.first + room.second - probe.size - 16;
        b.game_7ffd = s.port_7ffd;
        b.routine_7ffd = static_cast<std::uint8_t>((s.port_7ffd & 0xF8) | banked_bank);
        resident_part(b, 0xC000);  // its addresses
        banked = b;
      }
    }
  }
  if (origin < 0 && !banked) {
    plan.notes.push_back("No room in the game's memory for the disk routine (about " + std::to_string(copied_size) +
                         " bytes of one value in banks 2 or 5, away from where its later loads go).");
    return p;
  }
  if (banked) {
    // the routine's bank goes on the disk too: the virtual tape starts after it
    auto probe = s;
    probe.banks[static_cast<std::size_t>(banked_bank)] = std::vector<std::uint8_t>(kBank, 0);
    (*probe.banks[static_cast<std::size_t>(banked_bank)])[0] = 1;
    p.layout_first_free = snapshot_disk_first_free(probe);
    p.tape = lay_out_tape(tape, p.layout_first_free, options.three_and_a_half);
    if (!p.tape.ok) {
      plan.notes.push_back(p.tape.why);
      return p;
    }
    start = p.tape.block_at[static_cast<std::size_t>(rom_start)];
    spots.reset();  // the byte loop runs in the resident part
    origin = 0xC000;
  }
  const auto routine = assemble(origin, p.tape, start, p1ffd, spots, banked ? &*banked : nullptr);
  int entry = routine.entry;
  int entry_inside = routine.entry_inside;
  if (banked) {
    if (routine.code.size() > static_cast<std::size_t>(kBank)) {
      plan.notes.push_back("The disk routine is too big for a bank.");
      return p;
    }
    // the routine into its bank, the resident part into the game's memory
    p.patched.banks[static_cast<std::size_t>(banked_bank)] = std::vector<std::uint8_t>(kBank, 0);
    std::ranges::copy(routine.code, p.patched.banks[static_cast<std::size_t>(banked_bank)]->begin());
    const auto resident = resident_part(*banked, routine.entry);
    for (std::size_t i = 0; i < resident.size(); ++i) {
      const int address = banked->resident + static_cast<int>(i);
      const int bank = address < 0x8000 ? 5 : 2;
      (*p.patched.banks[static_cast<std::size_t>(bank)])[static_cast<std::size_t>(address & 0x3FFF)] = resident[i];
    }
    entry = banked->entry;
    entry_inside = banked->entry_inside;
    plan.routine_address = banked->resident;
    plan.notes.push_back("The game has no room for the disk routine, so it goes in bank " + std::to_string(banked_bank) +
                         " (which the game leaves empty), with " + std::to_string(banked->size) +
                         " bytes of it in the game's memory.");
  } else {
    plan.routine_address = origin;
    // into the game's memory
    for (std::size_t i = 0; i < routine.code.size(); ++i) {
      const int address = origin + static_cast<int>(i);
      const int bank = address < 0x8000 ? 5 : 2;
      (*p.patched.banks[static_cast<std::size_t>(bank)])[static_cast<std::size_t>(address & 0x3FFF)] = routine.code[i];
    }
  }
  // every call pointed at it
  for (const auto& c : p.calls) {
    auto& d = *p.patched.banks[static_cast<std::size_t>(c.bank)];
    const int target = c.inside ? entry_inside : entry;
    d[static_cast<std::size_t>(c.offset + 1)] = static_cast<std::uint8_t>(target & 0xFF);
    d[static_cast<std::size_t>(c.offset + 2)] = static_cast<std::uint8_t>(target >> 8);
  }
  // and the calls in code still to load
  if (const int in_blocks = patch_block_calls(tape.blocks, entry, entry_inside); in_blocks > 0) {
    auto relaid = lay_out_tape(tape, p.layout_first_free, options.three_and_a_half);
    if (!relaid.ok || relaid.block_at != p.tape.block_at) {
      plan.notes.push_back("The tape could not be laid out again with its later calls redirected.");
      return p;
    }
    p.tape = std::move(relaid);
    plan.notes.push_back(std::to_string(in_blocks) + " more call" + (in_blocks == 1 ? "" : "s") +
                         " in code the game loads later, redirected too.");
  }
  const auto base = plan_snapshot_disk(p.patched);
  if (!base.possible) {
    plan.notes.insert(plan.notes.end(), base.notes.begin(), base.notes.end());
    return p;
  }
  plan.notes.push_back(options.three_and_a_half
                           ? "One disk for a 3.5\" drive (the +3's 3.5\" drive option)."
                           : (plan.disks == 1 ? "One 3\" disk side."
                                              : "On " + std::to_string(plan.disks) +
                                                    " sides of 3\" disks: when the game wants another side, it "
                                                    "flashes the border (side 1 blue, 2 red, 3 magenta, 4 green)."));
  plan.possible = true;
  return p;
}

} // namespace

MultiloadPlan plan_multiload(const Snapshot& snapshot, std::span<const std::uint8_t> tape,
                             const MultiloadOptions& options) {
  return prepare(snapshot, tape, options).plan;
}

std::vector<std::vector<std::uint8_t>> make_multiload_disks(const Snapshot& snapshot, std::span<const std::uint8_t> tape,
                                                            const MultiloadOptions& options) {
  auto p = prepare(snapshot, tape, options);
  if (!p.plan.possible) {
    throw std::runtime_error(p.plan.notes.empty() ? "this game can't be put on disk" : p.plan.notes.back());
  }
  std::vector<std::vector<std::uint8_t>> disks;
  using devices::plus3dos::File;
  using devices::plus3dos::FileType;
  // each side's +3DOS part: its label, then its first stretch, as TAPEn
  const auto tape_file = [&](int side) {
    std::vector<std::uint8_t> data = label_sector(side);
    for (const auto& e : p.tape.extents) {
      if (e.side == side && !e.raw) {
        data.insert(data.end(), e.data.begin(), e.data.end());
      }
    }
    return File{"TAPE" + std::to_string(side), FileType::Code, data, 0, 0, false};
  };
  SnapshotDiskExtras extras;
  extras.loading_screen = options.loading_screen;
  const bool side1_file = std::ranges::any_of(p.tape.extents, [](const Extent& e) { return e.side == 1 && !e.raw; });
  if (side1_file) {
    extras.files.push_back(tape_file(1));
  }
  if (options.three_and_a_half) {
    extras.geometry = {80, 2};
    for (std::size_t i = 0; i < p.tape.extents.size(); ++i) {
      const auto& e = p.tape.extents[i];
      if (!e.raw) {
        continue;
      }
      auto data = e.data;
      if (!side1_file && i == 0) {
        auto label = label_sector(1);
        data.insert(data.begin(), label.begin(), label.end());
      }
      extras.raw.push_back({e.head, e.raw_cylinder, data});
    }
  }
  disks.push_back(make_snapshot_disk(p.patched, extras));
  for (int side = 2; side <= static_cast<int>(p.tape.sides.size()) && !options.three_and_a_half; ++side) {
    disks.push_back(devices::plus3dos::make_disk({tape_file(side)}));
  }
  return disks;
}

} // namespace vitrine::cores::zx
