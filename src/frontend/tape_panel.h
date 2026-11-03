// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Rml {
class Context;
class Element;
class ElementDocument;
}

namespace vitrine::frontend {

// The tape transport panel (docs/tape-disk-panels-and-tape-to-disk.md): stays open while the
// machine runs, docked beside the picture or floating over it. The tape as programs and their
// blocks, the block under the head with its details, the transport, and a click on any program or
// block winds the tape there (Session::seek_media, which a movie logs). It never takes the keyboard.
class TapePanel {
public:
  struct Callbacks {
    std::function<void(int block)> seek;
    std::function<void(const std::string& action)> transport;  // play, stop, rewind
    std::function<void()> make_disk;  // the tape-to-+3-disk tool
    std::function<void()> close;
    std::function<void()> reset;  // floating: back to the automatic place
    std::function<void(int index)> insert;  // one of the deck's tapes clicked: put it in
  };
  // The tapes the deck holds (its queue), when there's more than one: a game's sides, its several
  // tapes. Shown as buttons, as the disk panel shows its disks, the one in the deck marked.
  struct QueueEntry {
    std::string label;  // short: "Side A", "Tape 2"
    std::string title;  // the whole name, on hover
    bool in = false;    // in the deck
  };
  enum class Placement { Left, Right, Floating };

  TapePanel(Rml::Context* context, const std::filesystem::path& ui_dir, Callbacks callbacks);
  ~TapePanel();
  TapePanel(const TapePanel&) = delete;
  TapePanel& operator=(const TapePanel&) = delete;

  // The tape (its name and blocks; an empty list: no tape) and its loading scheme (TapeDeckStatus::loader).
  // Rebuilds the list only when it changed.
  void set_tape(const std::string& name, const std::vector<emu::TapeDeckStatus::Block>& blocks,
                const std::string& loader = {});
  // Where the head is: once a frame is plenty.
  void set_position(int block, bool playing, double seconds, double length_seconds, bool recording = false,
                    bool can_record = false);
  void set_queue(const std::vector<QueueEntry>& queue);
  // The tape-to-+3-disk tool's button: only where there is one (the Spectrum).
  void set_can_make_disk(bool can);
  void show(Placement placement);
  void hide();
  [[nodiscard]] bool visible() const;
  // Its window (what the floating layout places).
  [[nodiscard]] Rml::Element* window() const;
  // In front of the HUD (the keyboard, the box art); the menu bar and the viewer go in front of it.
  void raise();
  // Its width when docked, in dp (the picture makes room for it).
  static constexpr float kWidthDp = 330.0f;

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace vitrine::frontend
