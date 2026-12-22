// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

// The SingleStepTests suites' own file format, MOO (github.com/dbalsom/moo, doc/moo_format_v1.md), for the tests of
// every x86 CPU. Written from the format's description.
namespace vitrine::x86_tests {

// The registers of the 16-bit CPUs' tests, in the file's order.
enum MooRegister16 { kMooAx, kMooBx, kMooCx, kMooDx, kMooCs, kMooSs, kMooDs, kMooEs, kMooSp, kMooBp, kMooSi, kMooDi,
                     kMooIp, kMooFlags, kMooRegisters16 };

// Those of the 80386's.
enum MooRegister32 { kMooCr0, kMooCr3, kMooEax, kMooEbx, kMooEcx, kMooEdx, kMooEsi, kMooEdi, kMooEbp, kMooEsp,
                     kMooCs32, kMooDs32, kMooEs32, kMooFs32, kMooGs32, kMooSs32, kMooEip, kMooEflags, kMooDr6, kMooDr7,
                     kMooRegisters32 };

extern const std::array<const char*, kMooRegisters16> kMooNames16;
extern const std::array<const char*, kMooRegisters32> kMooNames32;

struct MooState {
  std::uint32_t present = 0;  // one bit a register; a final state only has those that changed
  std::array<std::uint32_t, 32> registers{};
  std::uint32_t masked = 0;   // the registers that have a mask
  std::array<std::uint32_t, 32> masks{};
  std::vector<std::pair<std::uint32_t, std::uint8_t>> ram;
  std::vector<std::uint8_t> queue;
};

// One clock of the recorded bus.
struct MooCycle {
  bool ale = false, ready = false, lock = false, intr = false, nmi = false, busy = false; // the pins' levels
  bool bhe = false;            // the BHE# pin's level (low for the upper byte)
  std::uint32_t address = 0;
  std::uint8_t segment = 0;    // S4:S3
  std::uint8_t memory = 0, io = 0; // the 8288's command lines: 1 write, 2 advanced write, 4 read
  std::uint16_t data = 0;
  std::uint8_t status = 0;     // S2:S0, decoded whatever the file's version
  std::uint8_t t_state = 0;    // 0 Ti, 1-4 T1-T4, 5 Tw
  std::uint8_t queue_status = 0;
  std::uint8_t queue_byte = 0;
};

struct MooTest {
  std::uint32_t index = 0;
  std::string name;
  std::vector<std::uint8_t> bytes; // the instruction
  MooState initial, final;
  std::vector<MooCycle> cycles;
  bool has_exception = false;
  std::uint8_t exception = 0;
  std::uint32_t exception_flags_address = 0; // where its FLAGS were pushed
  std::string hash;                // hexadecimal

  // A register's value after the instruction.
  [[nodiscard]] std::uint32_t final_register(int number) const {
    const auto i = static_cast<std::size_t>(number);
    return ((final.present >> number) & 1) != 0 ? final.registers[i] : initial.registers[i];
  }
  [[nodiscard]] std::uint32_t final_mask(int number) const {
    return ((final.masked >> number) & 1) != 0 ? final.masks[static_cast<std::size_t>(number)] : 0xFFFFFFFF;
  }
};

class MooFile {
public:
  // A .MOO or .MOO.gz file; with `size`, only that many of its bytes, for a sample. False if it isn't one.
  bool open(const std::filesystem::path& path, std::size_t size = 0);
  bool next(MooTest& test);

  [[nodiscard]] int version() const { return version_; } // 0x0102 for 1.2
  [[nodiscard]] std::uint32_t count() const { return count_; }
  [[nodiscard]] const std::string& cpu() const { return cpu_; }

private:
  struct Cursor;
  static void read_state(Cursor cursor, MooState& state);
  void read_test(Cursor cursor, MooTest& test) const;

  std::vector<std::uint8_t> data_;
  std::size_t position_ = 0;
  int version_ = 0;
  std::uint32_t count_ = 0;
  std::string cpu_;
  std::uint32_t masked_ = 0; // the file's own register masks
  std::array<std::uint32_t, 32> masks_{};
};

// tests/data/local/x86/<suite>; empty if it isn't there.
[[nodiscard]] std::filesystem::path moo_suite(const char* suite);
// The .MOO files of a folder, by name.
[[nodiscard]] std::vector<std::filesystem::path> moo_files(const std::filesystem::path& folder);
// The suite's withdrawn tests: a file of hashes, one a line.
[[nodiscard]] std::set<std::string> moo_revocations(const std::filesystem::path& file);

} // namespace vitrine::x86_tests
