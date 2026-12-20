// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "emu/settings.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <format>

namespace vitrine::emu {

namespace {

std::string lower(std::string_view s) {
  std::string out(s);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c); });
  return out;
}

} // namespace

SettingsSchema& SettingsSchema::add(SettingField field) {
  if (find(field.key) != nullptr) {
    throw SettingsError("duplicate setting key: " + field.key);
  }
  field.group = group_;
  fields_.push_back(std::move(field));
  return *this;
}

SettingsSchema& SettingsSchema::group(std::string name) {
  group_ = std::move(name);
  return *this;
}

SettingsSchema& SettingsSchema::for_models(std::vector<std::string> models) {
  if (fields_.empty()) {
    throw SettingsError("for_models before any setting");
  }
  fields_.back().models = std::move(models);
  return *this;
}

SettingsSchema& SettingsSchema::option_models(std::string_view key, std::string_view value,
                                              std::vector<std::string> models) {
  auto it = std::find_if(fields_.begin(), fields_.end(), [&](const SettingField& f) { return f.key == key; });
  if (it == fields_.end() || it->type != SettingType::Enum ||
      std::none_of(it->options.begin(), it->options.end(), [&](const SettingOption& o) { return o.value == value; })) {
    throw SettingsError("option_models: no option " + std::string(value) + " of " + std::string(key));
  }
  it->option_models[std::string(value)] = std::move(models);
  return *this;
}

bool SettingField::available_on(std::string_view model) const {
  return models.empty() || std::find(models.begin(), models.end(), model) != models.end();
}

bool SettingField::option_available(std::string_view value, std::string_view model) const {
  const auto it = option_models.find(std::string(value));
  return it == option_models.end() || std::find(it->second.begin(), it->second.end(), model) != it->second.end();
}

SettingsSchema& SettingsSchema::add_bool(std::string key, std::string label, std::string description,
                                         bool default_value) {
  SettingField f;
  f.key = std::move(key);
  f.label = std::move(label);
  f.description = std::move(description);
  f.type = SettingType::Bool;
  f.default_value = default_value;
  return add(std::move(f));
}

SettingsSchema& SettingsSchema::add_int(std::string key, std::string label, std::string description,
                                        std::int64_t default_value, std::int64_t min, std::int64_t max) {
  SettingField f;
  f.key = std::move(key);
  f.label = std::move(label);
  f.description = std::move(description);
  f.type = SettingType::Int;
  f.default_value = default_value;
  f.min = min;
  f.max = max;
  return add(std::move(f));
}

SettingsSchema& SettingsSchema::add_enum(std::string key, std::string label, std::string description,
                                         std::string default_value, std::vector<SettingOption> options) {
  SettingField f;
  f.key = std::move(key);
  f.label = std::move(label);
  f.description = std::move(description);
  f.type = SettingType::Enum;
  f.default_value = std::move(default_value);
  f.options = std::move(options);
  return add(std::move(f));
}

SettingsSchema& SettingsSchema::add_string(std::string key, std::string label, std::string description,
                                           std::string default_value) {
  SettingField f;
  f.key = std::move(key);
  f.label = std::move(label);
  f.description = std::move(description);
  f.type = SettingType::String;
  f.default_value = std::move(default_value);
  return add(std::move(f));
}

const SettingField* SettingsSchema::find(std::string_view key) const {
  for (const auto& f : fields_) {
    if (f.key == key) {
      return &f;
    }
  }
  return nullptr;
}

std::size_t SettingsSchema::index_of(std::string_view key) const {
  for (std::size_t i = 0; i < fields_.size(); ++i) {
    if (fields_[i].key == key) {
      return i;
    }
  }
  throw SettingsError(std::format("unknown setting '{}'", key));
}

SettingsValues::SettingsValues(const SettingsSchema& schema) : schema_(&schema) {
  values_.reserve(schema.fields().size());
  for (const auto& f : schema.fields()) {
    values_.push_back(validate(f, f.default_value));
  }
}

