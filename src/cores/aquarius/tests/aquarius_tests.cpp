// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Mattel Aquarius core: each model boots its ROM (local firmware) to the "Press RETURN key to start" screen,
// BASIC answers a typed PRINT 6*7 with 42, the picture has the machine's colours and border, a run is
// deterministic and a savestate halfway carries on to the same frames.

#include "cores/aquarius/caq.h"
#include "cores/registry.h"
#include "devices/storage/quickdisk/quickdisk.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

bool have_firmware(const char* model = "NTSC") {
  const auto* f = cores::find_core("aquarius");
  if (f == nullptr) {
    return false;
  }
  host::FirmwareManager fw(kLocal / "firmware", {});
  for (const auto& requirement : f->firmware()) {
    const bool needed = requirement.id == "aquarius.rom" || requirement.id == "aquarius.char" ||
                        (std::string_view(model) == "II" &&
                         (requirement.id == "aquarius.rom_s2" || requirement.id == "aquarius.aq2_2"));
    if (needed && !fw.resolve(requirement).found()) {
      return false;
    }
  }
  return true;
}

std::unique_ptr<host::Session> boot(const std::string& model = "NTSC",
                                    std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  const auto* f = cores::find_core("aquarius");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(kLocal / "firmware", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  for (const auto& [key, value] : f->model_sync_defaults(model)) {
    sync.set(key, value);
  }
  for (const auto& [key, value] : settings) {
    sync.set_from_string(key, value);
  }
  return std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), o);
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void run(host::Session& session, int frames) {
  const auto idle = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(idle);
  }
}

// Presses keys together for a few frames.
void press(host::Session& session, std::initializer_list<std::string> names, int frames = 3) {
  auto input = session.make_input();
  for (const auto& name : names) {
    const auto button = session.controller().find_button(name);
    REQUIRE(button.has_value());
    if (name == "Key Shift") {
      input.set_pressed(*button, true);
    }
  }
  session.run_frame(input);
  for (const auto& name : names) {
    input.set_pressed(*session.controller().find_button(name), true);
  }
  for (int i = 0; i < frames; ++i) {
    session.run_frame(input);
  }
  input.clear();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(input);
  }
}

// Types a line: A-Z and 0-9 as themselves, and the Aquarius's own shifted symbols through SHIFT.
void type(host::Session& session, const std::string& text) {
  for (const char c : text) {
    if (c == '\n') {
      press(session, {"Key Return"});
    } else if (c == ' ') {
      press(session, {"Key Space"});
    } else if (c == '*') {
      press(session, {"Key Shift", "Key Colon"});
    } else if (c == '+') {
      press(session, {"Key Shift", "Key Equals"});
    } else if (c == '-') {
      press(session, {"Key Minus"});
    } else if (c == '=') {
      press(session, {"Key Equals"});
    } else if (c == '/') {
      press(session, {"Key Slash"});
    } else if (c == '(') {
      press(session, {"Key Shift", "Key 8"});
    } else if (c == ')') {
      press(session, {"Key Shift", "Key 9"});
    } else if (c == ',') {
      press(session, {"Key Comma"});
    } else if (c == ';') {
      press(session, {"Key Semicolon"});
    } else if (c == ':') {
      press(session, {"Key Colon"});
    } else if (c == '.') {
      press(session, {"Key Period"});
    } else if (c == '"') {
      press(session, {"Key Shift", "Key 2"});
    } else {
      press(session, {std::string("Key ") + static_cast<char>(std::toupper(static_cast<unsigned char>(c)))});
    }
  }
  run(session, 10);
}

// The 40 x 25 text screen as the machine holds it in its character RAM (&3000).
std::string screen_text(host::Session& session) {
  auto* domains = session.core().service<emu::MemoryDomains>();
  REQUIRE(domains != nullptr);
  auto* video = domains->find("Video RAM");
  REQUIRE(video != nullptr);
  std::string out;
  out.reserve(40 * 25);
  for (std::uint64_t row = 0; row < 25; ++row) {
    for (std::uint64_t column = 0; column < 40; ++column) {
      const auto c = video->peek(row * 40 + column);
      out += c >= 0x20 && c < 0x7F ? static_cast<char>(c) : '.';
    }
    out += '\n';
  }
  return out;
}

std::uint32_t pixel(host::Session& session, int x, int y) {
  return session.core().video().row(y)[static_cast<std::size_t>(x)];
}

