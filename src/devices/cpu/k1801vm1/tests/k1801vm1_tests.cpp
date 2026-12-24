// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/k1801vm1/k1801vm1.h"
#include "devices/cpu/k1801vm1/pdp11_disassembler.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

using namespace vitrine;
using namespace vitrine::devices;

namespace {

constexpr std::uint16_t kProgramInRom = 0110000;
constexpr std::uint16_t kProgramInRam = 0002000;
constexpr std::uint16_t kPreamble = 0100000;
constexpr std::uint16_t kSystemRegister = 0177716;

// The memories a program can run from: one that replies at once, and the BK's dynamic memory, which the video
// controller lets the processor into once in every 4 clocks of 3 MHz or 5 1/3 of 4 MHz.
enum class Memory { Rom, Ram, FastRam };

struct Access {
  bool write = false;
  std::uint16_t address = 0;
  std::int64_t strobe = 0;
  std::uint16_t value = 0;
  bool byte = false;
};

// 60 KB of memory and nothing above it. It keeps a log of the bus.
struct Bus {
  Memory memory = Memory::Rom;
  std::vector<std::uint8_t> bytes = std::vector<std::uint8_t>(0x10000);
  std::vector<Access> log;
  std::int64_t origin = 0; // the time of the preamble's first fetch, which the memory's phase counts from
  bool aligned = false;
  std::uint8_t requests = 0;
  std::uint16_t vector = 0060;
  int resets = 0;
  std::uint16_t hole = 0170000; // nothing replies here either
  bool memory_at_top = false; // with it the console mode has somewhere to save its state

  static constexpr std::uint16_t kTop = 0170000;

  void put(std::uint16_t address, std::uint16_t value) {
    bytes[address] = static_cast<std::uint8_t>(value & 0xFF);
    bytes[address + 1u] = static_cast<std::uint8_t>(value >> 8);
  }
  std::uint16_t get(std::uint16_t address) const {
    const std::size_t even = address & 0xFFFEu;
    return static_cast<std::uint16_t>(bytes[even] | (bytes[even + 1] << 8));
  }

  // When a dynamic memory cycle asked for at `strobe` is answered.
  std::int64_t granted(std::int64_t strobe) const {
    if (memory == Memory::Ram) {
      constexpr std::int64_t kPhase = 3;
      return strobe + ((kPhase - strobe) % 8 + 8) % 8 + 8;
    }
    const auto ticks = [](std::int64_t half) { return (half / 2) * 6 + (half % 2) * 4; }; // of 24 MHz
    constexpr std::int64_t kPhase = 5;
    const std::int64_t start = ticks(strobe);
    const std::int64_t grant = start + ((kPhase - start) % 32 + 32) % 32;
    std::int64_t edge = strobe - strobe % 2;
    while (ticks(edge) < grant + 12) {
      edge += 2;
    }
    return edge + 3;
  }

  std::int64_t reply(std::uint16_t address, std::int64_t strobe, std::int64_t at_once) const {
    if ((address >= kTop && !memory_at_top) || address == hole) {
      return kK1801NoReply;
    }
    if (memory != Memory::Rom && address < 0x8000) {
      return granted(strobe - origin) + origin;
    }
    return strobe + at_once;
  }

  std::int64_t read_reply(std::uint16_t address, std::int64_t strobe) {
    if (address == kPreamble && !aligned) {
      constexpr std::int64_t kFirstStrobe = 15;
      origin = strobe - kFirstStrobe;
      aligned = true;
    }
    log.push_back({false, address, strobe});
    return reply(address, strobe, K1801Vm1<Bus>::kReadAtOnce);
  }
  std::int64_t write_reply(std::uint16_t address, std::int64_t strobe) {
    if (address >= kTop) {
      log.push_back({true, address, strobe});
    }
    return reply(address, strobe, K1801Vm1<Bus>::kWriteAtOnce);
  }
  std::uint16_t read_word(std::uint16_t address, std::int64_t time) {
    if (address >= kTop && !memory_at_top) {
      log.push_back({false, address, time - K1801Vm1<Bus>::kReadAtOnce});
      return (address & 0xFFFE) == kSystemRegister ? 0100200 : 0;
    }
    return get(address);
  }
  void write_word(std::uint16_t address, std::uint16_t value, std::int64_t time) {
    log.push_back({true, address, time, value});
    if (address < kTop || memory_at_top) {
      put(address & 0xFFFE, value);
    }
  }
  void write_byte(std::uint16_t address, std::uint8_t value, std::int64_t time) {
    log.push_back({true, address, time, value, true});
    bytes[address] = value;
  }
  std::uint8_t interrupt_requests(std::int64_t) const { return requests; }
  std::uint16_t take_interrupt(K1801Vm1Request request, std::int64_t) {
    requests &= static_cast<std::uint8_t>(~request);
    return vector;
  }
  void bus_reset(std::int64_t) { ++resets; }
  void instruction(std::uint16_t) {}
};

struct Machine {
  Bus bus;
  K1801Vm1<Bus> cpu{bus};

