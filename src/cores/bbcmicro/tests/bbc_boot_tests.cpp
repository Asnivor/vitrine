// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The BBC Micro's models boot to their banners and BASIC, take typing, and replay deterministically. The
// Acorn ROMs are local only (tests/data/local/firmware/bbc); without them these skip.

#include "cores/registry.h"
#include "host/firmware/firmware_manager.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <memory>
#include <string>

namespace {

using namespace vitrine;

std::filesystem::path firmware_dir() {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / "firmware" / "bbc";
}

bool have_roms() { return std::filesystem::exists(firmware_dir() / "OS12.ROM"); }

host::SessionOptions options() {
  const auto* f = cores::find_core("bbcmicro");
  static host::FirmwareManager fw(firmware_dir(), std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  return o;
}

emu::SettingsValues sync_for(const std::string& machine) {
  const auto* f = cores::find_core("bbcmicro");
  emu::SettingsValues sync(f->sync_schema());
  sync.set("machine", machine);
  return sync;
}

std::unique_ptr<host::Session> boot(const std::string& machine) {
  const auto* f = cores::find_core("bbcmicro");
  REQUIRE(f != nullptr);
  return std::make_unique<host::Session>(*f, sync_for(machine), emu::SettingsValues(f->settings_schema()), options());
}

void run(host::Session& s, int frames, const emu::InputFrame* in = nullptr) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in != nullptr ? *in : idle);
  }
}

// Mode 7's screen as text (&7C00 in RAM; the Model A's 16K puts it at &3C00)
std::string screen(host::Session& s) {
  auto* mem = s.core().service<emu::MemoryDomains>();
  REQUIRE(mem != nullptr);
  auto* ram = mem->main_memory();
  const std::uint64_t base = ram->size() == 0x4000 ? 0x3C00 : 0x7C00;
  std::string out;
  for (int r = 0; r < 25; ++r) {
    for (int x = 0; x < 40; ++x) {
      const int c = ram->peek(base + static_cast<std::uint64_t>(r * 40 + x)) & 0x7F;
      out.push_back(c >= 32 && c < 127 ? static_cast<char>(c) : ' ');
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
    run(s, 4, &in);
    run(s, 4);
  }
}

} // namespace

TEST_CASE("BBC Micro: every model boots to its banner and BASIC", "[bbcmicro]") {
  if (!have_roms()) {
    SKIP("The Acorn ROMs are not in tests/data/local/firmware/bbc");
  }
  for (const auto& [machine, banner] : {std::pair{"B", "BBC Computer 32K"}, std::pair{"A", "BBC Computer 16K"},
                                        std::pair{"BPlus", "Acorn OS 64K"}, std::pair{"Master128", "Acorn MOS"},
                                        std::pair{"MasterCompact", "Acorn MOS"}}) {
    INFO(machine);
    auto s = boot(machine);
    run(*s, 150);
    const auto text = screen(*s);
    INFO(text);
    CHECK(text.find(banner) != std::string::npos);
    CHECK(text.find("BASIC") != std::string::npos);
    CHECK(text.find('>') != std::string::npos);
  }
}

TEST_CASE("BBC Micro: BASIC takes typing (PRINT 6*7)", "[bbcmicro]") {
  if (!have_roms()) {
    SKIP("The Acorn ROMs are not in tests/data/local/firmware/bbc");
  }
  auto s = boot("B");
  run(*s, 150);
  type(*s, {{"Key P"}, {"Key R"}, {"Key I"}, {"Key N"}, {"Key T"}, {"Key 6"}, {"Key SHIFT", "Key Colon"}, {"Key 7"},
            {"Key RETURN"}});
  run(*s, 20);
  const auto text = screen(*s);
  INFO(text);
  CHECK(text.find("PRINT6*7") != std::string::npos);
  CHECK(text.find("        42") != std::string::npos);
}

TEST_CASE("BBC Micro: replays deterministically from a savestate", "[bbcmicro]") {
  if (!have_roms()) {
    SKIP("The Acorn ROMs are not in tests/data/local/firmware/bbc");
  }
  const auto* f = cores::find_core("bbcmicro");
  for (const char* machine : {"B", "Master128"}) {
    INFO(machine);
    const auto report = host::verify_determinism(*f, sync_for(machine), 200, 1, options());
    INFO(report.check << " at frame " << report.frame << ": " << report.detail);
    CHECK(report.passed);
  }
}
