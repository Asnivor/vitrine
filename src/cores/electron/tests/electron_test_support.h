// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// What the Electron's tests share: booting a session with the local ROMs, running it, reading its screen as text.

#pragma once

#include "common/long_path.h"
#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::electron_test {

inline std::filesystem::path local() { return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local"; }
inline std::filesystem::path firmware_dir() { return local() / "firmware" / "electron"; }
inline std::filesystem::path media_dir() { return local() / "electron"; }

inline bool have_roms() {
  return std::filesystem::exists(firmware_dir() / "os100.rom") && std::filesystem::exists(firmware_dir() / "basic2.rom") &&
         std::filesystem::exists(firmware_dir() / "plus1.rom") && std::filesystem::exists(firmware_dir() / "adfs100.rom") &&
         std::filesystem::exists(firmware_dir() / "acp_dfs220.rom");
}

inline host::SessionOptions options() {
  const auto* f = cores::find_core("electron");
  static host::FirmwareManager fw(firmware_dir(), std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  return o;
}

inline emu::SettingsValues sync_for(bool plus1, const std::string& plus3, bool accelerate = true) {
  const auto* f = cores::find_core("electron");
  emu::SettingsValues sync(f->sync_schema());
  sync.set("plus1", plus1);
  sync.set("plus3", plus3);
  sync.set("accelerate_loaders", accelerate);
  return sync;
}

inline std::unique_ptr<host::Session> boot(bool plus1, const std::string& plus3, bool accelerate = true) {
  const auto* f = cores::find_core("electron");
  REQUIRE(f != nullptr);
  return std::make_unique<host::Session>(*f, sync_for(plus1, plus3, accelerate), emu::SettingsValues(f->settings_schema()),
                                         options());
}

inline void run(host::Session& s, int frames, const emu::InputFrame* in = nullptr) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in != nullptr ? *in : idle);
  }
}

inline std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream f(vitrine::long_path(p), std::ios::binary);  // (TOSEC's names run past Windows' limit)
  return {std::istreambuf_iterator<char>(f), {}};
}

inline std::size_t slot_of(host::Session& s, const std::string& id) {
  auto* bay = s.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  std::size_t found = bay->slots().size();
  for (std::size_t i = 0; i < bay->slots().size(); ++i) {
    if (bay->slots()[i].id == id) found = i;
  }
  INFO("media slot " << id);
  REQUIRE(found < bay->slots().size());
  return found;
}

inline std::uint64_t reg(host::Session& s, const std::string& name) {
  auto* dbg = s.core().service<emu::Debuggable>();
  REQUIRE(dbg != nullptr);
  std::optional<std::uint64_t> value;
  for (const auto& r : dbg->registers()) {
    if (r.name == name) value = r.value;
  }
  INFO("register " << name);
  REQUIRE(value.has_value());
  return *value;
}

// The screen as text, in a one-bit mode (0, 3, 4 or 6): each character cell's eight bytes matched against the OS's
// font at &C000 ('?' for a cell that matches nothing, a space for a blank one). The screen starts where the ULA's
// start address has it (the OS scrolls it in hardware) and wraps at &8000 into the mode's own area.
inline std::string screen(host::Session& s) {
  auto* mem = s.core().service<emu::MemoryDomains>();
  REQUIRE(mem != nullptr);
  // (the ULA's RAM and the OS ROM's font, not the CPU's view: an Electron 64's shadow RAM hides the screen from it)
  auto* bus = mem->find("RAM");
  auto* os = mem->find("OS ROM");
  REQUIRE(bus != nullptr);
  REQUIRE(os != nullptr);
  const int mode = static_cast<int>(reg(s, "MODE"));
  const auto base = static_cast<std::uint32_t>(reg(s, "SCREEN"));
  const bool text = mode == 3 || mode == 6;
  const bool wide = mode == 0 || mode == 3;
  if (!(mode == 0 || mode == 3 || mode == 4 || mode == 6)) {
    return "(mode " + std::to_string(mode) + ")";
  }
  const std::uint32_t mode_base = mode == 0 ? 0x3000 : mode == 3 ? 0x4000 : mode == 6 ? 0x6000 : 0x5800;
  const int columns = wide ? 80 : 40;
  const int rows = text ? 25 : 32;
  std::string out;
  for (int r = 0; r < rows; ++r) {
    for (int c = 0; c < columns; ++c) {
      std::uint32_t a = base + static_cast<std::uint32_t>((r * columns + c) * 8);
      while (a >= 0x8000) a -= 0x8000 - mode_base;
      std::uint8_t cell[8];
      bool blank = true;
      for (int i = 0; i < 8; ++i) {
        cell[i] = bus->peek(a + static_cast<std::uint32_t>(i));
        blank = blank && cell[i] == 0;
      }
      char ch = blank ? ' ' : '?';
      for (int g = 33; g < 127 && !blank; ++g) {
        bool match = true;
        for (int i = 0; i < 8 && match; ++i) {
          match = os->peek(static_cast<std::uint32_t>((g - 32) * 8 + i)) == cell[i];
        }
        if (match) {
          ch = static_cast<char>(g);
          break;
        }
      }
      out.push_back(ch);
    }
    out.push_back('\n');
  }
  return out;
}

} // namespace vitrine::electron_test
