// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Kevin Thacker's self-checking FDC suites (the Arnold test distribution), in their Spectrum +3
// builds, run on Vitrine's +3. The program is read off its spec_fdctest.dsk (CP/M files, which +3
// BASIC will not LOAD) into &8000 from +3 BASIC, patched for the bugs below, and started; the menus
// are answered as a +3 is built (NEC D765AC-2, one 40-track single-sided 3" drive as A). Every test's
// results come from the suite itself: the runner's JP (HL) gives the test (its name at IX), and its
// simple_results routine is given the got/expected pairs (IX, BC). The screen is read with the
// suite's own 4x8 font (64 columns), to answer the menus.
//
// The Spectrum builds have never been run through; real hardware would hit their bugs too, so they
// are patched in memory (each is described where it is done): the text library's scc2 call, a
// wait_key that cannot return a key (answered here instead), an IM 2 table the suite clears, a result
// buffer under the stack, a runner that recurses, and a test table with no end. Tests the author has
// since retired (commented out of the .asm) and the few that cannot run on a +3 at all are skipped.
// docs/fdc-suites.md has the results.
//
// Local and hidden: the disks are not ours to commit (tests/data/local/fdc_suites/<suite>/ holds each
// suite's spec_fdctest.dsk and fdctest.asm, with the suite's font.bin beside them), and a suite takes
// minutes. Run with: vitrine_tests "[fdcsuite]" (VITRINE_FDC_SUITE picks one, VITRINE_FDC_FRAMES the
// budget, VITRINE_FDC_TRACE=1 logs jumps out of the program and the loop it stalls in; results are
// written to tests/data/local/fdc_suites/results/; VITRINE_FDC_DUMP=<file> saves the Z80's 64K at the first
// results).

#include "cores/registry.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"
#include "host/state/codec.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

// A blank 40-track single-sided EDSK: every track unformatted (a track size of 0).
std::vector<std::uint8_t> blank_edsk(int tracks) {
  std::vector<std::uint8_t> d(256, 0);
  const std::string magic = "EXTENDED CPC DSK File\r\nDisk-Info\r\n";
  std::copy(magic.begin(), magic.end(), d.begin());
  const std::string creator = "Vitrine";
  std::copy(creator.begin(), creator.end(), d.begin() + 0x22);
  d[0x30] = static_cast<std::uint8_t>(tracks);
  d[0x31] = 1;
  return d;
}

const std::filesystem::path kRoot = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/fdc_suites";

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// The suite's 4x8 font: 91 glyphs from ' ', each row in the top nibble.
struct Font {
  std::map<std::uint32_t, char> glyphs;
  explicit Font(const std::vector<std::uint8_t>& bin) {
    for (std::size_t g = 0; g * 8 + 8 <= bin.size(); ++g) {
      std::uint32_t key = 0;
      for (int row = 0; row < 8; ++row) {
        key = (key << 4) | ((bin[g * 8 + static_cast<std::size_t>(row)] >> 4) & 0x0F);
      }
      glyphs.emplace(key, static_cast<char>(' ' + g));
    }
  }
};

// The screen as 24 lines of 64 characters.
std::string screen_text(emu::MemoryDomain& bus, const Font& font) {
  std::string out;
  for (int row = 0; row < 24; ++row) {
    std::string line;
    for (int col = 0; col < 64; ++col) {
      std::uint32_t key = 0;
      for (int py = 0; py < 8; ++py) {
        const int y = row * 8 + py;
        const int address = 0x4000 | ((y & 0xC0) << 5) | ((y & 0x07) << 8) | ((y & 0x38) << 2) | (col >> 1);
        const auto b = bus.peek(static_cast<std::uint64_t>(address));
        key = (key << 4) | (((col & 1) == 0 ? (b >> 4) : b) & 0x0F);
      }
      const auto it = font.glyphs.find(key);
      line += it != font.glyphs.end() ? it->second : '?';
    }
    while (!line.empty() && line.back() == ' ') {
      line.pop_back();
    }
    out += line + "\n";
  }
  return out;
}

