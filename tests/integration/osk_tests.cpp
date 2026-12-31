// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Every core's on-screen keyboard: each key names a control the core has, so a click on it presses something.
// Cores whose firmware is not in tests/data/local/firmware (or firmware/) are passed over.

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/input/default_bindings.h"
#include "host/session.h"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <sstream>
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

// Keys that nobody should press by accident: they restart the machine or take it off line, or do nothing at all.
static bool left_out(const std::string& name) {
  return name == "Key Reset" || name == "Key Rst" || name == "Key CPU Reset" || name == "Key Off Line" ||
         name == "Key Unused";
}

// (A player who presses 2 on a TRS-80 wants no @ with it, which is what they got until December 2026.)
// In parts, which CTest runs at the same time.
TEMPLATE_TEST_CASE_SIG("On-screen keyboards: no key of the host's presses two of a machine's", "[osk]",
                       ((int Part, int Parts), Part, Parts), (0, 6), (1, 6), (2, 6), (3, 6), (4, 6), (5, 6)) {
  int number = 0;
  const auto src = std::filesystem::path(VITRINE_SOURCE_DIR);
  host::FirmwareManager fw(src / "tests" / "data" / "local" / "firmware", src / "firmware");
  for (const auto* f : cores::all_cores()) {
    if (number++ % Parts != Part) {
      continue;
    }
    for (const auto& preset : f->presets()) {
      host::SessionOptions o;
      o.firmware = fw.provider(f->firmware());
      auto sync = emu::SettingsValues(f->sync_schema());
      for (const auto& [key, value] : preset.values) {
        sync.set(key, value);
      }
      std::unique_ptr<host::Session> s;
      try {
        s = std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), o);
      } catch (const std::exception&) {
        continue; // its firmware is not here
      }
      const auto bindings = host::default_bindings(f->default_bindings(), s->controller());
      for (const auto& button : s->controller().buttons()) {
        const auto& name = button.name;
        if (name.starts_with("Key ") || name.starts_with("Keypad ")) {
          INFO(f->info().id << " " << preset.id << ": no key of the PC presses [" << name << "]");
          CHECK((bindings.contains(name) || left_out(name)));
        }
      }
      const auto* osk = s->core().service<emu::OnScreenKeyboard>();
      if (osk == nullptr) {
        continue;
      }
      std::map<std::string, std::set<std::string>> pressed; // by a host key: the machine's
      for (const auto& row : osk->keyboard_layout()) {
        for (const auto& k : row.keys) {
          if (const auto found = bindings.find(k.control); found != bindings.end()) {
            std::istringstream list(found->second);
            for (std::string host_key; std::getline(list >> std::ws, host_key, ',');) {
              pressed[host_key].insert(k.control);
            }
          }
        }
      }
      for (const auto& [host_key, controls] : pressed) {
        std::string names;
        for (const auto& control : controls) {
          names += " [" + control + "]";
        }
        INFO(f->info().id << " " << preset.id << ": " << host_key << " presses" << names);
        CHECK(controls.size() == 1);
      }
    }
  }
}
