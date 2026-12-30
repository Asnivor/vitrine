// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/ez80/ez80.h"
#include "devices/cpu/ez80/ez80_disassembler.h"
#include "devices/cpu/z80/z80.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <format>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace {

using vitrine::devices::disassemble_ez80;
using vitrine::devices::Ez80;

struct Bus {
  std::map<std::uint32_t, std::uint8_t> memory;
  std::map<std::uint16_t, std::uint8_t> inputs;
  std::vector<std::pair<std::uint16_t, std::uint8_t>> outputs;
  int clocks = 0;
  bool beyond = false;

  std::uint8_t read(std::uint32_t address) {
    ++clocks;
    beyond = beyond || address > 0xFFFFFF;
    const auto found = memory.find(address);
    return found == memory.end() ? std::uint8_t{0} : found->second;
  }
  void write(std::uint32_t address, std::uint8_t value) {
    ++clocks;
    beyond = beyond || address > 0xFFFFFF;
    memory[address] = value;
  }
  std::uint8_t in(std::uint16_t port) {
    ++clocks;
    const auto found = inputs.find(port);
    return found == inputs.end() ? static_cast<std::uint8_t>(port >> 8) : found->second;
  }
  void out(std::uint16_t port, std::uint8_t value) {
    ++clocks;
    outputs.emplace_back(port, value);
  }
  void idle(int count) { clocks += count; }
  void instruction_start(std::uint32_t) {}
};
using Cpu = Ez80<Bus>;

struct Fixture {
  Bus bus;
  Cpu cpu{bus};
  Fixture(bool adl, std::uint8_t mbase, std::uint32_t pc, const std::vector<int>& code) {
    cpu.power_on();
    cpu.set_adl(adl);
    cpu.set_mbase(mbase);
    cpu.set_pc(adl ? pc : pc & 0xFFFF);
    load(pc, code);
  }
  void load(std::uint32_t address, const std::vector<int>& bytes) {
    for (const int byte : bytes) {
      bus.memory[address++ & 0xFFFFFF] = static_cast<std::uint8_t>(byte);
    }
  }
};

} // namespace

TEST_CASE("the eZ80 keeps 16-bit addresses in the page of MBASE and 24-bit ones in the address space", "[ez80]") {
  {
    Fixture f(false, 0x25, 0x251000, {0xDD, 0x7E, 0xD0}); // LD A,(IX-30h)
    f.cpu.set_pair(Cpu::kIx, 0x000002);
    f.load(0x25FFD2, {0x42});
    f.load(0x24FFD2, {0x99});
    f.cpu.step();
    CHECK(f.cpu.a() == 0x42);
  }
  {
    Fixture f(true, 0x34, 0x001000, {0x40, 0xDD, 0x0F, 0x7F}); // LD.SIS (IX+7Fh),BC
    f.cpu.set_pair(Cpu::kIx, 0x12FFF0);
    f.cpu.set_pair(Cpu::kBc, 0x00BEEF);
    f.cpu.step();
    CHECK(f.bus.read(0x34006F) == 0xEF);
    CHECK(f.bus.read(0x340070) == 0xBE);
  }
  {
    Fixture f(true, 0, 0x001000, {0xC5, 0xD1, 0xFF}); // PUSH BC, POP DE, RST 38h
    f.cpu.set_pair(Cpu::kBc, 0x123456);
    f.cpu.step();
    CHECK(f.cpu.pair(Cpu::kSp) == 0xFFFFFD);
    CHECK(f.bus.read(0xFFFFFF) == 0x12);
    f.cpu.step();
    CHECK(f.cpu.pair(Cpu::kDe) == 0x123456);
    CHECK(f.cpu.pair(Cpu::kSp) == 0);
    f.cpu.step();
    CHECK(f.cpu.pc() == 0x38);
    CHECK_FALSE(f.bus.beyond);
  }
}