// The font draws a few glyphs alike (o and a; D, O and 0; B and 8; R and A; brackets), whichever its table has first wins: text
// is folded to one of each before it is matched.
std::string fold(std::string t) {
  for (auto& c : t) {
    switch (c) {
    case 'o': c = 'a'; break;
    case 'D':
    case 'O': c = '0'; break;
    case 'B': c = '8'; break;
    case 'R': c = 'A'; break;
    case '[': c = '('; break;
    case 'J':
    case ']': c = ')'; break;
    default: break;
    }
  }
  return t;
}

// A file off a +3 (CP/M) disk: 1K blocks from track 1, a 64-entry directory in blocks 0-1. The
// suites' disks were written by a CP/M tool, so their files have no +3DOS header.
std::vector<std::uint8_t> cpm_file(const std::vector<std::uint8_t>& image, const std::string& name) {
  const auto dsk = devices::parse_cpc_dsk(image);
  const auto sector = [&](int track, int id) -> const std::vector<std::uint8_t>* {
    for (const auto& t : dsk.tracks) {
      if (t.cylinder == track && t.side == 0) {
        for (const auto& sec : t.sectors) {
          if (sec.r == id) {
            return &sec.data;
          }
        }
      }
    }
    return nullptr;
  };
  // logical 512-byte sector n of the data area: track 1 + n / 9, id n % 9 + 1
  const auto logical = [&](int n) { return sector(1 + n / 9, n % 9 + 1); };
  std::vector<std::pair<int, std::vector<std::uint8_t>>> extents;  // (extent number, its bytes)
  for (int ds = 0; ds < 4; ++ds) {  // the directory: 2K
    const auto* d = logical(ds);
    REQUIRE(d != nullptr);
    for (std::size_t e = 0; e + 32 <= d->size(); e += 32) {
      if ((*d)[e] == 0xE5) {
        continue;
      }
      std::string entry;
      for (int k = 1; k <= 8; ++k) {
        entry += static_cast<char>((*d)[e + static_cast<std::size_t>(k)] & 0x7F);
      }
      while (!entry.empty() && entry.back() == ' ') {
        entry.pop_back();
      }
      if (entry != name) {
        continue;
      }
      const int ex = (*d)[e + 12] + 32 * (*d)[e + 14];
      const int records = (*d)[e + 15];
      std::vector<std::uint8_t> bytes;
      for (int k = 16; k < 32; ++k) {
        const int block = (*d)[e + static_cast<std::size_t>(k)];
        if (block == 0) {
          continue;
        }
        for (int half = 0; half < 2; ++half) {
          const auto* data = logical(block * 2 + half);
          REQUIRE(data != nullptr);
          bytes.insert(bytes.end(), data->begin(), data->end());
        }
      }
      bytes.resize(std::min<std::size_t>(bytes.size(), static_cast<std::size_t>(records) * 128));
      extents.emplace_back(ex, std::move(bytes));
    }
  }
  std::sort(extents.begin(), extents.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
  std::vector<std::uint8_t> out;
  for (const auto& [ex, bytes] : extents) {
    out.insert(out.end(), bytes.begin(), bytes.end());
  }
  if (out.size() >= 128 && std::equal(out.begin(), out.begin() + 8, "PLUS3DOS")) {
    out.erase(out.begin(), out.begin() + 128);  // a header after all
  }
  return out;
}

// The tests the suite's author has retired: commented out of the newer .asm beside the disk
// (;;DEFINE_TEST "name",...) with no live DEFINE_TEST of the same name.
std::vector<std::string> retired_tests(const std::filesystem::path& asm_path) {
  std::vector<std::string> live, retired;
  std::ifstream in(asm_path);
  std::string line;
  while (std::getline(in, line)) {
    const auto at = line.find("DEFINE_TEST");
    const auto q1 = at == std::string::npos ? at : line.find('"', at);
    const auto q2 = q1 == std::string::npos ? q1 : line.find('"', q1 + 1);
    if (q2 == std::string::npos) {
      continue;
    }
    const auto lead = line.substr(0, at);
    const bool commented = lead.find(';') != std::string::npos;
    if (!commented && lead.find_first_not_of(" \t") != std::string::npos) {
      continue;  // not a table line
    }
    (commented ? retired : live).push_back(line.substr(q1 + 1, q2 - q1 - 1));
  }
  std::erase_if(retired, [&](const std::string& n) { return std::find(live.begin(), live.end(), n) != live.end(); });
  return retired;
}

struct SuiteResult {
  int pass = 0, fail = 0, skipped = 0;
  bool done = false;
  std::vector<std::string> log;
};

SuiteResult run_suite(const std::string& suite, int max_frames) {
  SuiteResult res;
  const auto dir = kRoot / suite;
  const auto* f = cores::find_core("zxspectrum");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("machine", std::string("ZXSpectrum128Plus3"));
  host::Session s(*f, sync, emu::SettingsValues(f->settings_schema()), o);
  // The test disc is a blank one, as the suites expect: they format the tracks they use (format_test_disk)
  // and read the others as unformatted ("read id (formatted unformatted)"). The program is read off its own
  // disk image below, so that disc never needs to be in the drive.
  s.insert_media(1, blank_edsk(40), "blank.dsk");
  const Font font(read_file(kRoot / "font.bin"));
  auto* bus = s.core().service<emu::MemoryDomains>()->find("System Bus");
  auto* debug = s.core().service<emu::Debuggable>();
  auto* hooks = s.core().service<emu::ExecHooks>();
  REQUIRE(bus != nullptr);
  REQUIRE(debug != nullptr);
  REQUIRE(hooks != nullptr);
  const auto reg = [&](const char* n) -> int {
    for (const auto& r : debug->registers()) {
      if (r.name == n) {
        return static_cast<int>(r.value);
      }
    }
    return 0;
  };
  const auto idle = s.make_input();
  const auto press = [&](const char* key) {
    auto in = s.make_input();
    for (std::size_t i = 0; i < s.controller().buttons().size(); ++i) {
      if (s.controller().buttons()[i].name == key) {
        in.set_pressed(i, true);
      }
    }
    for (int i = 0; i < 4; ++i) {
      s.run_frame(in);
    }
    for (int i = 0; i < 6; ++i) {
      s.run_frame(idle);
    }
    res.log.push_back(std::string("KEY ") + key);
  };
  for (int i = 0; i < 150; ++i) {
    s.run_frame(idle);
  }
  // The disks' files have no +3DOS headers (a CP/M tool wrote them), so +3 BASIC can't LOAD them:
  // +3 BASIC is entered, then the suite goes straight into RAM at &8000 (its org) and the CPU there,
  // at an instruction boundary, with the stack below it (as CLEAR 32767 leaves it).
  press("Key Down Cursor");
  press("Key Return");
  for (int i = 0; i < 100; ++i) {
    s.run_frame(idle);
  }
  {
    auto code = cpm_file(read_file(dir / "spec_fdctest.dsk"), "FDCTEST");
    REQUIRE(code.size() > 1000);
    // A bug in the suites' Spectrum text library (lib/spec/writetext.asm): refresh_coords pushes HL, DE
    // and BC, then calls scc2, a label inside set_char_coords after that routine's own pushes, so
    // scc2's pops take the return address and its RET goes to the caller's HL (a screen address) and
    // runs whatever is there. The call is sent to set_char_coords itself, which pushes for itself and
    // stores the same coordinates again.
    int patched = 0;
    for (std::size_t i = 0; i + 11 < code.size(); ++i) {
      // set_char_coords: PUSH BC : PUSH DE : PUSH HL : LD A,H : LD (x),A : LD A,L : LD (y),A
      if (code[i] == 0xC5 && code[i + 1] == 0xD5 && code[i + 2] == 0xE5 && code[i + 3] == 0x7C &&
          code[i + 4] == 0x32 && code[i + 7] == 0x7D && code[i + 8] == 0x32) {
        const auto at = static_cast<int>(0x8000 + i);
        const auto scc2 = at + 11;
        for (std::size_t k = 0; k + 2 < code.size(); ++k) {
          if (code[k] == 0xCD && code[k + 1] == (scc2 & 0xFF) && code[k + 2] == (scc2 >> 8)) {
            code[k + 1] = static_cast<std::uint8_t>(at & 0xFF);
            code[k + 2] = static_cast<std::uint8_t>(at >> 8);
            ++patched;
          }
        }
        break;
      }
    }
    res.log.push_back("PATCHED " + std::to_string(patched) + " call(s) to scc2");
    // A second: init (lib/spec/init.asm) puts the IM 2 vector table at &FDFD-&FEFF and its JP at &FEFE,
    // but the Spectrum build's buffers run from &DF9A to &FF99, and the suite clears them before the
    // tests, so the next interrupt vectors to &0000 and resets the machine. The table is moved to
    // &5C00-&5D00 (I = &5C, the JP at &5D5D), over 48K BASIC's system variables, which nothing here
    // uses (the suite's own +3 copy of port &1FFD is at &5B67): an interrupt then costs a few
    // contended T-states more than it would have, and nothing else changes.
    // LD HL,&FDFD : LD E,L : LD D,H : LD (HL),&FE ... LD A,&FD : LD I,A : LD A,&C3 : LD (&FEFE),A :
    // LD HL,int_handler : LD (&FEFF),HL
    const std::vector<int> init_pattern = {0x21, 0xFD, 0xFD, 0x5D, 0x54, 0x36, 0xFE, 0x13, 0x01, 0x01, 0x01,
                                           0xED, 0xB0, 0x3E, 0xFD, 0xED, 0x47, 0x3E, 0xC3, 0x32, 0xFE, 0xFE,
                                           0x21, -1,   -1,   0x22, 0xFF, 0xFE};
    bool moved = false;
    for (std::size_t i = 0; i + init_pattern.size() < code.size() && !moved; ++i) {
      bool match = true;
      for (std::size_t k = 0; k < init_pattern.size() && match; ++k) {
        match = init_pattern[k] < 0 || code[i + k] == init_pattern[k];
      }
      if (match) {
        code[i + 1] = 0x00;  // LD HL,&5C00
        code[i + 2] = 0x5C;
        code[i + 6] = 0x5D;  // LD (HL),&5D
        code[i + 14] = 0x5C;  // LD A,&5C : LD I,A
        code[i + 20] = 0x5D;  // LD (&5D5D),A
        code[i + 21] = 0x5D;
        code[i + 26] = 0x5E;  // LD (&5D5E),HL
        code[i + 27] = 0x5D;
        moved = true;
      }
    }
    REQUIRE(moved);
    // A third: result_buffer is the first thing after the program (&FF9A in fdc_read's build), so a
    // test with many results (9 x 16 for the ready-change tests) writes up into the stack (SP starts at
    // &0000) and its return address goes. Every LD IX,result_buffer (by far the commonest LD IX,nn) is
    // sent to &5E00 instead, in bank 5, with room to &7FFF (8.5K): results are only stored in the
    // result phase, where nothing is timed.
    std::map<int, int> ix_targets;
    for (std::size_t i = 0; i + 3 < code.size(); ++i) {
      if (code[i] == 0xDD && code[i + 1] == 0x21) {
        ++ix_targets[code[i + 2] | (code[i + 3] << 8)];
      }
    }
    REQUIRE(!ix_targets.empty());
    const int result_buffer =
        std::max_element(ix_targets.begin(), ix_targets.end(), [](const auto& x, const auto& y) {
          return x.second < y.second;
        })->first;
    // (and LD IX,result_buffer+n, which a few tests use for a second table)
    for (std::size_t i = 0; i + 3 < code.size(); ++i) {
      const int target = code[i + 2] | (code[i + 3] << 8);
      if (code[i] == 0xDD && code[i + 1] == 0x21 && target >= result_buffer && target < result_buffer + 0x100) {
        const int to = 0x5E00 + target - result_buffer;
        code[i + 2] = static_cast<std::uint8_t>(to & 0xFF);
        code[i + 3] = static_cast<std::uint8_t>(to >> 8);
      }
    }
    res.log.push_back("MOVED " + std::to_string(ix_targets[result_buffer]) + " LD IX," +
                      std::to_string(result_buffer) + " to &5E00");
    // A fourth (lib/test.asm): run_all_tests ends each test with JR run_tests, not JR run_all_tests, so
    // every test calls run_all_tests once more and the stack sinks two bytes a test; some fifty tests
    // in, it is down in the data buffer below &FF9A and a read overwrites a return address. The JR is
    // sent to run_all_tests (LD A,(IX+0) : OR A : RET Z), as the loop means.
    // ... CALL jphl : POP IX : JR run_tests : jphl: JP (HL)
    bool looped = false;
    for (std::size_t i = 0; i + 8 < code.size() && !looped; ++i) {
      if (code[i] == 0xCD && code[i + 3] == 0xDD && code[i + 4] == 0xE1 && code[i + 5] == 0x18 && code[i + 7] == 0xE9 &&
          (code[i + 1] | (code[i + 2] << 8)) == static_cast<int>(0x8000 + i + 7)) {
        for (std::size_t k = i; k-- > 0 && i - k < 120;) {
          if (code[k] == 0xDD && code[k + 1] == 0x7E && code[k + 2] == 0x00 && code[k + 3] == 0xB7 && code[k + 4] == 0xC8) {
            code[i + 6] = static_cast<std::uint8_t>(static_cast<int>(k) - static_cast<int>(i + 7));
            looped = true;
            break;
          }
        }
      }
    }
    REQUIRE(looped);
    for (std::size_t i = 0; i < code.size() && 0x8000 + i < 0x10000; ++i) {
      bus->poke(0x8000 + i, code[i]);
    }
    bool sent = false;
    hooks->set_exec_hook([&](std::uint64_t pc) {
      if (!sent && (pc < 0x38 || pc > 0x52)) {
        debug->set_register("SP", 0x7FF0);
        debug->set_register("PC", 0x8000);
        sent = true;
      }
    });
    for (int i = 0; i < 2 && !sent; ++i) {
      s.run_frame(idle);
    }
    hooks->set_exec_hook({});
    REQUIRE(sent);
    res.log.push_back("LOADED " + std::to_string(code.size()) + " bytes at &8000");
  }

  // The suite's Spectrum wait_key (lib/spec/keyfn.asm) returns the keyboard matrix ORed together, not a
  // character, so no menu can ever take its answer from a key press (choose_num compares with '1'...).
  // wait_key is answered instead: at its entry the CPU returns from it with A holding the answer's
  // character, chosen by what is on the screen. The menus are answered as a +3 is built.
  const std::vector<std::pair<std::string, char>> answers = {
      {"choose FDC", '2'},                // NEC D765AC-2
      {"DACK wiring", '1'},               // through a resistor, as on the 6128 the suites were made on
      {"Interface configuration", '1'},   // two drives max: unit 2 is drive A again
      {"multiple drives", 'N'},
      {"Choose drive (0", '0'},
      {"drive type", '1'},                // 40 track single sided
      {"ready->not ready", '1'},          // slow (a 3" drive)
  };
  std::string ram(0x10000, '\0');
  for (int a = 0x8000; a < 0x10000; ++a) {
    ram[static_cast<std::size_t>(a)] = static_cast<char>(bus->peek(static_cast<std::uint64_t>(a)));
  }
  const auto byte_at = [&](int i) { return static_cast<std::uint8_t>(ram[static_cast<std::size_t>(i & 0xFFFF)]); };
  // wait_key: PUSH BC : PUSH HL : PUSH DE : HALT : CALL readkeys : CALL is_key_pressed : JR Z,-9
  int wait_key = -1;
  // do_results ends POP BC : EI : LD IX,result_buffer : JP simple_results
  int simple_results = -1;
  for (int i = 0x8000; i + 12 < 0x10000; ++i) {
    if (wait_key < 0 && byte_at(i) == 0xC5 && byte_at(i + 1) == 0xE5 && byte_at(i + 2) == 0xD5 &&
        byte_at(i + 3) == 0x76 && byte_at(i + 4) == 0xCD && byte_at(i + 7) == 0xCD && byte_at(i + 10) == 0x28 &&
        byte_at(i + 11) == 0xF7) {
      wait_key = i;
    }
    if (simple_results < 0 && byte_at(i) == 0xC1 && byte_at(i + 1) == 0xFB && byte_at(i + 2) == 0xDD &&
        byte_at(i + 3) == 0x21 && byte_at(i + 6) == 0xC3) {
      simple_results = byte_at(i + 7) | (byte_at(i + 8) << 8);
    }
  }
  REQUIRE(wait_key >= 0);
  REQUIRE(simple_results >= 0);
  // run_all_tests (lib/test.asm) calls jphl (JP (HL)) to start each test with IX still on the test's
  // table entry, its name first: CALL jphl : POP IX : JR run_tests : jphl: JP (HL). The disks' builds
  // are older than the .asm beside them, so the names are taken from the running table.
  int jphl = -1;
  for (int i = 0x8000; i + 8 < 0x10000 && jphl < 0; ++i) {
    if (byte_at(i) == 0xCD && byte_at(i + 3) == 0xDD && byte_at(i + 4) == 0xE1 && byte_at(i + 5) == 0x18 &&
        byte_at(i + 7) == 0xE9 && (byte_at(i + 1) | (byte_at(i + 2) << 8)) == i + 7) {
      jphl = i + 7;
    }
  }
  REQUIRE(jphl >= 0);
  res.log.push_back("HOOKS: wait_key at " + std::to_string(wait_key) + ", simple_results at " +
                    std::to_string(simple_results) + ", jphl at " + std::to_string(jphl));
  const auto retired = retired_tests(dir / "fdctest.asm");
  std::string current = "?";
  int waits = 0;
  int prev_pc = 0x8000;
  int jumps = 0;
  int watch = -1;
  int watched = 0;
  int watch_logs = 0;
  std::size_t ring_at = 0;
  const bool trace = std::getenv("VITRINE_FDC_TRACE") != nullptr;
  // VITRINE_FDC_DUMP=<file>: the 64K the Z80 sees, at the first results, to read the suite's library code
  // (its source isn't in the distribution)
  const char* dump_to = std::getenv("VITRINE_FDC_DUMP");
  bool dumped = false;
  std::vector<int> ring(trace ? 6000000 : 1);
  int dump_next = 0;
  hooks->set_exec_hook([&](std::uint64_t pc) {
    if (dump_next > 0) {
      --dump_next;
      std::ostringstream line;
      line << std::hex << "  STEP PC=" << pc << " A=" << reg("A") << " F=" << reg("F") << " BC=" << reg("BC")
        << " HL=" << reg("HL");
      res.log.push_back(line.str());
    }
    if (trace && current != "?" && pc != 0x5D5D && pc < 0x8000 && prev_pc >= 0x8000 && jumps < 40) {
      ++jumps;
      res.log.push_back("JUMP " + std::to_string(prev_pc) + " -> " + std::to_string(pc) + " SP=" +
                        std::to_string(reg("SP")));
      if (jumps == 1) {
        std::ostringstream line;
        for (std::size_t k = 0; k < ring.size(); ++k) {
          line << std::hex << ring[(ring_at + k) % ring.size()] << ' ';
        }
        res.log.push_back("  PCs before: " + line.str());
      }
    }
    if (trace) {
      ring[ring_at++ % ring.size()] = static_cast<int>(pc);
      if (watch >= 0) {
        const int v = bus->peek(static_cast<std::uint64_t>(watch)) | (bus->peek(static_cast<std::uint64_t>(watch + 1)) << 8);
        if (v != watched && watch_logs < 20) {
          ++watch_logs;
          res.log.push_back("WATCH " + std::to_string(watch) + " " + std::to_string(watched) + " -> " +
                            std::to_string(v) + " before PC=" + std::to_string(pc) + " after PC=" +
                            std::to_string(prev_pc) + " SP=" + std::to_string(reg("SP")));
          watched = v;
        }
      }
    }
    prev_pc = static_cast<int>(pc);
    if (static_cast<int>(pc) == jphl) {
      watch = reg("SP") + 2;  // the table position run_all_tests pushed
      watch_logs = 0;
      watched = bus->peek(static_cast<std::uint64_t>(watch)) | (bus->peek(static_cast<std::uint64_t>(watch + 1)) << 8);
      current.clear();
      for (int a = reg("IX"); current.size() < 100; ++a) {
        const auto c = bus->peek(static_cast<std::uint64_t>(a & 0xFFFF));
        if (c == 0) {
          break;
        }
        current += static_cast<char>(c);
      }
      // A seventh: fdctest3 ends its table with END_TESTS, which is not the end macro
      // (DEFINE_END_TEST), so the assembler made it a label and wrote no end marker: after the last
      // test the runner takes the format tables that follow for a test and jumps into them. An entry
      // that is not a printable name with an address in the program (or 0, a message) is the end:
      // run_all_tests is left as its RET Z would (the call to jphl and the table position it pushed
      // are dropped, then its own return).
      const int hl = reg("HL");
      const bool printable = !current.empty() && std::all_of(current.begin(), current.end(), [](char c) {
        return c >= 0x20 && c < 0x7F;
      });
      if (!printable || (hl != 0 && hl < 0x8000)) {
        res.log.push_back("TABLE END (no end marker)");
        const int sp = (reg("SP") + 4) & 0xFFFF;
        debug->set_register("PC", bus->peek(static_cast<std::uint64_t>(sp)) |
                                      (bus->peek(static_cast<std::uint64_t>((sp + 1) & 0xFFFF)) << 8));
        debug->set_register("SP", static_cast<std::uint64_t>((sp + 2) & 0xFFFF));
        return;
      }
      res.log.push_back("TEST " + current);
      // The disks' builds still run tests the author has since retired, and some cannot work on a
      // Spectrum: "write data (overrun)" compares 18 x 512 pairs, 18K, which runs past &FFFF on a real
      // +3 too, and "seek (command during seek)" hangs. They are skipped as a message is.
      // And tests that cannot run on a +3 at all.
      static const std::map<std::string, std::string> cannot = {
          // copies an 8K track into its results as got/expected pairs: 16K, past the end of memory
          {"read track (MFM)", "results too big for a Spectrum"},
          // 2048 reads of 8 results each, as pairs: 32K
          {"read data overrun (multi sector)", "results too big for a Spectrum"},
          {"write data overrun (multi sector)", "results too big for a Spectrum"},
          // CALL common_read_data (which ends JP fdc_result_phase), then CALL fdc_result_phase again:
          // the second waits for a result phase that never comes, on any machine
          {"format (all GPL)", "reads the result phase twice, so hangs on any machine"},
      };
      const bool is_retired = std::find(retired.begin(), retired.end(), current) != retired.end();
      const auto why = cannot.find(current);
      const bool skip = is_retired || why != cannot.end();
      if (skip) {
        res.log.push_back("SKIPPED (" + (is_retired ? std::string("retired by the author") : why->second) + ")");
        ++res.skipped;
      }
      if (reg("HL") == 0 || skip) {
        // a DEFINE_MESSAGE line (address 0): only a heading, which JP (HL) would take to &0000 and a
        // reset; the call returns instead
        res.log.push_back("MESSAGE " + current);
        const int sp = reg("SP");
        debug->set_register("PC", bus->peek(static_cast<std::uint64_t>(sp)) |
                                      (bus->peek(static_cast<std::uint64_t>((sp + 1) & 0xFFFF)) << 8));
        debug->set_register("SP", static_cast<std::uint64_t>((sp + 2) & 0xFFFF));
      }
    } else if (static_cast<int>(pc) == wait_key) {
      const auto text = fold(screen_text(*bus, font));
      char answer = ' ';
      for (const auto& [prompt, key] : answers) {
        if (text.find(fold(prompt)) != std::string::npos) {
          answer = key;
        }
      }
      ++waits;
      // fdc_wp: "Please WRITE PROTECT disc", once its test disk is formatted - the tab, as by hand
      if (text.find(fold("Please WRITE PROTECT disc")) != std::string::npos) {
        if (auto* bay = s.core().service<emu::MediaBay>(); bay != nullptr && !bay->write_protected(1).value_or(true)) {
          bay->set_write_protected(1, true);
          res.log.push_back("WRITE PROTECTED the disk");
        }
      }
      if (text.find(fold("Done.")) != std::string::npos) {
        res.done = true;  // "Done. Press a key to exit", then RST 0
      }
      res.log.push_back(std::string("ANSWER '") + answer + "' SP=" + std::to_string(reg("SP")) + " to:\n" + text);
      const int sp = reg("SP");
      const int ret = bus->peek(static_cast<std::uint64_t>(sp)) | (bus->peek(static_cast<std::uint64_t>((sp + 1) & 0xFFFF)) << 8);
      debug->set_register("A", static_cast<std::uint64_t>(static_cast<unsigned char>(answer)));
      debug->set_register("SP", static_cast<std::uint64_t>((sp + 2) & 0xFFFF));
      debug->set_register("PC", static_cast<std::uint64_t>(ret));
    } else if (static_cast<int>(pc) == simple_results) {
      if (dump_to != nullptr && !dumped) {
        dumped = true;
        std::ofstream out(dump_to, std::ios::binary);
        for (int a = 0; a < 0x10000; ++a) {
          out.put(static_cast<char>(bus->peek(static_cast<std::uint64_t>(a))));
        }
      }
      const int ix = reg("IX");
      const int bc = reg("BC");
      int bad = 0;
      std::ostringstream diff;
      for (int k = 0; k < bc && k < 4096; ++k) {
        const auto got = bus->peek(static_cast<std::uint64_t>((ix + k * 2) & 0xFFFF));
        const auto exp = bus->peek(static_cast<std::uint64_t>((ix + k * 2 + 1) & 0xFFFF));
        if (got != exp) {
          if (++bad <= 24) {
            diff << ' ' << std::hex << k << ':' << int(got) << '/' << int(exp) << std::dec;
          }
        }
      }
      (bad == 0 ? res.pass : res.fail)++;
      res.log.push_back("RESULTS SP=" + std::to_string(reg("SP")));
      res.log.push_back(std::string(bad == 0 ? "PASS " : "FAIL ") + current + " n=" + std::to_string(bc) +
                        (bad == 0 ? "" : " got/exp" + diff.str()));
    }
  });

  // run until "Done." (the suites end there) or the frame budget; a CPU that stops calling wait_key and
  // reporting results for a long time is taken as hung
  int quiet = 0;
  int seen = 0;
  std::string last_text;
  for (int frame = 0; frame < max_frames; ++frame) {
    s.run_frame(idle);
    if (frame % 50 != 0) {
      continue;
    }
    // progress: a prompt, a result, or anything new on the screen (the motor waits are long)
    const int activity = waits + res.pass + res.fail;
    auto text = screen_text(*bus, font);
    quiet = activity == seen && text == last_text ? quiet + 50 : 0;
    seen = activity;
    last_text = std::move(text);
    if (res.done) {
      break;
    }
    if (quiet >= 30000) {
      res.log.push_back("STALLED at frame " + std::to_string(frame) + " PC=" + std::to_string(reg("PC")));
      // what it is waiting on: its next instructions, with A (an IN's value) and the flags
      dump_next = 12;
      s.run_frame(idle);
      if (trace) {
        // the code it is going round: distinct PCs of the last few thousand instructions
        std::map<int, int> pcs;
        for (const int pc : ring) {
          ++pcs[pc];
        }
        std::ostringstream line;
        for (const auto& [pc, n] : pcs) {
          line << std::hex << pc << 'x' << std::dec << n << ' ';
        }
        res.log.push_back("  LOOP: " + line.str());
      }
      break;
    }
  }
  hooks->set_exec_hook({});
  res.log.push_back("FINAL SCREEN:\n" + screen_text(*bus, font));
  {
    const auto png = host::encode_png(s.core().video());
    std::filesystem::create_directories(kRoot / "results");
    std::ofstream out(kRoot / "results" / (suite + ".png"), std::ios::binary);
    out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
  }
  return res;
}

} // namespace

