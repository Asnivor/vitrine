// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/setting_rows.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <variant>

namespace vitrine::frontend {

namespace {

std::string value_text(const emu::SettingValue& v) {
  if (const auto* b = std::get_if<bool>(&v)) {
    return *b ? "true" : "false";
  }
  if (const auto* i = std::get_if<std::int64_t>(&v)) {
    return std::to_string(*i);
  }
  return std::get<std::string>(v);
}

} // namespace

std::vector<SettingRowView> setting_rows(const emu::SettingsValues& values, const std::vector<std::string>& fields,
                                         const std::string& model) {
  std::vector<SettingRowView> rows;
  std::string group;
  for (const auto& field : values.schema().fields()) {
    if (!fields.empty() && std::find(fields.begin(), fields.end(), field.key) == fields.end()) {
      continue;
    }
    if (!model.empty() && !field.available_on(model)) {
      continue;
    }
    SettingRowView row;
    if (field.group != group) {
      row.heading = field.group;
      group = field.group;
    }
    row.key = field.key;
    row.label = field.label;
    row.description = field.description;
    const auto& value = values.get(field.key);
    row.text = value_text(value);
    switch (field.type) {
    case emu::SettingType::Bool:
      row.kind = "bool";
      row.on = std::get<bool>(value);
      break;
    case emu::SettingType::Enum:
      row.kind = "enum";
      {
        std::size_t chars = 0;
        for (const auto& o : field.options) {
          if (!model.empty() && !field.option_available(o.value, model)) {
            continue;
          }
          row.options.push_back({o.value, o.label});
          chars += o.label.size();
        }
        // beside the text they'd wrap into a ragged cloud and squeeze the description
        row.stacked = field.options.size() > 4 || chars > 34;
      }
      break;
    case emu::SettingType::Int:
    case emu::SettingType::String:
      row.kind = "text";
      break;
    }
    rows.push_back(std::move(row));
  }
  return rows;
}

std::vector<SettingGroupView> setting_groups(std::vector<SettingRowView>& rows) {
  std::vector<SettingGroupView> groups;
  for (auto& row : rows) {
    if (row.heading.empty()) {
      continue;
    }
    const std::string id = "setting-group-" + std::to_string(groups.size());
    row.heading_id = id;
    groups.push_back({id, row.heading});
  }
  return groups;
}

void register_setting_rows(Rml::DataModelConstructor& ctor) {
  if (auto opt = ctor.RegisterStruct<SettingOptionView>()) {
    opt.RegisterMember("value", &SettingOptionView::value);
    opt.RegisterMember("label", &SettingOptionView::label);
  }
  ctor.RegisterArray<Rml::Vector<SettingOptionView>>();
  if (auto row = ctor.RegisterStruct<SettingRowView>()) {
    row.RegisterMember("key", &SettingRowView::key);
    row.RegisterMember("label", &SettingRowView::label);
    row.RegisterMember("description", &SettingRowView::description);
    row.RegisterMember("kind", &SettingRowView::kind);
    row.RegisterMember("text", &SettingRowView::text);
    row.RegisterMember("on", &SettingRowView::on);
    row.RegisterMember("error", &SettingRowView::error);
    row.RegisterMember("stacked", &SettingRowView::stacked);
    row.RegisterMember("options", &SettingRowView::options);
    row.RegisterMember("heading", &SettingRowView::heading);
    row.RegisterMember("heading_id", &SettingRowView::heading_id);
  }
  ctor.RegisterArray<Rml::Vector<SettingRowView>>();
}

} // namespace vitrine::frontend
