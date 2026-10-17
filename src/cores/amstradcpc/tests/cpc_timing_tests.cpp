// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Ported from CPCHawk's CpcInstructionTimingTests: on a CPC every instruction takes a whole number of
// microseconds (the Gate Array's WAIT), as ACCC chapter 26 lists them; I/O reaches the bus, and the CRTC,
// in the microsecond ACCC 4.4.3 gives (a microsecond later at the CRTC of CRTC 3 and 4 for OUT (C),r8);
// an interrupt's acknowledge takes its listed time; block outputs put the decremented B on the bus.

#include "cores/amstradcpc/tests/cpc_test_support.h"

#include <map>

using namespace cpc_test;
using cores::cpc::Model;
using Code = std::vector<std::uint8_t>;

namespace {

constexpr int kCopies = 8;

const Code kPrelude = {0xF3, 0x31, 0xF0, 0xBF, 0x21, 0x00, 0x80, 0x11, 0x00, 0x81, 0x01, 0xFF,
                       0xFF, 0xDD, 0x21, 0x00, 0x80, 0x3E, 0xFF, 0xB7};

// Cycles between consecutive copies of an instruction run straight through.
std::vector<std::int64_t> measure(const Code& instruction) {
  Code code = kPrelude;
  const auto start = code.size();
  for (int i = 0; i < kCopies; ++i) {
    code.insert(code.end(), instruction.begin(), instruction.end());
  }
  code.insert(code.end(), {0x18, 0xFE});
  auto m = boot_cart(code);
  std::array<std::int64_t, kCopies> at{};
  at.fill(-1);
  on_each_exec(*m, [&](std::uint16_t pc, std::int64_t t) {
    for (int i = 0; i < kCopies; ++i) {
      if (pc == start + static_cast<std::size_t>(i) * instruction.size() && at[static_cast<std::size_t>(i)] < 0) {
        at[static_cast<std::size_t>(i)] = t;
      }
    }
  });
  frames(*m, 1, false);
  std::vector<std::int64_t> lengths;
  for (int i = 1; i < kCopies - 1; ++i) {
    const auto a = at[static_cast<std::size_t>(i)], b = at[static_cast<std::size_t>(i + 1)];
    lengths.push_back(a >= 0 && b >= 0 ? b - a : -1);
  }
  return lengths;
}

constexpr std::uint16_t kAt = 0x0100, kTarget = 0x0180;

std::int64_t measure_once(const Code& setup, const Code& instruction, std::uint16_t to, int hit) {
  Code code(0x200, 0x00);
  code[0] = 0xC3;
  code[1] = 0x40;
  Code boot = kPrelude;
  boot.insert(boot.end(), setup.begin(), setup.end());
  boot.insert(boot.end(), {0xC3, kAt & 0xFF, kAt >> 8});
  std::copy(boot.begin(), boot.end(), code.begin() + 0x40);
  std::copy(instruction.begin(), instruction.end(), code.begin() + kAt);
  code[0x39] = 0x18;
  code[0x3A] = 0xFE;
  code[kTarget + 1] = 0x18;
  code[kTarget + 2] = 0xFE;
  auto m = boot_cart(code);
  std::vector<std::int64_t> at_hits, to_hits;
  on_each_exec(*m, [&](std::uint16_t pc, std::int64_t t) {
    if (pc == kAt) {
      at_hits.push_back(t);
    }
    if (pc == to) {
      to_hits.push_back(t);
    }
  });
  frames(*m, 1, false);
  return static_cast<int>(to_hits.size()) > hit && !at_hits.empty() ? to_hits[static_cast<std::size_t>(hit)] - at_hits[0] : -1;
}

int io_microsecond(const Code& setup, const Code& instruction, int crtc_type, bool crtc_takes) {
  Code code(0x200, 0x00);
  Code boot = {0xF3, 0x31, 0xF0, 0xBF, 0x21, 0x00, 0x80, 0x01, 0xFF, 0xFF, 0x3E, 0xFF};
  boot.insert(boot.end(), setup.begin(), setup.end());
  boot.insert(boot.end(), {0x00, 0x00, 0x00, 0x00, 0xC3, kAt & 0xFF, kAt >> 8});
  std::copy(boot.begin(), boot.end(), code.begin());
  std::copy(instruction.begin(), instruction.end(), code.begin() + kAt);
  code[kAt + instruction.size()] = 0x18;
  code[kAt + instruction.size() + 1] = 0xFE;
  auto m = boot_cart(code, Model::Gx4000, crtc_type);
  std::int64_t fetch = -1, access = -1;
  on_each_exec(*m, [&](std::uint16_t pc, std::int64_t t) {
    if (pc == kAt && fetch < 0) {
      fetch = t;
    }
  });
  if (crtc_takes) {
    m->crtc_write_observer = [&](std::uint16_t) {
      if (fetch >= 0 && access < 0) {
        access = m->cpu.TotalExecutedCycles;
      }
    };
  } else {
    m->port_access_observer = [&](std::uint16_t, bool) {
      if (fetch >= 0 && access < 0) {
        access = m->cpu.TotalExecutedCycles;
      }
    };
  }
  frames(*m, 1, false);
  return fetch >= 0 && access >= 0 ? static_cast<int>((access - fetch) / 4) + 1 : -1;
}

} // namespace