  explicit Machine(Memory memory = Memory::Rom) { bus.memory = memory; }

  void program(std::uint16_t address, std::initializer_list<std::uint16_t> words) {
    for (const std::uint16_t word : words) {
      bus.put(address, word);
      address = static_cast<std::uint16_t>(address + 2);
    }
  }
  // Registers and status loaded by a program in quick memory, which then jumps to `start`.
  void begin(std::uint16_t start, const std::array<std::uint16_t, 8>& registers) {
    std::uint16_t address = kPreamble;
    for (std::uint16_t number = 0; number < 7; ++number) {
      program(address, {static_cast<std::uint16_t>(0012700 + number), registers[number]});
      address = static_cast<std::uint16_t>(address + 4);
    }
    program(address, {0106427, registers[7], 0000137, start});
    cpu.power_on();
    for (int count = 0; count < 9; ++count) {
      cpu.step();
    }
  }
  void steps(int count) {
    for (int index = 0; index < count; ++index) {
      cpu.step();
    }
  }
};

constexpr std::array<std::uint16_t, 8> kRegisters = {04000, 04100, 04200, 04300, 04400, 04500, 01000, 0340};

struct Recorded {
  Memory memory;
  std::array<std::uint16_t, 8> registers; // R0 to R5, SP and the status
  std::vector<std::uint16_t> program;
  std::uint32_t digest;
};

// Random programs and the FNV-1a digest of their first hundred bus cycles: direction, address, time, data. Each was run
// on the gate-level model of the chip (vm1_qbus.v of github.com/1801BM1/cpu11, with the same author's 1801VP1-037 for
// the dynamic memory) and gave the same cycles at the same half clocks.
const std::vector<Recorded>& recorded() {
  // clang-format off
  static const std::vector<Recorded> kPrograms = {
    {Memory::Rom,
     {04017, 04104, 04212, 04324, 04424, 04516, 01000, 0341},
     {0150264, 030, 0267, 0160110, 0105414, 010025, 05067, 036, 0111122, 05735, 0110635, 032207, 0130441, 05061,
      042, 0165056, 0106270, 040, 061134, 0105103, 065527, 060303, 050404, 0105076, 052, 06742, 06363, 066,
      074023, 031446, 053370, 050, 0131034, 043075, 064, 0161711, 0106205, 077401, 03002, 0101000},
     0x41E78FBD},
    {Memory::Rom,
     {04032, 04102, 04217, 04322, 04427, 04500, 01000, 0345},
     {074154, 051614, 0112173, 0134, 0114715, 0146244, 0144, 0105237, 0361, 0144, 0105214, 024724, 074057,
      03401, 0113014, 010204, 06775, 060, 025454, 074315, 0120305, 0104400, 063511, 0105104, 060155, 042362,
      0110, 0102402, 0243, 0105331, 0105026, 0104400, 0116354, 0150, 0400, 074540, 02401, 026410, 012, 05316},
     0xD6121C33},
    {Memory::Rom,
     {04016, 04132, 04210, 04317, 04436, 04536, 01000, 0345},
     {0151065, 026, 0166651, 0134, 0401, 074577, 012, 0112644, 024512, 020051, 0131213, 0105104, 05324, 0350,
      00, 0104400, 077302, 0103402, 0121522, 05307, 033525, 06015, 06700, 0105044, 030514, 05461, 042, 0141200,
      0160301, 0106314, 077102, 062444, 0141510, 0106706, 05322, 0105413, 077402, 05732, 0152317, 0123001},
     0x0FF0FAD6},
    {Memory::Rom,
     {04033, 04134, 04202, 04303, 04412, 04500, 01000, 0343},
     {020014, 0141264, 060, 0130352, 06107, 06045, 0141503, 0102001, 0106762, 02, 0105711, 0141412, 0106210,
      0105130, 06110, 077202, 0157264, 0100, 0114, 0105127, 010403, 0102002, 0106700, 060443, 0400, 01401,
      013402, 0313, 0150750, 0250, 0254, 074002, 0121514, 0112204, 031602, 0330, 0102401, 077302, 010775, 044},
     0x2794E794},
    {Memory::Rom,
     {04030, 04120, 04202, 04334, 04416, 04530, 01000, 0354},
     {032301, 0106101, 0140170, 014, 067415, 0130, 0133247, 06221, 05200, 06715, 0244, 05402, 035213, 05015,
      016216, 0122, 05265, 012, 0103402, 0303, 0143452, 041505, 030504, 03400, 021001, 05476, 074, 077002, 0277,
      0117044, 0122, 0272, 01001, 0102401, 0157206, 0122, 0150470, 0100, 0274, 05213},
     0xDC98E87A},
    {Memory::Rom,
     {04030, 04132, 04230, 04306, 04424, 04513, 01000, 0343},
     {0161267, 054, 0276, 074203, 0271, 0106700, 0102400, 05205, 0105055, 077302, 0141742, 040451, 027512, 010,
      043323, 0131557, 0137570, 022, 042, 0121214, 020511, 0160511, 077101, 0111403, 03400, 027317, 0174, 0400,
      0153504, 0100402, 06103, 01000, 03001, 040343, 074460, 0166, 05452, 05754, 020515, 0106113},
     0x6CF5B828},
    {Memory::Ram,
     {04003, 04113, 04206, 04326, 04426, 04530, 01000, 0344},
     {0156222, 0164, 0121421, 0105414, 0105411, 035736, 0105437, 0106213, 06102, 074300, 074257, 02001, 03,
      0110735, 01000, 074265, 0132, 0134411, 021114, 035411, 0101402, 0270, 074362, 00, 0142101, 0157525, 0132,
      0160353, 0100402, 0313, 0110632, 0105410, 040433, 074405, 0105503, 0250, 025113, 0150510, 0106157,
      074111},
     0xAA8D46E8},
    {Memory::Ram,
     {04017, 04130, 04223, 04320, 04404, 04522, 01000, 0356},
     {05061, 052, 061167, 0130, 05347, 0120035, 06233, 0140651, 0124701, 057215, 0134, 0105410, 031504, 05311,
      0137104, 076, 0105603, 0400, 0102400, 05674, 0132, 0400, 0264, 0130544, 0266, 0102001, 06355, 05606,
      074342, 0247, 0116015, 0172, 03400, 026412, 0176, 03, 0263, 050302, 0102000, 0160105},
     0x692ED9EC},
    {Memory::Ram,
     {04014, 04130, 04210, 04332, 04406, 04530, 01000, 0356},
     {0162425, 0106200, 0105543, 051211, 074205, 0100401, 06145, 060640, 0116142, 0144, 0116412, 054, 0101002,
      0106115, 01400, 0115455, 0130116, 061364, 0120, 0161715, 0110450, 0106154, 0131155, 0137172, 0162, 02,
      0101000, 0105606, 0250, 0133015, 043166, 046, 06104, 0207, 02002, 0163437, 02000, 0142711, 074473, 066},
     0x1C86FEAC},
    {Memory::Ram,
     {04035, 04136, 04203, 04315, 04434, 04513, 01000, 0342},
     {0167473, 0132, 050, 061103, 0106746, 033137, 06040, 0143303, 074142, 0151102, 074224, 0101000, 0122166,
      0110, 0105345, 0127014, 010, 05014, 0147112, 0172, 0132504, 0106746, 0105074, 0154, 0125702, 03, 04,
      077301, 077102, 0121205, 0334, 010555, 074233, 0121465, 056, 06310, 00, 06111, 060600, 0142711},
     0xDC5DB41B},
    {Memory::Ram,
     {04016, 04106, 04232, 04327, 04400, 04533, 01000, 0354},
     {021047, 031040, 03000, 0122532, 024526, 06127, 077001, 041301, 0106177, 070, 0105552, 077202, 0260,
      041051, 01400, 0247, 050510, 021444, 06357, 0103000, 074217, 0105603, 0134546, 061500, 07, 0101001,
      074511, 0105064, 022, 0130412, 01401, 074234, 0123036, 0103402, 0265, 0163214, 0310, 0106000, 046653,
      072},
     0xC371E327},
    {Memory::Ram,
     {04020, 04100, 04214, 04334, 04417, 04533, 01000, 0346},
     {034012, 031104, 0144047, 066111, 04, 0101401, 0141514, 042613, 05133, 05066, 0144, 0240, 0117111, 046,
      0106245, 05403, 0105075, 076, 040360, 0144, 041616, 077102, 0106700, 06314, 06757, 0106114, 05310, 06763,
      0106, 06011, 0121454, 0275, 0103400, 025504, 0106254, 0125571, 010, 035552, 0106141, 0126406, 062},
     0xD4DAC1AC},
    {Memory::FastRam,
     {04000, 04102, 04220, 04306, 04430, 04521, 01000, 0350},
     {0101402, 0103402, 0106315, 0141541, 074212, 0105214, 060175, 0122, 016513, 0116, 0106315, 03400, 074460,
      012, 0114073, 0132, 0260, 0150443, 027622, 0130, 021305, 043705, 06750, 077302, 0105070, 070, 05345,
      051314, 0103401, 0105151, 0260, 0102000, 026123, 060, 031504, 074004, 077502, 017732, 036, 0102401},
     0xB6E75FAB},
    {Memory::FastRam,
     {04032, 04112, 04200, 04301, 04413, 04526, 01000, 0352},
     {0162012, 05611, 0100400, 06305, 015620, 0301, 0106746, 0140230, 05164, 034, 05713, 0243, 0131603, 060114,
      052557, 07, 01400, 0121513, 044714, 0111302, 074111, 034660, 0114, 0124776, 040, 0102400, 01000, 0106746,
      0121200, 0102001, 0152241, 0153204, 030320, 0250, 07, 0105005, 0104000, 0121361, 036, 06123},
     0xC3F7E87A},
    {Memory::FastRam,
     {04024, 04130, 04204, 04336, 04410, 04526, 01000, 0355},
     {0160177, 026, 0106270, 00, 0127365, 040, 072, 040141, 0105230, 077002, 05200, 041361, 072, 0110275, 064,
      0117146, 056, 0113533, 0127112, 0146, 0311, 013300, 0120204, 0101002, 010017, 0155633, 03001, 05713,
      0160221, 0106746, 05553, 0140312, 077401, 0110061, 0170, 0262, 0105454, 032413, 077102, 05214},
     0x04D5B7A8},
    {Memory::FastRam,
     {04030, 04132, 04236, 04310, 04430, 04506, 01000, 0340},
     {0140624, 010311, 0141472, 06, 0106201, 0271, 0100402, 032226, 015371, 0124, 0160775, 022, 050725, 0153563,
      0140, 013467, 0104, 0125326, 0131226, 034441, 06104, 020466, 074, 0265, 0111435, 0160307, 04, 0106011,
      03401, 0106251, 0105502, 0161536, 0131013, 036200, 070, 02402, 05764, 0176, 010103, 0101001},
     0xCC25EDCB},
  };
  // clang-format on
  return kPrograms;
}

class Digest {
public:
  void mix(std::int64_t value) {
    for (int shift = 0; shift < 24; shift += 8) {
      value_ = (value_ ^ static_cast<std::uint32_t>((value >> shift) & 0xFF)) * 16777619u;
    }
  }
  [[nodiscard]] std::uint32_t value() const { return value_; }

private:
  std::uint32_t value_ = 2166136261u;
};

// How long an instruction takes when it is repeated in the BK's memory, in clocks.
double clocks_each(std::initializer_list<std::uint16_t> instruction) {
  Machine machine(Memory::Ram);
  constexpr int kCount = 12;
  std::uint16_t address = kProgramInRam;
  for (int count = 0; count < kCount; ++count) {
    machine.program(address, instruction);
    address = static_cast<std::uint16_t>(address + 2 * instruction.size());
  }
  for (std::uint16_t data = 05000; data < 06000; data += 2) {
    machine.bus.put(data, 05000);
  }
  machine.begin(kProgramInRam, {05000, 05010, 05020, 05000, 05000, 0100, 01000, 0});
  machine.steps(4);
  const std::int64_t from = machine.cpu.time();
  machine.steps(4);
  return static_cast<double>(machine.cpu.time() - from) / 8.0;
}

} // namespace

