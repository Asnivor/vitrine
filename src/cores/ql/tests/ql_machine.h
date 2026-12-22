// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ql/ql.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::ql {

// A QL for the tests, driven through its controls as a user would.
class QlMachine {
public:
  explicit QlMachine(const std::map<std::string, std::string>& sync_values) {
    const auto& factory = ql_factory();
    static host::FirmwareManager manager(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware", {});
    emu::SettingsValues sync(factory.sync_schema());
    for (const auto& [key, value] : sync_values) {
      sync.set(key, value);
    }
    host::SessionOptions options;
    options.firmware = manager.provider(factory.firmware());
    try {
      session_ =
          std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
      input_.emplace(session_->make_input());
    } catch (const std::runtime_error& error) {
      if (!std::string_view(error.what()).starts_with("The Sinclair QL needs its ROM")) {
        throw;
      }
      session_.reset();
    }
  }

  [[nodiscard]] bool ready() const { return session_ != nullptr; }
  [[nodiscard]] host::Session& session() { return *session_; }

  template <typename Service>
  [[nodiscard]] Service* service() {
    return session_->core().service<Service>();
  }
  [[nodiscard]] emu::MemoryDomain* memory(std::string_view name) { return service<emu::MemoryDomains>()->find(name); }
  [[nodiscard]] int peek(std::uint32_t address) { return memory("System Bus")->peek(address); }

  void run(int frames) {
    while (frames-- > 0) {
      session_->run_frame(*input_, {});
    }
  }
  void set(std::string_view control, bool down) {
    input_->set_pressed(session_->controller().find_button(control).value(), down);
  }
  void press(std::string_view control, bool shifted = false) {
    if (shifted) {
      set("Key SHIFT", true);
      run(2);
    }
    set(control, true);
    run(3);
    set(control, false);
    run(1);
    if (shifted) {
      set("Key SHIFT", false);
    }
    run(2);
  }
  // '\n' is ENTER. The shifted characters are the British keyboard's; the others are on every QL's under one name.
  // Letters go unshifted whichever case they are written in, and the machine sees small ones.
  void type(std::string_view text) {
    for (const char c : text) {
      if (c == '\n') {
        press("Key ENTER");
      } else if (c == ' ') {
        press("Key SPACE");
      } else if (const auto at = kShifted.find(c); at != std::string_view::npos) {
        press(std::string("Key ") + kUnshifted[at], true);
      } else {
        press(std::string("Key ") + static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c));
      }
    }
  }

  // Past the memory test and "F1 ... monitor / F2 ... TV", with F1.
  void start_basic(int memory_test_frames = kStartFrames) {
    run(memory_test_frames);
    press("Key F1");
    run(420); // it looks for a boot program on each drive first
  }

  void insert(std::string_view slot, std::vector<std::uint8_t> image, const std::string& name) {
    session_->insert_media(slot_index(slot), std::move(image), name);
  }
  [[nodiscard]] std::size_t slot_index(std::string_view id) {
    const auto slots = service<emu::MediaBay>()->slots();
    for (std::size_t i = 0; i < slots.size(); ++i) {
      if (slots[i].id == id) {
        return i;
      }
    }
    throw std::runtime_error("no such slot");
  }

private:
  static constexpr std::string_view kShifted = "!@#$%^&*()_+:\"<>?";
  static constexpr std::string_view kUnshifted = "1234567890-=;',./";
  static constexpr int kStartFrames = 420;

  std::unique_ptr<host::Session> session_;
  std::optional<emu::InputFrame> input_;
};

// A file under tests/data/local/ql; empty if it isn't here.
inline std::vector<std::uint8_t> local_file(const std::string& name) {
  std::ifstream file(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/ql" / name, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

} // namespace vitrine::cores::ql
