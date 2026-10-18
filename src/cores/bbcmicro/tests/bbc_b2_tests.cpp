// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Tom Seddon's b2 test programs (github.com/tom-seddon/b2, etc/b2_tests, GPL-3.0; mostly Chris Evans's),
// run as b2 runs its "standard" tests: each BASIC program loaded at &1900 on a Model B (or a Master),
// PAGE=&1900, OLD, RUN. A test *SPOOLs its results; what it writes through OSWRCH while spooling is
// compared with the O. file the same program spooled on a real machine. As b2 does, the harness steps in
// for *SPOOL itself (the command never reaches the filing system); PAGE is &1900, as on the BBC B with
// DFS the results came from.
//
// The programs are local only (tests/data/local/bbc/b2_tests: b2's BeebLink volume, folders 0 and 1);
// without them, or the Acorn ROMs, these skip.

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdio>
#include <map>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

using namespace vitrine;

const std::filesystem::path kRoot = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / "bbc";

std::vector<std::uint8_t> read(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// A BeebLink file's PC name: the directory and its dot, then the name with any "." escaped as "#2e".
std::filesystem::path volume_file(const std::string& drive, const std::string& bbc_name) {
  std::string pc = bbc_name.substr(0, 2);
  for (const char c : bbc_name.substr(2)) {
    pc += c == '.' ? std::string("#2e") : std::string(1, c);
  }
  return kRoot / "b2_tests" / drive / pc;
}

// An empty 80-track DFS disc.
std::vector<std::uint8_t> blank_ssd() {
  std::vector<std::uint8_t> d(80 * 10 * 256, 0xE5);
  std::fill(d.begin(), d.begin() + 512, 0);
  d[256 + 6] = (800 >> 8) & 3;
  d[256 + 7] = 800 & 0xFF;
  return d;
}

std::string run_test(const std::string& machine, const std::string& drive, const std::string& name) {
  const auto* f = cores::find_core("bbcmicro");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(kRoot.parent_path() / "firmware" / "bbc", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("machine", machine);
  host::Session s(*f, sync, emu::SettingsValues(f->settings_schema()), o);
  s.insert_media(0, blank_ssd(), "blank.ssd");

  const auto idle = s.make_input();
  const auto frames = [&](int n, const emu::InputFrame& in) {
    for (int i = 0; i < n; ++i) {
      s.run_frame(in);
    }
  };
  frames(150, idle);  // to BASIC

  // the program at &1900, as b2 loads it
  auto* mem = s.core().service<emu::MemoryDomains>()->main_memory();
  const auto program = read(volume_file(drive, "T." + name));
  REQUIRE(!program.empty());
  for (std::size_t i = 0; i < program.size(); ++i) {
    mem->poke(0x1900 + i, program[i]);
  }

  // OSWRCH's characters while the program spools, as b2 collects them (at the WRCH vector's target)
  auto* regs = s.core().service<emu::Debuggable>();
  std::string spooled;
  bool spooling = false, done = false;
  const auto reg = [&](const char* r) {
    for (const auto& v : regs->registers()) {
      if (v.name == r) {
        return static_cast<int>(v.value);
      }
    }
    return 0;
  };
  s.core().service<emu::ExecHooks>()->set_exec_hook([&](std::uint64_t pc) {
    // where WRCHV points: every character written, however it was called (BASIC doesn't go by &FFEE)
    const auto wrch = static_cast<std::uint64_t>(mem->peek(0x20E) | mem->peek(0x20F) << 8);
    if (pc == wrch && spooling) {
      spooled.push_back(static_cast<char>(reg("A")));
    } else if (pc == 0xFFF7) {
      // OSCLI: the command at X/Y, to its CR
      const int at = reg("X") | reg("Y") << 8;
      std::string cmd;
      for (int a = at, i = 0; i < 80; ++i) {
        const auto c = static_cast<char>(mem->peek(static_cast<std::uint64_t>(a + i)));
        if (c == '\r') {
          break;
        }
        cmd.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
      }
      const auto skipped = cmd.find_first_not_of(" *");
      cmd.erase(0, skipped);
      if (cmd.starts_with("SPOOL")) {
        const bool named = cmd.find_first_not_of(' ', 5) != std::string::npos;
        if (!named && spooling) {
          done = true;
        }
        spooling = named;
        // b2 steps in for *SPOOL so no filing system runs (NOP1 overwrites the DFS's NMI handler at &0D00
        // and would hang a disc write): OSCLI is pointed at a harmless *FX1 instead (in the cassette
        // buffer at &0A00, unused here). The command's own text is left be: BASIC passes a pointer into
        // the program line.
        const char fx1[] = "FX1\r";
        for (std::size_t i = 0; i < 4; ++i) {
          mem->poke(0x0A00 + i, static_cast<std::uint8_t>(fx1[i]));
        }
        regs->set_register("X", 0x00);
        regs->set_register("Y", 0x0A);
      }
    }
  });

  // PAGE=&1900 (already so with the B's DFS; the Master's is &E00), OLD, RUN
  const auto type = [&](const std::vector<std::vector<const char*>>& keys) {
    for (const auto& chord : keys) {
      auto in = s.make_input();
      for (const char* k : chord) {
        in.set_pressed(*s.controller().find_button(k), true);
      }
      frames(3, in);
      frames(3, idle);
    }
  };
  type({{"Key P"}, {"Key A"}, {"Key G"}, {"Key E"}, {"Key SHIFT", "Key Minus"}, {"Key SHIFT", "Key 6"}, {"Key 1"},
        {"Key 9"}, {"Key 0"}, {"Key 0"}, {"Key RETURN"}, {"Key O"}, {"Key L"}, {"Key D"}, {"Key RETURN"}, {"Key R"},
        {"Key U"}, {"Key N"}, {"Key RETURN"}});
  for (int i = 0; i < 50 * 60 && !done; ++i) {
    s.run_frame(idle);
  }
  // where it is when it didn't finish: the commonest addresses run in a frame, and the 1770's status
  std::map<std::uint64_t, int> pcs;
  if (!done) {
    s.core().service<emu::ExecHooks>()->set_exec_hook([&](std::uint64_t pc) { ++pcs[pc]; });
    s.run_frame(idle);
  }
  std::vector<std::pair<int, std::uint64_t>> top;
  for (const auto& [pc, n] : pcs) {
    top.emplace_back(n, pc);
  }
  std::sort(top.rbegin(), top.rend());
  std::string where;
  for (std::size_t i = 0; i < std::min<std::size_t>(top.size(), 12); ++i) {
    char b[32];
    std::snprintf(b, sizeof b, "%04X:%d ", static_cast<unsigned>(top[i].second), top[i].first);
    where += b;
  }
  s.core().service<emu::ExecHooks>()->set_exec_hook({});
  if (!done) {
    auto* bus = s.core().service<emu::MemoryDomains>()->find("System Bus");
    char b[64];
    const bool master = machine != "B";  // the Master's 1770 is at &FE28, its control at &FE24
    std::snprintf(b, sizeof b, "; 1770 status &%02X control &%02X", bus->peek(master ? 0xFE28 : 0xFE84),
                  bus->peek(master ? 0xFE24 : 0xFE80));
    where += b;
  }
  // the screen (mode 7, at &7C00), to see why when it didn't
  std::string screen;
  for (int r = 0; r < 25 && !done; ++r) {
    for (int x = 0; x < 40; ++x) {
      const int c = mem->peek(static_cast<std::uint64_t>(0x7C00 + r * 40 + x)) & 0x7F;
      screen.push_back(c >= 32 && c < 127 ? static_cast<char>(c) : ' ');
    }
    screen.push_back('\n');
  }
  INFO(name << ": " << (done ? std::string("spooled") : "never finished spooling; PCs " + where + "; the screen:\n" + screen));
  CHECK(done);
  return spooled;
}

bool have_files() {
  return std::filesystem::exists(kRoot.parent_path() / "firmware" / "bbc" / "OS12.ROM") && std::filesystem::exists(kRoot / "b2_tests" / "0");
}

void check(const std::string& machine, const std::string& drive, const std::string& name) {
  const auto want_bytes = read(volume_file(drive, "O." + name));
  REQUIRE(!want_bytes.empty());
  const std::string want(want_bytes.begin(), want_bytes.end());
  const auto got = run_test(machine, drive, name);
  // readable when they differ: CRs as newlines
  const auto show = [](std::string t) {
    std::replace(t.begin(), t.end(), '\r', '\n');
    return t;
  };
  INFO(machine << " " << name << "\n--- real BBC ---\n" << show(want) << "\n--- Vitrine ---\n" << show(got));
  CHECK(got == want);
}

} // namespace

TEST_CASE("b2 tests: the 6522 VIA, against a real Model B", "[bbcmicro][b2tests]") {
  if (!have_files()) {
    SKIP("b2's tests or the Acorn ROMs are not in tests/data/local/bbc");
  }
  for (const char* t : {"VIA.AC1", "VIA.AC2", "VIA.AC3", "VIA.AC4", "VIA.AC5", "VIA.AC6", "VIA.AC7", "VIA.C1",
                        "VIA.C2", "VIA.C3", "VIA.C5", "VIA.I1", "VIA.I2", "VIA.PB2", "VIA.PB6", "VIA.PB7",
                        "VIA.T11", "VIA.T21", "VIA.T22", "VTIMERS"}) {
    DYNAMIC_SECTION(t) { check("B", "0", t); }
  }
}

TEST_CASE("b2 tests: the Model B's timings (instructions, the 1 MHz bus)", "[bbcmicro][b2tests]") {
  if (!have_files()) {
    SKIP("b2's tests or the Acorn ROMs are not in tests/data/local/bbc");
  }
  check("B", "0", "TIMINGS");
}

TEST_CASE("b2 tests: the Master's VIA and its CMOS 6502", "[bbcmicro][b2tests]") {
  if (!have_files()) {
    SKIP("b2's tests or the Acorn ROMs are not in tests/data/local/bbc");
  }
  for (const char* t : {"VIA.C4", "VTIMEOU", "VPOLL"}) {
    DYNAMIC_SECTION(t) { check("Master128", "0", t); }
  }
  DYNAMIC_SECTION("NOP1") { check("Master128", "1", "NOP1"); }
}
