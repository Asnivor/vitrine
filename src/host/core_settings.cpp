// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/core_settings.h"

#include <algorithm>
#include <variant>

namespace vitrine::host {

namespace {

std::string core_path(const emu::CoreFactory& factory) { return "cores/" + factory.info().id + "/sync"; }

std::string model_path(const emu::CoreFactory& factory, std::string_view model) {
  return "cores/" + factory.info().id + "/models/" + std::string(model) + "/sync";
}

void set_config_value(Config& config, const std::string& path, const emu::SettingValue& value) {
  if (const auto* b = std::get_if<bool>(&value)) {
    config.set_bool(path, *b);
  } else if (const auto* i = std::get_if<std::int64_t>(&value)) {
    config.set_int(path, *i);
  } else {
    config.set_string(path, std::get<std::string>(value));
  }
}

} // namespace

const emu::SettingField* model_field(const emu::CoreFactory& factory) {
  for (const auto& field : factory.sync_schema().fields()) {
    if ((field.key == "machine" || field.key == "model") && field.type == emu::SettingType::Enum) {
      return &field;
    }
  }
  return nullptr;
}

void apply_model_defaults(const emu::CoreFactory& factory, emu::SettingsValues& sync, const std::vector<std::string>& keep) {
  const auto* field = model_field(factory);
  if (field == nullptr) {
    return;
  }
  const auto defaults = factory.model_sync_defaults(sync.get_string(field->key));
  for (const auto& key : factory.per_model_sync_keys()) {
    if (std::find(keep.begin(), keep.end(), key) != keep.end()) {
      continue;
    }
    const auto own = defaults.find(key);
    sync.set(key, own != defaults.end() ? own->second : factory.sync_schema().find(key)->default_value);
  }
}

emu::SettingsValues load_sync_settings(const Config& config, const emu::CoreFactory& factory,
                                       std::vector<std::string>* problems, std::optional<std::string_view> model) {
  auto sync = config.get_settings(core_path(factory), factory.sync_schema(), problems);
  const auto* field = model_field(factory);
  if (field == nullptr) {
    return sync;
  }
  if (model) {
    sync.set(field->key, std::string(*model));
  }
  apply_model_defaults(factory, sync);
  const auto path = model_path(factory, sync.get_string(field->key));
  if (!config.contains(path)) {
    return sync;
  }
  const auto own = config.get_settings(path, factory.sync_schema(), problems);
  for (const auto& key : factory.per_model_sync_keys()) {
    if (config.contains(path + "/" + key)) {
      sync.set(key, own.get(key));
    }
  }
  return sync;
}

void save_sync_settings(Config& config, const emu::CoreFactory& factory, const emu::SettingsValues& sync) {
  const auto* field = model_field(factory);
  const auto keys = factory.per_model_sync_keys();
  if (field == nullptr || keys.empty()) {
    config.set_settings(core_path(factory), sync);
    return;
  }
  const auto before = load_sync_settings(config, factory);
  const auto& model = sync.get_string(field->key);
  const bool switched = before.get_string(field->key) != model;
  config.set_settings(core_path(factory), sync);
  const auto path = model_path(factory, model);
  for (const auto& key : keys) {
    config.erase(core_path(factory) + "/" + key);
    if (switched && sync.get(key) == before.get(key)) {
      continue;  // carried over from the previous model, not chosen for this one
    }
    set_config_value(config, path + "/" + key, sync.get(key));
  }
}

} // namespace vitrine::host
