// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Derived from: Moira Tests/Common/SSTFile.cpp and Tests/Smoke/Smoke.cpp @ 990e3d5 (github.com/dirkwhoffmann/Moira),
//   Copyright (C) Dirk W. Hoffmann, MIT License (licenses/Moira-MIT.txt)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later: one Catch2 runner over the suite.
//
// The 68000 against the SingleStepTests suite (github.com/SingleStepTests/m68000, MIT): 2,500 recorded
// instructions per opcode family, each with the registers and memory before and after, the cycle count and every
// bus access with its cycle. The suite was recorded from MAME's microcoded 68000, so this runner uses a copy of Moira
// built in its MAME compatibility mode (vitrine_moira_sst, tests/CMakeLists.txt); the machines use its default,
// hardware-accurate mode. The suite is local test data: tests/data/local/m68000/sst/v1/*.json.bin.

#include "Moira.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::m68000_sst {

namespace {

// ---- The suite's binary files (Moira's SSTFile reader) ----------------------------------------------------------
//
// Little-endian; every block starts with its size in bytes (including the two header words) and a magic number:
//   File: magic, test count, tests.  Test: size, magic, name, initial state, final state, transactions.
//   State: D0-D7, A0-A6, USP, SSP, SR, PC, the two prefetch words, then (address, word) RAM pairs.
//   Transactions: total cycles, count, then per transaction: type, cycles, and (but for idle) FC, address, data,
//   UDS, LDS.

constexpr std::uint32_t kMagicFile = 0x1A3F5D71;
constexpr std::uint32_t kMagicTest = 0xABC12367;
constexpr std::uint32_t kMagicName = 0x89ABCDEF;
constexpr std::uint32_t kMagicState = 0x01234567;
constexpr std::uint32_t kMagicTransactions = 0x456789AB;

struct SstState {
  std::uint32_t data_registers[8] = {};
  std::uint32_t address_registers[7] = {};
  std::uint32_t usp = 0;
  std::uint32_t ssp = 0;
  std::uint32_t sr = 0;
  std::uint32_t pc = 0;           // the address of the next prefetch
  std::uint32_t prefetch[2] = {}; // IRD, IRC
  std::vector<std::pair<std::uint32_t, std::uint8_t>> ram;
};

struct SstBusCycle {
  enum Type : std::uint8_t {
    kIdle = 0,
    kWrite = 1,
    kRead = 2,
    kTas = 3,
    kReadAddressError = 4,
    kWriteAddressError = 5
  };
  Type type = kIdle;
  std::uint32_t cycles = 0;
  std::uint32_t function_code = 0;
  std::uint32_t address = 0; // A1-A23: no A0 on the bus
  std::uint32_t data = 0;
  bool upper_strobe = false;
  bool lower_strobe = false;
};

struct SstTest {
  std::string name;
  SstState initial;
  SstState final;
  std::uint32_t cycles = 0;
  std::vector<SstBusCycle> bus;
};

struct Cursor {
  const std::uint8_t* position = nullptr;
  const std::uint8_t* end = nullptr;
  bool ok = true;