TEST_CASE("the eZ80's 24-bit sums take the half carry out of bit 11", "[ez80]") {
  struct Case {
    std::vector<int> code;
    std::uint32_t hl, other;
    std::uint8_t flags;
    std::uint32_t result;
    bool half;
  };
  for (const Case& c : {Case{{0x09}, 0x000800, 0x000800, 0, 0x001000, true},
                        Case{{0x09}, 0x080000, 0x080000, Cpu::kHalf, 0x100000, false},
                        Case{{0xED, 0x4A}, 0x000FFF, 0, Cpu::kCarry, 0x001000, true},
                        Case{{0xED, 0x42}, 0x001000, 1, 0, 0x000FFF, true}}) {
    Fixture f(true, 0, 0x001000, c.code);
    f.cpu.set_pair(Cpu::kHl, c.hl);
    f.cpu.set_pair(Cpu::kBc, c.other);
    f.cpu.set_f(c.flags);
    f.cpu.step();
    CHECK(f.cpu.pair(Cpu::kHl) == c.result);
    CHECK(((f.cpu.f() & Cpu::kHalf) != 0) == c.half);
  }
}

TEST_CASE("the eZ80's suffixes change the mode with a jump, and a call remembers the way back", "[ez80]") {
  {
    Fixture f(true, 0x12, 0x001000, {0x40, 0xCA, 0x56, 0x34}); // JP.SIS Z,3456h
    f.cpu.set_f(Cpu::kZero);
    f.cpu.step();
    CHECK_FALSE(f.cpu.adl());
    CHECK(f.cpu.pc() == 0x123456);
  }
  for (const bool taken : {true, false}) {
    Fixture f(false, 0x12, 0x121000, {0x5B, 0xD2, 0xBC, 0x9A, 0x78}); // JP.LIL NC,789ABCh
    f.cpu.set_f(taken ? 0 : Cpu::kCarry);
    f.cpu.step();
    CHECK(f.cpu.adl() == taken);
    CHECK(f.cpu.pc() == (taken ? 0x789ABCu : 0x121005u));
  }
  {
    Fixture f(false, 0x12, 0x121000, {0x49, 0xFD, 0xE9}); // JP.LIS (IY)
    f.cpu.set_pair(Cpu::kIy, 0x345678);
    f.cpu.step();
    CHECK(f.cpu.adl());
    CHECK(f.cpu.pc() == 0x345678);
  }
  {
    Fixture f(true, 0x12, 0x001000, {0x40, 0xE9}); // JP.SIS (HL)
    f.cpu.set_pair(Cpu::kHl, 0x345678);
    f.cpu.step();
    CHECK_FALSE(f.cpu.adl());
    CHECK(f.cpu.pc() == 0x125678);
  }
  { // Z80 mode calls an ADL routine, which comes back with RET.LIL.
    Fixture f(false, 0x12, 0x121000, {0x52, 0xCC, 0xBC, 0x9A, 0x78});
    f.load(0x789ABC, {0x5B, 0xC9});
    f.cpu.set_f(Cpu::kZero);
    f.cpu.set_pair(Cpu::kSp, 0x050000);
    f.cpu.step();
    CHECK(f.cpu.adl());
    CHECK(f.cpu.pc() == 0x789ABC);
    CHECK(f.cpu.pair(Cpu::kSp) == 0x04FFFD);
    CHECK(f.bus.read(0x04FFFD) == 0x02);
    f.cpu.step();
    CHECK_FALSE(f.cpu.adl());
    CHECK(f.cpu.pc() == 0x121005);
    CHECK(f.cpu.pair(Cpu::kSp) == 0x050000);
  }
  { // ADL mode calls a Z80 routine (as MOS starts Z80 programs), which comes back with RET.LIS.
    Fixture f(true, 0x12, 0x345678, {0x49, 0xCD, 0x00, 0x20});
    f.load(0x122000, {0x49, 0xC9});
    f.cpu.set_pair(Cpu::kSp, 0x050000);
    f.cpu.set_sps(0x8000);
    f.cpu.step();
    CHECK_FALSE(f.cpu.adl());
    CHECK(f.cpu.pc() == 0x122000);
    f.cpu.step();
    CHECK(f.cpu.adl());
    CHECK(f.cpu.pc() == 0x34567C);
    CHECK(f.cpu.pair(Cpu::kSp) == 0x050000);
    CHECK(f.cpu.sps() == 0x8000);
  }
}

