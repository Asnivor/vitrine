// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "host/core_settings.h"

#include <catch2/catch_test_macros.hpp>
#include <algorithm>

#include <stdexcept>

using namespace vitrine;

namespace {

// A core with two models; the "B" model has no joystick by default.
class TwoModels final : public emu::CoreFactory {
public:
  TwoModels() {
    info_.id = "twomodels";
    schema_.add_enum("machine", "Model", "", "A", {{"A", "A"}, {"B", "B"}});
    schema_.add_enum("joystick", "Joystick", "", "Kempston", {{"NULL", "None"}, {"Kempston", "Kempston"}, {"Cursor", "Cursor"}});
    schema_.add_bool("turbo", "Turbo", "", false);
  }
  [[nodiscard]] const emu::CoreInfo& info() const override { return info_; }
  [[nodiscard]] const emu::SettingsSchema& sync_schema() const override { return schema_; }
  [[nodiscard]] const emu::SettingsSchema& settings_schema() const override { return empty_; }
  [[nodiscard]] std::vector<std::string> per_model_sync_keys() const override { return {"joystick"}; }
  [[nodiscard]] std::map<std::string, emu::SettingValue> model_sync_defaults(std::string_view model) const override {
    if (model == "B") {
      return {{"joystick", std::string("NULL")}};
    }
    return {};
  }
  [[nodiscard]] std::unique_ptr<emu::Core> create(const emu::CoreCreateParams&) const override {
    throw std::logic_error("not for running");
  }

private:
  emu::CoreInfo info_;
  emu::SettingsSchema schema_;
  emu::SettingsSchema empty_;
};

} // namespace

TEST_CASE("Per-model sync settings: each model starts from its own default", "[host][config]") {
  const TwoModels f;
  host::Config config;
  CHECK(host::load_sync_settings(config, f).get_string("joystick") == "Kempston");
  CHECK(host::load_sync_settings(config, f, nullptr, "B").get_string("joystick") == "NULL");
}

TEST_CASE("Per-model sync settings: a choice on one model leaves the others alone", "[host][config]") {
  const TwoModels f;
  host::Config config;
  auto a = host::load_sync_settings(config, f);
  a.set("joystick", std::string("Cursor"));
  a.set("turbo", true);
  host::save_sync_settings(config, f, a);

  // B keeps its default, though the shared setting carries over
  const auto b = host::load_sync_settings(config, f, nullptr, "B");
  CHECK(b.get_string("joystick") == "NULL");
  CHECK(b.get_bool("turbo"));
  host::save_sync_settings(config, f, b);
  CHECK(host::load_sync_settings(config, f).get_string("machine") == "B");

  // back on A, its own choice is there
  const auto again = host::load_sync_settings(config, f, nullptr, "A");
  CHECK(again.get_string("joystick") == "Cursor");
  CHECK(!config.contains("cores/twomodels/sync/joystick"));
}

TEST_CASE("Per-model sync settings: only what differs from the model's defaults is kept", "[host][config]") {
  const TwoModels f;
  host::Config config;
  auto b = host::load_sync_settings(config, f, nullptr, "B");
  host::save_sync_settings(config, f, b);
  CHECK(config.get_string("cores/twomodels/sync/machine", "") == "B");
  CHECK_FALSE(config.contains("cores/twomodels/sync/turbo"));
  CHECK_FALSE(config.contains("cores/twomodels/models/B/sync/joystick"));

  b.set("joystick", std::string("Kempston")); // the core's default, but not this model's
  host::save_sync_settings(config, f, b);
  CHECK(host::load_sync_settings(config, f).get_string("joystick") == "Kempston");
  b.set("joystick", std::string("NULL"));
  host::save_sync_settings(config, f, b);
  CHECK(host::load_sync_settings(config, f).get_string("joystick") == "NULL");
  CHECK_FALSE(config.contains("cores/twomodels/models/B/sync/joystick"));

  const auto a = host::load_sync_settings(config, f, nullptr, "A"); // the usual model is written as well
  host::save_sync_settings(config, f, a);
  CHECK(config.get_string("cores/twomodels/sync/machine", "") == "A");
}

TEST_CASE("Per-model sync settings: switching model on the settings page keeps the new model's own", "[host][config]") {
  const TwoModels f;
  host::Config config;
  auto page = host::load_sync_settings(config, f);  // model A, Kempston
  page.set("machine", std::string("B"));             // the joystick left as A's
  host::save_sync_settings(config, f, page);
  CHECK(host::load_sync_settings(config, f).get_string("joystick") == "NULL");

  // a joystick chosen along with the switch is the new model's
  page = host::load_sync_settings(config, f, nullptr, "A");
  page.set("machine", std::string("B"));
  page.set("joystick", std::string("Cursor"));
  host::save_sync_settings(config, f, page);
  CHECK(host::load_sync_settings(config, f).get_string("joystick") == "Cursor");
}

TEST_CASE("Per-model sync settings: model defaults yield to values given explicitly", "[host][config]") {
  const TwoModels f;
  emu::SettingsValues sync(f.sync_schema());
  sync.set_assignment("machine=B");
  host::apply_model_defaults(f, sync);
  CHECK(sync.get_string("joystick") == "NULL");
  sync.set_assignment("joystick=Kempston");
  host::apply_model_defaults(f, sync, {"joystick"});
  CHECK(sync.get_string("joystick") == "Kempston");
}