TEST_CASE("1801VM1: every bus cycle of random programs is where the chip has it", "[k1801vm1]") {
  int number = 0;
  for (const Recorded& entry : recorded()) {
    CAPTURE(number++);
    Machine machine(entry.memory);
    for (std::size_t address = 0; address < 0x10000; address += 2) {
      machine.bus.put(static_cast<std::uint16_t>(address), static_cast<std::uint16_t>(address));
    }
    constexpr std::uint16_t kHandlers = 0110000;
    for (std::uint16_t address = kHandlers; address < kHandlers + 0x800; address += 2) {
      machine.bus.put(address, static_cast<std::uint16_t>(0240 + ((address >> 1) & 7)));
    }
    for (const int vector : {0004, 0010, 0014, 0020, 0024, 0030, 0034, 0100}) {
      machine.bus.put(static_cast<std::uint16_t>(vector), static_cast<std::uint16_t>(kHandlers + vector * 16));
      machine.bus.put(static_cast<std::uint16_t>(vector + 2), static_cast<std::uint16_t>(vector & 15));
    }
    const std::uint16_t start = entry.memory == Memory::Rom ? kProgramInRom : kProgramInRam;
    std::uint16_t address = start;
    for (const std::uint16_t word : entry.program) {
      machine.bus.put(address, word);
      address = static_cast<std::uint16_t>(address + 2);
    }
    machine.begin(start, entry.registers);
    machine.steps(120);

    std::size_t first = 0;
    while (first < machine.bus.log.size() && machine.bus.log[first].address != start) {
      ++first;
    }
    constexpr std::size_t kCompared = 100;
    REQUIRE(machine.bus.log.size() >= first + kCompared);
    Digest digest;
    for (std::size_t index = first; index < first + kCompared; ++index) {
      const Access& access = machine.bus.log[index];
      digest.mix(access.write ? 1 : 0);
      digest.mix(access.address);
      digest.mix(access.strobe - machine.bus.log[first].strobe);
      if (access.write) {
        digest.mix(access.value);
        digest.mix(access.byte ? 1 : 0);
      }
    }
    CHECK(digest.value() == entry.digest);
  }
}

