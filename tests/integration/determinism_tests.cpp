// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Every core's determinism (docs/development.md: save at N/2, run to N, reload, replay, compare the frames), with its default
// machine and seeded random input: the replay, a second power-on and the state's round trip must all match. Cores
// whose firmware is not in tests/data/local/firmware (or firmware/) are passed over.

#include "cores/registry.h"
#include "host/firmware/firmware_manager.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <memory>
#include <string>

using namespace vitrine;

TEST_CASE("Every core replays deterministically from a state under random input (local)", "[determinism]") {
  const auto src = std::filesystem::path(VITRINE_SOURCE_DIR);
  host::FirmwareManager fw(src / "tests" / "data" / "local" / "firmware", src / "firmware");
  int checked = 0;
  for (const auto* f : cores::all_cores()) {
    host::SessionOptions options;
    options.firmware = fw.provider(f->firmware());
    const emu::SettingsValues sync(f->sync_schema());
    try {
      // the machine must start with the firmware here at all
      host::Session probe(*f, sync, emu::SettingsValues(f->settings_schema()), options);
    } catch (const std::exception&) {
      continue;
    }
    host::DeterminismReport report;
    try {
      report = host::verify_determinism(*f, sync, 120, 1, options);
    } catch (const std::exception& error) {
      report.check = std::string("exception: ") + error.what();
    }
    INFO(f->info().id << ": " << report.check << " at frame " << report.frame << ": " << report.detail);
    CHECK(report.passed);
    ++checked;
  }
  CHECK(checked > 0);
}
