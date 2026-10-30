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

// The cartridge panel (backlog 15): the cartridge in the port, its type, ROM and RAM, how it is set now (the C64's
// bank and map with its lines, EXROM, GAME, a freezer's NMI, lit while pulled low; the CPC Plus's ROMs paged in),
// and a freezer's Freeze button. Docked beside the picture or floating, as the disk panel is; never takes the
// keyboard.
class CartridgePanel {
public:
  struct Callbacks {
    std::function<void()> close;
    std::function<void()> reset;   // floating: back to the automatic place
    std::function<void()> freeze;  // the Freeze button (pressed through the controller)
  };
  enum class Placement { Left, Right, Floating };

  CartridgePanel(Rml::Context* context, const std::filesystem::path& ui_dir, Callbacks callbacks);
  ~CartridgePanel();
  CartridgePanel(const CartridgePanel&) = delete;
  CartridgePanel& operator=(const CartridgePanel&) = delete;

  // The cartridge (nullopt: none), and its state now; each updates only what changed.
  void set_cartridge(const std::optional<emu::CartridgeInfo::Report>& report);
  void set_live(const emu::CartridgeInfo::Live& live);
  // `offset_px`: in from its edge, beside the tape and disk panels docked on the same side.
  void show(Placement placement, float offset_px = 0);
  void hide();
  [[nodiscard]] bool visible() const;
  [[nodiscard]] Rml::Element* window() const;
  void raise();
  static constexpr float kWidthDp = 330.0f;

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace vitrine::frontend