// Y. A. Zaltsman's table of instruction times on a BK-0010-01, in microseconds: every one is a whole number of the
// memory's 4-clock turns at 3 MHz.
TEST_CASE("1801VM1: instructions in the BK's memory take the times measured on the machine", "[k1801vm1]") {
  CHECK(clocks_each({0010203}) == 12.0);    // MOV R2,R3: 4.0 us
  CHECK(clocks_each({0060203}) == 12.0);    // ADD R2,R3
  CHECK(clocks_each({0011103}) == 24.0);    // MOV (R1),R3: 4.0 + 4.0
  CHECK(clocks_each({0016103, 0}) == 32.0); // MOV 0(R1),R3: 4.0 + 6.8
  CHECK(clocks_each({0017103, 0}) == 40.0); // MOV @0(R1),R3: 4.0 + 9.4
  CHECK(clocks_each({0010311}) == 32.0);    // MOV R3,(R1): 4.0 + 6.8
  CHECK(clocks_each({0010361, 2}) == 44.0); // MOV R3,2(R1): 4.0 + 10.8
  CHECK(clocks_each({0010371, 2}) == 52.0); // MOV R3,@2(R1): 4.0 + 13.4
  CHECK(clocks_each({0005011}) == 28.0);    // CLR (R1): 4.0 + 5.4
  CHECK(clocks_each({0005061, 2}) == 36.0); // CLR 2(R1): 4.0 + 8.0
  CHECK(clocks_each({0005071, 2}) == 44.0); // CLR @2(R1): 4.0 + 10.8
  CHECK(clocks_each({0011111}) == 40.0);    // MOV (R1),(R1): 4.0 + 4.0 + 5.4
  CHECK(clocks_each({0020011}) == 32.0);    // CMP R0,(R1): 4.0 + 6.8
  CHECK(clocks_each({0020061, 2}) == 40.0); // CMP R0,2(R1): 4.0 + 9.4
  CHECK(clocks_each({0021111}) == 36.0);    // CMP (R1),(R1): 4.0 + 4.0 + 4.0
  CHECK(clocks_each({0074011}) == 32.0);    // XOR R0,(R1): 4.0 + 6.8
  CHECK(clocks_each({0000400}) == 16.0);    // BR: 5.4 us
  CHECK(clocks_each({0001000}) == 16.0);    // BNE: 5.4 us, taken or not
}

