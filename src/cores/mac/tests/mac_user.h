// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Somebody at a Macintosh: what its tests share.

#pragma once

#include "cores/mac/mac.h"
#include "host/core_settings.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores::mac_tests {

// The system's own variables (Inside Macintosh volume III, "Global Variables").
constexpr std::uint32_t kMouseY = 0x830;
constexpr std::uint32_t kMouseX = 0x832;
constexpr std::uint32_t kApplicationName = 0x910;

constexpr std::size_t kDriveA = 0;
constexpr std::size_t kDriveB = 1;
constexpr std::size_t kHardDisk = 2;

inline std::vector<std::uint8_t> local_file(const std::string& name) {
  const auto path = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/mac" / name;
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    SKIP("No local file " + name);
  }
  return {std::istreambuf_iterator<char>(file), {}};
}

using Fitted = std::vector<std::pair<std::string, std::string>>;

inline std::unique_ptr<host::Session> make_session(const std::string& model, const Fitted& fitted = {}) {
  const auto& factory = mac_factory();
  static host::FirmwareManager manager(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("model", model);
  host::apply_model_defaults(factory, sync);
  for (const auto& [key, value] : fitted) {
    sync.set(key, value);
  }
  try {
    return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
  } catch (const std::exception& error) {
    SKIP(std::string("No local Macintosh ROMs: ") + error.what());
  }
}

// Somebody at the machine.
struct User {
  host::Session& session;
  emu::InputFrame input;

  explicit User(host::Session& machine) : session(machine), input(machine.make_input()) {}

  void wait(int frames) {
    for (int i = 0; i < frames; ++i) {
      session.run_frame(input, {});
    }
  }
  void hold(const std::string& button, bool down) {
    input.set_pressed(session.controller().find_button(button).value(), down);
  }
  void press(const std::string& button) {
    hold(button, true);
    wait(4);
    hold(button, false);
    wait(4);
  }
  void type(std::string_view text) {
    for (const char letter : text) {
      const std::string key = letter == ' ' ? "Space" : std::string(1, static_cast<char>(std::toupper(letter)));
      const bool shift = std::isupper(static_cast<unsigned char>(letter)) != 0;
      hold("Key Shift", shift);
      wait(shift ? 3 : 0);
      press("Key " + key);
      hold("Key Shift", false);
      wait(shift ? 3 : 0);
    }
  }
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    return session.core().service<emu::MemoryDomains>()->main_memory()->peek(address);
  }
  [[nodiscard]] int word(std::uint32_t address) const {
    return static_cast<std::int16_t>((peek(address) << 8) | peek(address + 1));
  }
  // Steers the pointer, watching where the system has it.
  void point_at(int x, int y) {
    const auto& definition = session.controller();
    const auto step = [](int away) {
      const int size = std::abs(away) > 80 ? 12 : std::abs(away) > 20 ? 4 : std::min(std::abs(away), 1);
      return away < 0 ? -size : size;
    };
    for (int tries = 0; tries < 900 && (word(kMouseX) != x || word(kMouseY) != y); ++tries) {
      input.set_axis(definition.find_axis("Mouse X").value(), step(x - word(kMouseX)));
      input.set_axis(definition.find_axis("Mouse Y").value(), step(y - word(kMouseY)));
      wait(1);
      input.set_axis(definition.find_axis("Mouse X").value(), 0);
      input.set_axis(definition.find_axis("Mouse Y").value(), 0);
      wait(3);
    }
    CHECK(word(kMouseX) == x);
    CHECK(word(kMouseY) == y);
  }
  void click(int times = 1) {
    for (int i = 0; i < times; ++i) {
      press("Mouse Left");
    }
  }
  [[nodiscard]] std::string application() const {
    std::string name;
    for (int i = 0; i < std::min<int>(peek(kApplicationName), 31); ++i) {
      name.push_back(static_cast<char>(peek(kApplicationName + 1 + static_cast<std::uint32_t>(i))));
    }
    return name;
  }
  // Until that program runs and has had time to draw.
  bool wait_for(const std::string& name, int longest) {
    constexpr int kStep = 20;
    constexpr int kDrawing = 900;
    for (int frames = 0; frames < longest; frames += kStep) {
      if (application() == name) {
        wait(kDrawing);
        return true;
      }
      wait(kStep);
    }
    return false;
  }
};

} // namespace vitrine::cores::mac_tests