TEST_CASE("the eZ80 traps on what it doesn't know", "[ez80]") {
  struct Case {
    std::vector<int> code;
    std::uint32_t good; // the bytes before the address it saves
  };
  const std::vector<Case> cases = {{{0xDD, 0x00}, 1},
                                   {{0xFD, 0x80}, 1},
                                   {{0xDD, 0xDD, 0x21}, 1},
                                   {{0xFD, 0xED, 0x4A}, 1},
                                   {{0xCB, 0x30}, 1},
                                   {{0xED, 0x0A}, 1},
                                   {{0xED, 0x70}, 1},
                                   {{0xED, 0xC7}, 1},
                                   {{0xED, 0xD7}, 1},
                                   {{0xED, 0x77}, 1},
                                   {{0xED, 0xFF}, 1},
                                   {{0xDD, 0xCB, 0x05, 0x40}, 2},
                                   {{0xFD, 0xCB, 0x05, 0x36}, 2}};
  for (const Case& c : cases) {
    std::vector<int> code = {0xED, 0x7D}; // STMIX
    code.insert(code.end(), c.code.begin(), c.code.end());
    INFO(std::format("{:02X} {:02X}", c.code[0], c.code[1]));
    {
      Fixture f(true, 0x12, 0x345676, code);
      f.cpu.set_pair(Cpu::kSp, 0x050000);
      f.cpu.step();
      f.cpu.step();
      const std::uint32_t back = 0x345678 + c.good;
      CHECK(f.cpu.pc() == 0);
      CHECK(f.cpu.pair(Cpu::kSp) == 0x04FFFC);
      CHECK(f.bus.read(0x04FFFC) == 3);
      CHECK(f.bus.read(0x04FFFD) == (back & 0xFF));
      CHECK(f.bus.read(0x04FFFF) == back >> 16);
    }
    {
      Fixture f(false, 0x12, 0x125676, code);
      f.cpu.set_pair(Cpu::kSp, 0x050000);
      f.cpu.set_sps(0x8000);
      f.cpu.step();
      f.cpu.step();
      CHECK(f.cpu.pc() == 0x120000);
      CHECK(f.cpu.sps() == 0x7FFE);
      CHECK(f.bus.read(0x127FFE) == ((0x5678 + c.good) & 0xFF));
      CHECK(f.bus.read(0x04FFFF) == 2);
    }
    const auto text = disassemble_ez80(
        0, true, [&](std::uint32_t at) { return static_cast<std::uint8_t>(at < c.code.size() ? c.code[at] : 0); });
    CHECK(text.text == "TRAP");
  }
}