TEST_CASE("CPC timing: straight-line instructions take their ACCC durations", "[amstradcpc][timing]") {
  const std::vector<std::tuple<std::string, Code, int>> table = {
      {"NOP", {0x00}, 1}, {"LD A,B", {0x78}, 1}, {"LD A,d", {0x3E, 0xFF}, 2}, {"LD A,(HL)", {0x7E}, 2},
      {"LD (HL),A", {0x77}, 2}, {"LD (HL),d", {0x36, 0x05}, 3}, {"LD A,(DE)", {0x1A}, 2}, {"LD (BC),A", {0x02}, 2},
      {"LD A,(IX+d)", {0xDD, 0x7E, 0x01}, 5}, {"LD (IX+d),A", {0xDD, 0x77, 0x01}, 5},
      {"LD (IX+d),d'", {0xDD, 0x36, 0x01, 0x05}, 6}, {"LD (aa),A", {0x32, 0x00, 0x81}, 4},
      {"LD A,(aa)", {0x3A, 0x00, 0x81}, 4}, {"LD (aa),HL", {0x22, 0x00, 0x81}, 5},
      {"LD HL,(aa)", {0x2A, 0x00, 0x81}, 5}, {"LD (aa),BC", {0xED, 0x43, 0x00, 0x81}, 6},
      {"LD (aa),IX", {0xDD, 0x22, 0x00, 0x81}, 6}, {"LD SP,(aa)", {0xED, 0x7B, 0xF0, 0xBF}, 6},
      {"LD DE,dd", {0x11, 0x00, 0x81}, 3}, {"LD IX,dd", {0xDD, 0x21, 0x00, 0x80}, 4}, {"LD SP,HL", {0xF9}, 2},
      {"LD SP,IX", {0xDD, 0xF9}, 3}, {"LD HX,d", {0xDD, 0x26, 0x05}, 3}, {"LD HX,B", {0xDD, 0x60}, 2},
      {"LD I,A", {0xED, 0x47}, 3}, {"LD A,I", {0xED, 0x57}, 3}, {"LD A,R", {0xED, 0x5F}, 3}, {"ADD A,B", {0x80}, 1},
      {"ADD A,(HL)", {0x86}, 2}, {"ADD A,d", {0xC6, 0x05}, 2}, {"ADD A,(IX+d)", {0xDD, 0x86, 0x01}, 5},
      {"ADD A,HX", {0xDD, 0x84}, 2}, {"ADD HL,BC", {0x09}, 3}, {"ADD IX,BC", {0xDD, 0x09}, 4},
      {"ADC HL,BC", {0xED, 0x4A}, 4}, {"SBC HL,BC", {0xED, 0x42}, 4}, {"CP (HL)", {0xBE}, 2},
      {"XOR (IX+d)", {0xDD, 0xAE, 0x01}, 5}, {"INC A", {0x3C}, 1}, {"INC (HL)", {0x34}, 3},
      {"INC (IX+d)", {0xDD, 0x34, 0x01}, 6}, {"INC HX", {0xDD, 0x24}, 2}, {"INC BC", {0x03}, 2},
      {"INC IX", {0xDD, 0x23}, 3}, {"DEC (HL)", {0x35}, 3}, {"DEC DE", {0x1B}, 2}, {"PUSH BC", {0xC5}, 4},
      {"POP DE", {0xD1}, 3}, {"PUSH IX", {0xDD, 0xE5}, 5}, {"POP IX", {0xDD, 0xE1}, 4}, {"EX (SP),HL", {0xE3}, 6},
      {"EX (SP),IX", {0xDD, 0xE3}, 7}, {"EX DE,HL", {0xEB}, 1}, {"EXX", {0xD9}, 1}, {"EX AF,AF'", {0x08}, 1},
      {"DI", {0xF3}, 1}, {"IM 1", {0xED, 0x56}, 2}, {"NEG", {0xED, 0x44}, 2}, {"CPL", {0x2F}, 1}, {"DAA", {0x27}, 1},
      {"SCF", {0x37}, 1}, {"CCF", {0x3F}, 1}, {"RLCA", {0x07}, 1}, {"RRA", {0x1F}, 1}, {"RLC B", {0xCB, 0x00}, 2},
      {"RLC (HL)", {0xCB, 0x06}, 4}, {"RLC (IX+d)", {0xDD, 0xCB, 0x01, 0x06}, 7}, {"SLL B", {0xCB, 0x30}, 2},
      {"BIT 0,B", {0xCB, 0x40}, 2}, {"BIT 0,(HL)", {0xCB, 0x46}, 3}, {"BIT 0,(IX+d)", {0xDD, 0xCB, 0x01, 0x46}, 6},
      {"SET 0,(HL)", {0xCB, 0xC6}, 4}, {"SET 0,(IX+d)", {0xDD, 0xCB, 0x01, 0xC6}, 7},
      {"SET 0,(IX+d),B", {0xDD, 0xCB, 0x01, 0xC0}, 7}, {"RES 0,B", {0xCB, 0x80}, 2}, {"RLD", {0xED, 0x6F}, 5},
      {"RRD", {0xED, 0x67}, 5}, {"LDI", {0xED, 0xA0}, 5}, {"LDD", {0xED, 0xA8}, 5}, {"CPI", {0xED, 0xA1}, 4},
      {"CPD", {0xED, 0xA9}, 4}, {"IN A,(C)", {0xED, 0x78}, 4}, {"IN F,(C)", {0xED, 0x70}, 4},
      {"IN A,(d)", {0xDB, 0xFF}, 3}, {"OUT (C),A", {0xED, 0x79}, 4}, {"OUT (C),0", {0xED, 0x71}, 4},
      {"OUT (d),A", {0xD3, 0xFF}, 3}, {"INI", {0xED, 0xA2}, 5}, {"IND", {0xED, 0xAA}, 5}, {"OUTI", {0xED, 0xA3}, 5},
      {"OUTD", {0xED, 0xAB}, 5}, {"JR +0", {0x18, 0x00}, 3}, {"JR NZ,+0 (taken)", {0x20, 0x00}, 3},
      {"JR Z,+0 (not taken)", {0x28, 0x00}, 2}, {"DJNZ +0 (taken)", {0x10, 0x00}, 4},
  };
  for (const auto& [name, code, us] : table) {
    INFO(name);
    for (const auto l : measure(code)) {
      CHECK(l == us * 4);
    }
  }
}

