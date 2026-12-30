// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Tom Harte's SingleStepTests for the 6502 family (github.com/SingleStepTests/65x02, MIT): 10,000
// random cases an opcode, each with the state before and after and every cycle's bus access. Kept
// local (2 GB): tests/data/local/cpu6502/harte/{6502,synertek65c02}/<op>.json. The NMOS set checks
// the Model B's 6502A, the Synertek 65C02 set (the 65SC02's instructions) the Master's 65C12, less
// the undefined opcodes where the two parts differ (see the m6502 README).
//
// The quick run takes the first 1,000 cases of each opcode; [.harte-full] runs all of them.

#include "devices/cpu/m6502/m6502.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

namespace {

using vitrine::devices::M6502;
using vitrine::devices::M6502Variant;

struct Access {
  std::uint16_t address;
  std::uint8_t value;
  bool write;
  bool operator==(const Access&) const = default;
};

struct TestBus {
  std::array<std::uint8_t, 65536> mem{};
  std::vector<Access> accesses;
  std::uint8_t read(std::uint16_t a) {
    accesses.push_back({a, mem[a], false});
    return mem[a];
  }
  void write(std::uint16_t a, std::uint8_t v) {
    accesses.push_back({a, v, true});
    mem[a] = v;
  }
};

struct CpuState {
  int pc = 0, s = 0, a = 0, x = 0, y = 0, p = 0;
  std::vector<std::pair<int, int>> ram;
};

struct Case {
  std::string name;
  CpuState initial, final;
  std::vector<Access> cycles;
};

// A small reader for the test files' fixed shape (numbers, strings, arrays, objects): far quicker than a
// general JSON library over gigabytes.
class Reader {
public:
  explicit Reader(std::string text) : s_(std::move(text)) {}