TEST_CASE("1801VM1: MOVB to a register hides the carry from the next branch", "[k1801vm1]") {
  Machine machine;
  machine.program(kProgramInRom, {0000261, 0110203, 0103402, 0000240, 0000240, 0000240}); // SEC; MOVB R2,R3; BCS
  machine.begin(kProgramInRom, kRegisters);
  machine.steps(3);
  CHECK(machine.cpu.instruction_address() == kProgramInRom + 6);
  CHECK((machine.cpu.psw() & 1) == 1);

  Machine separated;
  separated.program(kProgramInRom, {0000261, 0110203, 0000240, 0103402, 0000240, 0000240});
  separated.begin(kProgramInRom, kRegisters);
  separated.steps(4);
  CHECK(separated.cpu.instruction_address() == kProgramInRom + 12);
}

TEST_CASE("1801VM1: traps, interrupts and the console mode", "[k1801vm1]") {
  Machine machine;
  machine.program(0004, {0120000, 0});
  machine.program(0010, {0120100, 0});
  machine.program(0060, {0120200, 0200});
  machine.program(0100, {0120300, 0200});
  machine.program(0120000, {0000240, 0000240});
  machine.program(0120100, {0000240, 0000240});
  machine.program(0120200, {0000002, 0000240});
  machine.program(0120300, {0000002, 0000240});

  SECTION("undefined codes take vector 10, a jump to a register and a lost bus cycle vector 4") {
    for (const int code : {0000007, 0000077, 0000210, 0006500, 0070001, 0075000, 0107000, 0170000}) {
      CAPTURE(code);
      machine.program(kProgramInRom, {static_cast<std::uint16_t>(code)});
      machine.begin(kProgramInRom, kRegisters);
      machine.steps(1);
      CHECK(machine.cpu.instruction_address() == 0120100);
      CHECK(machine.bus.get(0774) == kProgramInRom + 2);
    }
    machine.program(kProgramInRom, {0000101});
    machine.begin(kProgramInRom, kRegisters);
    machine.steps(1);
    CHECK(machine.cpu.instruction_address() == 0120000);
    machine.program(kProgramInRom, {0005737, 0170000});
    machine.begin(kProgramInRom, kRegisters);
    const std::int64_t before = machine.cpu.time();
    machine.steps(1);
    CHECK(machine.cpu.instruction_address() == 0120000);
    CHECK((machine.cpu.time() - before) / 2 > 64);
  }
  SECTION("HALT fails to save its state and takes vector 4 too") {
    machine.program(kProgramInRom, {0000000});
    machine.begin(kProgramInRom, kRegisters);
    machine.steps(1);
    CHECK(machine.cpu.instruction_address() == 0120000);
    CHECK(machine.bus.get(0774) == kProgramInRom + 2);
  }
  SECTION("with memory for it the console mode saves its state and holds up interrupts") {
    constexpr std::uint16_t kSavedCounter = 0177674;
    constexpr std::uint16_t kSavedStatus = 0177676;
    machine.bus.memory_at_top = true;
    machine.bus.put(kSystemRegister, 0100000);
    machine.program(0160002, {0120000, 02340});
    machine.program(0120000, {0000012}); // START
    machine.program(kProgramInRom, {0000000, 0000240, 0000240});
    machine.begin(kProgramInRom, kRegisters);
    machine.steps(1);
    CHECK(machine.cpu.instruction_address() == 0120000);
    CHECK(machine.cpu.psw() == 02340);
    CHECK(machine.bus.get(kSavedCounter) == kProgramInRom + 2);
    CHECK(machine.bus.get(kSavedStatus) == 0340);
    CHECK((machine.bus.get(kSystemRegister) & 010) != 0);
    machine.bus.requests = kK1801Halt; // held up by the status
    machine.steps(1);
    CHECK(machine.cpu.instruction_address() == kProgramInRom + 2);
    CHECK(machine.cpu.psw() == 0340);
    CHECK((machine.bus.get(kSystemRegister) & 010) == 0);
  }
  SECTION("a status with bit 10 or 11 sends a bus error to the console") {
    machine.bus.memory_at_top = true;
    machine.bus.hole = 0140000;
    machine.bus.put(kSystemRegister, 0100000);
    machine.bus.put(0177674, 0120400);
    machine.bus.put(0177676, 02340);
    machine.program(0160002, {0120000, 02340});
    machine.program(0120400, {0005037, 0140000}); // CLR @#140000
    machine.program(kProgramInRom, {0000012});
    machine.begin(kProgramInRom, kRegisters);
    machine.steps(1);
    CHECK(machine.cpu.instruction_address() == 0120400);
    machine.steps(1);
    CHECK(machine.cpu.instruction_address() == 0120000);
  }
  SECTION("a stack that isn't there is the end") {
    machine.program(kProgramInRom, {0104000});
    machine.begin(kProgramInRom, {0, 0, 0, 0, 0, 0, 0170010, 0});
    machine.steps(20);
    CHECK(machine.cpu.dead());
  }
  SECTION("the priority bit masks both device interrupts, not the console's") {
    machine.program(kProgramInRom, {0000240, 0000240, 0106427, 0, 0000240, 0000240, 0000240});
    machine.begin(kProgramInRom, kRegisters);
    machine.bus.requests = kK1801Vectored | kK1801Radial2;
    machine.steps(2);
    CHECK(machine.cpu.instruction_address() == kProgramInRom + 4);
    machine.steps(2); // the mask comes off, and IRQ2 goes first
    CHECK(machine.cpu.instruction_address() == 0120300);
    CHECK(machine.bus.get(0774) == kProgramInRom + 010);
    machine.steps(2); // RTI, then VIRQ
    CHECK(machine.cpu.instruction_address() == 0120200);
    CHECK(machine.bus.get(0774) == kProgramInRom + 010);
    machine.bus.requests = kK1801Halt;
    machine.steps(2);
    CHECK(machine.cpu.instruction_address() == 0120000);
  }
  SECTION("WAIT waits") {
    machine.program(kProgramInRom, {0000001, 0000240, 0000240});
    machine.begin(kProgramInRom, {0, 0, 0, 0, 0, 0, 01000, 0});
    machine.steps(10);
    CHECK(machine.cpu.waiting());
    machine.bus.requests = kK1801Vectored;
    machine.steps(1);
    CHECK_FALSE(machine.cpu.waiting());
    CHECK(machine.bus.get(0774) == kProgramInRom + 2);
    machine.steps(1);
    CHECK(machine.cpu.instruction_address() == kProgramInRom + 2);
  }
  SECTION("RESET holds INIT and takes 381 microseconds at 3 MHz") {
    machine.program(kProgramInRom, {0000005, 0000240, 0000240});
    machine.begin(kProgramInRom, kRegisters);
    const int resets = machine.bus.resets;
    const std::int64_t before = machine.cpu.time();
    machine.steps(1);
    CHECK(machine.bus.resets == resets + 1);
    CHECK((machine.cpu.time() - before) / 2 == 1143);
  }
}

