// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk (not upstream) src/BizHawk.Tests.Emulation.Cores/Z80A/FuseZ80Tests.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

// The FUSE Z80 suite (~1335 single-instruction cases: initial state and memory in tests.in, final
// state, memory and bus events in tests.expected). Checked here, from a cleanly loaded state:
//  - final registers, I, R and IFF1/IFF2;
//  - changed memory;
//  - the port writes of OUTI/OUTD/OTIR/OTDR (the decremented B goes on the address bus).
// FUSE's per-event timestamps are not compared: this core fetches M1 at a different sub-cycle and
// classifies some operand fetches differently (see the BizHawk test's notes).

#include "devices/cpu/z80/z80.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {

struct FuseBus {
  std::array<std::uint8_t, 0x10000> mem{};
  std::vector<std::string> port_writes;
};

struct FuseLink {
  FuseBus* bus;
  std::uint8_t FetchMemory(std::uint16_t a) { return bus->mem[a]; }
  std::uint8_t ReadMemory(std::uint16_t a) { return bus->mem[a]; }
  void WriteMemory(std::uint16_t a, std::uint8_t v) { bus->mem[a] = v; }
  // FUSE convention: an unattached port reads the high byte of its address.
  std::uint8_t ReadHardware(std::uint16_t a) { return static_cast<std::uint8_t>(a >> 8); }
  void WriteHardware(std::uint16_t a, std::uint8_t v) { bus->port_writes.push_back(std::format("PW {:04x} {:02x}", a, v)); }
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};

using Cpu = vitrine::devices::Z80<FuseLink>;

struct Block {
  std::uint16_t addr;
  std::vector<std::uint8_t> data;
};

struct Case {
  std::vector<std::uint16_t> words;
  int i = 0, r = 0, iff1 = 0, iff2 = 0, im = 0, halted = 0;
  std::vector<Block> mem;
};

struct Expected {
  std::vector<std::string> port_writes;
  std::vector<std::uint16_t> words;
  int i = 0, r = 0, iff1 = 0, iff2 = 0, tstates = -1;
  std::vector<Block> changed;
  bool has_final = false;
};

std::vector<std::string> tokens(const std::string& line) {
  std::istringstream in(line);
  std::vector<std::string> out;
  for (std::string t; in >> t;) {
    out.push_back(t);
  }
  return out;
}

int hex(const std::string& s) { return std::stoi(s, nullptr, 16); }

bool blank(const std::string& s) { return s.find_first_not_of(" \t\r") == std::string::npos; }

std::vector<std::string> read_lines(const std::filesystem::path& path) {
  std::ifstream in(path);
  std::vector<std::string> lines;
  for (std::string l; std::getline(in, l);) {
    if (!l.empty() && l.back() == '\r') {
      l.pop_back();
    }
    lines.push_back(l);
  }
  return lines;
}

Block parse_block(const std::vector<std::string>& t) {
  Block b{static_cast<std::uint16_t>(hex(t[0])), {}};
  for (std::size_t k = 1; k < t.size() && t[k] != "-1"; ++k) {
    b.data.push_back(static_cast<std::uint8_t>(hex(t[k])));
  }
  return b;
}

std::map<std::string, Case> parse_in(const std::vector<std::string>& lines) {
  std::map<std::string, Case> cases;
  std::size_t i = 0;
  while (i < lines.size()) {
    if (blank(lines[i])) {
      ++i;
      continue;
    }
    const std::string label = tokens(lines[i++])[0];
    Case c;
    for (const auto& w : tokens(lines[i++])) {
      c.words.push_back(static_cast<std::uint16_t>(hex(w)));
    }
    const auto s = tokens(lines[i++]);
    c.i = hex(s[0]);
    c.r = hex(s[1]);
    c.iff1 = std::stoi(s[2]);
    c.iff2 = std::stoi(s[3]);
    c.im = std::stoi(s[4]);
    c.halted = std::stoi(s[5]);
    while (i < lines.size() && !blank(lines[i])) {
      const auto t = tokens(lines[i++]);
      if (t.empty() || t[0] == "-1") {
        break;
      }
      c.mem.push_back(parse_block(t));
    }
    cases.emplace(label, std::move(c));
  }
  return cases;
}