  bool next_case(Case& c) {
    skip();
    if (pos_ >= s_.size()) {
      return false;
    }
    if (s_[pos_] == '[' || s_[pos_] == ',') {
      ++pos_;
      skip();
    }
    if (pos_ >= s_.size() || s_[pos_] != '{') {
      return false;
    }
    ++pos_;
    c = Case{};
    while (true) {
      skip();
      if (s_[pos_] == '}') {
        ++pos_;
        return true;
      }
      if (s_[pos_] == ',') {
        ++pos_;
        continue;
      }
      const auto key = string();
      expect(':');
      if (key == "name") {
        c.name = string();
      } else if (key == "initial") {
        state(c.initial);
      } else if (key == "final") {
        state(c.final);
      } else if (key == "cycles") {
        expect('[');
        while (true) {
          skip();
          if (s_[pos_] == ']') {
            ++pos_;
            break;
          }
          if (s_[pos_] == ',') {
            ++pos_;
            continue;
          }
          expect('[');
          Access a{};
          a.address = static_cast<std::uint16_t>(number());
          expect(',');
          a.value = static_cast<std::uint8_t>(number());
          expect(',');
          a.write = string() == "write";
          expect(']');
          c.cycles.push_back(a);
        }
      } else {
        throw std::runtime_error("unexpected key " + key);
      }
    }
  }

private:
  void skip() {
    while (pos_ < s_.size() && std::isspace(static_cast<unsigned char>(s_[pos_])) != 0) {
      ++pos_;
    }
  }
  void expect(char ch) {
    skip();
    if (s_[pos_] != ch) {
      throw std::runtime_error(std::string("expected ") + ch);
    }
    ++pos_;
  }
  std::string string() {
    expect('"');
    const auto end = s_.find('"', pos_);
    std::string r = s_.substr(pos_, end - pos_);
    pos_ = end + 1;
    return r;
  }
  int number() {
    skip();
    int v = 0;
    while (std::isdigit(static_cast<unsigned char>(s_[pos_])) != 0) {
      v = v * 10 + (s_[pos_++] - '0');
    }
    return v;
  }
  void state(CpuState& st) {
    expect('{');
    while (true) {
      skip();
      if (s_[pos_] == '}') {
        ++pos_;
        return;
      }
      if (s_[pos_] == ',') {
        ++pos_;
        continue;
      }
      const auto key = string();
      expect(':');
      if (key == "ram") {
        expect('[');
        while (true) {
          skip();
          if (s_[pos_] == ']') {
            ++pos_;
            break;
          }
          if (s_[pos_] == ',') {
            ++pos_;
            continue;
          }
          expect('[');
          const int a = number();
          expect(',');
          const int v = number();
          expect(']');
          st.ram.emplace_back(a, v);
        }
      } else {
        const int v = number();
        if (key == "pc") st.pc = v;
        else if (key == "s") st.s = v;
        else if (key == "a") st.a = v;
        else if (key == "x") st.x = v;
        else if (key == "y") st.y = v;
        else if (key == "p") st.p = v;
      }
    }
  }
  std::string s_;
  std::size_t pos_ = 0;
};

std::filesystem::path harte_dir(const char* set) {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/cpu6502/harte" / set;
}

std::string describe(const Case& c, const std::vector<Access>& got) {
  std::ostringstream o;
  o << c.name << "\n expected:";
  for (const auto& a : c.cycles) {
    o << " " << std::hex << a.address << (a.write ? "w" : "r") << int(a.value);
  }
  o << "\n      got:";
  for (const auto& a : got) {
    o << " " << std::hex << a.address << (a.write ? "w" : "r") << int(a.value);
  }
  return o.str();
}

// Runs one opcode's file; returns the failures (described), up to a few.
std::vector<std::string> run_opcode(const std::filesystem::path& file, M6502Variant variant, int limit) {
  std::ifstream in(file, std::ios::binary);
  std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  Reader reader(std::move(text));
  std::vector<std::string> failures;
  TestBus bus;
  M6502<TestBus> cpu(bus, variant);
  Case c;
  int n = 0;
  while (n < limit && reader.next_case(c)) {
    ++n;
    for (const auto& [a, v] : c.initial.ram) {
      bus.mem[static_cast<std::size_t>(a)] = static_cast<std::uint8_t>(v);
    }
    cpu.power_on();
    cpu.A = static_cast<std::uint8_t>(c.initial.a);
    cpu.X = static_cast<std::uint8_t>(c.initial.x);
    cpu.Y = static_cast<std::uint8_t>(c.initial.y);
    cpu.S = static_cast<std::uint8_t>(c.initial.s);
    // the decoder keeps B set in P (it has no such bit: B is what's pushed), clearing it for an interrupt
    cpu.P = static_cast<std::uint8_t>(c.initial.p | 0x10);
    const auto pc = static_cast<std::uint16_t>(c.initial.pc);
    cpu.jump(pc, bus.mem[pc]);
    bus.accesses.clear();
    bus.accesses.push_back({pc, bus.mem[pc], false});  // the opcode fetch, made before jump()
    for (int i = 0; i < 16; ++i) {
      cpu.tick();
      if (cpu.sync()) {
        bus.accesses.pop_back();  // the next instruction's fetch
        break;
      }
    }
    bool ok = bus.accesses == c.cycles;
    // P's bits 4 and 5 don't exist in the register: as pushed, they are
    ok = ok && cpu.PC == c.final.pc && cpu.A == c.final.a && cpu.X == c.final.x && cpu.Y == c.final.y &&
         cpu.S == c.final.s && ((cpu.P | 0x30) == (c.final.p | 0x30));
    for (const auto& [a, v] : c.final.ram) {
      ok = ok && bus.mem[static_cast<std::size_t>(a)] == v;
    }
    if (!ok && failures.size() < 4) {
      std::ostringstream o;
      o << describe(c, bus.accesses) << "\n final pc " << std::hex << cpu.PC << "/" << c.final.pc << " a " << int(cpu.A)
        << "/" << c.final.a << " x " << int(cpu.X) << "/" << c.final.x << " y " << int(cpu.Y) << "/" << c.final.y
        << " s " << int(cpu.S) << "/" << c.final.s << " p " << int(cpu.P) << "/" << c.final.p;
      failures.push_back(o.str());
    }
    for (const auto& [a, v] : c.initial.ram) {
      bus.mem[static_cast<std::size_t>(a)] = 0;
    }
    for (const auto& a : bus.accesses) {
      bus.mem[a.address] = 0;
    }
  }
  return failures;
}

void run_set(const char* set, M6502Variant variant, int limit, bool skip_unstable) {
  const auto dir = harte_dir(set);
  if (!std::filesystem::exists(dir / "a9.json")) {
    SKIP("Tom Harte's 65x02 tests are not in " + dir.string());
  }
  int failed_opcodes = 0;
  for (int op = 0; op < 256; ++op) {
    if (!skip_unstable && ((op & 0x07) == 0x07 || op == 0xCB || op == 0xDB)) {
      // the Synertek part's x7 and xF (and CB, DB) differ from the 65C12's one-byte NOPs, which
      // Dormann's 65C02 test checks as b2 builds it for the Master
      continue;
    }
    if (skip_unstable) {
      // the JAMs halt the CPU; ANE and LXA's results hang on an analogue "magic constant", and the
      // SHA/SHX/SHY/TAS group's on the chip and the moment: neither is pinned by these files
      static constexpr std::array<int, 18> kSkip = {0x02, 0x12, 0x22, 0x32, 0x42, 0x52, 0x62, 0x72, 0x92,
                                                    0xB2, 0xD2, 0xF2, 0x8B, 0xAB, 0x93, 0x9B, 0x9C, 0x9E};
      bool skip = false;
      for (const int s : kSkip) {
        skip = skip || s == op;
      }
      if (skip || op == 0x9F) {
        continue;
      }
    }
    char name[8];
    std::snprintf(name, sizeof name, "%02x.json", op);
    const auto failures = run_opcode(dir / name, variant, limit);
    if (!failures.empty()) {
      ++failed_opcodes;
      UNSCOPED_INFO("opcode " << name << " fails:\n" << failures.front());
    }
  }
  CHECK(failed_opcodes == 0);
}

} // namespace