int count_colour(host::Session& session, std::uint32_t colour) {
  const auto view = session.core().video();
  int count = 0;
  for (int y = 0; y < view.height; ++y) {
    for (const auto p : view.row(y)) {
      count += p == colour;
    }
  }
  return count;
}

} // namespace

TEST_CASE("Aquarius: clean and composite pictures keep the frame count", "[aquarius][picture]") {
  if (!have_firmware()) {
    SKIP("the Aquarius firmware is not in tests/data/local/firmware");
  }
  auto session = boot();
  run(*session, 20);
  const auto clean = session->core().video();
  std::vector<std::uint32_t> clean_pixels(clean.pixels, clean.pixels + clean.width * clean.height);
  const std::uint64_t clean_frames = session->core().counters().frame;

  auto settings = session->settings();
  CHECK(settings.get_string("signal") == "Clean");
  settings.set("signal", "Composite");
  session->put_settings(settings);
  run(*session, 20);
  const auto composite = session->core().video();
  std::vector<std::uint32_t> composite_pixels(composite.pixels, composite.pixels + composite.width * composite.height);
  const bool same = composite_pixels == clean_pixels;
  CHECK_FALSE(same);
  // a plain part of the start screen, away from the edge: yellow
  const std::uint32_t plain = composite_pixels[static_cast<std::size_t>(20 * composite.width + 40)];
  const int red = plain >> 16 & 0xFF, green = plain >> 8 & 0xFF, blue = plain & 0xFF;
  CAPTURE(red, green, blue);
  CHECK(std::abs(red - green) < 40);
  CHECK(blue < green - 60);
  CHECK(session->core().counters().frame == clean_frames + 20);
}

TEST_CASE("Aquarius: each model boots to the start screen (local)", "[aquarius][local]") {
  for (const char* model : {"NTSC", "PAL", "II"}) {
    DYNAMIC_SECTION(model) {
      if (!have_firmware(model)) {
        SKIP("the Aquarius firmware is not in tests/data/local/firmware");
      }
      auto session = boot(model);
      run(*session, 200);
      const auto text = screen_text(*session);
      INFO(text);
      CHECK(text.find("BASIC") != std::string::npos);
      CHECK(text.find("RETURN") != std::string::npos);
      CHECK(session->core().counters().frame == 200);
      // The picture: 352 x 232. While it waits for RETURN the start-up screen cycles the paper colour through
      // the palette (green, light blue-green, yellow); the text is black on it.
      CHECK(session->core().video().width == 352);
      CHECK(session->core().video().height == 232);
      const int green = count_colour(*session, 0xFF07BF00u);
      const int teal = count_colour(*session, 0xFF00C6A4u);
      const int yellow = count_colour(*session, 0xFFC8B907u);
      CHECK(std::max({green, teal, yellow}) > 70000);
      CHECK(count_colour(*session, 0xFF000000u) > 200); // the black characters
    }
  }
}

TEST_CASE("Aquarius: BASIC answers PRINT 6*7 (local)", "[aquarius][local]") {
  for (const char* model : {"NTSC", "PAL", "II"}) {
    DYNAMIC_SECTION(model) {
      if (!have_firmware(model)) {
        SKIP("the Aquarius firmware is not in tests/data/local/firmware");
      }
      auto session = boot(model);
      run(*session, 200);
      press(*session, {"Key Return"});
      run(*session, 60);
      type(*session, "PRINT 6*7\n");
      run(*session, 60);
      const auto text = screen_text(*session);
      INFO(text);
      CHECK(text.find("42") != std::string::npos);
    }
  }
}