TEST_CASE("CPC timing: branches, calls and loops take their ACCC durations", "[amstradcpc][timing]") {
  const std::uint8_t lo = kTarget & 0xFF, hi = kTarget >> 8;
  const Code none;
  const Code push_target = {0x21, lo, hi, 0xE5, 0x21, 0x00, 0x80};
  const std::vector<std::tuple<std::string, Code, Code, std::uint16_t, int, int>> rows = {
      {"JP aa", none, {0xC3, lo, hi}, kTarget, 0, 3},
      {"JP NZ,aa (taken)", none, {0xC2, lo, hi}, kTarget, 0, 3},
      {"JP Z,aa (not taken)", none, {0xCA, lo, hi}, kAt + 3, 0, 3},
      {"JP (HL)", {0x21, lo, hi}, {0xE9}, kTarget, 0, 1},
      {"JP (IX)", {0xDD, 0x21, lo, hi}, {0xDD, 0xE9}, kTarget, 0, 2},
      {"CALL aa", none, {0xCD, lo, hi}, kTarget, 0, 5},
      {"CALL NZ,aa (taken)", none, {0xC4, lo, hi}, kTarget, 0, 5},
      {"CALL Z,aa (not taken)", none, {0xCC, lo, hi}, kAt + 3, 0, 3},
      {"RET", push_target, {0xC9}, kTarget, 0, 3},
      {"RET NZ (taken)", push_target, {0xC0}, kTarget, 0, 4},
      {"RET Z (not taken)", push_target, {0xC8}, kAt + 1, 0, 2},
      {"RETI", push_target, {0xED, 0x4D}, kTarget, 0, 4},
      {"RETN", push_target, {0xED, 0x45}, kTarget, 0, 4},
      {"RST 38h", none, {0xFF}, 0x38, 0, 4},
      {"DJNZ (not taken)", {0x06, 0x01}, {0x10, 0xFE}, kAt + 2, 0, 3},
      {"LDIR (repeating)", {0x01, 0x02, 0x00}, {0xED, 0xB0}, kAt, 1, 6},
      {"LDIR (last)", {0x01, 0x01, 0x00}, {0xED, 0xB0}, kAt + 2, 0, 5},
      {"LDDR (repeating)", {0x01, 0x02, 0x00}, {0xED, 0xB8}, kAt, 1, 6},
      {"CPIR (repeating)", {0x01, 0x02, 0x00, 0x3E, 0x55}, {0xED, 0xB1}, kAt, 1, 6},
      {"CPIR (last)", {0x01, 0x01, 0x00, 0x3E, 0x55}, {0xED, 0xB1}, kAt + 2, 0, 4},
      {"CPDR (repeating)", {0x01, 0x02, 0x00, 0x3E, 0x55}, {0xED, 0xB9}, kAt, 1, 6},
      {"INIR (repeating)", {0x01, 0xFF, 0x02}, {0xED, 0xB2}, kAt, 1, 6},
      {"INIR (last)", {0x01, 0xFF, 0x01}, {0xED, 0xB2}, kAt + 2, 0, 5},
      {"OTIR (repeating)", {0x01, 0xFF, 0x03}, {0xED, 0xB3}, kAt, 1, 6},
      {"OTIR (last)", {0x01, 0xFF, 0x01}, {0xED, 0xB3}, kAt + 2, 0, 5},
  };
  for (const auto& [name, setup, code, to, hit, us] : rows) {
    INFO(name);
    CHECK(measure_once(setup, code, to, hit) == us * 4);
  }
}