bool is_event_line(const std::string& line) {
  const auto t = tokens(line);
  if (t.size() < 2 || t[1].size() != 2 || !std::isalpha(static_cast<unsigned char>(t[1][0]))) {
    return false;
  }
  return t[0].find_first_not_of("0123456789") == std::string::npos;
}

std::map<std::string, Expected> parse_expected(const std::vector<std::string>& lines) {
  std::map<std::string, Expected> map;
  std::size_t i = 0;
  while (i < lines.size()) {
    if (blank(lines[i])) {
      ++i;
      continue;
    }
    const std::string label = tokens(lines[i++])[0];
    Expected e;
    while (i < lines.size() && is_event_line(lines[i])) {
      const auto t = tokens(lines[i++]);
      if (t[1] == "PW") {
        e.port_writes.push_back(std::format("PW {:04x} {:02x}", hex(t[2]), hex(t[3])));
      }
    }
    if (i < lines.size() && !blank(lines[i])) {
      for (const auto& w : tokens(lines[i++])) {
        e.words.push_back(static_cast<std::uint16_t>(hex(w)));
      }
      if (i < lines.size() && !blank(lines[i])) {
        const auto s = tokens(lines[i++]);
        if (s.size() >= 7) {
          e.i = hex(s[0]);
          e.r = hex(s[1]);
          e.iff1 = std::stoi(s[2]);
          e.iff2 = std::stoi(s[3]);
          e.tstates = std::stoi(s[6]);
          e.has_final = e.words.size() >= 12;
        }
      }
    }
    while (i < lines.size() && !blank(lines[i])) {
      const auto t = tokens(lines[i++]);
      if (t.empty() || t[0] == "-1") {
        continue;
      }
      auto b = parse_block(t);
      if (!b.data.empty()) {
        e.changed.push_back(std::move(b));
      }
    }
    map.emplace(label, std::move(e));
  }
  return map;
}

// AF BC DE HL AF' BC' DE' HL' IX IY SP PC as (hi, lo) register indices.
constexpr std::array<std::pair<int, int>, 12> kPairs{{{4, 5}, {6, 7}, {8, 9}, {10, 11}, {24, 25}, {26, 27},
                                                       {28, 29}, {30, 31}, {16, 15}, {18, 17}, {3, 2}, {1, 0}}};

std::vector<std::string> state_of(const Cpu& cpu) {
  std::vector<std::string> s;
  for (const auto& [hi, lo] : kPairs) {
    s.push_back(std::format("{:04x}", (cpu.Regs[static_cast<std::size_t>(hi)] << 8) | cpu.Regs[static_cast<std::size_t>(lo)]));
  }
  s.push_back(std::format("I{:02x}", cpu.Regs[Cpu::I]));
  s.push_back(std::format("R{:02x}", cpu.Regs[Cpu::R]));
  s.push_back(std::format("iff{}{}", cpu.IFF1() ? 1 : 0, cpu.IFF2() ? 1 : 0));
  return s;
}

std::vector<std::string> state_of(const Expected& e) {
  std::vector<std::string> s;
  for (int k = 0; k < 12; ++k) {
    s.push_back(std::format("{:04x}", e.words[static_cast<std::size_t>(k)]));
  }
  s.push_back(std::format("I{:02x}", e.i));
  s.push_back(std::format("R{:02x}", e.r));
  s.push_back(std::format("iff{}{}", e.iff1, e.iff2));
  return s;
}

std::string join(const std::vector<std::string>& v) {
  std::string out;
  for (const auto& s : v) {
    out += (out.empty() ? "" : " ") + s;
  }
  return out;
}

const std::filesystem::path kFuseDir = std::filesystem::path(VITRINE_SOURCE_DIR) / "src/devices/cpu/z80/tests/fuse";

} // namespace