TEST_CASE("1801VM1: the timer inside the chip", "[k1801vm1]") {
  K1801Vm1Timer timer;
  timer.power_on();
  timer.set_limit(3, 0);
  timer.set_control(K1801Vm1Timer::kRun, 0);
  CHECK(timer.count(127) == 3);
  CHECK(timer.count(128) == 2);
  CHECK(timer.count(128 * 2) == 1);
  CHECK(timer.count(128 * 3) == 3); // zero takes the limit at once
  CHECK((timer.control(128 * 3) & 0xFF) == K1801Vm1Timer::kRun);

  // FL comes with the second zero after power on, since nothing answers the first request.
  timer.set_control(K1801Vm1Timer::kRun | K1801Vm1Timer::kMonitor, 128 * 3);
  CHECK((timer.control(128 * 6) & K1801Vm1Timer::kElapsed) == 0);
  CHECK((timer.control(128 * 9) & K1801Vm1Timer::kElapsed) != 0);

  timer.set_control(K1801Vm1Timer::kRun | K1801Vm1Timer::kOneShot, 0x10000);
  CHECK((timer.control(0x10000 + 128 * 3) & K1801Vm1Timer::kRun) == 0);

  timer.set_limit(0, 0x20000);
  timer.set_control(K1801Vm1Timer::kRun | K1801Vm1Timer::kDivideBy4, 0x20000);
  CHECK(timer.count(0x20000 + 128 * 4) == 0xFFFF);
  CHECK(timer.count(0x20000 + 128 * 8) == 0xFFFE);
  timer.set_control(K1801Vm1Timer::kRun | K1801Vm1Timer::kDivideBy4 | K1801Vm1Timer::kDivideBy16, 0x40000);
  CHECK(timer.count(0x40000 + 128 * 64) == 0xFFFF);
}

