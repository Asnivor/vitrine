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
}

namespace vitrine::frontend {

// The machine's media slots (tape deck, disk drives...) with what is in each, and Insert / Eject.
// Which file types a slot takes is the core's call (emu::MediaSlot::extensions).
class MediaScreen {
public:
  struct Slot {
    std::string label;      // "Tape"
    std::string inserted;   // file name, or empty
    std::string formats;    // "TZX, TAP, PZX" - shown as a hint
  };
  // A tape deck's transport, shown under its slot.
  struct Tape {
    bool present = false;
    bool playing = false;
    std::string status;
    std::vector<std::string> blocks;
    int current = -1;
  };
  struct Callbacks {
    std::function<void(const std::string& action)> tape;  // play, stop, rewind, next, prev
    std::function<void(int slot)> insert;
    std::function<void(int slot)> eject;
    std::function<void()> close;
  };

  MediaScreen(Rml::Context* context, const std::filesystem::path& ui_dir, Callbacks callbacks);
  ~MediaScreen();
  MediaScreen(const MediaScreen&) = delete;
  MediaScreen& operator=(const MediaScreen&) = delete;

  void open(std::vector<Slot> slots, Tape tape = {});
  void close();
  [[nodiscard]] bool is_open() const;

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace vitrine::frontend
