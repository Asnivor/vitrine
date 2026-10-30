// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// VICE's test programs (testprogs, local only: tests/data/local/c64/ref/vice-testprogs), as VICE's own test bench
// runs them: each "exitcode" test of its C64 list in the chosen folders, on the model its options name, until it
// writes its result to $D7FF (0 passed, $FF failed) or its cycle budget runs out. A tool for raising the pass
// count (docs/c64-testprogs.md), not a check: it writes the results to build/c64-testprogs.txt.
//
// The harness puts each program in memory and types RUN, as VICE's autostart does in effect: that shortcut is the
// test harness's, never the core's (docs/c64.md, decision 4).

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace vitrine;

std::filesystem::path local() { return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local"; }

struct Test {
  std::string dir, prg, model;
  std::string reu = "None";     // the REU's size in K ("reu512k")
  std::string georam = "None";  // the GeoRAM's ("geo512k")
  std::string drive = "None";   // the disk drive on 8
  std::uint64_t cycles = 0;
  bool expect_error = false, expect_timeout = false;
};

struct Result {
  Test test;
  std::string outcome;  // "pass", "fail", "timeout", "error: ..."
  bool ok = false;
};

std::vector<Test> read_list(const std::filesystem::path& file, const std::vector<std::string>& folders) {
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
    if (f.size() < 4 || f[2] != "exitcode" || f[1].empty()) {
      continue;
    }
    const auto dir = f[0].back() == '/' ? f[0] : f[0] + "/";  // (a few lines leave its slash off)
    const bool wanted = std::any_of(folders.begin(), folders.end(), [&](const std::string& d) {
      return dir.rfind("../" + d + "/", 0) == 0;
    });
    if (!wanted) {
      continue;
    }
    Test t;
    t.dir = dir.substr(3);
    // emu-fuxxor's tests talk to the disk drive: VICE's testbench runs x64sc with its defaults, a true 1541 on
    // drive 8 among them ("fails without true drive emulation")
    if (t.dir.rfind("general/fuxxortest/", 0) == 0) {
      t.drive = "1541";
    }
    t.prg = f[1];
    t.cycles = std::stoull(f[3]);
    // floating3b reads only 0s, as the real REU does, so its binary search runs the whole way: 1.73G cycles, past
    // the list's 1.5G
    if (t.dir == "REU/floatingbus/" && t.prg == "floating3b.prg") {
      t.cycles = 2'000'000'000;
    }
    bool ntsc = false, ntsc_old = false, vic_new = false, cia_new = false, skip = false;
    for (std::size_t i = 4; i < f.size(); ++i) {
      const auto& o = f[i];
      if (o == "vicii-ntsc" || o == "vicii-ntscold") {
        ntsc = true;
        ntsc_old = o == "vicii-ntscold";
      } else if (o == "vicii-new") {
        vic_new = true;
      } else if (o.rfind("reu", 0) == 0 && o.size() > 4 && (o.back() == 'k' || o.back() == 'm')) {
        // "reu512k": a 512K REU; "reu2m": 2 MB
        const int n = std::stoi(o.substr(3, o.size() - 4));
        t.reu = std::to_string(o.back() == 'm' ? n * 1024 : n);
      } else if (o.rfind("geo", 0) == 0 && o.size() > 4 && o.back() == 'k') {
        t.georam = o.substr(3, o.size() - 4);
      } else if (o == "cia-new") {
        cia_new = true;
      } else if (o == "expect:error") {
        t.expect_error = true;
      } else if (o == "expect:timeout") {
        t.expect_timeout = true;
      } else if (o.rfind("mount", 0) == 0 || o.rfind("vicii-old", 0) == 0 || o.rfind("vicii-new", 0) == 0 ||
                 o.rfind("sid-", 0) == 0) {
        skip = o.rfind("vicii-", 0) != 0 ? true : skip;  // carts, disks, SIDs: not this harness's
      }
    }
    if (skip) {
      continue;
    }
    // the VIC-II asked for: the early NTSC chip (6567R56A), a new one (the C64C's 8562/8565), else the
    // breadbin's; a new CIA with it, or alone, makes it a C64C
    t.model = ntsc_old ? "C64NtscEarly"
              : ntsc   ? (cia_new || vic_new ? "C64cNtsc" : "C64Ntsc")
                       : (cia_new || vic_new ? "C64cPal" : "C64Pal");
    out.push_back(t);
  }
  return out;
}

