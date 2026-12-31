// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/settings.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::host {

// The user's persistent configuration: one JSON document (config.json). Keys are slash paths
// ("audio/buffer_ms"). Missing keys read as the caller's default, so adding an option never needs a
// migration. Per-core data lives under "cores/<core id>/...".
class Config {
public:
  Config();
  ~Config();
  Config(Config&&) noexcept;
  Config& operator=(Config&&) noexcept;

  // Missing file: empty config. Unreadable or corrupt file: it is renamed to <name>.corrupt and an
  // empty config is used; the returned message says so (empty when all was well).
  [[nodiscard]] std::string load(const std::filesystem::path& path);
  // Writes atomically (temp file + rename). Throws std::runtime_error on failure.
  void save(const std::filesystem::path& path) const;

  // Everything back to the defaults. The file at `path`, if there is one, is first copied beside itself with the date
  // in its name, which is returned. Throws, and changes nothing, if that fails.
  std::filesystem::path reset(const std::filesystem::path& path);

  [[nodiscard]] bool get_bool(std::string_view path, bool fallback) const;
  [[nodiscard]] std::int64_t get_int(std::string_view path, std::int64_t fallback) const;
  [[nodiscard]] std::string get_string(std::string_view path, std::string_view fallback) const;
  [[nodiscard]] std::map<std::string, std::string> get_string_map(std::string_view path) const;
  [[nodiscard]] std::vector<std::string> get_string_list(std::string_view path) const;

  void set_bool(std::string_view path, bool value);
  void set_int(std::string_view path, std::int64_t value);
  void set_string(std::string_view path, std::string_view value);
  void set_string_map(std::string_view path, const std::map<std::string, std::string>& value);
  void set_string_list(std::string_view path, const std::vector<std::string>& value);

  // A core's settings, merged over the schema defaults. Unknown or invalid stored values are
  // dropped (and reported in `problems`), never fatal: a config written by an older or newer
  // build must not stop a core from starting.
  [[nodiscard]] emu::SettingsValues get_settings(std::string_view path, const emu::SettingsSchema& schema,
                                                 std::vector<std::string>* problems = nullptr) const;
  // Keeps only what differs from the schema's defaults, so that a default that a later version changes reaches everyone
  // who never chose another value. The object is there even when nothing differs.
  void set_settings(std::string_view path, const emu::SettingsValues& values);

  [[nodiscard]] bool contains(std::string_view path) const;
  void erase(std::string_view path);  // nothing happens if it isn't there

  [[nodiscard]] std::string dump() const;

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace vitrine::host