TEST_CASE("1801VM1: a state round trip in mid program", "[k1801vm1]") {
  Machine machine(Memory::Ram);
  machine.program(kProgramInRam, {0012700, 010, 0110203, 0103401, 0010311, 0077004, 0000137, kProgramInRam});
  machine.begin(kProgramInRam, kRegisters);
  machine.steps(11);
  std::vector<std::byte> state;
  auto writer = emu::StateArchive::writer(state);
  machine.cpu.sync_state(writer);
  Machine copy(Memory::Ram);
  copy.bus = machine.bus;
  auto reader = emu::StateArchive::reader(state);
  copy.cpu.sync_state(reader);
  reader.finish();
  machine.steps(200);
  copy.steps(200);
  CHECK(copy.cpu.time() == machine.cpu.time());
  CHECK(copy.cpu.instruction_address() == machine.cpu.instruction_address());
  CHECK(copy.bus.log.size() == machine.bus.log.size());
}

TEST_CASE("PDP-11 disassembler", "[k1801vm1]") {
  std::vector<std::uint8_t> bytes(0x10000);
  const auto text = [&](std::initializer_list<std::uint16_t> words) {
    std::size_t address = 01000;
    for (const std::uint16_t word : words) {
      bytes[address] = static_cast<std::uint8_t>(word & 0xFF);
      bytes[address + 1] = static_cast<std::uint8_t>(word >> 8);
      address += 2;
    }
    const auto result = disassemble_pdp11(01000, [&](std::uint16_t at) { return bytes[at]; });
    return result.text + "|" + std::to_string(result.length);
  };
  CHECK(text({0012706, 01000}) == "MOV #1000,SP|4");
  CHECK(text({0113737, 0177662, 0100}) == "MOVB @#177662,@#100|6");
  CHECK(text({0066163, 2, 4}) == "ADD 2(R1),4(R3)|6");
  CHECK(text({0160102}) == "SUB R1,R2|2");
  CHECK(text({0005067, 0100}) == "CLR 1104|4");
  CHECK(text({0105777, 010}) == "TSTB @1014|4");
  CHECK(text({0001375}) == "BNE 774|2");
  CHECK(text({0103402}) == "BCS 1006|2");
  CHECK(text({0077203}) == "SOB R2,774|2");
  CHECK(text({0004737, 0100000}) == "JSR PC,@#100000|4");
  CHECK(text({0000207}) == "RTS PC|2");
  CHECK(text({0000113}) == "JMP (R3)|2");
  CHECK(text({0104016}) == "EMT 16|2");
  CHECK(text({0104402}) == "TRAP 2|2");
  CHECK(text({0000240}) == "NOP|2");
  CHECK(text({0000257}) == "CCC|2");
  CHECK(text({0000265}) == "SEZ!SEC|2");
  CHECK(text({0106427, 0340}) == "MTPS #340|4");
  CHECK(text({0106746}) == "MFPS -(SP)|2");
  CHECK(text({0006700}) == "SXT R0|2");
  CHECK(text({0006402}) == "MARK 2|2");
  CHECK(text({0074152}) == "XOR R1,@-(R2)|2");
  CHECK(text({0070001}) == ".WORD 70001|2");
  CHECK(text({0000005}) == "RESET|2");
}
