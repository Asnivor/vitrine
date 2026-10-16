// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/core_settings.h"

#include <catch2/catch_test_macros.hpp>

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