TEST_CASE("CPC timing: I/O reaches the bus, and the CRTC, in its ACCC microsecond", "[amstradcpc][timing]") {
  const Code none;
  const std::vector<std::tuple<std::string, Code, Code, int, int>> bus = {
      {"OUT (C),r8", none, {0xED, 0x79}, 3, 3}, {"OUT (C),0", none, {0xED, 0x71}, 3, 3},
      {"OUT (n),A", none, {0xD3, 0xFF}, 3, 3},  {"OUTI", none, {0xED, 0xA3}, 5, 5},
      {"OUTD", none, {0xED, 0xAB}, 5, 5},       {"IN r8,(C)", none, {0xED, 0x78}, 4, 4},
      {"INI", none, {0xED, 0xA2}, 4, 4},        {"IND", none, {0xED, 0xAA}, 4, 4},
      {"IN A,(n)", none, {0xDB, 0xFF}, 3, 3},
  };
  for (const auto& [name, setup, code, discrete, asic] : bus) {
    INFO(name << " at the bus");
    CHECK(io_microsecond(setup, code, 0, false) == discrete);
    CHECK(io_microsecond(setup, code, 3, false) == asic);
  }
  const Code to_crtc = {0x01, 0x00, 0xBD};
  const std::vector<std::tuple<std::string, Code, Code, int, int>> crtc = {
      {"OUT (C),r8", to_crtc, {0xED, 0x79}, 3, 4},
      {"OUT (C),0", to_crtc, {0xED, 0x71}, 3, 4},
      {"OUT (n),A", {0x3E, 0xBD}, {0xD3, 0x00}, 3, 3},
      {"OUTI", {0x01, 0x00, 0xBE}, {0xED, 0xA3}, 5, 5},
  };
  for (const auto& [name, setup, code, discrete, asic] : crtc) {
    INFO(name << " at the CRTC");
    CHECK(io_microsecond(setup, code, 0, true) == discrete);
    CHECK(io_microsecond(setup, code, 3, true) == asic);
  }
}

