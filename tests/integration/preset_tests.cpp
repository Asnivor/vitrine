// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Every core's machine presets (docs/machine-configuration.md §4): each applies to the default machine, gives values
// the schema accepts, and is recognised again afterwards (the Machine sheet's Preset row reads it back).

#include "cores/registry.h"
#include "host/core_settings.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <set>
#include <string>
#include <string_view>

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

TEST_CASE("A model whose parts name a flat display has a flat screen, and draws no tube", "[presets]") {
  for (const auto* f : cores::all_cores()) {
    const auto* models = host::model_field(*f);
    std::set<std::string> names;
    if (models == nullptr) {
      names.insert("");
    } else {
      for (const auto& model : models->options) {
        names.insert(model.value);
      }
    }
    for (const auto& name : names) {
      std::string video(host::model_parts(*f, name).video);
      std::ranges::transform(video, video.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      const auto says = [&video](std::string_view word) { return video.find(word) != std::string::npos; };
      const auto word = [&video](std::string_view wanted) {
        const auto letter = [&video](std::size_t at) { return at < video.size() && std::isalpha(video[at]) != 0; };
        std::size_t at = video.find(wanted);
        while (at != std::string::npos && ((at > 0 && letter(at - 1)) || letter(at + wanted.size()))) {
          at = video.find(wanted, at + 1);
        }
        return at != std::string::npos;
      };
      const bool flat = says("lcd") || says("liquid crystal") || says("thin-film") || says("led display") || says("hd44780") ||
                        says("hd61830") || says("-segment") || says("panel") || says("fluorescent") ||
                        says("vector tube") || std::ranges::any_of(std::array{"led", "leds", "lamps", "lights"}, word);
      const bool tube_too = says("ttl"); // a NewBrain's one line stands beside its monitor
      if (video == "none") {
        continue; // nothing is drawn but the machine itself
      }
      INFO(f->info().id << " " << name << ": " << video);
      CHECK(f->flat_screen(name) == (flat && !tube_too));
      CHECK((f->lcd_dots(name) == emu::LcdDots::None || f->flat_screen(name))); // a tube has no dots
    }
  }
}