void press(host::Session& s, std::initializer_list<const char*> names) {
  auto in = s.make_input();
  for (const char* n : names) {
    if (const auto b = s.controller().find_button(n)) {
      in.set_pressed(*b, true);
    }
  }
  for (int i = 0; i < 3; ++i) {
    s.run_frame(in);
  }
  const auto idle = s.make_input();
  for (int i = 0; i < 3; ++i) {
    s.run_frame(idle);
  }
}

Result run_one(const Test& t) {
  Result r{t, "", false};
  const auto* f = cores::find_core("c64");
  host::FirmwareManager fw(local() / "firmware" / "c64", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", t.model);
  sync.set("reu", t.reu);
  sync.set("georam", t.georam);
  sync.set("rom_set", "Commodore");
  sync.set("drive", t.drive);
  sync.set("debug_register", true);
  emu::SettingsValues settings(f->settings_schema());
  settings.set("signal", "Clean");
  try {
    host::Session s(*f, sync, settings, o);
    const auto path = local() / "c64" / "ref" / "vice-testprogs" / t.dir / t.prg;
    std::ifstream in(path, std::ios::binary);
    const std::vector<std::uint8_t> prg((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (prg.size() < 3) {
      r.outcome = "error: missing " + t.dir + t.prg;
      return r;
    }
    const auto idle = s.make_input();
    for (int i = 0; i < 150; ++i) {
      s.run_frame(idle);
    }
    auto* domains = s.core().service<emu::MemoryDomains>();
    auto* ram = domains->main_memory();
    const int start = prg[0] | prg[1] << 8;
    const int end = start + static_cast<int>(prg.size()) - 2;
    for (std::size_t i = 2; i < prg.size(); ++i) {
      ram->poke(static_cast<std::uint64_t>(start) + i - 2, prg[i]);
    }
    // BASIC's pointers past the program (VARTAB, ARYTAB, STREND), as a LOAD leaves them
    for (int p : {0x2D, 0x2F, 0x31}) {
      ram->poke(static_cast<std::uint64_t>(p), static_cast<std::uint8_t>(end & 0xFF));
      ram->poke(static_cast<std::uint64_t>(p + 1), static_cast<std::uint8_t>(end >> 8));
    }
    // and the device it came from (FA, $BA), as VICE's testbench autostarts it from drive 8: emu-fuxxor's
    // combined test talks to the drive by it
    ram->poke(0xBA, 8);
    // (a few are saved from $0800, BASIC's leading zero byte included)
    if (start != 0x0801 && !(start == 0x0800 && prg.size() > 3 && prg[2] == 0)) {
      r.outcome = "error: loads at " + std::to_string(start) + " (no BASIC start)";
      return r;
    }
    press(s, {"Key R"});
    press(s, {"Key U"});
    press(s, {"Key N"});
    press(s, {"Key Return"});
    auto* debug = domains->find("Debug");
    emu::RunFlags quiet;  // (nothing to see or hear: quicker)
    quiet.render_video = false;
    quiet.render_audio = false;
    std::uint64_t cycles = 0;
    while (cycles < t.cycles) {
      cycles += s.run_frame(idle, quiet).cycles;
      if (debug->peek(0) != 0) {
        break;
      }
    }
    if (debug->peek(0) == 0) {
      r.outcome = "timeout";
      r.ok = t.expect_timeout;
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

TEST_CASE("C64: VICE's test programs, by folder", "[.testprogs]") {
  const auto list = local() / "c64" / "ref" / "vice-testprogs" / "testbench" / "c64-testlist.in";
  if (!std::filesystem::exists(list)) {
    SKIP("VICE's testprogs are local only");
  }
  std::vector<std::string> folders = {"CIA", "CPU", "interrupts", "VICII", "general", "REU", "GEO-RAM"};
  if (const char* env = std::getenv("VITRINE_TESTPROGS")) {
    folders.clear();
    std::stringstream ss(env);
    for (std::string d; std::getline(ss, d, ',');) {
      folders.push_back(d);
    }
  }
  const auto tests = read_list(list, folders);
  std::vector<Result> results(tests.size());
  std::atomic<std::size_t> next{0};
  const unsigned threads = std::max(1u, std::min(12u, std::thread::hardware_concurrency()));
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
  std::ofstream out(std::filesystem::path(VITRINE_SOURCE_DIR) / "build" / "c64-testprogs.txt");
  for (const auto& r : results) {
    const auto folder = r.test.dir.substr(0, r.test.dir.find('/'));
    auto& [pass, total] = by_folder[folder];
    ++total;
    pass += r.ok ? 1 : 0;
    out << (r.ok ? "ok    " : "FAIL  ") << r.test.model << "  " << r.test.dir << r.test.prg << "  " << r.outcome << "\n";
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

// A test program run for a while, then RAM from $2000 to $9FFF saved as a dump, as VICE's "record" programs leave
// it (irqdma's): VITRINE_RECORD_PRG (a path), VITRINE_RECORD_CYCLES, VITRINE_RECORD_OUT, VITRINE_RECORD_MODEL.
// VITRINE_RECORD_REU (a size in K) fits an REU, and its first 64K is saved too, to VITRINE_RECORD_OUT.reu.
// For comparing with the references measured on a real C64.
TEST_CASE("C64: record a test program's data", "[.c64-record]") {
  const char* prg_env = std::getenv("VITRINE_RECORD_PRG");
  const char* out_env = std::getenv("VITRINE_RECORD_OUT");
  if (prg_env == nullptr || out_env == nullptr) {
    SKIP("VITRINE_RECORD_PRG and VITRINE_RECORD_OUT not set");
  }
  const char* cycles_env = std::getenv("VITRINE_RECORD_CYCLES");
  const char* model_env = std::getenv("VITRINE_RECORD_MODEL");
  const auto* f = cores::find_core("c64");
  host::FirmwareManager fw(local() / "firmware" / "c64", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", std::string(model_env != nullptr ? model_env : "C64Pal"));
  sync.set("rom_set", std::string("Commodore"));
  sync.set("drive", std::string("None"));
  const char* reu_env = std::getenv("VITRINE_RECORD_REU");
  if (reu_env != nullptr) {
    sync.set("reu", std::string(reu_env));
  }
  emu::SettingsValues settings(f->settings_schema());
  settings.set("signal", std::string("Clean"));
  host::Session s(*f, sync, settings, o);
  std::ifstream in(prg_env, std::ios::binary);
  const std::vector<std::uint8_t> prg((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  REQUIRE(prg.size() > 2);
  const auto idle = s.make_input();
  for (int i = 0; i < 150; ++i) {
    s.run_frame(idle);
  }
  auto* ram = s.core().service<emu::MemoryDomains>()->main_memory();
  const int start = prg[0] | prg[1] << 8;
  const int end = start + static_cast<int>(prg.size()) - 2;
  for (std::size_t i = 2; i < prg.size(); ++i) {
    ram->poke(static_cast<std::uint64_t>(start) + i - 2, prg[i]);
  }
  for (int p : {0x2D, 0x2F, 0x31}) {
    ram->poke(static_cast<std::uint64_t>(p), static_cast<std::uint8_t>(end & 0xFF));
    ram->poke(static_cast<std::uint64_t>(p + 1), static_cast<std::uint8_t>(end >> 8));
  }
  press(s, {"Key R"});
  press(s, {"Key U"});
  press(s, {"Key N"});
  press(s, {"Key Return"});
  emu::RunFlags quiet;
  quiet.render_video = false;
  quiet.render_audio = false;
  const std::uint64_t limit = cycles_env != nullptr ? std::stoull(cycles_env) : 300'000'000ULL;
  for (std::uint64_t c = 0; c < limit;) {
    c += s.run_frame(idle, quiet).cycles;
  }
  std::ofstream out(out_env, std::ios::binary);
  out.put(0x00);
  out.put(0x20);
  for (std::uint64_t a = 0x2000; a < 0xA000; ++a) {
    out.put(static_cast<char>(ram->peek(a)));
  }
  if (reu_env != nullptr) {
    for (auto* d : s.core().service<emu::MemoryDomains>()->domains()) {
      if (d->name() == "REU") {
        std::ofstream reu_out(std::string(out_env) + ".reu", std::ios::binary);
        for (std::uint64_t a = 0; a < 0x10000; ++a) {
          reu_out.put(static_cast<char>(d->peek(a)));
        }
      }
    }
  }
}
