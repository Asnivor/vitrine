// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// EACA's Video Genie family and the HT-1080Z: each boots its own ROM to BASIC; its printer port, second cassette,
// Video Cut switch, reset key, extension ROM's monitor, sound chip and disks work as the machine's manuals say.

#include "cores/registry.h"
#include "cores/trs80/keyboard.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace vitrine;

namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const std::filesystem::path kShipped = std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware";
constexpr const char* kModels[] = {"VideoGenie", "GenieI", "GenieII", "HT1080Z", "HT1080Z2"};

std::unique_ptr<host::Session> boot(const std::string& model,
                                    std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  const auto* f = cores::find_core("trs80");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(kLocal / "firmware", kShipped);
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  for (const char* needed : {"trs80.genie_a", "trs80.genie_ext", "trs80.ht1080z2_ext"}) {
    if (!o.firmware(needed)) {
      SKIP("the local Video Genie firmware is absent (" << needed << ")");
    }
  }
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  for (const auto& [k, v] : settings) {
    sync.set_from_string(k, v);
  }
  return std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), o);
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

void press(host::Session& s, std::initializer_list<std::string> names, int frames = 6) {
  auto in = s.make_input();
  for (const auto& n : names) {
    const auto b = s.controller().find_button(n);
    INFO(n);
    REQUIRE(b.has_value());
    in.set_pressed(*b, true);
  }
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in);
  }
  run(s, 4);
}

void type(host::Session& s, const std::string& text) {
  static const std::vector<std::pair<char, std::vector<std::string>>> kKeys = {
      {'\n', {"Key Enter"}},           {' ', {"Key Space"}},
      {'*', {"Key Shift", "Key Colon"}}, {'"', {"Key Shift", "Key 2"}},
      {'#', {"Key Shift", "Key 3"}},   {'(', {"Key Shift", "Key 8"}},
      {')', {"Key Shift", "Key 9"}},   {'-', {"Key Minus"}},
      {',', {"Key Comma"}},            {'/', {"Key Slash"}},
      {'=', {"Key Shift", "Key Minus"}}};
  for (const char c : text) {
    const auto found = std::find_if(kKeys.begin(), kKeys.end(), [c](const auto& k) { return k.first == c; });
    if (found == kKeys.end()) {
      press(s, {std::string("Key ") + c});
    } else if (found->second.size() == 1) {
      press(s, {found->second[0]});
    } else {
      press(s, {found->second[0], found->second[1]});
    }
  }
}

emu::MemoryDomain& domain(host::Session& s, std::string_view name) {
  for (auto* d : s.core().service<emu::MemoryDomains>()->domains()) {
    if (d->name() == name) {
      return *d;
    }
  }
  FAIL("no such memory domain");
  throw std::runtime_error("no such memory domain");
}

std::string screen(host::Session& s) {
  auto& vram = domain(s, "Video RAM");
  std::string out;
  for (std::uint64_t a = 0; a < 16 * 64; ++a) {
    auto c = vram.peek(a);
    if (c < 0x20) {
      c = static_cast<std::uint8_t>(c + 0x40);
    }
    out += c < 0x7F ? static_cast<char>(c) : ' ';
  }
  return out;
}

bool wait_for(host::Session& s, std::string_view text, int frames) {
  for (int i = 0; i < frames; ++i) {
    if (screen(s).find(text) != std::string::npos) {
      return true;
    }
    run(s, 1);
  }
  return false;
}

// The Genie asks "READY ?" where the Model I asks "MEMORY SIZE?"; NEW LINE goes on to BASIC's prompt, >.
void to_basic(host::Session& s) {
  REQUIRE(wait_for(s, "READY ?", 400));
  run(s, 10);
  press(s, {"Key Enter"});
  INFO(screen(s));
  REQUIRE(wait_for(s, ">", 200));
  run(s, 20);
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

} // namespace

TEST_CASE("Video Genie: every model boots its ROM to BASIC and answers a typed line (local)", "[trs80][genie][local]") {
  for (const char* model : kModels) {
    DYNAMIC_SECTION(model) {
      auto s = boot(model);
      to_basic(*s);
      type(*s, "PRINT 6*7\n");
      run(*s, 30);
      INFO(screen(*s));
      CHECK(screen(*s).find(" 42 ") != std::string::npos);
    }
  }
}

