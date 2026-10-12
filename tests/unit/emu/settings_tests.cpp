// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "emu/settings.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

using namespace vitrine::emu;
using Catch::Matchers::ContainsSubstring;

namespace {

const SettingsSchema& schema() {
  static const SettingsSchema s = [] {
    SettingsSchema x;
    x.add_enum("machine", "Machine", "", "48k", {{"16k", "16K"}, {"48k", "48K"}, {"128k", "128K"}});
    x.add_int("ram_kb", "RAM", "", 64, 1, 1024);
    x.add_bool("turbo", "Turbo", "", false);
    x.add_string("label", "Label", "", "none");
    return x;
  }();
  return s;
}

} // namespace

TEST_CASE("SettingsValues start at the schema defaults", "[emu][settings]") {
  const SettingsValues v(schema());
  CHECK(v.get_string("machine") == "48k");
  CHECK(v.get_int("ram_kb") == 64);
  CHECK_FALSE(v.get_bool("turbo"));
  CHECK(v.get_string("label") == "none");
}

TEST_CASE("SettingsValues parse strings per field type", "[emu][settings]") {
  SettingsValues v(schema());
  v.set_from_string("turbo", "ON");
  v.set_from_string("ram_kb", "128");
  v.set_assignment("machine=128k");
  v.set_assignment("label=a=b");  // only the first '=' splits
  CHECK(v.get_bool("turbo"));
  CHECK(v.get_int("ram_kb") == 128);
  CHECK(v.get_string("machine") == "128k");
  CHECK(v.get_string("label") == "a=b");
}

TEST_CASE("SettingsValues reject invalid values with a clear message", "[emu][settings]") {
  SettingsValues v(schema());
  CHECK_THROWS_WITH(v.set_from_string("ram_kb", "2048"), ContainsSubstring("between 1 and 1024"));
  CHECK_THROWS_WITH(v.set_from_string("ram_kb", "12x"), ContainsSubstring("expects an integer"));
  CHECK_THROWS_WITH(v.set_from_string("turbo", "maybe"), ContainsSubstring("true or false"));
  CHECK_THROWS_WITH(v.set_from_string("machine", "plus3"), ContainsSubstring("expected: 16k, 48k, 128k"));
  CHECK_THROWS_WITH(v.set_from_string("nope", "1"), ContainsSubstring("unknown setting 'nope'"));
  CHECK_THROWS_WITH(v.set_assignment("novalue"), ContainsSubstring("key=value"));
  CHECK_THROWS_AS(v.set("ram_kb", true), SettingsError);
  // A failed set leaves the old value.
  CHECK(v.get_int("ram_kb") == 64);
}

TEST_CASE("SettingsValues JSON is canonical and round-trips", "[emu][settings]") {
  SettingsValues v(schema());
  v.set_assignment("machine=16k");
  v.set_assignment("turbo=true");
  CHECK(v.to_json() == R"({"machine":"16k","ram_kb":64,"turbo":true,"label":"none"})");

  const auto back = SettingsValues::from_json(schema(), v.to_json());
  CHECK(back == v);
  CHECK(back.to_json() == v.to_json());
}

TEST_CASE("SettingsValues from_json keeps defaults and reports unknown keys", "[emu][settings]") {
  std::vector<std::string> unknown;
  const auto v = SettingsValues::from_json(schema(), R"({"ram_kb":256,"old_option":1})", &unknown);
  CHECK(v.get_int("ram_kb") == 256);
  CHECK(v.get_string("machine") == "48k");
  REQUIRE(unknown.size() == 1);
  CHECK(unknown[0] == "old_option");

  CHECK_THROWS_AS(SettingsValues::from_json(schema(), "{not json"), SettingsError);
  CHECK_THROWS_AS(SettingsValues::from_json(schema(), R"({"ram_kb":"lots"})"), SettingsError);
}

TEST_CASE("SettingsSchema rejects duplicate keys", "[emu][settings]") {
  SettingsSchema s;
  s.add_bool("a", "A", "", false);
  CHECK_THROWS_AS(s.add_int("a", "A", "", 0, 0, 1), SettingsError);
}
