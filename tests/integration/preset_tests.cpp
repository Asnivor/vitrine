// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Every core's machine presets (docs/machine-configuration.md §4): each applies to the default machine, gives values
// the schema accepts, and is recognised again afterwards (the Machine sheet's Preset row reads it back).

#include "cores/registry.h"
#include "host/core_settings.h"

#include <catch2/catch_test_macros.hpp>

#include <set>
#include <string>

using namespace vitrine;

// A model's own value of a setting is applied only where the core also says that the setting is kept per model.
TEST_CASE("Every model's own settings are applied with the model", "[presets]") {
  for (const auto* f : cores::all_cores()) {
    const auto* models = host::model_field(*f);
    if (models == nullptr) {
      continue;
    }
    for (const auto& model : models->options) {
      INFO(f->info().id << ": " << model.value);
      emu::SettingsValues sync(f->sync_schema());
      sync.set(models->key, model.value);
      host::apply_model_defaults(*f, sync);
      for (const auto& [key, value] : f->model_sync_defaults(model.value)) {
        INFO(key);
        CHECK(sync.get(key) == value);
      }
    }
  }
}

TEST_CASE("Every core's presets apply and are recognised", "[presets]") {
  for (const auto* f : cores::all_cores()) {
    std::set<std::string> ids;
    for (const auto& preset : f->presets()) {
      INFO(f->info().id << ": " << preset.id);
      CHECK(ids.insert(preset.id).second); // ids are unique
      emu::SettingsValues sync(f->sync_schema());
      REQUIRE(host::apply_preset(*f, sync, preset.id));
      for (const auto& [key, value] : preset.values) {
        CHECK(sync.get(key) == value); // nothing the preset set was undone by fitting the model
      }
      CHECK(host::matching_preset(*f, sync) == preset.id);
    }
  }
}
