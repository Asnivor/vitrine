// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// What the tests of whole machines share: a session with the local ROMs, typing, and the text that is on the screen.

#pragma once

#include "common/hash.h"
#include "cores/ibmpc/ibmpc.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/media/media_files.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <initializer_list>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace vitrine::cores::ibmpc_tests {

inline const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
inline const std::filesystem::path kDisks = kLocal / "ibmpc/mame-sl";

using Settings = std::initializer_list<std::pair<const char*, const char*>>;

inline host::SessionOptions options() {
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions result;
  result.firmware = manager.provider(ibmpc_factory().firmware());
  return result;
}

inline bool has_firmware() {
  const auto firmware = options().firmware;
  return firmware("ibmpc.5150-bios-1982") && firmware("ibmpc.5160-bios-1986") && firmware("ibmpc.characters");
}

inline std::unique_ptr<host::Session> make(Settings settings) {
  const auto& factory = ibmpc_factory();
  emu::SettingsValues sync(factory.sync_schema());
  for (const auto& [name, value] : settings) {
    if (std::string_view(value) == "true" || std::string_view(value) == "false") {
      sync.set(name, std::string_view(value) == "true");
    } else {
      sync.set(name, std::string(value));
    }
  }
  return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options());
}

inline void run(host::Session& session, int frames) {
  const auto input = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(input, {});
  }
}

// The text page in memory, a line at a time.
inline std::string screen(host::Session& session, int columns) {
  auto* domains = session.core().service<emu::MemoryDomains>();
  const emu::MemoryDomain* bus = domains->domains()[0];
  const auto& settings = session.sync_settings();
  const std::string& model = settings.get_string("model");
  const std::string& display = settings.get_string(model == "5170"     ? "video_5170"
                                                   : model == "pc1640" ? "video_pc1640"
                                                   : model == "es1840" ? "video_es"
                                                                       : "video");
  const bool monochrome = display == "mda" || display == "hercules";
  const std::uint64_t page = monochrome ? 0xB0000 : 0xB8000;
  std::string text;
  for (int row = 0; row < 25; ++row) {
    std::string line;
    for (int column = 0; column < columns; ++column) {
      const std::uint8_t code = bus->peek(page + static_cast<std::uint64_t>((row * columns + column) * 2));
      line += code >= 0x20 && code < 0x7F ? static_cast<char>(code) : ' ';
    }
    line.erase(line.find_last_not_of(' ') + 1);
    text += line + "\n";
  }
  return text;
}

inline bool run_until(host::Session& session, const std::string& text, int frames, int columns = 80) {
  for (int i = 0; i < frames; i += 20) {
    run(session, 20);
    if (screen(session, columns).find(text) != std::string::npos) {
      return true;
    }
  }
  return false;
}

inline void type(host::Session& session, std::string_view text) {
  static const std::map<char, std::string> kNamed{{' ', "Space"}, {'\n', "Enter"}, {'\x1B', "Esc"}};
  // A US keyboard's shifted characters and the keys they are on.
  constexpr std::string_view kShifted = ":\"*+()&$<>";
  constexpr std::string_view kUnder = ";'8=9074,.";
  for (const char letter : text) {
    const auto named = kNamed.find(letter);
    const std::size_t place = kShifted.find(letter);
    const bool shifted = place != std::string_view::npos;
    const std::string name = named != kNamed.end() ? named->second : std::string(1, shifted ? kUnder[place] : letter);
    auto input = session.make_input();
    if (shifted) {
      input.set_pressed(*session.core().controller().find_button("Key Left Shift"), true);
      session.run_frame(input, {});
    }
    const auto button = session.core().controller().find_button("Key " + name);
    REQUIRE(button.has_value());
    input.set_pressed(*button, true);
    for (int i = 0; i < 4; ++i) {
      session.run_frame(input, {});
    }
    run(session, 4);
  }
}

inline bool insert(host::Session& session, std::size_t slot, const char* archive, std::string_view part) {
  const std::filesystem::path path = kDisks / archive;
  if (!std::filesystem::exists(path)) {
    return false;
  }
  for (auto& file : host::read_media_files(path, *session.core().service<emu::MediaBay>(), slot)) {
    if (file.path.find(part) != std::string::npos) {
      session.insert_media(slot, std::move(file));
      return true;
    }
  }
  return false;
}

// Five seconds' picture and sound.
inline std::uint64_t replay_hash(host::Session& session) {
  std::uint64_t value = 0;
  for (int i = 0; i < 300; ++i) {
    run(session, 1);
    const auto view = session.core().video();
    for (int y = 0; y < view.height; ++y) {
      value = value * 31 + fnv1a64(std::as_bytes(view.row(y)));
    }
    value = value * 31 + fnv1a64(std::as_bytes(session.core().audio().samples));
  }
  return value;
}

} // namespace vitrine::cores::ibmpc_tests