  std::uint32_t u32() {
    if (end - position < 4) {
      ok = false;
      return 0;
    }
    const std::uint32_t value = static_cast<std::uint32_t>(position[0]) | static_cast<std::uint32_t>(position[1]) << 8 |
                                static_cast<std::uint32_t>(position[2]) << 16 |
                                static_cast<std::uint32_t>(position[3]) << 24;
    position += 4;
    return value;
  }
  std::uint16_t u16() {
    if (end - position < 2) {
      ok = false;
      return 0;
    }
    const auto value = static_cast<std::uint16_t>(position[0] | position[1] << 8);
    position += 2;
    return value;
  }
  std::uint8_t u8() {
    if (end - position < 1) {
      ok = false;
      return 0;
    }
    return *position++;
  }
  // Checks a block's magic number, steps past the block, and returns a cursor over its payload.
  Cursor block(std::uint32_t magic) {
    const std::uint8_t* start = position;
    const std::uint32_t size = u32();
    if (u32() != magic || size < 8 || static_cast<std::size_t>(end - start) < size) {
      ok = false;
    }
    if (!ok) {
      return {position, position, false};
    }
    position = start + size;
    return {start + 8, start + size, true};
  }
};

bool read_state(Cursor& parent, SstState& state) {
  Cursor cursor = parent.block(kMagicState);
  for (auto& value : state.data_registers) {
    value = cursor.u32();
  }
  for (auto& value : state.address_registers) {
    value = cursor.u32();
  }
  state.usp = cursor.u32();
  state.ssp = cursor.u32();
  state.sr = cursor.u32();
  state.pc = cursor.u32();
  state.prefetch[0] = cursor.u32();
  state.prefetch[1] = cursor.u32();
  state.ram.clear();
  for (std::uint32_t count = cursor.u32(); count != 0 && cursor.ok; --count) {
    const std::uint32_t address = cursor.u32();
    const std::uint16_t word = cursor.u16(); // big-endian within the word
    state.ram.emplace_back(address, static_cast<std::uint8_t>(word >> 8));
    state.ram.emplace_back(address | 1, static_cast<std::uint8_t>(word));
  }
  return cursor.ok;
}

class SstFile {
public:
  bool open(const std::filesystem::path& path) {
    std::FILE* file = std::fopen(path.string().c_str(), "rb");
    if (file == nullptr) {
      return false;
    }
    std::fseek(file, 0, SEEK_END);
    const long size = std::ftell(file);
    std::fseek(file, 0, SEEK_SET);
    data_.resize(static_cast<std::size_t>(size));
    const bool read = size >= 8 && std::fread(data_.data(), 1, data_.size(), file) == data_.size();
    std::fclose(file);
    if (!read) {
      return false;
    }
    Cursor cursor{data_.data(), data_.data() + data_.size(), true};
    if (cursor.u32() != kMagicFile) {
      return false;
    }
    remaining_ = cursor.u32();
    offset_ = 8;
    return true;
  }

  bool next(SstTest& test) {
    if (remaining_ == 0) {
      return false;
    }
    Cursor file{data_.data() + offset_, data_.data() + data_.size(), true};
    Cursor body = file.block(kMagicTest);
    if (!file.ok) {
      return false;
    }
    Cursor name = body.block(kMagicName);
    const std::uint32_t length = name.u32();
    if (!name.ok || static_cast<std::size_t>(name.end - name.position) < length) {
      return false;
    }
    test.name.assign(reinterpret_cast<const char*>(name.position), length);
    if (!read_state(body, test.initial) || !read_state(body, test.final)) {
      return false;
    }
    Cursor transactions = body.block(kMagicTransactions);
    test.cycles = transactions.u32();
    test.bus.clear();
    for (std::uint32_t count = transactions.u32(); count != 0 && transactions.ok; --count) {
      SstBusCycle cycle;
      cycle.type = static_cast<SstBusCycle::Type>(transactions.u8());
      cycle.cycles = transactions.u32();
      if (cycle.type > SstBusCycle::kWriteAddressError) {
        return false;
      }
      if (cycle.type != SstBusCycle::kIdle) {
        cycle.function_code = transactions.u32();
        cycle.address = transactions.u32();
        cycle.data = transactions.u32();
        cycle.upper_strobe = transactions.u32() != 0;
        cycle.lower_strobe = transactions.u32() != 0;
      }
      test.bus.push_back(cycle);
    }
    if (!transactions.ok || !body.ok) {
      return false;
    }
    offset_ = static_cast<std::size_t>(file.position - data_.data());
    --remaining_;
    return true;
  }

private:
  std::vector<std::uint8_t> data_;
  std::size_t offset_ = 0;
  std::uint32_t remaining_ = 0;
};

// ---- The CPU under test --------------------------------------------------------------------------------------

constexpr std::uint32_t kAddressMask = 0xFFFFFF;

// A bus access as the CPU made it: the clock, direction, size (1 or 2 bytes), address, data, function code.
struct BusAccess {
  std::int64_t cycle = 0;
  bool write = false;
  int size = 0;
  std::uint32_t address = 0;
  std::uint32_t data = 0;
  std::uint8_t function_code = 0;

  bool operator==(const BusAccess&) const = default;
};

class TestCpu : public Moira {
public:
  TestCpu() : ram_(std::size_t{1} << 24) { setModel(CPUModel::M68000); }

  std::uint8_t peek8(std::uint32_t address) const { return ram_[address & kAddressMask]; }
  std::uint16_t peek16(std::uint32_t address) const {
    return static_cast<std::uint16_t>(peek8(address) << 8 | peek8(address + 1));
  }

