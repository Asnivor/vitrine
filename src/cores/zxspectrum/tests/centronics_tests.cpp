// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The printer ports (the sync setting "printer"): LPRINT in 128 or +3 BASIC reaches the session's printer sink
// through the ROM's own routine: on the +2A and +3 the Centronics port (BUSY on &0FFD bit 0, the data to &0FFD,
// the strobe on &1FFD bit 4), on the 128 and +2 the RS232 port (DTR on the AY's port A bit 6, TXD on bit 3, at
// 9600 baud). Amstrad's ROMs ship in firmware/.

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <initializer_list>
#include <span>
#include <string>

using namespace vitrine;

namespace {

const emu::CoreFactory& zx() {
  const auto* f = cores::find_core("zxspectrum");
  REQUIRE(f != nullptr);
  return *f;
}

std::unique_ptr<host::Session> boot(const char* model, bool printer) {
  static host::FirmwareManager fw(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware/zxspectrum",
                                  std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  emu::SettingsValues sync(zx().sync_schema());
  sync.set("machine", std::string(model));
  sync.set("printer", printer);
  host::SessionOptions o;
  o.firmware = fw.provider(zx().firmware());
  return std::make_unique<host::Session>(zx(), sync, emu::SettingsValues(zx().settings_schema()), o);
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

void press(host::Session& s, std::initializer_list<const char*> names) {
  auto in = s.make_input();
  for (const auto* n : names) {
    const auto b = s.controller().find_button(n);
    REQUIRE(b.has_value());
    in.set_pressed(*b, true);
  }
  for (int i = 0; i < 4; ++i) {
    s.run_frame(in);
  }
  run(s, 6);
}

// Types into the 128 editor, a letter at a time (lower case; a quote is Symbol Shift + P).
void type(host::Session& s, const std::string& text) {
  for (const char c : text) {
    if (c == '"') {
      press(s, {"Key Symbol Shift", "Key P"});
    } else if (c == ' ') {
      press(s, {"Key Space"});
    } else {
      const std::string key = std::string("Key ") + static_cast<char>(c >= 'a' ? c - 32 : c);
      press(s, {key.c_str()});
    }
  }
  press(s, {"Key Return"});
}

} // namespace

TEST_CASE("128 to +3: LPRINT prints through the RS232 or Centronics port", "[zx][printer]") {
  for (const char* model : {"ZXSpectrum128Plus3", "ZXSpectrum128Plus2a", "ZXSpectrum128", "ZXSpectrum128Plus2"}) {
    INFO(model);
    for (const bool fitted : {true, false}) {
      INFO("printer " << fitted);
      auto s = boot(model, fitted);
      CHECK(s->has_printer() == fitted);
      std::string out;
      s->set_printer_sink([&](std::span<const std::uint8_t> bytes) { out.append(bytes.begin(), bytes.end()); });
      run(*s, 200);
      press(*s, {"Key Caps Shift", "Key 6"});  // the menu: down to +3 BASIC (128 BASIC on the +2A)
      press(*s, {"Key Return"});
      run(*s, 50);
      type(*s, "lprint \"hi\"");
      run(*s, 50);
      if (fitted) {
        CHECK(out == "hi\r\n");  // the ROM ends a line with CR LF
      } else {
        CHECK(out.empty());
        press(*s, {"Key Caps Shift", "Key Space"});  // BREAK: without a printer the ROM waits on BUSY or DTR
      }
    }
  }
}
