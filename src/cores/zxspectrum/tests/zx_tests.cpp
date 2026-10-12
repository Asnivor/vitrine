// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/hash.h"
#include "cores/registry.h"
#include "host/firmware/firmware_manager.h"
#include "host/runner.h"
#include "host/session.h"
#include "host/state/savestate_file.h"

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <filesystem>
#include <string>

using namespace vitrine;

namespace {

const emu::CoreFactory& zx() {
  const auto* f = cores::find_core("zxspectrum");
  REQUIRE(f != nullptr);
  return *f;
}

host::FirmwareManager& firmware() {
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  return fw;
}

host::SessionOptions options() {
  host::SessionOptions o;
  o.firmware = firmware().provider(zx().firmware());
  return o;
}

std::unique_ptr<host::Session> boot(const std::string& model) {
  const auto& f = zx();
  emu::SettingsValues sync(f.sync_schema());
  sync.set("machine", model);
  return std::make_unique<host::Session>(f, sync, emu::SettingsValues(f.settings_schema()), options());
}

void run(host::Session& s, int frames, const emu::InputFrame* input = nullptr) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(input != nullptr ? *input : idle);
  }
}

// The colour at a pixel of the displayed frame.
std::uint32_t pixel(host::Session& s, int x, int y) {
  const auto v = s.core().video();
  return v.row(y)[static_cast<std::size_t>(x)];
}

} // namespace

TEST_CASE("Every Sinclair model boots to its ROM's screen", "[zx]") {
  struct Boot {
    const char* model;
    int frames;
  };
  for (const auto& b : {Boot{"ZXSpectrum16", 150}, Boot{"ZXSpectrum48", 150}, Boot{"ZXSpectrum128", 150},
                        Boot{"ZXSpectrum128Plus2", 150}, Boot{"ZXSpectrum128Plus2a", 200}, Boot{"ZXSpectrum128Plus3", 200}}) {
    INFO(b.model);
    auto s = boot(b.model);
    run(*s, b.frames);
    const auto v = s->core().video();
    REQUIRE(v.width == 352);
    REQUIRE(v.height == 288);
    // White paper and border (&D7D7D7) with the copyright line drawn in black near the bottom.
    CHECK(pixel(*s, 5, 5) == 0xFFD7D7D7u);
    int black = 0;
    for (int x = 48; x < 304; ++x) {
      black += pixel(*s, x, 48 + 186) == 0xFF000000u ? 1 : 0;
    }
    CHECK(black > 20);
    // The machine's audio is exactly its clock's worth of 48 kHz samples.
    CHECK(s->core().audio().frames() >= 950);
  }
}

TEST_CASE("Spectrum boot screens match their goldens", "[zx][golden]") {
  // Video only: integer rendering, identical on every platform.
  auto s48 = boot("ZXSpectrum48");
  run(*s48, 150);
  const auto d48 = s48->digest();
  auto s128 = boot("ZXSpectrum128");
  run(*s128, 150);
  const auto d128 = s128->digest();
  INFO("48K " << to_hex(d48.video) << "  128K " << to_hex(d128.video));
  CHECK(to_hex(d48.video) == "35cc658fb6f98c14");
  CHECK(to_hex(d128.video) == "54d5079376df3008");
}

TEST_CASE("Spectrum models are deterministic across savestates", "[zx][determinism]") {
  for (const char* model : {"ZXSpectrum48", "ZXSpectrum128", "ZXSpectrum128Plus3"}) {
    INFO(model);
    emu::SettingsValues sync(zx().sync_schema());
    sync.set("machine", std::string(model));
    const auto report = host::verify_determinism(zx(), sync, 200, 7, options());
    INFO(report.check << ": " << report.detail);
    CHECK(report.passed);
  }
}

TEST_CASE("A savestate in the middle of a tape load continues identically", "[zx][local]") {
  const auto tape = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/tapes/Starbike (1984)(Edge, The).tzx";
  std::error_code ec;
  if (!std::filesystem::exists(tape, ec)) {
    SKIP("Starbike tape not in tests/data/local/tapes");
  }
  const auto bytes = host::read_file(tape);
  std::vector<std::uint8_t> image(bytes.size());
  std::memcpy(image.data(), bytes.data(), bytes.size());

  auto a = boot("ZXSpectrum48");
  a->insert_media(0, image, "starbike.tzx");
  run(*a, 150);
  // LOAD "": J, symbol shift + P twice, ENTER
  const auto& def = a->controller();
  auto press = [&](std::initializer_list<const char*> names) {
    auto in = a->make_input();
    for (const auto* n : names) {
      for (std::size_t i = 0; i < def.buttons().size(); ++i) {
        if (def.buttons()[i].name == n) {
          in.set_pressed(i, true);
        }
      }
    }
    run(*a, 4, &in);
    run(*a, 6);
  };
  press({"Key J"});
  press({"Key Symbol Shift", "Key P"});
  press({"Key Symbol Shift", "Key P"});
  press({"Key Return"});
  run(*a, 700);  // into the load (the header has gone by)

  const auto state = a->save_state();
  run(*a, 800);
  const auto expected = a->digest();

  auto b = boot("ZXSpectrum48");
  b->insert_media(0, image, "starbike.tzx");
  b->load_state(state);
  run(*b, 800);
  CHECK(b->digest().video == expected.video);
  CHECK(b->digest().audio == expected.audio);

  // and the state refuses a session without that tape
  auto c = boot("ZXSpectrum48");
  CHECK_THROWS(c->load_state(state));
}

TEST_CASE("A Spectrum movie plays back to the same machine", "[zx][movie]") {
  auto rec = boot("ZXSpectrum128");
  rec->start_recording("test");
  const auto& def = rec->controller();
  auto in = rec->make_input();
  // Enter the 128 BASIC from the menu (cursor down, ENTER) and type a little.
  const std::vector<std::pair<int, const char*>> script = {{120, "Key Down Cursor"}, {140, "Key Return"},
                                                           {220, "Key P"},           {240, "Key R"},
                                                           {260, "Key I"},           {280, "Key Return"}};
  for (int f = 0; f < 340; ++f) {
    in.clear();
    for (const auto& [at, name] : script) {
      if (f >= at && f < at + 4) {
        for (std::size_t i = 0; i < def.buttons().size(); ++i) {
          if (def.buttons()[i].name == name) {
            in.set_pressed(i, true);
          }
        }
      }
    }
    rec->run_frame(in);
  }
  const auto expected = rec->digest();
  auto movie = rec->movie()->movie();
  REQUIRE(movie.frames.size() == 340);

  auto play = boot("ZXSpectrum128");
  play->start_playback(std::move(movie), [](const host::MediaEvent&) { return std::nullopt; });
  run(*play, 340);
  CHECK(play->digest().video == expected.video);
  CHECK(play->digest().audio == expected.audio);
}
