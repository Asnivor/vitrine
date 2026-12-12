// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// VICE's Plus/4 test programs (testprogs/Plus4, local only: tests/data/local/c16/testprogs) that report through
// the test bench register at $FDCF: 0 passed, $FF failed. The rest are visual (docs/c16.md §9).

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/media/media_files.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <memory>
#include <string>

namespace {

using namespace vitrine;
namespace fs = std::filesystem;

fs::path local() { return fs::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local"; }

// Runs a test program (put in memory and RUN) until it writes its result; -1 if it never does.
int run_test(const fs::path& prg, const std::string& model) {
  const auto* f = cores::find_core("c16");
  static host::FirmwareManager fw(local() / "firmware" / "c16", fs::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  sync.set("drive", std::string("None"));
  sync.set("debug_register", true);
  emu::SettingsValues settings(f->settings_schema());
  settings.set("display", std::string("Clean"));
  host::Session s(*f, sync, settings, o);
  auto* bay = s.core().service<emu::MediaBay>();
  auto files = host::read_media_files(prg, *bay, 0);
  bay->insert(0, std::move(files.front().data), files.front().name);
  auto* debug = s.core().service<emu::MemoryDomains>()->find("Debug");
  REQUIRE(debug != nullptr);
  const auto idle = s.make_input();
  for (int frame = 0; frame < 600; ++frame) {
    s.run_frame(idle);
    if (debug->peek(0) != 0) {
      return debug->peek(1);
    }
  }
  return -1;
}

} // namespace

TEST_CASE("C16: VICE's open I/O tests (Turbo Outrun's emulator checks) (local)", "[c16]") {
  const auto dir = local() / "c16" / "testprogs" / "Plus4" / "openio";
  if (!fs::exists(dir / "outrun.prg") || !fs::exists(local() / "firmware" / "c16" / "kernal-318004-05.bin")) {
    SKIP("VICE's testprogs/Plus4 or the ROMs are not in tests/data/local");
  }
  for (const char* name : {"outrun.prg", "outrun2.prg"}) {
    for (const char* model : {"C16", "Plus4"}) {
      INFO(name << " on " << model);
      CHECK(run_test(dir / name, model) == 0);
    }
  }
}
