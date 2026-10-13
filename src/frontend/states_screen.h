// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Rml {
class Context;
class ElementDocument;
}

namespace vitrine::frontend {

// The save / load slot picker: a grid of the ten slots with thumbnails, the frame and when each was
// saved. It only presents; the App does the saving and loading.
class StatesScreen {
public:
  enum class Mode { Save, Load };

  struct Slot {
    int number = 0;              // 1..10
    bool filled = false;
    std::string thumbnail;       // image file path, or empty
    std::string detail;          // "frame 1234 · 21:02"
  };

  struct Callbacks {
    std::function<void(Mode mode, int slot)> pick;
    std::function<void()> close;
  };

  StatesScreen(Rml::Context* context, const std::filesystem::path& ui_dir, Callbacks callbacks);
  ~StatesScreen();
  StatesScreen(const StatesScreen&) = delete;
  StatesScreen& operator=(const StatesScreen&) = delete;

  void open(Mode mode, std::vector<Slot> slots, int current_slot);
  void close();
  [[nodiscard]] bool is_open() const;
  // The document, for the menu bar to place it as a dropdown.
  [[nodiscard]] Rml::ElementDocument* document() const;

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace vitrine::frontend