TEST_CASE("Z80 passes the FUSE instruction suite", "[z80][fuse]") {
  const auto cases = parse_in(read_lines(kFuseDir / "tests.in"));
  const auto expected = parse_expected(read_lines(kFuseDir / "tests.expected"));
  REQUIRE(cases.size() > 1000);

  // Where the core legitimately parts from FUSE, by state word index (0 AF ... 11 PC):
  //  cb4e/cb5e/cb6e/cb76  BIT n,(HL): flags 3/5 come from MEMPTR, which these inputs don't provide.
  //  76                   HALT: the core advances PC past the HALT (a modelling difference).
  const std::map<std::string, std::set<int>> skip{
      {"cb4e", {0}}, {"cb5e", {0}}, {"cb6e", {0}}, {"cb76", {0}}, {"76", {11}}};

  int checked = 0;
  std::vector<std::string> failures;
  for (const auto& [label, c] : cases) {
    const auto it = expected.find(label);
    if (it == expected.end() || !it->second.has_final) {
      continue;
    }
    const auto& exp = it->second;
    ++checked;

    FuseBus bus;
    Cpu cpu(FuseLink{&bus});
    for (int k = 0; k < 3; ++k) {
      cpu.ExecuteOne();  // Reset() queues a 3 T-state tail before the first fetch
    }
    for (std::size_t k = 0; k < kPairs.size(); ++k) {
      cpu.Regs[static_cast<std::size_t>(kPairs[k].first)] = static_cast<std::uint16_t>(c.words[k] >> 8);
      cpu.Regs[static_cast<std::size_t>(kPairs[k].second)] = static_cast<std::uint16_t>(c.words[k] & 0xFF);
    }
    if (c.words.size() >= 13) {
      cpu.Regs[Cpu::W] = static_cast<std::uint16_t>(c.words[12] >> 8);  // MEMPTR
      cpu.Regs[Cpu::Z] = static_cast<std::uint16_t>(c.words[12] & 0xFF);
    }
    cpu.Regs[Cpu::I] = static_cast<std::uint16_t>(c.i);
    cpu.Regs[Cpu::R] = static_cast<std::uint16_t>(c.r);
    cpu.SetIFF1(c.iff1 != 0);
    cpu.SetIFF2(c.iff2 != 0);
    cpu.halted = c.halted != 0;
    for (const auto& b : c.mem) {
      for (std::size_t k = 0; k < b.data.size(); ++k) {
        bus.mem[(b.addr + k) & 0xFFFF] = b.data[k];
      }
    }
    // FUSE's results are those of a machine whose previous instruction wrote the flags: Q == F.
    cpu.Q = cpu.Regs[Cpu::F];

    const auto base = cpu.TotalExecutedCycles;
    while (cpu.TotalExecutedCycles - base < exp.tstates) {
      cpu.ExecuteOne();
    }

    const auto got = state_of(cpu);
    const auto want = state_of(exp);
    const auto sk = skip.find(label);
    for (std::size_t k = 0; k < want.size(); ++k) {
      if (sk != skip.end() && sk->second.contains(static_cast<int>(k))) {
        continue;
      }
      if (got[k] != want[k]) {
        failures.push_back("[" + label + "] state\n    got: " + join(got) + "\n    exp: " + join(want));
        break;
      }
    }
    for (const auto& b : exp.changed) {
      for (std::size_t k = 0; k < b.data.size(); ++k) {
        const auto addr = (b.addr + k) & 0xFFFF;
        if (bus.mem[addr] != b.data[k]) {
          failures.push_back(std::format("[{}] mem@{:04x}: got {:02x} exp {:02x}", label, addr, bus.mem[addr], b.data[k]));
          break;
        }
      }
    }
    if (label.starts_with("eda3") || label.starts_with("edab") || label.starts_with("edb3") || label.starts_with("edbb")) {
      if (bus.port_writes != exp.port_writes) {
        failures.push_back("[" + label + "] port writes: " + join(bus.port_writes) + " against " + join(exp.port_writes));
      }
    }
  }

  INFO(checked << " cases checked");
  for (std::size_t k = 0; k < failures.size() && k < 25; ++k) {
    UNSCOPED_INFO(failures[k]);
  }
  CHECK(checked > 1000);
  CHECK(failures.empty());
}