namespace {

std::int64_t acknowledge(int mode, std::uint8_t sled, int sled_us) {
  Code code(0x4000, 0x00);
  std::fill(code.begin() + 0x100, code.begin() + 0x1F00, sled);
  code[0x1F00] = 0xC3;
  code[0x1F01] = 0x00;
  code[0x1F02] = 0x01;
  std::fill(code.begin() + 0x3000, code.begin() + 0x3101, 0x20);
  code[0x2021] = 0x18;
  code[0x2022] = 0xFE;
  code[0x39] = 0x18;
  code[0x3A] = 0xFE;
  Code boot = {0xF3, 0x31, 0xF0, 0xBF};
  for (const auto& [r, v] : std::initializer_list<std::pair<int, int>>{
           {0, 63}, {1, 40}, {2, 46}, {3, 0x8E}, {4, 38}, {6, 25}, {7, 30}, {9, 7}}) {
    boot.insert(boot.end(), {0x01, static_cast<std::uint8_t>(r), 0xBC, 0xED, 0x49, 0x01, static_cast<std::uint8_t>(v), 0xBD, 0xED, 0x49});
  }
  if (mode == 2) {
    boot.insert(boot.end(), {0x3E, 0x30, 0xED, 0x47, 0xED, 0x5E});
  } else {
    boot.insert(boot.end(), {0xED, 0x56});
  }
  boot.insert(boot.end(), {0x21, 0x00, 0x90, 0xFB, 0xC3, 0x00, 0x01});
  std::copy(boot.begin(), boot.end(), code.begin() + 0x40);
  code[0] = 0xC3;
  code[1] = 0x40;
  code[2] = 0x00;
  auto m = boot_cart(code);
  const std::uint16_t handler = mode == 2 ? 0x2020 : 0x38;
  std::int64_t previous = -1, ack = -1;
  on_each_exec(*m, [&](std::uint16_t pc, std::int64_t now) {
    if (pc == handler && ack < 0 && previous >= 0) {
      ack = now - previous - sled_us * 4;
    }
    if (pc >= 0x100 && pc < 0x1F00) {
      previous = now;
    }
  });
  frames(*m, 1, false);
  return ack;
}

} // namespace

TEST_CASE("CPC timing: an interrupt's acknowledge takes its ACCC duration", "[amstradcpc][timing]") {
  CHECK(acknowledge(1, 0x00, 1) == 5 * 4);  // IM 1 after a NOP
  CHECK(acknowledge(2, 0x00, 1) == 7 * 4);  // IM 2 after a NOP
  // after an instruction whose T-states leave its last microsecond part-used, a microsecond less
  CHECK(acknowledge(1, 0x23, 2) == 4 * 4);  // INC HL
  CHECK(acknowledge(1, 0x1B, 2) == 4 * 4);  // DEC DE
  CHECK(acknowledge(1, 0xF9, 2) == 4 * 4);  // LD SP,HL
  CHECK(acknowledge(2, 0x23, 2) == 6 * 4);
  CHECK(acknowledge(1, 0x7E, 2) == 5 * 4);  // LD A,(HL): 7 T, the full 5 us
  CHECK(acknowledge(1, 0x09, 3) == 5 * 4);  // ADD HL,BC
}

TEST_CASE("CPC timing: block outputs put the decremented B on the bus", "[amstradcpc][timing]") {
  for (const auto& [name, op] : {std::pair{"OUTI", 0xA3}, std::pair{"OUTD", 0xAB}, std::pair{"OTIR", 0xB3}, std::pair{"OTDR", 0xBB}}) {
    INFO(name);
    const Code code = {0xF3, 0x31, 0xF0, 0xBF, 0x21, 0x00, 0x80, 0x01, 0x34, 0x81, 0xED, static_cast<std::uint8_t>(op), 0x18, 0xFE};
    auto m = boot_cart(code);
    std::vector<std::uint16_t> ports;
    m->port_access_observer = [&](std::uint16_t port, bool write) {
      if (write) {
        ports.push_back(port);
      }
    };
    frames(*m, 1, false);
    REQUIRE_FALSE(ports.empty());
    CHECK(ports[0] == 0x8034);
    if (op == 0xB3 || op == 0xBB) {
      REQUIRE(ports.size() > 1);
      CHECK(ports[1] == 0x7F34);
    }
  }
}
