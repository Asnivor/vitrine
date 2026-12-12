// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// VICE's test programs for the VIC-20 (testprogs, local only: tests/data/local/vic20/ref/vice-testprogs), as VICE's
// own test bench runs them: each "exitcode" test of its xvic list, on a PAL VIC-20 with the memory its options name,
// until it writes its result to $910F (0 passed, $FF failed) or its cycle budget runs out. A tool for raising the
// pass count (docs/vic20.md §8), not a check: it writes the results to build/vic20-testprogs.txt.
//
// The harness loads each program as the core's "Put in memory" quick load does, then RUN.

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <future>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace vitrine;

std::filesystem::path local() { return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local"; }
std::filesystem::path testprogs() { return local() / "vic20" / "ref" / "vice-testprogs"; }

struct Test {
  std::string dir, prg, memory = "None";
  std::uint64_t cycles = 0;
  bool expect_error = false;
};

struct Result {
  Test test;
  std::string outcome;
  bool ok = false;
};

std::vector<Test> read_list(const std::filesystem::path& file) {
  std::ifstream in(file);
  std::vector<Test> out;
  std::string line;
  while (std::getline(in, line)) {
    if (line.empty() || line[0] == '#') {
      continue;
    }
    std::vector<std::string> f;
    std::stringstream ss(line);
    for (std::string part; std::getline(ss, part, ',');) {
      f.push_back(part);
    }
    if (f.size() < 4 || f[2] != "exitcode" || f[1].empty() || f[0].rfind("../", 0) != 0) {
      continue;
    }
    Test t;
    t.dir = f[0].substr(3);
    if (t.dir.back() != '/') {
      t.dir += '/';
    }
    t.prg = f[1];
    t.cycles = std::stoull(f[3]);
    bool skip = false;
    for (std::size_t i = 4; i < f.size(); ++i) {
      const auto& o = f[i];
      if (o == "vic20-8k") {
        t.memory = "8K";
      } else if (o == "vic20-32k") {
        t.memory = "35K";
      } else if (o == "expect:error") {
        t.expect_error = true;
      } else if (o.rfind("mount", 0) == 0 || o.rfind("geo", 0) == 0) {
        skip = true;  // cartridges and GeoRAM: not this harness's
      }
    }
    if (!skip) {
      out.push_back(t);
    }
  }
  return out;
}

Result run_one(const Test& t) {
  Result r{t, "", false};
  const auto* f = cores::find_core("vic20");
  host::FirmwareManager fw(local() / "firmware", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", std::string("VicPal"));
  sync.set("memory", t.memory);
  sync.set("drive", std::string("None"));
  sync.set("debug_register", true);
  emu::SettingsValues settings(f->settings_schema());
  settings.set("signal", std::string("Clean"));
  try {
    host::Session s(*f, sync, settings, o);
    const auto path = testprogs() / t.dir / t.prg;
    std::ifstream in(path, std::ios::binary);
    std::vector<std::uint8_t> prg((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (prg.size() < 3) {
      r.outcome = "error: missing " + t.dir + t.prg;
      return r;
    }
    auto* bay = s.core().service<emu::MediaBay>();
    bay->insert(0, std::move(prg), t.prg);
    auto* debug = s.core().service<emu::MemoryDomains>()->find("Debug");
    const auto idle = s.make_input();
    emu::RunFlags quiet;
    quiet.render_video = false;
    quiet.render_audio = false;
    std::uint64_t cycles = 0;
    while (cycles < t.cycles + 3'000'000) {  // (and the boot)
      cycles += s.run_frame(idle, quiet).cycles;
      if (debug->peek(0) != 0) {
        break;
      }
    }
    if (debug->peek(0) == 0) {
      r.outcome = "timeout";
    } else {
      const int v = debug->peek(1);
      r.outcome = v == 0 ? "pass" : "fail (" + std::to_string(v) + ")";
      r.ok = t.expect_error ? v != 0 : v == 0;
    }
  } catch (const std::exception& e) {
    r.outcome = std::string("error: ") + e.what();
  }
  return r;
}

} // namespace

TEST_CASE("VIC-20: VICE's test programs", "[.testprogs-vic20]") {
  const auto list = testprogs() / "testbench" / "xvic-testlist.txt";
  if (!std::filesystem::exists(list)) {
    SKIP("VICE's testprogs are local only");
  }
  const auto tests = read_list(list);
  std::vector<Result> results(tests.size());
  std::atomic<std::size_t> next{0};
  const unsigned threads = std::max(1u, std::min(4u, std::thread::hardware_concurrency()));
  std::vector<std::future<void>> pool;
  for (unsigned i = 0; i < threads; ++i) {
    pool.push_back(std::async(std::launch::async, [&] {
      for (std::size_t k = next++; k < tests.size(); k = next++) {
        results[k] = run_one(tests[k]);
      }
    }));
  }
  for (auto& p : pool) {
    p.get();
  }
  std::map<std::string, std::pair<int, int>> by_folder;
  std::ofstream out(std::filesystem::path(VITRINE_SOURCE_DIR) / "build" / "vic20-testprogs.txt");
  for (const auto& r : results) {
    const auto folder = r.test.dir;
    auto& [pass, total] = by_folder[folder];
    ++total;
    pass += r.ok ? 1 : 0;
    out << (r.ok ? "ok    " : "FAIL  ") << r.test.memory << "  " << r.test.dir << r.test.prg << "  " << r.outcome << "\n";
  }
  int pass = 0, total = 0;
  for (const auto& [folder, c] : by_folder) {
    WARN(folder << ": " << c.first << " of " << c.second);
    out << "# " << folder << ": " << c.first << " of " << c.second << "\n";
    pass += c.first;
    total += c.second;
  }
  WARN("all: " << pass << " of " << total);
}

// Daniel Kahlin's split tests (testprogs/VIC20/split-tests): each measures the VIC (the raster register's timing, the
// light pen's latch) cycle by cycle and leaves its results at $17C0-$1BFF, which must match the dumps taken on real
// machines (a 6561E, and a 6560-101 for the NTSC light pen test). The NTSC timing test's dump is of another revision
// of the program (R01C), so it isn't compared. Hidden: each runs 80 seconds of the machine's time.
TEST_CASE("VIC-20: tlr's split tests match the real machines' dumps", "[.testprogs-vic20-split]") {
  struct Case {
    const char* prg;
    const char* dump;
    const char* model;
  };
  const auto dir = testprogs() / "VIC20" / "split-tests";
  if (!std::filesystem::exists(dir)) {
    SKIP("VICE's testprogs are local only");
  }
  for (const auto& c : {Case{"timing/timing.prg", "timing/dumps/dump6561e.prg", "VicPal"},
                        Case{"lightpen/lightpen.prg", "lightpen/dumps/dump6561e.prg", "VicPal"},
                        Case{"lightpen/lightpen_ntsc.prg", "lightpen/dumps/dump6560.prg", "VicNtsc"}}) {
    INFO(c.prg);
    const auto* f = cores::find_core("vic20");
    host::FirmwareManager fw(local() / "firmware", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
    host::SessionOptions o;
    o.firmware = fw.provider(f->firmware());
    emu::SettingsValues sync(f->sync_schema());
    sync.set("model", std::string(c.model));
    sync.set("drive", std::string("None"));
    emu::SettingsValues settings(f->settings_schema());
    settings.set("signal", std::string("Clean"));
    host::Session s(*f, sync, settings, o);
    std::ifstream in(dir / c.prg, std::ios::binary);
    std::vector<std::uint8_t> prg((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::ifstream din(dir / c.dump, std::ios::binary);
    std::vector<std::uint8_t> dump((std::istreambuf_iterator<char>(din)), std::istreambuf_iterator<char>());
    REQUIRE(prg.size() > 2);
    REQUIRE(dump.size() > 2);
    s.core().service<emu::MediaBay>()->insert(0, std::move(prg), "test.prg");
    const auto idle = s.make_input();
    emu::RunFlags quiet;
    quiet.render_video = false;
    quiet.render_audio = false;
    for (int i = 0; i < 4000; ++i) {
      s.run_frame(idle, quiet);
    }
    auto* bus = s.core().service<emu::MemoryDomains>()->find("System Bus");
    const std::uint64_t start = dump[0] | dump[1] << 8;
    int differ = 0;
    for (std::size_t i = 2; i < dump.size(); ++i) {
      differ += bus->peek(start + i - 2) != dump[i] ? 1 : 0;
    }
    CHECK(differ == 0);
  }
}
