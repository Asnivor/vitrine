// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The C16, C116 and Plus/4 boot to BASIC 3.5, take typing from the host's own key bindings, and replay
// deterministically. The ROMs are local only (tests/data/local/firmware/c16); without them these skip.

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/input/binding.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <memory>
#include <string>
#include <utility>

namespace {

using namespace vitrine;

std::filesystem::path firmware_dir() {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / "firmware" / "c16";
}

bool have_roms() {
  return std::filesystem::exists(firmware_dir() / "kernal-318004-05.bin") &&
         std::filesystem::exists(firmware_dir() / "basic-318006-01.bin");
}

host::SessionOptions options() {
  const auto* f = cores::find_core("c16");
  static host::FirmwareManager fw(firmware_dir(), std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  return o;
}

std::unique_ptr<host::Session> boot(const std::string& model, const std::string& drive = "None") {
  const auto* f = cores::find_core("c16");
  REQUIRE(f != nullptr);
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  sync.set("drive", drive);
  emu::SettingsValues settings(f->settings_schema());
  settings.set("display", std::string("Clean"));
  return std::make_unique<host::Session>(*f, sync, settings, options());
}

void run(host::Session& s, int frames, const emu::InputFrame* in = nullptr) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in != nullptr ? *in : idle);
  }
}

// The text screen at $0C00 (40 x 25 screen codes) as ASCII.
std::string screen(host::Session& s) {
  auto* mem = s.core().service<emu::MemoryDomains>();
  REQUIRE(mem != nullptr);
  auto* bus = mem->find("System Bus");
  REQUIRE(bus != nullptr);
  std::string out;
  for (int r = 0; r < 25; ++r) {
    for (int x = 0; x < 40; ++x) {
      int c = bus->peek(0x0C00 + static_cast<std::uint64_t>(r * 40 + x)) & 0x7F;
      c = c < 0x20 ? c + 0x40 : c;
      out.push_back(static_cast<char>(c));
    }
    out.push_back('\n');
  }
  return out;
}

void type(host::Session& s, std::initializer_list<std::initializer_list<const char*>> keys) {
  for (const auto& chord : keys) {
    auto in = s.make_input();
    for (const char* k : chord) {
      const auto b = s.controller().find_button(k);
      REQUIRE(b.has_value());
      in.set_pressed(*b, true);
    }
    run(s, 3, &in);
    run(s, 3);
  }
}

} // namespace

TEST_CASE("C16: each model boots to BASIC 3.5 (local)", "[c16]") {
  if (!have_roms()) {
    SKIP("The C16/Plus/4 ROMs are not in tests/data/local/firmware/c16");
  }
  struct Case {
    const char* model;
    const char* bytes;
  };
  for (const auto& c : {Case{"C16", "12277 BYTES FREE"}, Case{"C116", "12277 BYTES FREE"},
                        Case{"C16Ntsc", "12277 BYTES FREE"}, Case{"C16_64K", "60671 BYTES FREE"},
                        Case{"Plus4", "60671 BYTES FREE"}, Case{"Plus4Ntsc", "60671 BYTES FREE"},
                        Case{"C232", "28661 BYTES FREE"}}) {
    INFO(c.model);
    auto s = boot(c.model);
    run(*s, 150);
    const auto text = screen(*s);
    INFO(text);
    CHECK(text.find("COMMODORE BASIC V3.5") != std::string::npos);
    CHECK(text.find(c.bytes) != std::string::npos);
    CHECK(text.find("READY.") != std::string::npos);
  }
}

TEST_CASE("C16: BASIC takes typing (PRINT 6*7) (local)", "[c16]") {
  if (!have_roms()) {
    SKIP("The C16/Plus/4 ROMs are not in tests/data/local/firmware/c16");
  }
  for (const char* model : {"C16", "Plus4"}) {
    INFO(model);
    auto s = boot(model);
    run(*s, 150);
    type(*s, {{"Key P"}, {"Key R"}, {"Key I"}, {"Key N"}, {"Key T"}, {"Key 6"}, {"Key Asterisk"}, {"Key 7"},
              {"Key Return"}});
    run(*s, 10);
    const auto text = screen(*s);
    INFO(text);
    CHECK(text.find("PRINT6*7") != std::string::npos);
    CHECK(text.find(" 42") != std::string::npos);
  }
}

TEST_CASE("C16: save at N/2, run to N, reload and replay: the same frames (local)", "[c16]") {
  if (!have_roms()) {
    SKIP("The C16/Plus/4 ROMs are not in tests/data/local/firmware/c16");
  }
  const auto* f = cores::find_core("c16");
  for (const auto& [model, drive] : {std::pair{"C16", "None"}, std::pair{"Plus4", "None"}, std::pair{"Plus4Ntsc", "None"},
                                     std::pair{"C16", "1541II"}, std::pair{"Plus4", "1551"}}) {
    INFO(model << " " << drive);
    emu::SettingsValues sync(f->sync_schema());
    sync.set("model", std::string(model));
    sync.set("drive", std::string(drive));
    const auto report = host::verify_determinism(*f, sync, 200, 1, options());
    INFO(report.check << " at frame " << report.frame << ": " << report.detail);
    CHECK(report.passed);
  }
}
TEST_CASE("C16: every model types from the host's default key bindings (local)", "[c16]") {
  if (!have_roms()) {
    SKIP("The C16/Plus/4 ROMs are not in tests/data/local/firmware/c16");
  }
  const auto* f = cores::find_core("c16");
  const auto bindings = f->default_bindings();
  for (const char* model : {"C16", "C116", "C16Ntsc", "C16_64K", "Plus4", "Plus4Ntsc", "C232"}) {
    INFO(model);
    auto s = boot(model);
    run(*s, 150);
    // the host's keys for PRINT 6*7 and RETURN, through the bindings as the GUI applies them
    for (const char* host_key : {"P", "R", "I", "N", "T", "6", "]", "7", "Return"}) {
      host::HostInput hi;
      hi.pressed.insert(host_key);
      auto in = s->make_input();
      for (const auto& [control, text] : bindings) {
        if (host::Binding::parse(text).active(hi)) {
          if (const auto b = s->controller().find_button(control)) {
            in.set_pressed(*b, true);
          }
        }
      }
      run(*s, 3, &in);
      run(*s, 3);
    }
    run(*s, 10);
    const auto text = screen(*s);
    INFO(text);
    CHECK(text.find("PRINT6*7") != std::string::npos);
    CHECK(text.find(" 42") != std::string::npos);
  }
}
TEST_CASE("C16: the Plus/4's F1 starts its 3-plus-1 software (local)", "[c16]") {
  if (!have_roms() || !std::filesystem::exists(firmware_dir() / "3plus1-317053-01.bin")) {
    SKIP("The Plus/4's ROMs (and its 3-plus-1) are not in tests/data/local/firmware/c16");
  }
  auto s = boot("Plus4");
  run(*s, 150);
  type(*s, {{"Key F1"}});
  run(*s, 20);
  if (screen(*s).find("SYS1525") != std::string::npos && screen(*s).find("3-PLUS-1", 200) != std::string::npos) {
    type(*s, {{"Key Return"}});
  }
  run(*s, 200);
  const auto text = screen(*s);
  INFO(text);
  CHECK(text.find("COMMODORE BASIC V3.5") == std::string::npos);  // the word processor's screen instead
}