TEST_CASE("Video Genie: a savestate halfway replays the run on every model (local)", "[trs80][genie][local]") {
  for (const char* model : kModels) {
    DYNAMIC_SECTION(model) {
      auto s = boot(model, {{"expansion_interface", "true"}, {"disk_drives", "1"}});
      run(*s, 45);
      press(*s, {"Video Cut"});
      const auto state = s->save_state();
      run(*s, 45);
      const auto digest = s->digest();
      auto t = boot(model, {{"expansion_interface", "true"}, {"disk_drives", "1"}});
      t->load_state(state);
      CHECK(t->save_state() == state);
      run(*t, 45);
      CHECK(t->digest() == digest);
    }
  }
}

TEST_CASE("Video Genie: the picture is 50 Hz, or 60 Hz for North America (local)", "[trs80][genie][local]") {
  const auto rate = [](host::Session& s) {
    const auto r = s.core().refresh_rate();
    return static_cast<double>(r.num) / static_cast<double>(r.den);
  };
  auto pal = boot("VideoGenie");
  CHECK(std::abs(rate(*pal) - 50.0) < 0.1);
  auto ntsc = boot("VideoGenie", {{"television", "60"}});
  CHECK(std::abs(rate(*ntsc) - 60.0) < 0.1);
}

TEST_CASE("Video Genie: LPRINT goes to the printer at port FD (local)", "[trs80][genie][local]") {
  auto s = boot("GenieI", {{"printer", "true"}});
  to_basic(*s);
  auto* printer = s->core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  auto text = std::string();
  type(*s, "LPRINT 6*7");
  auto in = s->make_input();
  in.set_pressed(*s->controller().find_button("Key Enter"), true);
  for (int i = 0; i < 40; ++i) {
    s->run_frame(i < 6 ? in : s->make_input());
    for (const auto c : printer->printed()) {
      text += static_cast<char>(c);
    }
  }
  CHECK(text.find("42") != std::string::npos);
}

TEST_CASE("Video Genie: CLOAD#-2 reads the second cassette and CLOAD the built-in deck (local)",
          "[trs80][genie][local]") {
  const auto path = kLocal / "trs80/tosec/CLOAD Magazine Cover Issue 79-06 (1979)(CLOAD Magazine)[CAS]/cld7906c.cas";
  if (!std::filesystem::exists(path)) {
    SKIP("no local .cas tapes");
  }
  for (const std::size_t slot : {std::size_t{0}, std::size_t{1}}) {
    DYNAMIC_SECTION("cassette " << slot + 1) {
      auto s = boot("VideoGenie");
      to_basic(*s);
      s->insert_media(slot, read_file(path), "cld7906c.cas");
      type(*s, slot == 0 ? "CLOAD\n" : "CLOAD#-2,\n");
      run(*s, 2400);
      type(*s, "LIST\n");
      run(*s, 60);
      INFO(screen(*s));
      CHECK(screen(*s).find("THE AUDIBLE MAGAZINE") != std::string::npos);
    }
  }
}

TEST_CASE("Video Genie: Video Cut shows half the screen enlarged, and PAGE the other half (local)",
          "[trs80][genie][local]") {
  auto s = boot("GenieI");
  to_basic(*s);
  auto& vram = domain(*s, "Video RAM");
  const auto full = s->core().video().width;
  const auto lit = [&] {
    const auto v = s->core().video();
    int count = 0;
    for (int y = 0; y < v.height; ++y) {
      for (const auto pixel : v.row(y)) {
        count += (pixel & 0xFFFFFF) != 0 ? 1 : 0;
      }
    }
    return count;
  };
  press(*s, {"Video Cut"});
  for (std::uint64_t a = 0; a < 0x400; ++a) {
    vram.poke(a, (a & 0x3F) == 40 ? 0xBF : 0x20);  // one full column, in the right half
  }
  run(*s, 1);
  CHECK(s->core().video().width == full / 2);
  CHECK(lit() < 100);  // (the cursor)
  auto in = s->make_input();
  in.set_pressed(*s->controller().find_button("Key Page"), true);
  s->run_frame(in);
  CHECK(lit() >= 16 * 12 * 6);
  press(*s, {"Video Cut"});
  CHECK(s->core().video().width == full);
}

TEST_CASE("Video Genie: the reset key is an NMI that keeps the program (local)", "[trs80][genie][local]") {
  auto s = boot("GenieI");
  to_basic(*s);
  type(*s, "10 PRINT 6*7\n");
  run(*s, 10);
  press(*s, {"Reset"});
  run(*s, 60);
  type(*s, "RUN\n");
  run(*s, 30);
  INFO(screen(*s));
  CHECK(screen(*s).find(" 42 ") != std::string::npos);
}

