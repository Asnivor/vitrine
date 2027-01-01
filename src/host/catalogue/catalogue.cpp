// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/catalogue/catalogue.h"

#include "emu/services.h"
#include "host/core_settings.h"
#include "host/firmware/known_sums.h"
#include "host/input/default_bindings.h"
#include "host/session.h"
#include "host/typing/loading.h"
#include "media/registry/formats.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace vitrine::host {
namespace {

using Json = nlohmann::ordered_json;

std::vector<std::string> words(std::string_view text) {
  std::istringstream in{std::string(text)};
  std::vector<std::string> out;
  for (std::string word; in >> word;) {
    out.push_back(std::move(word));
  }
  return out;
}

Json models(const emu::CoreFactory& core) {
  Json out = Json::array();
  const auto* field = model_field(core);
  const auto options = field != nullptr ? field->options : std::vector<emu::SettingOption>{{"", core.info().system}};
  for (const auto& model : options) {
    const auto parts = model_parts(core, model.value);
    out.push_back({{"id", model.value},
                   {"name", model.label},
                   {"processor", parts.processor},
                   {"video", parts.video},
                   {"sound", parts.sound},
                   {"memory", parts.memory},
                   {"media", parts.media}});
  }
  return out;
}

Json settings(const emu::SettingsSchema& schema, const emu::SettingField* model) {
  Json out = Json::array();
  for (const auto& field : schema.fields()) {
    if (model != nullptr && &field == model) {
      continue; // the models have their own list
    }
    Json one{{"key", field.key}, {"name", field.label}, {"about", field.description}};
    std::visit([&](const auto& value) { one["default"] = value; }, field.default_value);
    if (!field.options.empty()) {
      Json options = Json::array();
      for (const auto& option : field.options) {
        options.push_back({{"id", option.value}, {"name", option.label}});
      }
      one["options"] = std::move(options);
    }
    if (!field.group.empty()) {
      one["group"] = field.group;
    }
    if (!field.models.empty()) {
      one["models"] = field.models;
    }
    out.push_back(std::move(one));
  }
  return out;
}

Json firmware_files(const emu::CoreFactory& core) {
  Json out = Json::array();
  for (const auto& needed : core.firmware()) {
    Json files = Json::array();
    for (const auto& dump : needed.known_dumps) {
      if (dump.status != emu::KnownDump::Status::Bad) {
        files.push_back({{"name", dump.label}, {"size", dump.size}, {"sha1", dump.sha1}});
        const auto sums = known_sums(dump.sha1);
        for (const auto& [name, sum] : {std::pair("crc32", sums.crc32), {"md5", sums.md5}, {"sha256", sums.sha256}}) {
          if (!sum.empty()) {
            files.back()[name] = sum;
          }
        }
      }
    }
    out.push_back(
        {{"id", needed.id}, {"about", needed.description}, {"required", needed.required}, {"files", std::move(files)}});
  }
  return out;
}

// Artwork that the user may add, by the name that MAME has for its file.
Json artwork_files(const emu::CoreFactory& core) {
  Json out = Json::array();
  for (const auto& game : core.artwork()) {
    out.push_back({{"title", game.title},
                   {"file", (game.set.empty() ? game.id : game.set) + ".zip"},
                   {"adds", game.adds},
                   {"names", game.names}});
    if (!game.model.empty()) {
      out.back()["model"] = game.model;
    }
  }
  return out;
}

struct Slot {
  std::string id;
  std::string name;
  std::vector<std::string> extensions;
  std::map<std::string, std::string> typed; // by extension: what Vitrine types to start it
  std::vector<std::string> models;          // that have it
};

// The sockets of every model that can be made here.
std::vector<Slot> slots(const emu::CoreFactory& core, const emu::FirmwareProvider& firmware) {
  std::vector<Slot> found;
  const auto* field = model_field(core);
  const auto options = field != nullptr ? field->options : std::vector<emu::SettingOption>{{"", ""}};
  for (const auto& model : options) {
    emu::SettingsValues sync(core.sync_schema());
    if (field != nullptr) {
      sync.set(field->key, model.value);
      apply_model_defaults(core, sync);
    }
    SessionOptions session_options;
    session_options.firmware = firmware;
    std::unique_ptr<Session> session;
    try {
      session = std::make_unique<Session>(core, sync, emu::SettingsValues(core.settings_schema()), session_options);
    } catch (const std::exception&) {
      continue; // its firmware isn't here
    }
    const auto* bay = session->core().service<emu::MediaBay>();
    if (bay == nullptr) {
      continue;
    }
    for (const auto& slot : bay->slots()) {
      auto at = std::ranges::find(found, slot.id, &Slot::id);
      if (at == found.end()) {
        at = found.insert(found.end(), Slot{slot.id, slot.label, {}, {}, {}});
      }
      at->models.push_back(model.value);
      for (const auto& extension : slot.extensions) {
        if (std::ranges::find(at->extensions, extension) != at->extensions.end()) {
          continue;
        }
        at->extensions.push_back(extension);
        if (auto script = loading_script(core, sync, "a." + extension, {}); !script.empty()) {
          at->typed[extension] = std::move(script);
        }
      }
    }
  }
  return found;
}

Json as_json(const std::vector<Slot>& found, std::size_t model_count) {
  Json out = Json::array();
  for (const auto& slot : found) {
    Json one{{"id", slot.id}, {"name", slot.name}, {"extensions", slot.extensions}};
    if (!slot.typed.empty()) {
      one["typed"] = slot.typed;
    }
    if (slot.models.size() != model_count) {
      one["models"] = slot.models;
    }
    out.push_back(std::move(one));
  }
  return out;
}

Json formats() {
  Json out = Json::array();
  for (const auto& format : media::formats()) {
    out.push_back({{"id", format.id},
                   {"name", format.name},
                   {"extensions", words(format.extensions)},
                   {"machines", words(format.machines)}});
  }
  return out;
}

} // namespace

nlohmann::ordered_json catalogue_entry(const emu::CoreFactory& core, const FirmwareFor& firmware) {
  const auto& info = core.info();
  Json out{{"id", info.id},
           {"system", info.system},
           {"maker", info.maker},
           {"year", info.year},
           {"about", info.description},
           {"models", models(core)},
           {"machine_settings", settings(core.sync_schema(), model_field(core))},
           {"settings", settings(core.settings_schema(), nullptr)},
           {"firmware", firmware_files(core)},
           {"keys", with_function_keys(core.default_bindings())}};
  if (auto artwork = artwork_files(core); !artwork.empty()) {
    out["artwork"] = std::move(artwork);
  }
  if (firmware) {
    if (const auto found = slots(core, firmware(core)); !found.empty()) {
      out["slots"] = as_json(found, out["models"].size());
    }
  }
  return out;
}

nlohmann::ordered_json catalogue(std::span<const emu::CoreFactory* const> cores, const FirmwareFor& firmware) {
  Json systems = Json::array();
  for (const auto* core : cores) {
    if (core->info().on_launcher) {
      systems.push_back(catalogue_entry(*core, firmware));
    }
  }
  return {{"systems", std::move(systems)}, {"formats", formats()}};
}

void keep_known_slots(nlohmann::ordered_json& fresh, const nlohmann::ordered_json& older) {
  for (auto& system : fresh.at("systems")) {
    if (system.contains("slots")) {
      continue;
    }
    for (const auto& before : older.at("systems")) {
      if (before.at("id") == system.at("id") && before.contains("slots")) {
        system["slots"] = before.at("slots");
      }
    }
  }
}

} // namespace vitrine::host