// The recording (header and data blocks, 295/590 us half-periods) loads back and runs. It was hidden as failing because
// the test stopped the tape at "Found:", taking the boot's "Ok" above it for the end of the load.
TEST_CASE("Aquarius: a BASIC SAVE to a blank tape loads back on a fresh machine (local)", "[aquarius][local]") {
  if (!have_firmware()) {
    SKIP("the Aquarius firmware is not in tests/data/local/firmware");
  }

  auto session = boot("NTSC", {{"accelerate_loaders", "false"}});
  run(*session, 200);
  press(*session, {"Key Return"});
  run(*session, 60);
  type(*session, "10 PRINT 42\n");
  run(*session, 60);

  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const auto tape = bay->slots().size() > 1 ? std::size_t{1} : std::size_t{0};
  auto* deck = session->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  session->insert_media(tape, blank->image, "blank." + blank->extension);

  press(*session, {"Record Tape"});
  type(*session, "CSAVE\"T\"\n");
  press(*session, {"Key Return"});

  bool save_started = false;
  for (int frame = 0; frame < 4000; ++frame) {
    run(*session, 1);
    if (deck->tape_recording()) {
      save_started = true;
    }
    const auto text = screen_text(*session);
    if (text.find("Press") != std::string::npos && text.find("RETURN") != std::string::npos) {
      press(*session, {"Key Return"});
    }
    if (save_started && !deck->tape_recording()) {
      break;
    }
  }
  REQUIRE(save_started);
  press(*session, {"Stop Tape"});

  const auto written = bay->written(tape, 0);
  REQUIRE(written.has_value());

  auto fresh = boot("NTSC", {{"accelerate_loaders", "false"}});
  run(*fresh, 200);
  press(*fresh, {"Key Return"});
  run(*fresh, 60);
  fresh->insert_media(tape, written->image, "saved." + written->extension);
  type(*fresh, "CLOAD\"T\"\n");
  run(*fresh, 90);
  press(*fresh, {"Key Return"});
  run(*fresh, 5);
  press(*fresh, {"Key Return"});
  press(*fresh, {"Play Tape"});

  bool load_finished = false;
  for (int frame = 0; frame < 4000; ++frame) {
    run(*fresh, 1);
    const auto text = screen_text(*fresh);
    if (text.find("Press") != std::string::npos && text.find("RETURN") != std::string::npos) {
      press(*fresh, {"Key Return"});
    }
    // BASIC's "Ok" after the "Found:" line (the boot's own "Ok" is above it): the data block is in
    const auto found = text.find("Found:");
    if (found != std::string::npos && text.rfind("Ok") != std::string::npos && text.rfind("Ok") > found) {
      load_finished = true;
      break;
    }
  }
  press(*fresh, {"Stop Tape"});
  CHECK(load_finished);
  type(*fresh, "RUN\n");
  run(*fresh, 120);
  const auto text = screen_text(*fresh);
  INFO(text);
  CHECK(text.find("42") != std::string::npos);
}

TEST_CASE("Aquarius: a run is deterministic and a savestate halfway replays it (local)", "[aquarius][local]") {
  if (!have_firmware()) {
    SKIP("the Aquarius firmware is not in tests/data/local/firmware");
  }
  auto a = boot();
  run(*a, 150);
  const auto state = a->save_state();
  run(*a, 150);
  const auto expected = a->digest();

  auto b = boot();
  run(*b, 300);
  CHECK(b->digest() == expected);

  auto c = boot();
  c->load_state(state);
  run(*c, 150);
  CHECK(c->digest() == expected);
}

TEST_CASE("Aquarius: a state round-trips (local)", "[aquarius][local]") {
  if (!have_firmware()) {
    SKIP("the Aquarius firmware is not in tests/data/local/firmware");
  }
  auto first = boot();
  run(*first, 100);
  const auto state = first->save_state();
  run(*first, 100);
  first->load_state(state);
  run(*first, 1);
  const auto expected = first->digest();

  auto second = boot();
  run(*second, 100);
  second->load_state(state);
  run(*second, 1);
  CHECK(second->digest() == expected);
}

namespace {

// The local .caq games: the smallest complete one (a one-file BASIC game) loads quickest.
std::filesystem::path caq_game() {
  const auto root = kLocal / "aquarius/tosec/Mattel/Aquarius/Games/[CAQ]";
  std::filesystem::path best;
  if (!std::filesystem::exists(root)) {
    return best;
  }
  for (const auto& entry : std::filesystem::recursive_directory_iterator(root)) {
    if (entry.path().extension() != ".caq") {
      continue;
    }
    // The TOSEC set's two-tape games split a program across files (and the 145-byte ones are headers only):
    // prefer a single complete tape, which "Window" is.
    if (entry.path().string().find("Tape ") != std::string::npos) {
      continue;
    }
    if (best.empty() || entry.file_size() < std::filesystem::file_size(best)) {
      best = entry.path();
    }
  }
  if (best.empty()) {
    // (fall back to any file with a body)
    for (const auto& entry : std::filesystem::recursive_directory_iterator(root)) {
      if (entry.path().extension() == ".caq" && entry.file_size() > 500 &&
          (best.empty() || entry.file_size() < std::filesystem::file_size(best))) {
        best = entry.path();
      }
    }
  }
  return best;
}

std::vector<std::uint8_t> ram_snapshot(host::Session& session) {
  auto* ram = session.core().service<emu::MemoryDomains>()->find("RAM");
  REQUIRE(ram != nullptr);
  std::vector<std::uint8_t> out(ram->size());
  for (std::size_t i = 0; i < out.size(); ++i) {
    out[i] = ram->peek(i);
  }
  return out;
}

// CLOAD, as the manual's page 12: type it, press RTN at "Press RETURN key to start", then PLAY.
int cload(host::Session& session, int max_frames) {
  const auto* deck = session.core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  press(session, {"Key Return"});
  run(session, 30);
  type(session, "CLOAD\n");
  run(session, 90);
  press(session, {"Key Return"});
  run(session, 5);
  press(session, {"Play Tape"});
  int frames = 0;
  for (; frames < max_frames; frames += 5) {
    run(session, 5);
    const auto text = screen_text(session);
    const auto found = text.find("Found:");
    if (found != std::string::npos && text.find("Ok", found) != std::string::npos) {
      break; // CLOAD has returned to BASIC
    }
    if (!deck->playing() && frames > 20) {
      break;
    }
  }
  run(session, 30);
  return frames;
}

} // namespace