TEST_CASE("Kevin Thacker's FDC suites on the +3 (local)", "[.fdcsuite][local]") {
  if (!std::filesystem::exists(kRoot / "font.bin")) {
    SKIP("the FDC suites are not in tests/data/local/fdc_suites");
  }
  std::vector<std::string> suites;
  if (const char* one = std::getenv("VITRINE_FDC_SUITE")) {
    suites.emplace_back(one);
  } else {
    for (const auto& e : std::filesystem::directory_iterator(kRoot)) {
      if (e.is_directory() && std::filesystem::exists(e.path() / "spec_fdctest.dsk")) {
        suites.push_back(e.path().filename().string());
      }
    }
  }
  const char* frames_env = std::getenv("VITRINE_FDC_FRAMES");
  std::filesystem::create_directories(kRoot / "results");
  for (const auto& suite : suites) {
    // fdctest3 pages through long failure listings (512 entries a "read data (all dtl)" test) one screen at
    // a time, and needs more than 60,000 frames on the blank disc (it finishes inside 250,000); the others finish inside
    // 60,000
    const int frames = frames_env != nullptr ? std::atoi(frames_env) : suite == "fdctest3" ? 250000 : 60000;
    const auto r = run_suite(suite, frames);
    std::ofstream out(kRoot / "results" / (suite + ".txt"));
    for (const auto& l : r.log) {
      out << l << "\n";
    }
    std::printf("%-10s %3d pass %3d fail %3d skipped%s\n", suite.c_str(), r.pass, r.fail, r.skipped,
                r.done ? "" : " (did not finish)");
    CHECK(r.pass + r.fail > 0);
  }
}
