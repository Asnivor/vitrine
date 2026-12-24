// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// What the tests of the CP/M machines (Osborne, Kaypro, QX-10) share. The ROMs and the software are local files that
// aren't in the repository: the tests that need them are skipped without them.
namespace vitrine::cores::cpm_test {

inline const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
inline const std::filesystem::path kMedia = kLocal / "cpm/unpacked";

using Settings = std::initializer_list<std::pair<const char*, const char*>>;

// Whether every ROM that the core can't do without is there, or every one there is with `all`.
inline bool have_firmware(std::string_view core, bool all = false) {
  const auto* factory = find_core(core);
  host::FirmwareManager firmware(kLocal / "firmware", {});
  for (const auto& rom : factory->firmware()) {
    if ((rom.required || all) && !firmware.resolve(rom).found()) {
      return false;
    }
  }
  return true;
}

inline std::unique_ptr<host::Session> boot(std::string_view core, Settings settings = {}) {
  const auto* factory = find_core(core);
  REQUIRE(factory != nullptr);
  static host::FirmwareManager firmware(kLocal / "firmware", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions options;
  options.firmware = firmware.provider(factory->firmware());
  emu::SettingsValues sync(factory->sync_schema());
  for (const auto& [key, value] : settings) {
    sync.set_from_string(key, value);
  }
  return std::make_unique<host::Session>(*factory, sync, emu::SettingsValues(factory->settings_schema()), options);
}

inline void run(host::Session& session, int frames) {
  const auto idle = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(idle);
  }
}

// Types as the host does (host/typing/typist.h has the script's language).
inline void type(host::Session& session, std::string_view core, std::string_view script, int after = 0) {
  host::Typist typist(session.core(), core);
  typist.type(script);
  while (typist.busy()) {
    auto input = session.make_input();
    typist.fill(input);
    session.run_frame(input);
  }
  run(session, after);
}

inline std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

inline void insert(host::Session& session, std::size_t slot, const std::filesystem::path& path) {
  session.insert_media(slot, read_file(path), path.filename().string());
}

inline emu::MemoryDomain* domain(host::Session& session, std::string_view name) {
  for (auto* memory : session.core().service<emu::MemoryDomains>()->domains()) {
    if (memory->name() == name) {
      return memory;
    }
  }
  return nullptr;
}

// How many colours the picture has.
inline int colours(host::Session& session) {
  const auto view = session.core().video();
  std::set<std::uint32_t> found;
  for (int y = 0; y < view.height; ++y) {
    for (const auto pixel : view.row(y)) {
      found.insert(pixel & 0xFFFFFF);
    }
  }
  return static_cast<int>(found.size());
}

// Runs until `condition` holds, a second at a time; false if it doesn't within `seconds`.
template <class Condition>
bool run_until(host::Session& session, int seconds, Condition condition) {
  constexpr int kStep = 60;
  for (int second = 0; second < seconds; ++second) {
    if (condition()) {
      return true;
    }
    run(session, kStep);
  }
  return condition();
}

// A run comes out the same twice, and again from a savestate taken halfway.
template <class Start>
void check_deterministic(Start start, int frames) {
  auto first = start();
  run(*first, frames / 2);
  const auto state = first->save_state();
  run(*first, frames - frames / 2);
  const auto expected = first->digest();

  auto second = start();
  run(*second, frames);
  CHECK(second->digest() == expected);

  auto third = start();
  third->load_state(state);
  CHECK(third->save_state() == state);
  run(*third, frames - frames / 2);
  CHECK(third->digest() == expected);
}

} // namespace vitrine::cores::cpm_test