SettingValue SettingsValues::validate(const SettingField& field, SettingValue value) {
  switch (field.type) {
  case SettingType::Bool:
    if (!std::holds_alternative<bool>(value)) {
      throw SettingsError(std::format("setting '{}' expects true or false", field.key));
    }
    break;
  case SettingType::Int: {
    if (!std::holds_alternative<std::int64_t>(value)) {
      throw SettingsError(std::format("setting '{}' expects an integer", field.key));
    }
    const auto v = std::get<std::int64_t>(value);
    if (v < field.min || v > field.max) {
      throw SettingsError(std::format("setting '{}' must be between {} and {} (got {})", field.key, field.min,
                                      field.max, v));
    }
    break;
  }
  case SettingType::Enum: {
    if (!std::holds_alternative<std::string>(value)) {
      throw SettingsError(std::format("setting '{}' expects one of its option names", field.key));
    }
    const auto& v = std::get<std::string>(value);
    const bool known = std::any_of(field.options.begin(), field.options.end(),
                                   [&](const SettingOption& o) { return o.value == v; });
    if (!known) {
      std::string names;
      for (const auto& o : field.options) {
        names += names.empty() ? o.value : ", " + o.value;
      }
      throw SettingsError(std::format("setting '{}' has no option '{}' (expected: {})", field.key, v, names));
    }
    break;
  }
  case SettingType::String:
    if (!std::holds_alternative<std::string>(value)) {
      throw SettingsError(std::format("setting '{}' expects a string", field.key));
    }
    break;
  }
  return value;
}

void SettingsValues::set(std::string_view key, SettingValue value) {
  const auto i = schema_->index_of(key);
  values_[i] = validate(schema_->fields()[i], std::move(value));
}

void SettingsValues::set_from_string(std::string_view key, std::string_view text) {
  const auto i = schema_->index_of(key);
  const SettingField& field = schema_->fields()[i];
  switch (field.type) {
  case SettingType::Bool: {
    const std::string t = lower(text);
    if (t == "true" || t == "1" || t == "yes" || t == "on") {
      set(key, true);
    } else if (t == "false" || t == "0" || t == "no" || t == "off") {
      set(key, false);
    } else {
      throw SettingsError(std::format("setting '{}' expects true or false (got '{}')", key, text));
    }
    break;
  }
  case SettingType::Int: {
    std::int64_t v = 0;
    const auto* end = text.data() + text.size();
    const auto [ptr, ec] = std::from_chars(text.data(), end, v);
    if (ec != std::errc{} || ptr != end) {
      throw SettingsError(std::format("setting '{}' expects an integer (got '{}')", key, text));
    }
    set(key, v);
    break;
  }
  case SettingType::Enum:
  case SettingType::String: set(key, std::string(text)); break;
  }
}

void SettingsValues::set_assignment(std::string_view assignment) {
  const auto eq = assignment.find('=');
  if (eq == std::string_view::npos || eq == 0) {
    throw SettingsError(std::format("expected key=value (got '{}')", assignment));
  }
  set_from_string(assignment.substr(0, eq), assignment.substr(eq + 1));
}

const SettingValue& SettingsValues::get(std::string_view key) const { return values_[schema_->index_of(key)]; }

bool SettingsValues::get_bool(std::string_view key) const { return std::get<bool>(get(key)); }

std::int64_t SettingsValues::get_int(std::string_view key) const { return std::get<std::int64_t>(get(key)); }

const std::string& SettingsValues::get_string(std::string_view key) const { return std::get<std::string>(get(key)); }

std::string SettingsValues::to_json() const {
  nlohmann::ordered_json j = nlohmann::ordered_json::object();
  const auto& fields = schema_->fields();
  for (std::size_t i = 0; i < fields.size(); ++i) {
    std::visit([&](const auto& v) { j[fields[i].key] = v; }, values_[i]);
  }
  return j.dump();
}

SettingsValues SettingsValues::from_json(const SettingsSchema& schema, std::string_view json,
                                         std::vector<std::string>* unknown_keys) {
  nlohmann::json j;
  try {
    j = nlohmann::json::parse(json);
  } catch (const nlohmann::json::parse_error& e) {
    throw SettingsError(std::string("settings JSON is malformed: ") + e.what());
  }
  if (!j.is_object()) {
    throw SettingsError("settings JSON must be an object");
  }
  SettingsValues values(schema);
  for (const auto& [key, item] : j.items()) {
    const SettingField* field = schema.find(key);
    if (field == nullptr) {
      if (unknown_keys != nullptr) {
        unknown_keys->push_back(key);
      }
      continue;
    }
    if (item.is_boolean()) {
      values.set(key, item.get<bool>());
    } else if (item.is_number_integer()) {
      values.set(key, item.get<std::int64_t>());
    } else if (item.is_string()) {
      values.set(key, item.get<std::string>());
    } else {
      throw SettingsError(std::format("setting '{}' has an unsupported JSON type", key));
    }
  }
  return values;
}

} // namespace vitrine::emu