TEST_CASE("Aquarius: CLOAD loads a .caq, accelerated and in real time to the same memory (local)",
          "[aquarius][tape][local]") {
  if (!have_firmware()) {
    SKIP("the Aquarius firmware is not in tests/data/local/firmware");
  }
  const auto game = caq_game();
  if (game.empty()) {
    SKIP("no local .caq games");
  }
  const auto image = read_file(game);
  std::vector<std::uint8_t> accelerated_ram, realtime_ram;
  for (const char* accelerate : {"true", "false"}) {
    INFO(game.filename().string() << ", accelerate " << accelerate);
    auto session = boot("NTSC", {{"accelerate_loaders", accelerate}});
    session->insert_media(1, image, game.filename().string());
    run(*session, 200);
    const int frames = cload(*session, accelerate[0] == 't' ? 1200 : 6000);
    std::uint64_t pc = 0;
    for (const auto& r : session->core().service<emu::Debuggable>()->registers()) {
      if (r.name == "PC") {
        pc = r.value;
      }
    }
    INFO("frames " << frames << ", PC " << std::hex << pc << std::dec << ", screen:\n" << screen_text(*session));
    CHECK(frames < (accelerate[0] == 't' ? 1200 : 6000));
    auto& memory = accelerate[0] == 't' ? accelerated_ram : realtime_ram;
    memory = ram_snapshot(*session);
    CHECK(std::ranges::count(memory, std::uint8_t{0}) < static_cast<std::ptrdiff_t>(memory.size()));
  }
  CHECK(accelerated_ram == realtime_ram);
}

namespace {

std::uint64_t register_value(host::Session& session, std::string_view name) {
  auto* debug = session.core().service<emu::Debuggable>();
  REQUIRE(debug != nullptr);
  for (const auto& r : debug->registers()) {
    if (r.name == name) {
      return r.value;
    }
  }
  return 0;
}

// Runs one frame with those controls held, and reads a register before letting go.
std::uint64_t held_value(host::Session& session, std::string_view reg, std::initializer_list<std::string> controls) {
  auto input = session.make_input();
  for (const auto& control : controls) {
    const auto button = session.controller().find_button(control);
    REQUIRE(button.has_value());
    input.set_pressed(*button, true);
  }
  session.run_frame(input);
  const auto value = register_value(session, reg);
  input.clear();
  run(session, 2);
  return value;
}

} // namespace

std::uint64_t held_axes(host::Session& session, std::int32_t horizontal, std::int32_t vertical) {
  auto input = session.make_input();
  input.set_axis(*session.controller().find_axis("P1 Horizontal"), horizontal);
  input.set_axis(*session.controller().find_axis("P1 Vertical"), vertical);
  session.run_frame(input);
  const auto value = register_value(session, "P1 Hand Controller");
  input.clear();
  run(session, 2);
  return value;
}