  void record(bool write, int size, std::uint32_t address, std::uint32_t data) const {
    if (logging_) {
      log_.push_back({getClock(), write, size, address & kAddressMask, data, getFC()});
    }
  }

  void poke(std::uint32_t address, std::uint8_t value) const {
    auto* self = const_cast<TestCpu*>(this);
    self->ram_[address & kAddressMask] = value;
    self->touched_.push_back(address & kAddressMask);
  }

  // Sets the CPU and memory up as a test's initial state describes.
  void load(const SstState& state) {
    for (const std::uint32_t address : touched_) {
      ram_[address] = 0;
    }
    touched_.clear();
    for (const auto& [address, value] : state.ram) {
      poke(address, value);
    }
    reset();
    setSR(static_cast<u16>(state.sr));
    setUSP(state.usp);
    setISP(state.ssp);
    for (int index = 0; index < 8; ++index) {
      setD(index, state.data_registers[index]);
    }
    for (int index = 0; index < 7; ++index) {
      setA(index, state.address_registers[index]);
    }
    // The suite's PC is the next prefetch address, 4 bytes past the instruction.
    setPC(state.pc - 4);
    setPC0(state.pc - 4);
    queue.ird = static_cast<u16>(state.prefetch[0]);
    queue.irc = static_cast<u16>(state.prefetch[1]);
    setClock(0);
  }

  void start_log() {
    log_.clear();
    logging_ = true;
  }
  void stop_log() { logging_ = false; }
  const std::vector<BusAccess>& log() const { return log_; }

private:
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint32_t> touched_;
  mutable std::vector<BusAccess> log_;
  bool logging_ = false;
};

// ---- Comparing a run with the recording ------------------------------------------------------------------------

// The suite counts bus accesses from the start of their cycle; Moira reports them two cycles in.
constexpr std::int64_t kBusCycleOffset = 2;
// The SR bits the 68000 has.
constexpr std::uint32_t kStatusMask = 0xA71F;
constexpr std::uint16_t kStopOpcode = 0x4E72;
constexpr std::uint32_t kSupervisorBit = 0x2000;

std::vector<BusAccess> expected_bus(const SstTest& test) {
  std::vector<BusAccess> result;
  std::int64_t cycle = 0;
  for (const SstBusCycle& bus : test.bus) {
    if (bus.type == SstBusCycle::kRead || bus.type == SstBusCycle::kWrite || bus.type == SstBusCycle::kTas) {
      // A byte travels on the lane its strobe selects; A0 follows from LDS.
      const int size = (bus.upper_strobe && bus.lower_strobe) ? 2 : 1;
      const std::uint32_t address = size == 2 ? bus.address : (bus.address | (bus.lower_strobe ? 1u : 0u));
      const std::uint32_t data = size == 2 ? bus.data : ((bus.upper_strobe ? bus.data >> 8 : bus.data) & 0xFF);
      result.push_back({cycle + kBusCycleOffset, bus.type == SstBusCycle::kWrite, size, address, data,
                        static_cast<std::uint8_t>(bus.function_code)});
    }
    cycle += bus.cycles;
  }
  return result;
}

// A stopped CPU does not prefetch, so the suite's PC has no 4-byte offset after a STOP in supervisor mode.
std::uint32_t pc_offset(const SstTest& test) {
  const bool stops = test.initial.prefetch[0] == kStopOpcode && (test.initial.sr & kSupervisorBit) != 0;
  return stops ? 0 : 4;
}

// What differs between the run and the recording, or empty.
std::string differences(const TestCpu& cpu, const SstTest& test) {
  std::string result;
  const SstState& expected = test.final;
  for (int index = 0; index < 8; ++index) {
    if (cpu.getD(index) != expected.data_registers[index]) {
      result += " D" + std::to_string(index);
    }
  }
  for (int index = 0; index < 7; ++index) {
    if (cpu.getA(index) != expected.address_registers[index]) {
      result += " A" + std::to_string(index);
    }
  }
  if (cpu.getUSP() != expected.usp || cpu.getISP() != expected.ssp) {
    result += " SP";
  }
  if ((cpu.getSR() & kStatusMask) != (expected.sr & kStatusMask)) {
    result += " SR";
  }
  if (((cpu.getPC() + pc_offset(test)) & kAddressMask) != (expected.pc & kAddressMask)) {
    result += " PC";
  }
  for (const auto& [address, value] : expected.ram) {
    if (cpu.peek8(address) != value) {
      result += " RAM";
      break;
    }
  }
  if (cpu.getClock() != static_cast<std::int64_t>(test.cycles)) {
    result += " cycles(" + std::to_string(cpu.getClock()) + " for " + std::to_string(test.cycles) + ")";
  }
  if (expected_bus(test) != cpu.log()) {
    result += " bus";
  }
  return result;
}

std::filesystem::path suite_folder() {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/m68000/sst/v1";
}

std::vector<std::filesystem::path> suite_files() {
  std::vector<std::filesystem::path> files;
  std::error_code error;
  for (const auto& entry : std::filesystem::directory_iterator(suite_folder(), error)) {
    const std::string name = entry.path().filename().string();
    if (name.ends_with(".json.bin")) {
      files.push_back(entry.path());
    }
  }
  std::sort(files.begin(), files.end());
  return files;
}

struct SuiteResult {
  long tests_run = 0;
  long tests_failed = 0;
  std::vector<std::string> failures; // at most a few per file
};

// Runs up to `limit` tests of every file (0: all).
SuiteResult run_suite(long limit) {
  static TestCpu cpu; // 16 MB of RAM: made once
  SuiteResult result;
  for (const auto& path : suite_files()) {
    SstFile file;
    if (!file.open(path)) {
      result.failures.push_back(path.filename().string() + ": cannot be read");
      continue;
    }
    SstTest test;
    int shown = 0;
    for (long index = 0; file.next(test); ++index) {
      if (limit != 0 && index >= limit) {
        break;
      }
      cpu.load(test.initial);
      cpu.start_log();
      cpu.execute();
      cpu.stop_log();
      const std::string difference = differences(cpu, test);
      ++result.tests_run;
      if (!difference.empty()) {
        ++result.tests_failed;
        if (shown < 3) {
          result.failures.push_back(path.filename().string() + " " + test.name + ":" + difference);
          ++shown;
        }
      }
    }
  }
  return result;
}

} // namespace