TEST_CASE("the eZ80's block instructions: ports, counts, suffixes and clocks", "[ez80]") {
  struct Io {
    int op;
    std::uint16_t port;
    std::uint32_t bc, de;
    bool input, up, repeat;
  };
  // From BC 000310 and DE 004020, each after one turn.
  for (const Io& c :
       {Io{0xA2, 0x0310, 0x0210, 0x4020, true, true, false}, Io{0xBB, 0x0310, 0x0210, 0x4020, false, false, true},
        Io{0x82, 0x0010, 0x0211, 0x4020, true, true, false}, Io{0x9A, 0x0010, 0x020F, 0x4020, true, false, true},
        Io{0x83, 0x0010, 0x0211, 0x4020, false, true, false}, Io{0x9B, 0x0010, 0x020F, 0x4020, false, false, true},
        Io{0x84, 0x0310, 0x0211, 0x4020, true, true, false}, Io{0xAC, 0x0310, 0x020F, 0x4020, false, false, false},
        Io{0x94, 0x4020, 0x030F, 0x4021, true, true, true}, Io{0xBC, 0x4020, 0x030F, 0x401F, false, false, true},
        Io{0xC2, 0x4020, 0x030F, 0x4020, true, true, true}, Io{0xCB, 0x4020, 0x030F, 0x4020, false, false, true}}) {
    INFO(std::format("ED {:02X}", c.op));
    Fixture f(true, 0, 0x001000, {0xED, c.op});
    f.cpu.set_pair(Cpu::kHl, 0x020000);
    f.cpu.set_pair(Cpu::kBc, 0x000310);
    f.cpu.set_pair(Cpu::kDe, 0x004020);
    f.bus.inputs[c.port] = 0x9C;
    f.load(0x020000, {0x85});
    f.cpu.step();
    if (c.input) {
      CHECK(f.bus.read(0x020000) == 0x9C);
    } else {
      REQUIRE(f.bus.outputs.size() == 1);
      CHECK(f.bus.outputs[0] == std::pair<std::uint16_t, std::uint8_t>{c.port, std::uint8_t{0x85}});
    }
    CHECK(f.cpu.pair(Cpu::kHl) == (c.up ? 0x020001u : 0x01FFFFu));
    CHECK(f.cpu.pair(Cpu::kBc) == c.bc);
    CHECK(f.cpu.pair(Cpu::kDe) == c.de);
    CHECK(f.cpu.pc() == (c.repeat ? 0x001000u : 0x001002u));
    CHECK((f.cpu.f() & Cpu::kSubtract) != 0);
    CHECK((f.cpu.f() & Cpu::kZero) == 0);
  }
  { // LDIR takes two clocks and three for each byte.
    Fixture f(true, 0, 0x001000, {0xED, 0xB0});
    f.cpu.set_pair(Cpu::kHl, 0x020000);
    f.cpu.set_pair(Cpu::kDe, 0x030000);
    f.cpu.set_pair(Cpu::kBc, 10);
    int steps = 0;
    while (f.cpu.pc() == 0x001000) {
      f.cpu.step();
      ++steps;
    }
    CHECK(steps == 10);
    CHECK(f.bus.clocks == 32);
  }
  { // A suffix is part of what is repeated.
    Fixture f(false, 0x34, 0x343456, {0x5B, 0xED, 0xB0});
    f.cpu.set_pair(Cpu::kHl, 0x020000);
    f.cpu.set_pair(Cpu::kDe, 0x030000);
    f.cpu.set_pair(Cpu::kBc, 2);
    f.load(0x020000, {0x11, 0x22});
    f.cpu.step();
    CHECK(f.cpu.pc() == 0x343456);
    f.cpu.step();
    CHECK(f.cpu.pc() == 0x343459);
    CHECK(f.bus.read(0x030001) == 0x22);
  }
}

