// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// test386.asm (Jeff Parsons, Marco Bortolin), a tester for the 80386 that runs in place of a BIOS: real and protected
// mode, paging, faults, rings, virtual 8086 mode and task switches. It is assembled into tests/data/local/x86/test386
// (see docs/x86.md).

#include "devices/cpu/i80386/i80386.h"
#include "devices/cpu/x86/tests/flat_bench.h"
#include "devices/cpu/x86/tests/moo_reader.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <memory>
#include <sstream>
#include <string>

namespace {

using vitrine::devices::X86Model;

std::string read_file(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

// The text without carriage returns and spaces at the ends of lines.
std::string tidied(const std::string& text) {
  std::string result;
  for (const char c : text) {
    if (c == '\r') {
      continue;
    }
    if (c == '\n') {
      result.erase(result.find_last_not_of(' ') + 1);
    }
    result += c;
  }
  return result;
}

template <X86Model kModel>
void run_test386(bool direct) {
  const auto folder = vitrine::x86_tests::moo_suite("test386");
  const std::string rom = folder.empty() ? std::string() : read_file(folder / "test386.bin");
  if (rom.size() != 0x20000) {
    SKIP("test386.bin is not in tests/data/local/x86/test386 (local)");
  }
  const auto bench = std::make_unique<vitrine::x86_tests::FlatBench<kModel>>(0x100000);
  bench->direct = direct;
  std::copy(rom.begin(), rom.end(), bench->memory.begin() + 0xE0000);
  bench->writable = 0xE0000;
  bench->cpu.flush_pages();
  int post = -1;
  std::string text;
  bench->on_out = [&](std::uint16_t port, std::uint32_t value) {
    if (port == 0x190) {
      post = static_cast<int>(value & 0xFF);
    } else if (port == 0xE9) {
      text += static_cast<char>(value);
    }
  };
  // The reset vector is at the top of the address space, where the machine has the ROM again.
  bench->cpu.set_real_segment(1, 0xF000);
  for (int i = 0; i < 400'000'000 && post != 0xFF && !bench->cpu.halted(); ++i) {
    bench->cpu.step();
  }
  INFO(std::format("POST {:02X}, at {:04X}:{:08X} EAX {:08X} EBX {:08X} ECX {:08X} EDX {:08X} EFLAGS {:08X}", post,
                   bench->cpu.segment(1).selector, bench->cpu.ip(), bench->cpu.regs[0], bench->cpu.regs[3],
                   bench->cpu.regs[1], bench->cpu.regs[2], bench->cpu.flags()));
  CHECK(post == 0xFF);
  const std::string expected = tidied(read_file(folder / "test386-EE-reference.txt"));
  const std::string actual = tidied(text);
  const std::size_t start = actual.find(expected.substr(0, 40));
  REQUIRE(start != std::string::npos);
  // Four of the 44,926 lines differ: IDIVs of a quotient that doesn't fit, where the reference has a fault and the
  // CPU's divider gives the most negative number (see divide_signed_bitwise; the bytes' case is in SingleStepTests'
  // recordings of a real 80386EX). The suite's README calls this part unverified.
  std::istringstream mine(actual.substr(start));
  std::istringstream theirs(expected);
  std::string got;
  std::string want;
  int overflows = 0;
  int wrong = 0;
  while (std::getline(theirs, want)) {
    REQUIRE(std::getline(mine, got));
    if (got == want) {
      continue;
    }
    if (got.starts_with("F7 IDIV") && want.find("#DE") != std::string::npos) {
      ++overflows;
      continue;
    }
    if (++wrong <= 5) {
      UNSCOPED_INFO("got  " << got << "\nwant " << want);
    }
  }
  CHECK(wrong == 0);
  CHECK(overflows == 4);
}

} // namespace

TEST_CASE("80386: test386.asm passes (local)", "[i80386][x86]") { run_test386<X86Model::k80386Dx>(true); }

TEST_CASE("80386SX: test386.asm passes with every access on the bus (local)", "[.][i80386][x86]") {
  run_test386<X86Model::k80386Sx>(false);
}
