// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Every core's on-screen keyboard: each key names a control the core has, so a click on it presses something.
// Cores whose firmware is not in tests/data/local/firmware (or firmware/) are passed over.

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <memory>
#include <string>

namespace {

using namespace vitrine;

} // namespace

TEST_CASE("On-screen keyboards: every key is one of the core's controls", "[osk]") {
  const auto src = std::filesystem::path(VITRINE_SOURCE_DIR);
  host::FirmwareManager fw(src / "tests" / "data" / "local" / "firmware", src / "firmware");
  for (const auto* f : cores::all_cores()) {
    host::SessionOptions o;
    o.firmware = fw.provider(f->firmware());
    std::unique_ptr<host::Session> s;
    try {
      s = std::make_unique<host::Session>(*f, emu::SettingsValues(f->sync_schema()),
                                          emu::SettingsValues(f->settings_schema()), o);
    } catch (const std::exception&) {
      continue; // its firmware is not here
    }
    const auto* osk = s->core().service<emu::OnScreenKeyboard>();
    if (osk == nullptr) {
      continue;
    }
    for (const auto& row : osk->keyboard_layout()) {
      for (const auto& k : row.keys) {
        if (!k.control.empty()) {
          INFO(f->info().id << ": " << k.control);
          CHECK(s->controller().find_button(k.control).has_value());
        }
      }
    }
  }
}