TEST_CASE("the eZ80's own instructions", "[ez80]") {
  {
    Fixture f(true, 0, 0x001000, {0xED, 0x7C, 0x40, 0xED, 0x7C}); // MLT SP, MLT.SIS SP
    f.cpu.set_pair(Cpu::kSp, 0x120304);
    f.cpu.set_sps(0x0506);
    f.cpu.step();
    CHECK(f.cpu.pair(Cpu::kSp) == 0x00000C);
    f.cpu.step();
    CHECK(f.cpu.sps() == 0x001E);
  }
  for (const bool adl : {true, false}) {
    Fixture f(adl, 0x12, 0x121000, {0xED, 0x6D}); // LD MB,A
    f.cpu.set_a(0x34);
    f.cpu.step();
    CHECK(f.cpu.mbase() == (adl ? 0x34 : 0x12));
  }
  {
    Fixture f(true, 0, 0x001000, {0xED, 0x74, 0x81}); // TSTIO 81h
    f.cpu.set_pair(Cpu::kBc, 0x123456);
    f.bus.inputs[0x0056] = 0xF0;
    f.cpu.set_f(0x03);
    f.cpu.step();
    CHECK(f.cpu.pc() == 0x001003);
    CHECK((f.cpu.f() & 0xD7) == (Cpu::kSign | Cpu::kHalf));
  }
  for (const auto& [data, flags] :
       {std::pair{0x80, 0x81}, std::pair{0x00, 0x45}, std::pair{0x03, 0x05}}) { // IN0 B,(42h)
    Fixture f(true, 0, 0x001000, {0xED, 0x00, 0x42});
    f.bus.inputs[0x0042] = static_cast<std::uint8_t>(data);
    f.cpu.set_f(0xFF);
    f.cpu.step();
    CHECK((f.cpu.f() & 0xD7) == flags);
    CHECK(f.cpu.pair(Cpu::kBc) >> 8 == static_cast<std::uint32_t>(data));
  }
  {
    Fixture f(true, 0, 0x001000, {0xED, 0x12, 0xFE, 0xED, 0x65, 0x02, 0xED, 0x17, 0xDD, 0x31, 0x00});
    f.cpu.set_pair(Cpu::kIx, 0x020001);
    f.cpu.set_pair(Cpu::kSp, 0x050000);
    f.cpu.set_pair(Cpu::kHl, 0x04FFFD);
    f.load(0x020001, {0xEF, 0xCD, 0xAB});
    f.cpu.step(); // LEA DE,IX-2
    CHECK(f.cpu.pair(Cpu::kDe) == 0x01FFFF);
    f.cpu.step(); // PEA IX+2
    f.cpu.step(); // LD DE,(HL)
    CHECK(f.cpu.pair(Cpu::kDe) == 0x020003);
    f.cpu.step(); // LD IY,(IX+0)
    CHECK(f.cpu.pair(Cpu::kIy) == 0xABCDEF);
  }
}

TEST_CASE("the eZ80's interrupts take a 16-bit vector from the table at I", "[ez80]") {
  Fixture f(true, 0, 0x041000, {0xFB, 0x00, 0x76}); // EI, NOP, HALT
  f.cpu.set_pair(Cpu::kSp, 0x050000);
  f.load(0x000018, {0x34, 0x12});
  f.cpu.step();
  CHECK_FALSE(f.cpu.accepts_interrupt()); // not right after EI
  f.cpu.step();
  CHECK(f.cpu.accepts_interrupt());
  f.cpu.step();
  CHECK(f.cpu.halted());
  const int before = f.bus.clocks;
  f.cpu.interrupt(0x18);
  CHECK(f.bus.clocks - before == 10); // and a clock more with the mode byte of MADL
  CHECK_FALSE(f.cpu.halted());
  CHECK_FALSE(f.cpu.accepts_interrupt());
  CHECK(f.cpu.pc() == 0x001234);
  CHECK(f.cpu.pair(Cpu::kSp) == 0x04FFFD);
  CHECK(f.bus.read(0x04FFFD) == 0x03);
  CHECK(f.bus.read(0x04FFFF) == 0x04);

  Fixture z(false, 0x12, 0x121000, {0xFB, 0x00});
  z.cpu.set_sps(0x8000);
  z.load(0x120018, {0x34, 0x12});
  z.cpu.step();
  z.cpu.step();
  z.cpu.interrupt(0x18);
  CHECK(z.cpu.pc() == 0x121234);
  CHECK(z.cpu.sps() == 0x7FFE);
  z.cpu.request_nmi();
  z.cpu.step();
  CHECK(z.cpu.pc() == 0x120066);
}

