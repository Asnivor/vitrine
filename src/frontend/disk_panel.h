// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>

namespace Rml {
class Context;
class Element;
}

namespace vitrine::frontend {

// The disk information panel (docs/tape-disk-panels-and-tape-to-disk.md), read-only: the disk's
// layout, its protection, its catalogue, a grid of its tracks coloured by what is on them with the
// head's track marked, and a track's sectors on a click. Docked beside the picture or floating;
// never takes the keyboard.
class DiskPanel {
public:
  struct Callbacks {
    std::function<void()> close;
    std::function<void()> reset;  // floating: back to the automatic place
    std::function<void(int index)> insert;  // one of the drive's disks clicked: put it in
    std::function<void(int drive)> show_drive;  // a drive's button clicked: show that drive
  };
  // The disks the drive holds (its queue), when there's more than one: the two sides of a disk, a
  // game's several disks. The panel shows them as buttons, the one in the drive marked.
  struct QueueEntry {
    std::string label;  // short: "Side A", "Side 2", "Disk 3"
    std::string title;  // the whole name, on hover
    bool in = false;    // in the drive
  };
  enum class Placement { Left, Right, Floating };

  DiskPanel(Rml::Context* context, const std::filesystem::path& ui_dir, Callbacks callbacks);
  ~DiskPanel();
  DiskPanel(const DiskPanel&) = delete;
  DiskPanel& operator=(const DiskPanel&) = delete;

  // The disk (nullopt: none). Rebuilds only when it changed.
  // `reading`: one is in, and is still being looked at.
  void set_disk(const std::optional<emu::DiskInfo::Report>& report, bool reading = false);
  void set_live(const std::optional<emu::DiskInfo::Live>& live); // nullopt: not known
  void set_queue(const std::vector<QueueEntry>& queue);
  // The machine's drives, by name ("Drive 1", "Drive B"), and the one shown: a button each when there
  // is more than one.
  void set_drives(const std::vector<std::string>& names, int shown);
  // `offset_px`: in from its edge, beside the tape panel docked on the same side.
  void show(Placement placement, float offset_px = 0);
  void hide();
  [[nodiscard]] bool visible() const;
  // Its window (what the floating layout places).
  [[nodiscard]] Rml::Element* window() const;
  void raise();
  static constexpr float kWidthDp = 330.0f;

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace vitrine::frontend