TEST_CASE("Aquarius: the Mini Expander's hand controllers read as MAME's matrix (local)", "[aquarius][local]") {
  if (!have_firmware()) {
    SKIP("the Aquarius firmware is not in tests/data/local/firmware");
  }
  auto session = boot();
  run(*session, 60);
  CHECK(register_value(*session, "P1 Hand Controller") == 0xFF);
  CHECK(register_value(*session, "P2 Hand Controller") == 0xFF);
  // The disc: up is bit 2, right bit 1, down bit 0, left bit 3 (active low).
  CHECK(held_value(*session, "P1 Hand Controller", {"P1 Up"}) == 0xFB);
  CHECK(held_value(*session, "P1 Hand Controller", {"P1 Right"}) == 0xFD);
  CHECK(held_value(*session, "P1 Hand Controller", {"P1 Down"}) == 0xFE);
  CHECK(held_value(*session, "P1 Hand Controller", {"P1 Left"}) == 0xF7);
  // A diagonal is both directions at once.
  CHECK(held_value(*session, "P1 Hand Controller", {"P1 Up", "P1 Right"}) == 0xF9);
  // The six buttons are the controller's own matrix codes (MAME's masks).
  const std::array<std::uint8_t, 6> buttons = {0xBF, 0x7B, 0x5F, 0xDF, 0x7D, 0x7E};
  for (int b = 0; b < 6; ++b) {
    const auto button = std::string("P1 Button ") + std::to_string(b + 1);
    CHECK(held_value(*session, "P1 Hand Controller", {button}) == buttons[static_cast<std::size_t>(b)]);
  }
  CHECK(session->controller().find_axis("P1 Horizontal").has_value());
  CHECK(session->controller().find_axis("P1 Vertical").has_value());
  CHECK(held_axes(*session, 127, 0) == 0xFD);
  CHECK(held_axes(*session, 0, 127) == 0xFE);
  CHECK(held_axes(*session, -127, 0) == 0xF7);
  CHECK(held_axes(*session, 0, -127) == 0xFB);
  CHECK(held_axes(*session, 100, 100) == 0xEC); // a true diagonal grounds a line of its own
  CHECK(held_value(*session, "P2 Hand Controller", {"P2 Up"}) == 0xFB);
}

namespace {

int loudest_sample(host::Session& session, int frames) {
  int loudest = 0;
  for (int i = 0; i < frames; ++i) {
    run(session, 1);
    for (const auto sample : session.core().audio().samples) {
      loudest = std::max(loudest, std::abs(static_cast<int>(sample)));
    }
  }
  return loudest;
}

const std::filesystem::path kCartridges = kLocal / "aquarius/tosec/Mattel/Aquarius/Games/[BIN]";

std::filesystem::path cartridge(const char* name) {
  const auto path = kCartridges / name;
  return std::filesystem::exists(path) ? path : std::filesystem::path{};
}

} // namespace

TEST_CASE("Aquarius: the speaker plays a BASIC SOUND (local)", "[aquarius][local]") {
  if (!have_firmware()) {
    SKIP("the Aquarius firmware is not in tests/data/local/firmware");
  }
  for (const char* mini : {"false", "true"}) {
    DYNAMIC_SECTION("mini " << mini) {
      auto session = boot("NTSC", {{"mini_expander", mini}});
      run(*session, 200);
      press(*session, {"Key Return"});
      run(*session, 60);
      type(*session, "SOUND(2000,20)\n");
      const int loudest = loudest_sample(*session, 60);
      INFO("loudest " << loudest << ", screen:\n" << screen_text(*session));
      CHECK(loudest > 100);
    }
  }
}

TEST_CASE("Aquarius: an Astrosmash cartridge runs through the scrambler (local)", "[aquarius][cart][local]") {
  if (!have_firmware()) {
    SKIP("the Aquarius firmware is not in tests/data/local/firmware");
  }
  const auto game = cartridge("Astrosmash (1982)(Mattel)/Astrosmash (1982)(Mattel).bin");
  if (game.empty()) {
    SKIP("the local Astrosmash cartridge is absent");
  }
  auto session = boot();
  session->insert_media(0, read_file(game), game.filename().string());
  run(*session, 300);
  const auto text = screen_text(*session);
  INFO(text);
  CHECK(text.find("HOME COMPUTER SYSTEM") != std::string::npos);
  CHECK(text.find("MATTEL ELECTRONICS") != std::string::npos);
  // The board's scrambler is set from the cartridge's header before the ROM jumps to its code.
  CHECK(register_value(*session, "Scrambler") != 0);
  // Its title screen: light blue-green paper with black ink.
  INFO("pixel(100,100) " << std::hex << pixel(*session, 100, 100) << std::dec);
  CHECK(count_colour(*session, 0xFF40A695u) > 50000);
  CHECK(count_colour(*session, 0xFF000000u) > 1000);
}

