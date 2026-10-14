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
  };
  enum class Placement { Left, Right, Floating };

  DiskPanel(Rml::Context* context, const std::filesystem::path& ui_dir, Callbacks callbacks);
  ~DiskPanel();
  DiskPanel(const DiskPanel&) = delete;
  DiskPanel& operator=(const DiskPanel&) = delete;

  // The disk (nullopt: none). Rebuilds only when it changed.
  void set_disk(const std::optional<emu::DiskInfo::Report>& report);
  void set_live(const emu::DiskInfo::Live& live);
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