namespace {

// A core whose models differ in what they have (docs/machine-configuration.md): only "big" has the expansion, only
// "big" takes 2 MB, and two presets.
class Configurable final : public emu::CoreFactory {
public:
  Configurable() {
    info_.id = "configurable";
    schema_.group("Model").add_enum("model", "Model", "", "small", {{"small", "Small"}, {"big", "Big"}});
    schema_.group("Memory").add_enum("ram", "RAM", "", "1", {{"1", "1 MB"}, {"2", "2 MB"}});
    schema_.option_models("ram", "2", {"big"});
    schema_.group("Expansions").add_bool("expansion", "Expansion", "", false).for_models({"big"});
    schema_.add_bool("turbo", "Turbo", "", false);
  }
  [[nodiscard]] const emu::CoreInfo& info() const override { return info_; }
  [[nodiscard]] const emu::SettingsSchema& sync_schema() const override { return schema_; }
  [[nodiscard]] const emu::SettingsSchema& settings_schema() const override { return empty_; }
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    return {
        {"small", "Small", "", {{"model", std::string("small")}}},
        {"big-full", "Big, full", "", {{"model", std::string("big")}, {"ram", std::string("2")}, {"expansion", true}}},
        {"big", "Big", "", {{"model", std::string("big")}}}};
  }
  [[nodiscard]] std::unique_ptr<emu::Core> create(const emu::CoreCreateParams&) const override {
    throw std::logic_error("not for running");
  }

private:
  emu::CoreInfo info_;
  emu::SettingsSchema schema_;
  emu::SettingsSchema empty_;
};

} // namespace

TEST_CASE("Machine configuration: the schema keeps groups and what each model has", "[host][config]") {
  const Configurable f;
  const auto& fields = f.sync_schema().fields();
  CHECK(fields[0].group == "Model");
  CHECK(fields[2].group == "Expansions");
  CHECK(fields[3].group == "Expansions"); // the group carries on to the fields after it
  CHECK(fields[2].available_on("big"));
  CHECK_FALSE(fields[2].available_on("small"));
  CHECK(fields[3].available_on("small"));
  CHECK(fields[1].option_available("1", "small"));
  CHECK_FALSE(fields[1].option_available("2", "small"));
  CHECK_THROWS_AS(emu::SettingsSchema().option_models("nothing", "1", {}), emu::SettingsError);
}

TEST_CASE("Machine configuration: values a model can't have go back to what it can", "[host][config]") {
  const Configurable f;
  emu::SettingsValues sync(f.sync_schema());
  sync.set("model", std::string("big"));
  sync.set("ram", std::string("2"));
  sync.set("expansion", true);
  CHECK(host::fit_to_model(f, sync).empty());
  sync.set("model", std::string("small"));
  const auto changed = host::fit_to_model(f, sync);
  CHECK(changed.size() == 2);
  CHECK(sync.get_string("ram") == "1");
  CHECK_FALSE(sync.get_bool("expansion"));
}

TEST_CASE("Machine configuration: presets set their values and are recognised, Custom otherwise", "[host][config]") {
  const Configurable f;
  emu::SettingsValues sync(f.sync_schema());
  CHECK(host::matching_preset(f, sync) == "small");
  REQUIRE(host::apply_preset(f, sync, "big-full"));
  CHECK(sync.get_string("model") == "big");
  CHECK(sync.get_string("ram") == "2");
  CHECK(sync.get_bool("expansion"));
  CHECK(host::matching_preset(f, sync) == "big-full");
  // a preset that leaves a setting out means its default: "big" is not "big-full"
  REQUIRE(host::apply_preset(f, sync, "big"));
  CHECK(sync.get_string("ram") == "1");
  CHECK_FALSE(sync.get_bool("expansion"));
  CHECK(host::matching_preset(f, sync) == "big");
  // a setting no preset speaks of doesn't matter; one changed by hand makes it Custom
  sync.set("turbo", true);
  CHECK(host::matching_preset(f, sync) == "big");
  sync.set("expansion", true);
  CHECK_FALSE(host::matching_preset(f, sync));
  CHECK_FALSE(host::apply_preset(f, sync, "nothing"));
}

TEST_CASE("Every model of every machine says what it is built from", "[core_settings]") {
  int with_6502 = 0;
  for (const auto* factory : vitrine::cores::all_cores()) {
    if (factory->info().year == 0) {
      continue;  // not a machine
    }
    INFO(factory->info().id);
    std::vector<std::string> models;
    if (const auto* field = vitrine::host::model_field(*factory)) {
      for (const auto& o : field->options) {
        models.push_back(o.value);
      }
    } else {
      models.emplace_back();
    }
    bool has_6502 = false;
    for (const auto& model : models) {
      INFO(model);
      const auto parts = vitrine::host::model_parts(*factory, model);
      CHECK_FALSE(parts.processor.empty());
      CHECK_FALSE(parts.video.empty());
      CHECK_FALSE(parts.memory.empty());
      CHECK_FALSE(parts.media.empty());
      has_6502 = has_6502 || parts.processor.find("6502") != std::string_view::npos;
    }
    with_6502 += has_6502 ? 1 : 0;
    // and no row is for a model that isn't there
    for (const auto& row : factory->parts()) {
      for (auto rest = row.models; !rest.empty();) {
        const auto bar = rest.find('|');
        INFO(rest);
        CHECK(std::ranges::find(models, rest.substr(0, bar)) != models.end());
        rest = bar == std::string_view::npos ? std::string_view{} : rest.substr(bar + 1);
      }
    }
  }
  CHECK(with_6502 >= 15);
}