// Every hook Moira's MAME-mode copy needs: a flat 16 MB memory with each access logged.
u8 Moira::read8(u32 addr) const {
  const auto& cpu = static_cast<const TestCpu&>(*this);
  cpu.record(false, 1, addr, cpu.peek8(addr));
  return cpu.peek8(addr);
}
u16 Moira::read16(u32 addr) const {
  const auto& cpu = static_cast<const TestCpu&>(*this);
  cpu.record(false, 2, addr, cpu.peek16(addr));
  return cpu.peek16(addr);
}
u32 Moira::read32(u32 addr) const { return static_cast<u32>(read16(addr)) << 16 | read16(addr + 2); }
void Moira::write8(u32 addr, u8 val) const {
  const auto& cpu = static_cast<const TestCpu&>(*this);
  cpu.record(true, 1, addr, val);
  cpu.poke(addr, val);
}
void Moira::write16(u32 addr, u16 val) const {
  const auto& cpu = static_cast<const TestCpu&>(*this);
  cpu.record(true, 2, addr, val);
  cpu.poke(addr, static_cast<u8>(val >> 8));
  cpu.poke(addr + 1, static_cast<u8>(val));
}
void Moira::write32(u32 addr, u32 val) const {
  write16(addr, static_cast<u16>(val >> 16));
  write16(addr + 2, static_cast<u16>(val));
}

#include "moira_hooks.h"

TEST_CASE("M68000: SingleStepTests, the first 100 of each instruction (local)", "[m68000]") {
  if (suite_files().empty()) {
    SKIP("the SingleStepTests 68000 suite is not in " + suite_folder().string());
  }
  const SuiteResult result = run_suite(100);
  for (const std::string& failure : result.failures) {
    UNSCOPED_INFO(failure);
  }
  CHECK(result.tests_run == 127 * 100);
  CHECK(result.tests_failed == 0);
}

TEST_CASE("M68000: SingleStepTests, the whole suite (local)", "[.m68000-full]") {
  if (suite_files().empty()) {
    SKIP("the SingleStepTests 68000 suite is not in " + suite_folder().string());
  }
  const SuiteResult result = run_suite(0);
  for (const std::string& failure : result.failures) {
    UNSCOPED_INFO(failure);
  }
  CHECK(result.tests_run == 317'500);
  CHECK(result.tests_failed == 0);
}

} // namespace vitrine::m68000_sst
