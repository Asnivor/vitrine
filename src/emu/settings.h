// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace vitrine::emu {

// BizHawk's Settings / SyncSettings split, kept exactly:
//  - SyncSettings affect emulation. Fixed for a core instance; stored in movies and savestates and
//    compared on state load.
//  - Settings are cosmetic and may change while the core runs.
//
// C++ has no reflection, so instead of attributed POCOs each core declares a SettingsSchema. The
// host generates the settings UI, JSON persistence, CLI parsing and movie headers from it.

using SettingValue = std::variant<bool, std::int64_t, std::string>;

enum class SettingType { Bool, Int, Enum, String };

struct SettingOption {
  std::string value;  // stable identifier, stored in JSON
  std::string label;  // shown in the UI
};

struct SettingField {
  std::string key;
  std::string label;
  std::string description;
  SettingType type = SettingType::Bool;
  SettingValue default_value;
  std::int64_t min = std::numeric_limits<std::int64_t>::min();
  std::int64_t max = std::numeric_limits<std::int64_t>::max();
  std::vector<SettingOption> options;  // Enum only
  // Where it is shown and when it applies (docs/machine-configuration.md): its section on the machine's sheet (empty:
  // the top), the models (values of the core's "model" or "machine" setting) that have it (empty: every model), and
  // for an enum the options only some models can take (option value -> those models).
  std::string group;
  std::vector<std::string> models;
  std::map<std::string, std::vector<std::string>> option_models;

  // Whether a machine of that model has this setting, and can take this option.
  [[nodiscard]] bool available_on(std::string_view model) const;
  [[nodiscard]] bool option_available(std::string_view value, std::string_view model) const;
};

class SettingsError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

class SettingsSchema {
public:
  SettingsSchema& add_bool(std::string key, std::string label, std::string description, bool default_value);
  SettingsSchema& add_int(std::string key, std::string label, std::string description, std::int64_t default_value,
                          std::int64_t min, std::int64_t max);
  SettingsSchema& add_enum(std::string key, std::string label, std::string description, std::string default_value,
                           std::vector<SettingOption> options);
  SettingsSchema& add_string(std::string key, std::string label, std::string description, std::string default_value);

  // The section the fields added after this go in (empty: the top).
  SettingsSchema& group(std::string name);
  // The models the field added last exists on.
  SettingsSchema& for_models(std::vector<std::string> models);
  // The models an enum's option exists on (throws SettingsError for an unknown key or value).
  SettingsSchema& option_models(std::string_view key, std::string_view value, std::vector<std::string> models);

  [[nodiscard]] const std::vector<SettingField>& fields() const { return fields_; }
  [[nodiscard]] const SettingField* find(std::string_view key) const;
  [[nodiscard]] std::size_t index_of(std::string_view key) const;  // throws SettingsError if unknown

private:
  SettingsSchema& add(SettingField field);

  std::vector<SettingField> fields_;
  std::string group_;
};

// A full set of values for one schema. Always complete and valid: every field has a value that
// satisfies its type, range and options.
class SettingsValues {
public:
  // The schema must outlive the values (schemas are static, owned by core factories).
  explicit SettingsValues(const SettingsSchema& schema);

  [[nodiscard]] const SettingsSchema& schema() const { return *schema_; }

  // All setters throw SettingsError on an unknown key or an invalid value.
  void set(std::string_view key, SettingValue value);
  // Parses text per the field's type: bools accept true/false/1/0/yes/no/on/off.
  void set_from_string(std::string_view key, std::string_view text);
  // "key=value"
  void set_assignment(std::string_view assignment);

  [[nodiscard]] const SettingValue& get(std::string_view key) const;
  [[nodiscard]] bool get_bool(std::string_view key) const;
  [[nodiscard]] std::int64_t get_int(std::string_view key) const;
  [[nodiscard]] const std::string& get_string(std::string_view key) const;  // String and Enum

  // Canonical JSON: an object in schema order, compact. Two equal value sets always produce the
  // same string, so it can be compared byte-for-byte (as BizHawk does on state load).
  [[nodiscard]] std::string to_json() const;
  // Missing keys keep their defaults. Unknown keys are ignored and reported via `unknown_keys`.
  [[nodiscard]] static SettingsValues from_json(const SettingsSchema& schema, std::string_view json,
                                                std::vector<std::string>* unknown_keys = nullptr);

  friend bool operator==(const SettingsValues& a, const SettingsValues& b) {
    return a.schema_ == b.schema_ && a.values_ == b.values_;
  }

private:
  [[nodiscard]] static SettingValue validate(const SettingField& field, SettingValue value);

  const SettingsSchema* schema_;
  std::vector<SettingValue> values_;
};

} // namespace vitrine::emu