TEST_CASE("Video Genie: the 1980 machine has no lower case, the Genie I has (local)", "[trs80][genie][local]") {
  constexpr std::uint8_t kSmallA = 0x61;
  constexpr std::uint64_t kScreen = 0x3C00;
  const auto stored = [&](const char* model) {
    auto s = boot(model);
    run(*s, 60);
    // LD A,(&3C00) : JR -5
    auto& bus = domain(*s, "System Bus");
    const std::uint8_t program[] = {0x3A, 0x00, 0x3C, 0x18, 0xFB};
    for (std::size_t i = 0; i < std::size(program); ++i) {
      bus.poke(0x5000 + i, program[i]);
    }
    bus.poke(kScreen, kSmallA);
    REQUIRE(s->core().service<emu::Debuggable>()->set_register("PC", 0x5000));
    run(*s, 1);
    return bus.peek(kScreen);
  };
  const auto genie_1980 = stored("VideoGenie"); // (outside CHECK, which takes a skip for a failure)
  const auto genie_i = stored("GenieI");
  CHECK(genie_1980 == 0x21);
  CHECK(genie_i == kSmallA);
}

TEST_CASE("Video Genie: the extension ROM's monitor starts from SYSTEM (local)", "[trs80][genie][local]") {
  auto s = boot("GenieI");
  to_basic(*s);
  type(*s, "SYSTEM\n");
  run(*s, 20);
  type(*s, "/12710\n");
  run(*s, 60);
  INFO(screen(*s));
  CHECK(screen(*s).find("IY") != std::string::npos);
  CHECK(screen(*s).find("SP") != std::string::npos);
}

TEST_CASE("HT-1080Z: the AY-3-8910 plays from ports 1F and 1E (local)", "[trs80][genie][local]") {
  auto s = boot("HT1080Z");
  to_basic(*s);
  auto& bus = domain(*s, "System Bus");
  // For each pair at HL: OUT (&1F),register : OUT (&1E),value; then a loop.
  const std::uint8_t program[] = {0x21, 0x12, 0x50, 0x06, 0x04, 0x7E, 0x23, 0xD3, 0x1F, 0x7E, 0x23, 0xD3,
                                  0x1E, 0x10, 0xF6, 0x18, 0xFE, 0x00,
                                  0x00, 0xFE, 0x01, 0x00, 0x07, 0x3E, 0x08, 0x0F};
  for (std::size_t i = 0; i < std::size(program); ++i) {
    bus.poke(0x5000 + i, program[i]);
  }
  REQUIRE(s->core().service<emu::Debuggable>()->set_register("PC", 0x5000));
  run(*s, 5);
  int crossings = 0;
  int samples = 0;
  double mean = 0;
  std::vector<int> left;
  for (int frame = 0; frame < 50; ++frame) {
    run(*s, 1);
    const auto sound = s->core().audio().samples;
    for (std::size_t i = 0; i < sound.size(); i += 2) {
      left.push_back(sound[i]);
      mean += sound[i];
      ++samples;
    }
  }
  mean /= samples;
  for (std::size_t i = 1; i < left.size(); ++i) {
    crossings += left[i - 1] < mean && left[i] >= mean ? 1 : 0;
  }
  // 1.746667 MHz / 16 / 254 is 430 Hz, for one second
  CHECK(crossings > 420);
  CHECK(crossings < 440);
}

TEST_CASE("Video Genie: the Expander boots TRSDOS and lists its files (local)", "[trs80][genie][local]") {
  const auto path = kLocal / "trs80/tosec/TRSDOS v2.1 (1979)(Radio Shack)[DMK]/TRSDOS21.DSK";
  if (!std::filesystem::exists(path)) {
    SKIP("no local Model I system disk");
  }
  auto s = boot("GenieI", {{"expansion_interface", "true"}, {"disk_drives", "1"}});
  s->insert_media(3, read_file(path), "TRSDOS21.DSK");
  INFO(screen(*s));
  REQUIRE(wait_for(*s, "DOS READY", 800));
  run(*s, 20);
  type(*s, "DIR\n");
  CHECK(wait_for(*s, "FILE DIRECTORY", 200));
}

TEST_CASE("Video Genie: every key on the screen is one the machine has (local)", "[trs80][genie][local]") {
  for (const char* model : kModels) {
    DYNAMIC_SECTION(model) {
      auto s = boot(model);
      std::vector<std::string> shown;
      for (const auto& row : s->core().service<emu::OnScreenKeyboard>()->keyboard_layout()) {
        for (const auto& key : row.keys) {
          if (!key.control.empty()) {
            INFO(key.control);
            CHECK(s->controller().find_button(key.control).has_value());
            shown.push_back(key.control);
          }
        }
      }
      for (const auto& key : cores::trs80::genie_keys(std::string(model) == "GenieII")) {
        INFO(key.control);
        CHECK(std::find(shown.begin(), shown.end(), key.control) != shown.end());
      }
    }
  }
}