TEST_CASE("M6502: Tom Harte's NMOS 6502 tests", "[m6502]") {
  run_set("6502", M6502Variant::Nmos6502, 1000, true);
}

TEST_CASE("M6502: Tom Harte's 65C02 (Synertek) tests on the 65C12", "[m6502]") {
  run_set("synertek65c02", M6502Variant::Cmos65C12, 1000, false);
}

namespace {

// Not the whole set: the instructions only WDC's part has, and those whose dummy reads a machine with registers in
// memory would notice. The immediate ADC is left out, whose extra decimal cycle reads another address there.
void run_wdc(int limit) {
  const auto dir = harte_dir("wdc65c02");
  if (!std::filesystem::exists(dir / "07.json")) {
    SKIP("Tom Harte's wdc65c02 tests are not in " + dir.string());
  }
  int failed_opcodes = 0;
  for (int op = 0; op < 256; ++op) {
    char name[8];
    std::snprintf(name, sizeof name, "%02x.json", op);
    if (!std::filesystem::exists(dir / name) || op == 0x69) {
      continue;
    }
    const auto failures = run_opcode(dir / name, M6502Variant::Wdc65C02, limit);
    if (!failures.empty()) {
      ++failed_opcodes;
      UNSCOPED_INFO("opcode " << name << " fails:\n" << failures.front());
    }
  }
  CHECK(failed_opcodes == 0);
}

} // namespace

TEST_CASE("M6502: Tom Harte's WDC 65C02 tests", "[m6502][x16]") { run_wdc(1000); }

TEST_CASE("M6502: WAI waits for an interrupt and STP for a reset", "[m6502][x16]") {
  TestBus bus;
  bus.mem[0x0200] = 0xCB; // WAI
  bus.mem[0x0201] = 0xE8; // INX
  bus.mem[0x0202] = 0xDB; // STP
  bus.mem[0x0203] = 0xE8;
  bus.mem[0xFFFC] = 0x00;
  bus.mem[0xFFFD] = 0x04;
  M6502<TestBus> cpu(bus, M6502Variant::Wdc65C02);
  cpu.jump(0x0200, bus.mem[0x0200]);
  cpu.P |= 0x04; // I: the interrupt only wakes it
  const auto run = [&](int cycles) {
    for (int cycle = 0; cycle < cycles; ++cycle) {
      cpu.tick();
    }
  };
  run(50);
  CHECK(cpu.X == 0);
  CHECK(cpu.instruction_pc() == 0x0200);
  cpu.set_irq(true);
  run(50);
  CHECK(cpu.X == 1);
  CHECK(cpu.instruction_pc() == 0x0202);
  cpu.set_nmi(true);
  run(50);
  CHECK(cpu.instruction_pc() == 0x0202);
  bus.mem[0x0400] = 0xDB;
  cpu.reset();
  run(50);
  CHECK(cpu.instruction_pc() == 0x0400);
}

TEST_CASE("M6502: Rockwell's part has the bit instructions and no WAI", "[m6502][atarilynx]") {
  TestBus bus;
  bus.mem[0x0010] = 0xFF;
  bus.mem[0x0200] = 0x17; // RMB1 10h
  bus.mem[0x0201] = 0x10;
  bus.mem[0x0202] = 0xCB; // does nothing
  bus.mem[0x0203] = 0xE8; // INX
  bus.mem[0x0204] = 0x80; // BRA to itself
  bus.mem[0x0205] = 0xFE;
  M6502<TestBus> cpu(bus, M6502Variant::Rockwell65C02);
  cpu.jump(0x0200, bus.mem[0x0200]);
  for (int cycle = 0; cycle < 50; ++cycle) {
    cpu.tick();
  }
  CHECK(bus.mem[0x0010] == 0xFD);
  CHECK(cpu.X == 1);
}

TEST_CASE("M6502: every Harte case", "[.harte-full]") {
  run_set("6502", M6502Variant::Nmos6502, 10000, true);
  run_set("synertek65c02", M6502Variant::Cmos65C12, 10000, false);
  run_wdc(10000);
}