TEST_CASE("Aquarius: a cartridge's Mini Expander AY-3-8910 is heard (local)", "[aquarius][cart][local]") {
  if (!have_firmware()) {
    SKIP("the Aquarius firmware is not in tests/data/local/firmware");
  }
  const auto game = cartridge("Astrosmash (1982)(Mattel)/Astrosmash (1982)(Mattel).bin");
  if (game.empty()) {
    SKIP("the local Astrosmash cartridge is absent");
  }
  auto session = boot();
  int ay_writes = 0;
  session->core().service<emu::ExecHooks>()->set_port_write_hook([&](std::uint64_t port, std::uint8_t) {
    if ((port & 0xFF) == 0xF6 || (port & 0xFF) == 0xF7) {
      ++ay_writes;
    }
  });
  session->insert_media(0, read_file(game), game.filename().string());
  run(*session, 300);
  // Start the game: a button is what the title screen asks for.
  auto input = session->make_input();
  const auto fire = session->controller().find_button("P1 Button 1");
  REQUIRE(fire.has_value());
  input.set_pressed(*fire, true);
  for (int i = 0; i < 30; ++i) {
    session->run_frame(input);
  }
  input.clear();
  CHECK(ay_writes > 0);
  const int loudest = loudest_sample(*session, 600);
  INFO("AY writes " << ay_writes << ", loudest " << loudest << ", screen:\n" << screen_text(*session));
  CHECK(loudest > 100);
}

TEST_CASE("Aquarius: the on-screen keyboard follows the machine's four rows (local)", "[aquarius][local]") {
  if (!have_firmware()) {
    SKIP("the Aquarius firmware is not in tests/data/local/firmware");
  }
  auto session = boot();
  auto* osk = session->core().service<emu::OnScreenKeyboard>();
  REQUIRE(osk != nullptr);
  const auto rows = osk->keyboard_layout();
  REQUIRE(rows.size() == 4);
  CHECK(rows[0].keys.size() == 14); // RST and 1-0, - = and <-
  CHECK(rows[1].keys.size() == 12); // CTL, QWERTYUIOP, ;
  CHECK(rows[2].keys.size() == 11); // SHIFT, ASDFGHJKL, /
  CHECK(rows[3].keys.size() == 12); // SPACE, ZXCVBNM, , . : and RTN
  CHECK(osk->keyboard_style().shape == "aquarius");
  // Wide keys are wide, and the legends are on the right keys.
  CHECK(rows[3].keys.front().control == "Key Space");
  CHECK(rows[3].keys.front().width == 1.5f);
  CHECK(rows[3].keys.back().control == "Key Return");
  CHECK(rows[3].keys.back().width == 1.8f);
  CHECK(rows[0].keys.front().control == "RST");
  CHECK(rows[2].keys.front().control == "Key Shift");
  CHECK(rows[0].keys[1].legends.back().text == "!");
  CHECK(rows[1].keys[1].control == "Key Q");
  CHECK(rows[1].keys.back().control == "Key Semicolon");
}

TEST_CASE("Aquarius: an 8K cartridge is mirrored in the 16K window (local)", "[aquarius][cart][local]") {
  if (!have_firmware()) {
    SKIP("the Aquarius firmware is not in tests/data/local/firmware");
  }
  const auto game = cartridge("Zero-In (1983)(Mattel)[8KB]/Zero-In (1983)(Mattel)[8KB].bin");
  if (game.empty()) {
    SKIP("the local Zero-In 8K cartridge is absent");
  }
  auto session = boot();
  session->insert_media(0, read_file(game), game.filename().string());
  run(*session, 400);
  const auto text = screen_text(*session);
  INFO(text);
  CHECK(text.find("MATTEL. INC.") != std::string::npos);
  CHECK(register_value(*session, "Scrambler") == 0); // this one has no key
}

TEST_CASE("Aquarius: RST returns to the start screen (local)", "[aquarius][local]") {
  if (!have_firmware()) {
    SKIP("the Aquarius firmware is not in tests/data/local/firmware");
  }
  auto session = boot();
  run(*session, 200);
  press(*session, {"Key Return"});
  run(*session, 60);
  type(*session, "PRINT 6*7\n");
  run(*session, 60);
  REQUIRE(screen_text(*session).find("42") != std::string::npos);
  press(*session, {"RST"}, 10);
  run(*session, 200);
  const auto text = screen_text(*session);
  INFO(text);
  CHECK(text.find("BASIC") != std::string::npos);
  CHECK(text.find("RETURN") != std::string::npos);
}