TEST_CASE("the eZ80's disassembler", "[ez80]") {
  struct Case {
    bool adl;
    std::vector<int> code;
    std::string text;
  };
  for (const Case& c :
       {Case{true, {0x21, 0x56, 0x34, 0x12}, "LD HL, 123456h"}, Case{false, {0x21, 0x56, 0x34}, "LD HL, 3456h"},
        Case{false, {0x5B, 0x21, 0x56, 0x34, 0x12}, "LD.LIL HL, 123456h"}, Case{true, {0x49, 0xD7}, "RST.LIS 10h"},
        Case{true, {0xDD, 0x36, 0xFE, 0x12}, "LD (IX-02h), 12h"}, Case{true, {0xDD, 0x66, 0x05}, "LD H, (IX+05h)"},
        Case{true, {0xFD, 0x7C}, "LD A, IYH"}, Case{true, {0xDD, 0x31, 0x05}, "LD IY, (IX+05h)"},
        Case{true, {0xFD, 0xCB, 0x05, 0x46}, "BIT 0, (IY+05h)"}, Case{true, {0xED, 0x32, 0x80}, "LEA IX, IX-80h"},
        Case{true, {0xED, 0x39, 0x9A}, "OUT0 (9Ah), A"}, Case{true, {0xED, 0x94}, "INI2R"},
        Case{true, {0xED, 0x93}, "OTIMR"}, Case{true, {0x18, 0xFE}, "JR 000100h"},
        Case{false, {0x5B, 0xC9}, "RET.LIL"}}) {
    const auto got = disassemble_ez80(0x100, c.adl, [&](std::uint32_t at) {
      return static_cast<std::uint8_t>(at - 0x100 < c.code.size() ? c.code[at - 0x100] : 0);
    });
    CHECK(got.text == c.text);
    CHECK(got.length == static_cast<int>(c.code.size()));
  }
}

namespace {

// One memory for each processor, filled alike: they stay alike for as long as the two write the same.
struct Flat {
  std::array<std::uint8_t, 0x10000> memory{};
  std::map<std::uint16_t, std::uint8_t> writes;
  std::vector<std::pair<std::uint16_t, std::uint8_t>> outputs;
  int fetches = 0;
  std::uint16_t next = 0;

  void store(std::uint16_t address, std::uint8_t value) {
    memory[address] = value;
    writes[address] = value;
  }
};
struct ZLink {
  Flat* bus;
  std::uint8_t FetchMemory(std::uint16_t a) { return bus->memory[a]; }
  std::uint8_t ReadMemory(std::uint16_t a) { return bus->memory[a]; }
  void WriteMemory(std::uint16_t a, std::uint8_t v) { bus->store(a, v); }
  std::uint8_t ReadHardware(std::uint16_t a) { return static_cast<std::uint8_t>(a >> 8 ^ a); }
  void WriteHardware(std::uint16_t a, std::uint8_t v) { bus->outputs.emplace_back(a, v); }
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t pc) {
    ++bus->fetches;
    bus->next = pc;
  }
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
struct ELink {
  Flat* bus;
  std::uint8_t read(std::uint32_t a) { return bus->memory[a & 0xFFFF]; }
  void write(std::uint32_t a, std::uint8_t v) { bus->store(static_cast<std::uint16_t>(a), v); }
  std::uint8_t in(std::uint16_t a) { return static_cast<std::uint8_t>(a >> 8 ^ a); }
  void out(std::uint16_t a, std::uint8_t v) { bus->outputs.emplace_back(a, v); }
  void idle(int) {}
  void instruction_start(std::uint32_t) {}
};
using Z = vitrine::devices::Z80<ZLink>;
using E = Ez80<ELink>;

std::vector<std::vector<int>> shared_instructions() {
  std::vector<std::vector<int>> all;
  for (int op = 0; op < 256; ++op) {
    if (op != 0xCB && op != 0xDD && op != 0xED && op != 0xFD && op != 0x40 && op != 0x49 && op != 0x52 && op != 0x5B &&
        op != 0x76) {
      all.push_back({op});
    }
    const int z = op & 7;
    // After DD and FD the eZ80 has loads of its own in the first quarter.
    const bool own = op < 0x40 && (z == 7 || op == 0x31 || op == 0x3E);
    const bool after_ed =
        (op >= 0x40 && op < 0x80 &&
         (z < 4 || op == 0x44 || op == 0x45 || op == 0x47 || op == 0x4D || op == 0x57 || op == 0x67 || op == 0x6F)) ||
        (op & 0xE4) == 0xA0;
    all.push_back({0xCB, op});
    if (!own) {
      all.push_back({0xDD, op});
      all.push_back({0xFD, op});
    }
    if (after_ed) {
      all.push_back({0xED, op});
    }
    all.push_back({0xDD, 0xCB, -1, op});
    all.push_back({0xFD, 0xCB, -1, op});
  }
  std::erase_if(all, [](const std::vector<int>& code) {
    return disassemble_ez80(0, false, [&](std::uint32_t at) {
             return static_cast<std::uint8_t>(at < code.size() ? code[at] : 0);
           }).text == "TRAP";
  });
  return all;
}

} // namespace

