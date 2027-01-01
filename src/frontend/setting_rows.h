// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/settings.h"

#include <RmlUi/Core.h>

#include <string>
#include <vector>

namespace vitrine::frontend {

// Settings as the rows that the interface draws: a switch, a choice or a field each (the settings screen, Re-shoot).
struct SettingOptionView {
  Rml::String value;
  Rml::String label;
};

struct SettingRowView {
  Rml::String key;
  Rml::String label;
  Rml::String description;
  Rml::String kind; // "bool" | "enum" | "text"
  Rml::String text; // current value as text (enum: the option value)
  bool on = false;
  bool error = false;
  bool stacked = false; // many or long options: they go under the text, the row's full width
  Rml::Vector<SettingOptionView> options;
  Rml::String heading; // the section this row starts (empty: it continues the one above)
  Rml::String heading_id;
};

struct SettingGroupView {
  Rml::String id;
  Rml::String title;
};

// `fields`: the keys shown (empty: all). `model`: the machine's, which leaves out what others have (empty: everything).
[[nodiscard]] std::vector<SettingRowView> setting_rows(const emu::SettingsValues& values,
                                                       const std::vector<std::string>& fields = {},
                                                       const std::string& model = {});
// The sections in a settings page, with ids for the matching headings.
[[nodiscard]] std::vector<SettingGroupView> setting_groups(std::vector<SettingRowView>& rows);
void register_setting_rows(Rml::DataModelConstructor& ctor);

} // namespace vitrine::frontend
