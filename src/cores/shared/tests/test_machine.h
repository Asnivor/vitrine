// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/input/binding.h"
#include "host/media/media_files.h"
#include "host/session.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores::testing {

inline const std::filesystem::path kLocalData = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

inline std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// A machine under test: a session of one core, driven through the controller's own buttons as the frontend would.
class TestMachine {
public:
  using Sync = std::map<std::string, emu::SettingValue>;

  // Boots `core` with the model's own defaults and then `sync`. Skips the test when its firmware isn't here.
  TestMachine(const std::string& core, const std::string& model, const Sync& sync = {}) {
    const auto* factory = find_core(core);
    REQUIRE(factory != nullptr);
    static host::FirmwareManager firmware(kLocalData / "firmware",
                                          std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
    host::SessionOptions options;
    options.firmware = firmware.provider(factory->firmware());
    options.message = [this](std::string_view text) { told_ = text; };
    emu::SettingsValues values(factory->sync_schema());
    if (!model.empty()) { // a core of one model has no such setting
      values.set("model", model);
    }
    for (const auto& [key, value] : factory->model_sync_defaults(model)) {
      values.set(key, value);
    }
    for (const auto& [key, value] : sync) {
      values.set(key, value);
    }
    try {
      session_ =
          std::make_unique<host::Session>(*factory, values, emu::SettingsValues(factory->settings_schema()), options);
    } catch (const std::exception& error) {
      const std::string message = error.what();
      const bool missing = std::ranges::any_of(factory->firmware(), [&](const emu::FirmwareRequirement& wanted) {
        return !options.firmware(wanted.id).has_value();
      });
      if (missing || message.find("firmware") != std::string::npos) {
        SKIP("Local firmware is missing: " << message);
      }
      throw;
    }
  }

  [[nodiscard]] host::Session& session() { return *session_; }
  // The last message for the user, or nothing.
  [[nodiscard]] const std::string& told() const { return told_; }

  void run(int frames) {
    const auto idle = session_->make_input();
    for (int frame = 0; frame < frames; ++frame) {
      session_->run_frame(idle);
    }
  }
  // Runs until `done`, for at most `frames`. True if it was.
  bool run_until(const std::function<bool()>& done, int frames) {
    for (int frame = 0; frame < frames; ++frame) {
      if (done()) {
        return true;
      }
      run(1);
    }
    return done();
  }

  // Holds the buttons together for some frames, then lets go for some.
  void press(std::initializer_list<std::string> names, int hold = 4, int gap = 4) {
    auto input = session_->make_input();
    for (const std::string& name : names) {
      const auto button = session_->controller().find_button(name);
      INFO("button " << name);
      REQUIRE(button.has_value());
      input.set_pressed(*button, true);
    }
    for (int frame = 0; frame < hold; ++frame) {
      session_->run_frame(input);
    }
    run(gap);
  }

  // A key with a shift, which goes down first, as a typist's does.
  void press_shifted(const std::string& shift, const std::string& key, int hold = 4, int gap = 4) {
    press({shift}, 3, 0);
    press({shift, key}, hold, gap);
  }
  // Types on keys named "Key " and the character; a new line is Enter.
  void type(std::string_view text, int hold = 4, int gap = 4) {
    for (const char character : text) {
      const std::string key = character == ' ' ? "Space" : character == '\n' ? "Enter" : std::string(1, character);
      press({"Key " + key}, hold, gap);
    }
  }

  // Types as a user's `--type` does (src/host/typing/typist.h), and returns what was printed meanwhile.
  std::string type_script(std::string_view core, std::string_view script) {
    host::Typist typist(session_->core(), core);
    typist.type(script);
    auto* printer = session_->core().service<emu::Printer>();
    std::string printed;
    while (typist.busy()) {
      auto input = session_->make_input();
      typist.fill(input);
      session_->run_frame(input);
      if (printer != nullptr) {
        printed.append(printer->printed().begin(), printer->printed().end());
      }
    }
    return printed;
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address, std::string_view domain = "System Bus") {
    auto* memory = session_->core().service<emu::MemoryDomains>()->find(domain);
    REQUIRE(memory != nullptr);
    return memory->peek(address);
  }
  [[nodiscard]] std::vector<std::uint8_t> memory(std::uint16_t address, std::size_t size) {
    std::vector<std::uint8_t> out(size);
    for (std::size_t index = 0; index < size; ++index) {
      out[index] = peek(static_cast<std::uint16_t>(address + index));
    }
    return out;
  }

  [[nodiscard]] std::size_t slot(std::string_view id) {
    const auto slots = session_->core().service<emu::MediaBay>()->slots();
    for (std::size_t index = 0; index < slots.size(); ++index) {
      if (slots[index].id == id) {
        return index;
      }
    }
    throw std::out_of_range("no media slot " + std::string(id));
  }
  void insert(std::string_view slot_id, std::vector<std::uint8_t> image, const std::string& name) {
    session_->insert_media(slot(slot_id), std::move(image), name, name);
  }
  // Skips the test when the file isn't here.
  void insert_file(std::string_view slot_id, const std::filesystem::path& path) {
    if (!std::filesystem::exists(path)) {
      SKIP("Local software is missing: " << path.string());
    }
    if (path.extension() == ".cue") { // with the files that it names
      auto& bay = *session_->core().service<emu::MediaBay>();
      session_->insert_media(slot(slot_id), std::move(host::read_media_files(path, bay, slot(slot_id)).at(0)));
      return;
    }
    insert(slot_id, read_file(path), path.filename().string());
  }

  // How many pixels of the picture aren't its first pixel's colour.
  [[nodiscard]] int lit_pixels() {
    const auto video = session_->core().video();
    int count = 0;
    for (int y = 0; y < video.height; ++y) {
      for (int x = 0; x < video.width; ++x) {
        count += video.pixels[static_cast<std::ptrdiff_t>(y) * video.pitch + x] != video.pixels[0] ? 1 : 0;
      }
    }
    return count;
  }

  // The picture as it is, to compare a later one with.
  [[nodiscard]] std::vector<std::uint32_t> picture() {
    const auto video = session_->core().video();
    std::vector<std::uint32_t> copy;
    for (int y = 0; y < video.height; ++y) {
      const auto row = video.row(y);
      copy.insert(copy.end(), row.begin(), row.end());
    }
    return copy;
  }
  // How many of its rows are now others. A cursor that blinks changes a few; an answer changes many.
  [[nodiscard]] int rows_changed(const std::vector<std::uint32_t>& before) {
    const auto now = picture();
    const auto width = static_cast<std::size_t>(session_->core().video().width);
    if (now.size() != before.size()) {
      return session_->core().video().height;
    }
    int count = 0;
    for (std::size_t at = 0; at < now.size(); at += width) {
      count += std::memcmp(&now[at], &before[at], width * sizeof(now[at])) != 0 ? 1 : 0;
    }
    return count;
  }

private:
  std::string told_;
  std::unique_ptr<host::Session> session_;
};

// Saves halfway through a run in which `play` gives each frame's buttons, plays the rest, goes back and plays it
// again: the two must be the same, frame for frame.
inline void check_replay(TestMachine& machine, int frames,
                         const std::function<std::vector<std::string>(int frame)>& play) {
  host::Session& session = machine.session();
  const auto run_from = [&](int first, int last) {
    for (int frame = first; frame < last; ++frame) {
      auto input = session.make_input();
      for (const std::string& name : play(frame)) {
        const auto button = session.controller().find_button(name);
        REQUIRE(button.has_value());
        input.set_pressed(*button, true);
      }
      session.run_frame(input);
    }
  };
  run_from(0, frames / 2);
  const auto middle = session.save_state();
  run_from(frames / 2, frames);
  const auto digest = session.digest();
  const auto end = session.save_state();
  session.load_state(middle);
  CHECK((session.save_state() == middle)); // in brackets: not to print two states
  run_from(frames / 2, frames);
  CHECK(session.digest() == digest);
  CHECK((session.save_state() == end));
}

// Every default binding parses, and every key of the on-screen keyboard names a button that has one.
inline void check_controls(TestMachine& machine) {
  auto& session = machine.session();
  const auto bindings = session.factory().default_bindings();
  for (const auto& [control, binding] : bindings) {
    INFO(control << " = " << binding);
    CHECK_FALSE(host::Binding::parse(binding).empty());
  }
  auto* keyboard = session.core().service<emu::OnScreenKeyboard>();
  REQUIRE(keyboard != nullptr);
  for (const auto& row : keyboard->keyboard_layout()) {
    for (const auto& key : row.keys) {
      if (!key.control.empty()) {
        INFO(key.control);
        CHECK(session.controller().find_button(key.control).has_value());
      }
    }
  }
}

} // namespace vitrine::cores::testing