TEST_CASE("the eZ80 in Z80 mode does what a Z80 does", "[ez80]") {
  std::uint32_t seed = 0x1234567;
  const auto random = [&seed] {
    seed = seed * 1664525 + 1013904223;
    return static_cast<std::uint8_t>(seed >> 24);
  };
  Flat zbus, ebus;
  for (std::uint8_t& byte : zbus.memory) {
    byte = random();
  }
  ebus.memory = zbus.memory;
  const auto all = shared_instructions();
  int compared = 0;
  std::vector<std::string> failures;
  for (const auto& instruction : all) {
    for (int turn = 0; turn < 40 && failures.size() < 20; ++turn) {
      Z z(ZLink{&zbus});
      ELink link{&ebus};
      E e(link);
      e.power_on();
      for (int k = 0; k < 3; ++k) {
        z.ExecuteOne(); // the reset's tail
      }
      for (std::size_t at = 0; at < instruction.size() + 3; ++at) {
        const int given = at < instruction.size() ? instruction[at] : -1;
        zbus.memory[0x4000 + at] = ebus.memory[0x4000 + at] = given < 0 ? random() : static_cast<std::uint8_t>(given);
      }
      for (Flat* bus : {&zbus, &ebus}) {
        bus->writes.clear();
        bus->outputs.clear();
        bus->fetches = 0;
      }
      // The Z80's registers: PC, SP, A, F, BC, DE, HL, IX, IY and the second set.
      constexpr std::array<std::pair<int, int>, 6> kPairs{{{6, 7}, {8, 9}, {10, 11}, {16, 15}, {18, 17}, {3, 2}}};
      const std::uint8_t a = random(), flags = random();
      z.Regs[1] = 0x40;
      z.Regs[0] = 0;
      z.Regs[4] = a;
      z.Regs[5] = flags;
      z.Q = flags;
      for (int k = 24; k < 32; ++k) {
        z.Regs[static_cast<std::size_t>(k)] = 0;
      }
      e.set_pc(0x4000);
      e.set_a(a);
      e.set_f(flags);
      for (std::size_t k = 0; k < kPairs.size(); ++k) {
        const std::uint8_t high = random(), low = random();
        z.Regs[static_cast<std::size_t>(kPairs[k].first)] = high;
        z.Regs[static_cast<std::size_t>(kPairs[k].second)] = low;
        const auto whole = static_cast<std::uint16_t>(high << 8 | low);
        if (k < 5) {
          e.set_pair(static_cast<int>(k), whole);
        } else {
          e.set_sps(whole);
        }
      }
      for (int guard = 0; guard < 100 && zbus.fetches < 2; ++guard) {
        z.ExecuteOne();
      }
      e.step();
      ++compared;
      // Bits 3 and 5 mean nothing on an eZ80, and its block input and output leave all but Z and N alone.
      const bool block_io = instruction[0] == 0xED && (instruction[1] & 0xE6) == 0xA2;
      const int mask = block_io ? 0x40 : 0xD7;
      const auto word = [&](int k) {
        return z.Regs[static_cast<std::size_t>(kPairs[static_cast<std::size_t>(k)].first)] << 8 |
               z.Regs[static_cast<std::size_t>(kPairs[static_cast<std::size_t>(k)].second)];
      };
      std::string want = std::format("{:04X} {:02X} {:02X} {:04X}", zbus.next, z.Regs[4], z.Regs[5] & mask, word(5));
      std::string got = std::format("{:04X} {:02X} {:02X} {:04X}", e.pc(), e.a(), e.f() & mask, e.sps());
      for (int k = 0; k < 5; ++k) {
        want += std::format(" {:04X}", word(k));
        got += std::format(" {:04X}", e.pair(k));
      }
      if (block_io && !zbus.outputs.empty()) { // OUTI: B goes on the bus before it counts down, on a Z80 after
        zbus.outputs[0].first = static_cast<std::uint16_t>(zbus.outputs[0].first + 0x100);
      }
      if (want != got || zbus.writes != ebus.writes || zbus.outputs != ebus.outputs) {
        std::string code;
        for (const int byte : instruction) {
          code += std::format("{:02X} ", byte & 0xFF);
        }
        failures.push_back(std::format("{}(A {:02X} F {:02X}): Z80 {}, eZ80 {}, writes {}", code, a, flags, want, got,
                                       zbus.writes == ebus.writes ? "alike" : "differ"));
        ebus.memory = zbus.memory;
        break;
      }
    }
  }
  CHECK(compared > 20000);
  for (const std::string& failure : failures) {
    UNSCOPED_INFO(failure);
  }
  CHECK(failures.empty());
}

