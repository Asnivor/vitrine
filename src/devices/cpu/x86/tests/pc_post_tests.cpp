// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// IBM's own BIOS on the bench machine: its power-on test tries the CPU, the 8237, 8253, 8255 and 8259, the memory with
// the refresh running, the video memory and the keyboard, and says so on the screen if one of them is wrong. With no disk
// drive the PC then starts the BASIC in its ROM. These take a while in a debug build, so two run by default and the rest
// with "[pc-post]".

#include "devices/cpu/i8086/i8086.h"
#include "devices/cpu/v30/v30.h"
#include "devices/cpu/x86/tests/pc_bench.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <memory>
#include <string>

namespace vitrine::x86_tests {

namespace {

constexpr std::uint64_t kClocksPerSecond = 4772727;

} // namespace

TEST_CASE("IBM PC: the BIOS passes its power-on test and starts BASIC (local)", "[devices][x86][pc-post]") {
  const auto bench = std::make_unique<PcBench<devices::I8088>>(PcModel::kPc, 64);
  if (!bench->load({{0xF6000, "ibm5150/5000019.u29"},
                    {0xF8000, "ibm5150/5000021.u30"},
                    {0xFA000, "ibm5150/5000022.u31"},
                    {0xFC000, "ibm5150/5000023.u32"},
                    {0xFE000, "ibm5150/1501476.u33"}})) {
    SKIP("the IBM PC's ROMs are not in tests/data/local/firmware/ibmpc/ibm5150 (local)");
  }
  const bool started = bench->run_until("Ok", 40 * kClocksPerSecond);
  INFO(bench->screen());
  CHECK(started);
  CHECK(bench->screen().find("The IBM Personal Computer Basic") != std::string::npos);
  CHECK(bench->screen().find("01\n") == std::string::npos); // the errors are 101, 201, 301...
  CHECK(bench->refreshes > 1000);

  // PRINT 6*7, typed.
  for (const int key : {0x19, 0x13, 0x17, 0x31, 0x14, 0x39, 0x07, 0x37, 0x08, 0x1C}) {
    bench->press(static_cast<std::uint8_t>(key));
    bench->press(static_cast<std::uint8_t>(key | 0x80));
  }
  CHECK(bench->run_until(" 42", 5 * kClocksPerSecond));
}

TEST_CASE("IBM PC: the BIOS boots a disk (local)", "[.][devices][x86][pc-post]") {
  const auto bench = std::make_unique<PcBench<devices::I8088>>(PcModel::kPc, 64, true);
  if (!bench->load({{0xFE000, "ibm5150/1501476.u33"}})) {
    SKIP("the IBM PC's ROMs are not in tests/data/local/firmware/ibmpc/ibm5150 (local)");
  }
  bench->insert(boot_disk("READ FROM THE DISK"));
  const bool started = bench->run_until("READ FROM THE DISK", 40 * kClocksPerSecond);
  INFO(bench->screen());
  CHECK(started);
  CHECK(bench->screen().find("601") == std::string::npos); // the diskette test
}

TEST_CASE("IBM XT: the BIOS passes its power-on test and boots a disk (local)", "[devices][x86][pc-post]") {
  const auto bench = std::make_unique<PcBench<devices::I8088>>(PcModel::kXt, 128, true);
  if (!bench->load({{0xF0000, "ibm5160/5000027.u19"}, {0xF8000, "ibm5160/1501512.u18"}})) {
    SKIP("the IBM XT's ROMs are not in tests/data/local/firmware/ibmpc/ibm5160 (local)");
  }
  bench->insert(boot_disk("READ FROM THE DISK"));
  const bool started = bench->run_until("READ FROM THE DISK", 60 * kClocksPerSecond);
  INFO(bench->screen());
  CHECK(started);
  CHECK(bench->screen().find("01\n") == std::string::npos);
}

TEST_CASE("IBM XT: the same with a V20 (local)", "[.][devices][x86][v30][pc-post]") {
  const auto bench = std::make_unique<PcBench<devices::V20>>(PcModel::kXt, 128, true);
  if (!bench->load({{0xF0000, "ibm5160/5000027.u19"}, {0xF8000, "ibm5160/1501512.u18"}})) {
    SKIP("the IBM XT's ROMs are not in tests/data/local/firmware/ibmpc/ibm5160 (local)");
  }
  bench->insert(boot_disk("READ FROM THE DISK"));
  const bool started = bench->run_until("READ FROM THE DISK", 60 * kClocksPerSecond);
  INFO(bench->screen());
  CHECK(started);
  CHECK(bench->screen().find("01\n") == std::string::npos);
}

TEST_CASE("IBM XT: with no disk in the drive the BIOS starts BASIC (local)", "[.][devices][x86][pc-post]") {
  const auto bench = std::make_unique<PcBench<devices::I8088>>(PcModel::kXt, 64, true);
  if (!bench->load({{0xF0000, "ibm5160/5000027.u19"}, {0xF8000, "ibm5160/1501512.u18"}})) {
    SKIP("the IBM XT's ROMs are not in tests/data/local/firmware/ibmpc/ibm5160 (local)");
  }
  const bool started = bench->run_until("Ok", 60 * kClocksPerSecond);
  INFO(bench->screen());
  CHECK(started);
  CHECK(bench->screen().find("The IBM Personal Computer Basic") != std::string::npos);
}

} // namespace vitrine::x86_tests
