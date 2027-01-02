// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"
#include "emu/settings.h"
#include "host/input/binding.h"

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

// The settings screen, generated from settings schemas (plan §5.5): every SettingsSchema becomes a
// tab of toggles (bool), pill selectors (enum) and validated text fields (int, string), so any core
// gets a settings UI for free. Binding tabs list controls or hotkeys with click-to-rebind.
class SettingsScreen {
public:
  // A button at the foot of a page that puts something back to its defaults.
  struct Reset {
    std::string id; // reported back
    std::string label;
    std::string question; // asked before it is done; empty: done at once
  };
  struct SettingsPage {
    std::string id;     // reported back in callbacks
    std::string title;  // tab label
    std::string note;   // shown above the rows
    emu::SettingsValues values;
    // true: edits take effect when the machine restarts (SyncSettings); each is still reported
    // (changed), so it is saved at once and any restart applies it. false: each edit applies live.
    bool apply_on_restart = false;
    bool pending = false;  // apply_on_restart: these values were changed and the machine not yet restarted
    std::vector<std::string> fields = {};  // the keys shown, in schema order (empty: all of them)
    // The machine's sheet: its core, for the model's own settings and options, its presets and the combinations it
    // refuses (docs/machine-configuration.md). nullptr elsewhere.
    const emu::CoreFactory* factory = nullptr;
    std::vector<Reset> resets = {};
  };
  struct BindingRow {
    std::string name;   // control name or hotkey id
    std::string label;
    std::string binding;
  };
  struct BindingPage {
    std::string id;
    std::string title;
    std::string note;
    std::vector<BindingRow> rows;
    std::vector<Reset> resets = {};
  };
  struct Callbacks {
    std::function<void(const std::string& page, const emu::SettingsValues& values)> changed;
    std::function<void(const std::string& page, const emu::SettingsValues& values)> restart;
    // a click on a control's column, to bind it anew
    std::function<void(const std::string& page, const std::string& name, host::Binding::Device column)> capture;
    std::function<void(const std::string& reset)> reset;
    std::function<void()> close;
  };

  SettingsScreen(Rml::Context* context, const std::filesystem::path& ui_dir, Callbacks callbacks);
  ~SettingsScreen();
  SettingsScreen(const SettingsScreen&) = delete;
  SettingsScreen& operator=(const SettingsScreen&) = delete;

  // title: the sheet's heading ("Settings", or the machine's name for its own settings).
  void open(std::vector<SettingsPage> pages, std::vector<BindingPage> binding_pages,
            const std::string& title = "Settings");
  void close();
  void select_tab(int index);
  // Scrolls to a section of the page that is open.
  void jump(int section);
  [[nodiscard]] bool is_open() const;
  // The document, for the menu bar to place it as a dropdown.
  [[nodiscard]] Rml::ElementDocument* document() const;

  // After a capture: shows the new binding (empty = unbound) and leaves capture mode.
  void set_binding(const std::string& page, const std::string& name, const std::string& binding);
  void cancel_capture();
  // The mouse is over the column being bound, where a mouse button is a binding.
  [[nodiscard]] bool over_capturing_row() const;

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace vitrine::frontend