TEST_CASE("the eZ80 LDIR continues alike after a half-operation savestate", "[ez80]") {
  Fixture first(true, 0, 0x001000, {0xED, 0xB0});
  first.cpu.set_pair(Cpu::kHl, 0x020000);
  first.cpu.set_pair(Cpu::kDe, 0x030000);
  first.cpu.set_pair(Cpu::kBc, 3);
  first.load(0x020000, {0x11, 0x22, 0x33});

  first.cpu.step();

  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  first.cpu.sync_state(writer);

  Fixture second(true, 0, 0x001000, {0xED, 0xB0});
  second.cpu.set_pair(Cpu::kHl, 0x020000);
  second.cpu.set_pair(Cpu::kDe, 0x030000);
  second.cpu.set_pair(Cpu::kBc, 3);
  second.load(0x020000, {0x11, 0x22, 0x33});
  second.cpu.step();

  auto reader = vitrine::emu::StateArchive::reader(state);
  second.cpu.sync_state(reader);
  reader.finish();

  while (first.cpu.pc() == 0x001000) {
    first.cpu.step();
  }
  while (second.cpu.pc() == 0x001000) {
    second.cpu.step();
  }

  CHECK(first.cpu.pair(Cpu::kBc) == 0);
  CHECK(second.cpu.pair(Cpu::kBc) == 0);
  CHECK(first.cpu.pair(Cpu::kHl) == 0x020003);
  CHECK(second.cpu.pair(Cpu::kHl) == 0x020003);
  CHECK(first.cpu.pair(Cpu::kDe) == 0x030003);
  CHECK(second.cpu.pair(Cpu::kDe) == 0x030003);
  CHECK(first.bus.read(0x030000) == 0x11);
  CHECK(second.bus.read(0x030000) == 0x11);
  CHECK(first.bus.read(0x030001) == 0x22);
  CHECK(second.bus.read(0x030001) == 0x22);
  CHECK(first.bus.read(0x030002) == 0x33);
  CHECK(second.bus.read(0x030002) == 0x33);
}

TEST_CASE("the eZ80 leaves HALT and returns an interrupt NMI to 66h", "[ez80]") {
  Fixture fixture(false, 0x12, 0x120100, {0x76}); // HALT
  fixture.cpu.request_nmi();

  fixture.cpu.step();

  // An accepted NMI is one instruction action: it returns the processor to fixed address 0066h in the page.
  CHECK_FALSE(fixture.cpu.halted());
  CHECK(fixture.cpu.pc() == 0x120066);
  CHECK(fixture.cpu.accepts_interrupt() == false);
}
