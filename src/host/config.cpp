// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/config.h"

#include <nlohmann/json.hpp>

#include <array>
#include <ctime>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace vitrine::host {

namespace {

constexpr int kConfigVersion = 1;

nlohmann::json::json_pointer pointer(std::string_view path) {
  std::string p = "/";
  p += path;
  return nlohmann::json::json_pointer(p);
}

} // namespace

struct Config::Impl {
  nlohmann::json root = nlohmann::json::object();

  [[nodiscard]] const nlohmann::json* find(std::string_view path) const {
    const auto ptr = pointer(path);
    return root.contains(ptr) ? &root.at(ptr) : nullptr;
  }
};

Config::Config() : impl_(std::make_unique<Impl>()) {}
Config::~Config() = default;
Config::Config(Config&&) noexcept = default;
Config& Config::operator=(Config&&) noexcept = default;

std::filesystem::path Config::reset(const std::filesystem::path& path) {
  std::filesystem::path copy;
  if (std::filesystem::exists(path)) {
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    std::array<char, 32> stamp{};
    std::strftime(stamp.data(), stamp.size(), "-%Y%m%d-%H%M%S", &local);
    copy = path;
    copy.replace_filename(path.stem().native() + std::filesystem::path(stamp.data()).native() + path.extension().native());
    std::filesystem::copy_file(path, copy, std::filesystem::copy_options::overwrite_existing);
  }
  impl_->root = nlohmann::json::object();
  return copy;
}

std::string Config::load(const std::filesystem::path& path) {
  impl_->root = nlohmann::json::object();
  std::error_code ec;
  if (!std::filesystem::exists(path, ec)) {
    return {};
  }
  std::ifstream in(path, std::ios::binary);
  std::stringstream text;
  text << in.rdbuf();
  try {
    auto parsed = nlohmann::json::parse(text.str());
    if (!parsed.is_object()) {
      throw std::runtime_error("not a JSON object");
    }
    impl_->root = std::move(parsed);
    // the jukebox core was "aymusic" before it took every sound chip: its settings move across
    if (auto cores = impl_->root.find("cores"); cores != impl_->root.end() && cores->is_object() &&
                                                cores->contains("aymusic") && !cores->contains("jukebox")) {
      (*cores)["jukebox"] = std::move((*cores)["aymusic"]);
      cores->erase("aymusic");
    }
    return {};
  } catch (const std::exception& e) {
    auto backup = path;
    backup += ".corrupt";
    in.close();
    std::filesystem::rename(path, backup, ec);
    return "config file " + path.string() + " could not be read (" + e.what() + "); it was moved to " +
           backup.string() + " and defaults are in use";
  }
}

void Config::save(const std::filesystem::path& path) const {
  impl_->root["version"] = kConfigVersion;
  std::error_code ec;
  if (path.has_parent_path()) {
    std::filesystem::create_directories(path.parent_path(), ec);
  }
  auto temp = path;
  temp += ".tmp";
  {
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    out << impl_->root.dump(2) << '\n';
    if (!out) {
      throw std::runtime_error("could not write " + temp.string());
    }
  }
  std::filesystem::rename(temp, path, ec);
  if (ec) {
    throw std::runtime_error("could not replace " + path.string() + ": " + ec.message());
  }
}

bool Config::get_bool(std::string_view path, bool fallback) const {
  const auto* v = impl_->find(path);
  return v != nullptr && v->is_boolean() ? v->get<bool>() : fallback;
}

std::int64_t Config::get_int(std::string_view path, std::int64_t fallback) const {
  const auto* v = impl_->find(path);
  return v != nullptr && v->is_number_integer() ? v->get<std::int64_t>() : fallback;
}

std::string Config::get_string(std::string_view path, std::string_view fallback) const {
  const auto* v = impl_->find(path);
  return v != nullptr && v->is_string() ? v->get<std::string>() : std::string(fallback);
}

std::map<std::string, std::string> Config::get_string_map(std::string_view path) const {
  std::map<std::string, std::string> out;
  const auto* v = impl_->find(path);
  if (v != nullptr && v->is_object()) {
    for (const auto& [key, item] : v->items()) {
      if (item.is_string()) {
        out[key] = item.get<std::string>();
      }
    }
  }
  return out;
}

std::vector<std::string> Config::get_string_list(std::string_view path) const {
  std::vector<std::string> out;
  const auto* v = impl_->find(path);
  if (v != nullptr && v->is_array()) {
    for (const auto& item : *v) {
      if (item.is_string()) {
        out.push_back(item.get<std::string>());
      }
    }
  }
  return out;
}

void Config::set_bool(std::string_view path, bool value) { impl_->root[pointer(path)] = value; }
void Config::set_int(std::string_view path, std::int64_t value) { impl_->root[pointer(path)] = value; }
void Config::set_string(std::string_view path, std::string_view value) {
  impl_->root[pointer(path)] = std::string(value);
}
void Config::set_string_map(std::string_view path, const std::map<std::string, std::string>& value) {
  impl_->root[pointer(path)] = value;
}
void Config::set_string_list(std::string_view path, const std::vector<std::string>& value) {
  impl_->root[pointer(path)] = value;
}

emu::SettingsValues Config::get_settings(std::string_view path, const emu::SettingsSchema& schema,
                                         std::vector<std::string>* problems) const {
  emu::SettingsValues values(schema);
  const auto* v = impl_->find(path);
  if (v == nullptr || !v->is_object()) {
    return values;
  }
  for (const auto& [key, item] : v->items()) {
    try {
      if (schema.find(key) == nullptr) {
        throw emu::SettingsError("unknown setting '" + key + "'");
      }
      if (item.is_boolean()) {
        values.set(key, item.get<bool>());
      } else if (item.is_number_integer()) {
        values.set(key, item.get<std::int64_t>());
      } else if (item.is_string()) {
        values.set(key, item.get<std::string>());
      } else {
        throw emu::SettingsError("setting '" + key + "' has an unsupported type");
      }
    } catch (const emu::SettingsError& e) {
      if (problems != nullptr) {
        problems->emplace_back(e.what());
      }
    }
  }
  return values;
}

void Config::set_settings(std::string_view path, const emu::SettingsValues& values) {
  auto changed = nlohmann::json::parse(values.to_json());
  for (const auto& field : values.schema().fields()) {
    if (values.get(field.key) == field.default_value) {
      changed.erase(field.key);
    }
  }
  impl_->root[pointer(path)] = std::move(changed);
}

bool Config::contains(std::string_view path) const { return impl_->find(path) != nullptr; }

void Config::erase(std::string_view path) {
  const auto ptr = pointer(path);
  if (impl_->root.contains(ptr)) {
    impl_->root.at(ptr.parent_pointer()).erase(ptr.back());
  }
}

std::string Config::dump() const { return impl_->root.dump(2); }

} // namespace vitrine::host