TEST_CASE("Aquarius: a WAV cassette is read by the deck (local)", "[aquarius][tape][local]") {
  if (!have_firmware()) {
    SKIP("the Aquarius firmware is not in tests/data/local/firmware");
  }
  const auto wav = kLocal /
                   "aquarius/tosec/Mattel/Aquarius/Games/[WAV]/Millypede (1983)(Add On Electronics)(Tape 1 of 2)/"
                   "Millypede (1983)(Add On Electronics)(Tape 1 of 2).wav";
  if (!std::filesystem::exists(wav)) {
    SKIP("the local Aquarius WAV tape is absent");
  }
  auto session = boot();
  session->insert_media(1, read_file(wav), wav.filename().string());
  const auto* deck = session->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  CHECK(deck->loaded());
  CHECK(deck->blocks().size() >= 1);
  CHECK(deck->length_seconds() > 1.0);
  press(*session, {"Play Tape"});
  run(*session, 10);
  CHECK(deck->playing());
  press(*session, {"Stop Tape"});
  CHECK(!deck->playing());
}

TEST_CASE("Aquarius: a two-side .caq game loads and runs (local)", "[aquarius][tape][local]") {
  if (!have_firmware()) {
    SKIP("the Aquarius firmware is not in tests/data/local/firmware");
  }
  // Cute Cubes is a TOSEC two-side game: side 1 is a short BASIC loader that asks for side 2, which is the game.
  const auto root = kLocal / "aquarius/tosec/Mattel/Aquarius/Games/[CAQ]/Cute Cubes (19xx)(K. Baker)(Tape 1 of 2)";
  const auto side_one = root / "Cute Cubes (19xx)(K. Baker)(Tape 1 of 2).caq";
  const auto side_two = kLocal / "aquarius/tosec/Mattel/Aquarius/Games/[CAQ]/Cute Cubes (19xx)(K. Baker)(Tape 2 of 2)/"
                                 "Cute Cubes (19xx)(K. Baker)(Tape 2 of 2).caq";
  if (!std::filesystem::exists(side_one) || !std::filesystem::exists(side_two)) {
    SKIP("the local two-side Cute Cubes tapes are absent");
  }
  auto session = boot();
  run(*session, 200);

  // Side 1: CLOAD, then RTN and PLAY as the manual says.
  session->insert_media(1, read_file(side_one), side_one.filename().string());
  press(*session, {"Key Return"});
  run(*session, 30);
  type(*session, "CLOAD\n");
  run(*session, 90);
  press(*session, {"Key Return"});
  press(*session, {"Play Tape"});
  run(*session, 400);
  auto text = screen_text(*session);
  INFO("side 1:\n" << text);
  CHECK(text.find("Found: CUBES") != std::string::npos);
  CHECK(text.find("Ok") != std::string::npos);

  // The loader runs and asks for side 2: swap the tape, PLAY and RTN.
  type(*session, "RUN\n");
  run(*session, 300);
  text = screen_text(*session);
  INFO("before side 2:\n" << text);
  CHECK(text.find("Press <PLAY>") != std::string::npos);
  session->insert_media(1, read_file(side_two), side_two.filename().string());
  press(*session, {"Play Tape"});
  press(*session, {"Key Return"});
  run(*session, 1200);
  text = screen_text(*session);
  INFO("side 2:\n" << text);
  CHECK(text.find("ARRANGE THE CUBES") != std::string::npos);
  CHECK(text.find("SELECT LEVEL") != std::string::npos);
}

TEST_CASE("Aquarius: the .caq modulation is a start bit, eight data bits and two stop bits", "[aquarius]") {
  // One 0x00 byte: leader, then a 0 start bit, eight 0 bits, two 1 stop bits (four half-cycles a bit), then leader.
  const std::array<std::uint8_t, 1> image = {0x00};
  const auto blocks = cores::aquarius::read_caq(image, "test.caq");
  REQUIRE(blocks.size() == 1);
  const auto& periods = blocks[0].periods;
  REQUIRE(periods.size() == 2 + 11 * 4);
  CHECK(periods.front() == 1'750'000); // half a second of silence
  CHECK(periods.back() == 1'750'000);
  // The start bit and the eight data bits are 0s: 900 Hz, so 1944 T-states a half-cycle.
  for (std::size_t bit = 0; bit < 9; ++bit) {
    CHECK(periods[1 + bit * 4] == 1944);
    CHECK(periods[1 + bit * 4 + 2] == 1944);
  }
  // The two stop bits are 1s: 1800 Hz, 972 T-states a half-cycle.
  for (std::size_t bit = 9; bit < 11; ++bit) {
    CHECK(periods[1 + bit * 4] == 972);
    CHECK(periods[1 + bit * 4 + 2] == 972);
  }
}

