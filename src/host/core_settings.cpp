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
  fit_to_model(factory, sync);
  return sync;
}

void save_sync_settings(Config& config, const emu::CoreFactory& factory, const emu::SettingsValues& sync) {
  const auto* field = model_field(factory);
  const auto keys = factory.per_model_sync_keys();
  if (field == nullptr) {
    config.set_settings(core_path(factory), sync);
    return;
  }
  const auto before = load_sync_settings(config, factory);
  const auto& model = sync.get_string(field->key);
  const bool switched = before.get_string(field->key) != model;
  config.set_settings(core_path(factory), sync);
  config.set_string(core_path(factory) + "/" + field->key, model); // the machine is a choice, the usual one too
  const auto path = model_path(factory, model);
  auto usual = sync;
  apply_model_defaults(factory, usual);
  for (const auto& key : keys) {
    config.erase(core_path(factory) + "/" + key);
    if (switched && sync.get(key) == before.get(key)) {
      continue;  // carried over from the previous model, not chosen for this one
    }
    if (sync.get(key) == usual.get(key)) {
      config.erase(path + "/" + key);
    } else {
      set_config_value(config, path + "/" + key, sync.get(key));
    }
  }
}

std::vector<std::string> fit_to_model(const emu::CoreFactory& factory, emu::SettingsValues& sync) {
  std::vector<std::string> changed;
  const auto* field = model_field(factory);
  if (field == nullptr) {
    return changed;
  }
  const std::string model = sync.get_string(field->key);
  const auto defaults = factory.model_sync_defaults(model);
  for (const auto& f : factory.sync_schema().fields()) {
    if (&f == field) {
      continue;
    }
    const auto own = defaults.find(f.key);
    const emu::SettingValue fallback = own != defaults.end() ? own->second : f.default_value;
    const auto& value = sync.get(f.key);
    emu::SettingValue wanted = value;
    if (!f.available_on(model)) {
      wanted = fallback;
    } else if (f.type == emu::SettingType::Enum && !f.option_available(std::get<std::string>(value), model)) {
      wanted = fallback;
      if (!f.option_available(std::get<std::string>(wanted), model)) {
        for (const auto& option : f.options) {
          if (f.option_available(option.value, model)) {
            wanted = option.value;
            break;
          }
        }
      }
    }
    if (wanted != value) {
      sync.set(f.key, wanted);
      changed.push_back(f.key);
    }
  }
  return changed;
}

namespace {

// Every key some preset sets: a preset that leaves one out means its default.
std::vector<std::string> preset_keys(const emu::CoreFactory& factory) {
  std::vector<std::string> keys;
  for (const auto& preset : factory.presets()) {
    for (const auto& [key, value] : preset.values) {
      if (std::ranges::find(keys, key) == keys.end()) {
        keys.push_back(key);
      }
    }
  }
  return keys;
}

} // namespace

std::optional<std::string> matching_preset(const emu::CoreFactory& factory, const emu::SettingsValues& sync) {
  auto keys = preset_keys(factory);
  for (const auto& key : factory.per_model_sync_keys()) {
    if (std::ranges::find(keys, key) == keys.end()) {
      keys.push_back(key);
    }
  }
  for (const auto& preset : factory.presets()) {
    emu::SettingsValues expected = sync;
    if (!apply_preset(factory, expected, preset.id)) {
      continue;
    }
    // settings no preset speaks of (the video standard, the clock) don't tell presets apart
    if (std::ranges::all_of(keys, [&](const std::string& key) { return expected.get(key) == sync.get(key); })) {
      return preset.id;
    }
  }
  return std::nullopt;
}

bool apply_preset(const emu::CoreFactory& factory, emu::SettingsValues& sync, std::string_view id) {
  const auto presets = factory.presets();
  const auto preset = std::ranges::find_if(presets, [&](const emu::MachinePreset& p) { return p.id == id; });
  if (preset == presets.end()) {
    return false;
  }
  const auto* field = model_field(factory);
  for (const auto& key : preset_keys(factory)) {
    if (field == nullptr || key != field->key) {
      sync.set(key, factory.sync_schema().find(key)->default_value);
    }
  }
  if (field != nullptr) {
    if (const auto model = preset->values.find(field->key); model != preset->values.end()) {
      sync.set(field->key, model->second);
    }
    apply_model_defaults(factory, sync);
  }
  for (const auto& [key, value] : preset->values) {
    sync.set(key, value);
  }
  fit_to_model(factory, sync);
  return true;
}

emu::ModelParts model_parts(const emu::CoreFactory& factory, std::string_view model) {
  emu::ModelParts parts;
  for (const auto& row : factory.parts()) {
    bool this_model = row.models.empty();
    for (auto rest = row.models; !rest.empty() && !this_model;) {
      const auto bar = rest.find('|');
      this_model = rest.substr(0, bar) == model;
      rest = bar == std::string_view::npos ? std::string_view{} : rest.substr(bar + 1);
    }
    if (!this_model) {
      continue;
    }
    for (const auto member : {&emu::ModelParts::processor, &emu::ModelParts::video, &emu::ModelParts::sound,
                              &emu::ModelParts::memory, &emu::ModelParts::media}) {
      if (!(row.*member).empty()) {
        parts.*member = row.*member;
      }
    }
  }
  parts.models = model;
  return parts;
}

std::string parts_text(const emu::ModelParts& parts) {
  std::string text;
  for (const auto part : {parts.processor, parts.video, parts.sound, parts.memory, parts.media}) {
    if (!part.empty()) {
      text += (text.empty() ? "" : "  ·  ") + std::string(part);
    }
  }
  return text;
}

} // namespace vitrine::host