TEST_CASE("Aquarius: without the Mini Expander there are no hand controllers (local)", "[aquarius][local]") {
  if (!have_firmware()) {
    SKIP("the Aquarius firmware is not in tests/data/local/firmware");
  }
  auto session = boot("NTSC", {{"mini_expander", "false"}});
  CHECK(!session->controller().find_button("P1 Up").has_value());
  CHECK(!session->controller().find_button("P2 Button 6").has_value());
  run(*session, 200);
  CHECK(screen_text(*session).find("BASIC") != std::string::npos);
}

TEST_CASE("Aquarius: the Quick Disk formats a blank disk, saves a program and loads it back (local)",
          "[aquarius][quickdisk][local]") {
  if (!have_firmware() || !std::filesystem::exists(kLocal / "firmware/aquarius/aquarius_qdisk_qd1_02.bin")) {
    SKIP("the Aquarius or AQ-DOS firmware is not in tests/data/local/firmware");
  }
  auto session = boot("NTSC", {{"quick_disk", "true"}});
  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  REQUIRE(bay->slots().size() == 4);
  CHECK(bay->slots()[2].id == "quick_disk_1");
  const auto blank = vitrine::devices::write_quick_disk(vitrine::devices::blank_quick_disk());
  session->insert_media(2, blank, "blank.qd");
  run(*session, 200);
  press(*session, {"Key Return"});
  run(*session, 120);
  CHECK(screen_text(*session).find("AQUARIUS DOS BASIC") != std::string::npos);
  type(*session, "INIT,1\n");
  run(*session, 900);
  type(*session, "10 PRINT 6*7\n");
  type(*session, "SAVE \"TEST\",1\n");
  run(*session, 700);
  type(*session, "NEW\n");
  type(*session, "DIR,1\n");
  run(*session, 700);
  {
    const auto text = screen_text(*session);
    INFO(text);
    CHECK(text.find("test") != std::string::npos);  // (the keyboard types lower case, and AQ-DOS keeps the name so)
  }
  type(*session, "LOAD \"TEST\",1\n");
  run(*session, 700);
  type(*session, "RUN\n");
  run(*session, 60);
  const auto text = screen_text(*session);
  INFO(text);
  CHECK(text.find("WRONG FORMAT") == std::string::npos);
  CHECK(text.find("42") != std::string::npos);
  // The written disk comes out for write-back, as a .qd like the one put in.
  const auto written = bay->written(2, 0);
  REQUIRE(written.has_value());
  CHECK(written->extension == "qd");
}

TEST_CASE("Aquarius: a savestate taken while the Quick Disk formats replays the same disk and machine (local)",
          "[aquarius][quickdisk][local]") {
  if (!have_firmware() || !std::filesystem::exists(kLocal / "firmware/aquarius/aquarius_qdisk_qd1_02.bin")) {
    SKIP("the Aquarius or AQ-DOS firmware is not in tests/data/local/firmware");
  }
  const auto blank = vitrine::devices::write_quick_disk(vitrine::devices::blank_quick_disk());
  const auto start = [&] {
    auto session = boot("NTSC", {{"quick_disk", "true"}});
    session->insert_media(2, blank, "blank.qd");
    run(*session, 200);
    press(*session, {"Key Return"});
    run(*session, 120);
    type(*session, "INIT,1\n");
    run(*session, 300);  // halfway through formatting: the motor running, the disk half written
    return session;
  };
  auto a = start();
  const auto state = a->save_state();
  run(*a, 400);
  const auto expected = a->digest();
  auto* bay = a->core().service<emu::MediaBay>();
  const auto disk = bay->written(2, 0);
  REQUIRE(disk.has_value());

  auto b = start();
  b->load_state(state);
  run(*b, 400);
  CHECK(b->digest() == expected);
  const auto disk_b = b->core().service<emu::MediaBay>()->written(2, 0);
  REQUIRE(disk_b.has_value());
  CHECK(disk_b->image == disk->image);
}
