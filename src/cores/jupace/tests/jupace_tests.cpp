// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>

using namespace vitrine;

namespace {

void type_line(host::Session& session, std::string_view line);
void insert_tape(host::Session& session, const std::filesystem::path& path);

const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const auto kTosec = kLocal / "jupace/tosec/Jupiter Cantab/Jupiter Ace";

std::unique_ptr<host::Session> boot(std::string_view model = "Ace", bool accelerate = true, bool speech = false) {
  const auto* factory = cores::find_core("jupace");
  REQUIRE(factory);
  static host::FirmwareManager firmware(kLocal / "firmware", {});
  const auto declarations = factory->firmware();
  if (!firmware.resolve(declarations[0]).found() || !firmware.resolve(declarations[1]).found()) {
    SKIP("Local Jupiter Ace firmware is missing");
  }
  host::SessionOptions options;
  options.firmware = firmware.provider(declarations);
  emu::SettingsValues sync(factory->sync_schema());
  sync.set("model", std::string(model));
  sync.set("accelerate", accelerate);
  sync.set("speech", speech);
  return std::make_unique<host::Session>(*factory, sync, emu::SettingsValues(factory->settings_schema()), options);
}

void run(host::Session& session, int frames) {
  const auto idle = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(idle);
  }
}

void key(host::Session& session, std::string_view name, bool shift = false) {
  auto input = session.make_input();
  if (shift) {
    input.set_pressed(*session.controller().find_button("Key Symbol Shift"), true);
    session.run_frame(input);
  }
  const auto button = session.controller().find_button(name);
  REQUIRE(button.has_value());
  input.set_pressed(*button, true);
  for (int i = 0; i < 3; ++i) {
    session.run_frame(input);
  }
  input.set_pressed(*button, false);
  if (shift) {
    input.set_pressed(*session.controller().find_button("Key Symbol Shift"), false);
  }
  for (int i = 0; i < 3; ++i) {
    session.run_frame(input);
  }
}

emu::MemoryDomain& bus(host::Session& session) {
  return *session.core().service<emu::MemoryDomains>()->find("System Bus");
}

std::string screen_text(host::Session& session) {
  // the 32 x 24 character screen at &2400, spaces for the blank codes
  auto& memory = bus(session);
  std::string text;
  for (int i = 0; i < 24 * 32; ++i) {
    const auto code = memory.peek(0x2400 + i);
    text.push_back(code >= 0x20 && code < 0x7F ? static_cast<char>(code) : ' ');
  }
  return text;
}

bool screen_has(host::Session& session, std::string_view words) {
  return screen_text(session).find(words) != std::string::npos;
}

// A letter in capitals: the Ace's SHIFT key is its first shift.
void shift_key(host::Session& session, std::string_view name) {
  auto input = session.make_input();
  input.set_pressed(*session.controller().find_button("Key Shift"), true);
  input.set_pressed(*session.controller().find_button(name), true);
  for (int i = 0; i < 3; ++i) {
    session.run_frame(input);
  }
  input.clear();
  for (int i = 0; i < 3; ++i) {
    session.run_frame(input);
  }
}

void press_tape_play(host::Session& session) {
  auto input = session.make_input();
  const auto play = session.controller().find_button("Play Tape");
  REQUIRE(play.has_value());
  input.set_pressed(*play, true);
  for (int i = 0; i < 3; ++i) {
    session.run_frame(input);
  }
  input.clear();
  for (int i = 0; i < 3; ++i) {
    session.run_frame(input);
  }
}

void press_tape_control(host::Session& session, std::string_view name) {
  auto input = session.make_input();
  const auto button = session.controller().find_button(name);
  REQUIRE(button.has_value());
  input.set_pressed(*button, true);
  for (int i = 0; i < 3; ++i) {
    session.run_frame(input);
  }
  input.clear();
  for (int i = 0; i < 3; ++i) {
    session.run_frame(input);
  }
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// A port read as the CPU sees it: a small routine in RAM reads the port and stores it, and the machine runs a
// frame of it (the frame interrupt returns to it, as it would to any program).
std::uint8_t session_read_port(host::Session& session, std::uint16_t port) {
  auto& memory = bus(session);
  constexpr int kCode = 0x5000, kResult = 0x5010, kStack = 0x5FF0;
  const std::array<std::uint8_t, 9> code = {0x3E, static_cast<std::uint8_t>(port >> 8),
                                            0xDB, static_cast<std::uint8_t>(port & 0xFF),
                                            0x32, static_cast<std::uint8_t>(kResult & 0xFF),
                                            static_cast<std::uint8_t>(kResult >> 8), 0x18, 0xFE};
  for (std::size_t i = 0; i < code.size(); ++i) {
    memory.poke(kCode + static_cast<int>(i), code[i]);
  }
  memory.poke(kResult, 0xEE);
  auto* debug = session.core().service<emu::Debuggable>();
  REQUIRE(debug != nullptr);
  REQUIRE(debug->set_register("PC", kCode));
  REQUIRE(debug->set_register("SP", kStack));
  run(session, 2);
  return memory.peek(kResult);
}

std::uint16_t word_at(host::Session& session, int address) {
  auto& memory = bus(session);
  return static_cast<std::uint16_t>(memory.peek(address) | (memory.peek(address + 1) << 8));
}

// What a load changes: the picture the FORTH messages drew, the system variables and the dictionary. The frame
// counters and the return stack below its base are left out: they count emulated time, which a real-time and an
// accelerated load do not take the same amount of.
std::vector<std::uint8_t> loaded_memory(host::Session& session) {
  auto& memory = bus(session);
  std::vector<std::uint8_t> out;
  for (int address = 0x2000; address < 0x2800; ++address) {  // the video RAM
    out.push_back(memory.peek(address));
  }
  for (int address = 0x3000; address < 0x3400; ++address) {  // the system variables (0x3C00 is mirrored here)
    if (address == 0x3027 || (address >= 0x302B && address <= 0x302E)) {
      continue;  // KEYCNT and FRAMES
    }
    out.push_back(memory.peek(address));
  }
  for (int address = 0x3C40; address < 0x7F00; ++address) {  // the dictionary and the stack
    out.push_back(memory.peek(address));
  }
  return out;
}

void insert_tape(host::Session& session, const std::filesystem::path& path) {
  session.insert_media(0, read_file(path), path.filename().string());
}

// A WAV or CSW recording of a tape, played through the ROM's loader.
void check_wav_tape(host::Session& session, const std::filesystem::path& path) {
  insert_tape(session, path);
  type_line(session, "load divn");
  press_tape_play(session);
  int frames = 0;
  while (frames < 8000 && !screen_has(session, "OK")) {
    run(session, 10);
    frames += 10;
  }
  CAPTURE(frames);
  INFO(screen_text(session));
  CHECK(screen_has(session, "Dict: divn"));
  CHECK(screen_has(session, "OK"));
}

void insert_snapshot(host::Session& session, std::vector<std::uint8_t> image, std::string name) {
  session.insert_media(1, std::move(image), std::move(name));
}

void type_line(host::Session& session, std::string_view line) {
  for (const char c : line) {
    if (c == ':') {
      key(session, "Key Z", true);
      continue;
    }
    if (c == ' ') {
      key(session, "Key Space");
      continue;
    }
    if (c == ';') {
      key(session, "Key O", true);
      continue;
    }
    if (c == '*') {
      key(session, "Key B", true);
      continue;
    }
    if (c == '.') {
      key(session, "Key M", true);
      continue;
    }
    if (c >= '0' && c <= '9') {
      key(session, std::string("Key ") + c);
      continue;
    }
    if (c >= 'A' && c <= 'Z') {
      shift_key(session, std::string("Key ") + c);
      continue;
    }
    if (c >= 'a' && c <= 'z') {
      key(session, std::string("Key ") + static_cast<char>(c - 'a' + 'A'));
      continue;
    }
  }
  key(session, "Key Enter");
}

} // namespace

TEST_CASE("Jupiter Ace models boot with a cursor and answer Forth (local)", "[jupace][local]") {
  for (const auto model : {"Ace", "Ace16K", "Ace32K", "Ace48K"}) {
    CAPTURE(model);
    auto session = boot(model);
    run(*session, 60);
    CHECK(session->core().refresh_rate() == Rational{3'250'000, 64'896u});
    CHECK(session->core().video().width > 300);
    CHECK(session->core().video().height > 240);
    // a blank screen with the cursor at the start of the input line
    CHECK_FALSE(screen_has(*session, "OK"));
    type_line(*session, "6 7 * .");
    run(*session, 40);
    INFO(screen_text(*session));
    CHECK(screen_has(*session, "42"));
    CHECK(screen_has(*session, "OK"));
  }
}

TEST_CASE("Jupiter Ace picture: the character window is drawn in the border", "[jupace][local]") {
  auto session = boot();
  run(*session, 60);
  auto& memory = bus(*session);
  for (int i = 0; i < 768; ++i) {
    memory.poke(0x2400 + i, 0xFF);  // inverse spaces: a solid white window
  }
  run(*session, 2);
  const auto video = session->core().video();
  CAPTURE(video.width, video.height);
  int white = 0, min_x = video.width, max_x = -1, min_y = video.height, max_y = -1;
  for (int y = 0; y < video.height; ++y) {
    for (int x = 0; x < video.width; ++x) {
      if (video.row(y)[x] == 0xFFFFFFFFu) {
        ++white;
        min_x = std::min(min_x, x);
        max_x = std::max(max_x, x);
        min_y = std::min(min_y, y);
        max_y = std::max(max_y, y);
      }
    }
  }
  CAPTURE(white, min_x, min_y, max_x, max_y);
  CHECK(white > 10000);
}

TEST_CASE("Jupiter Ace video and character RAM, and the RAM pack (local)", "[jupace][local]") {
  auto session = boot("Ace16K");
  run(*session, 60);
  auto& memory = bus(*session);
  // the character generator RAM can only be written: its reads float high
  memory.poke(0x2C00, 0xA5);
  CHECK(memory.peek(0x2C00) == 0xFF);
  CHECK(memory.peek(0x2800) == 0xFF);  // the front door reads back the same way
  // the video RAM is readable through both doors: the FORTH input buffer lives in it
  memory.poke(0x2400, 0x41);
  CHECK(memory.peek(0x2400) == 0x41);
  CHECK(memory.peek(0x2000) == 0x41);
  memory.poke(0x2001, 0x42);
  CHECK(memory.peek(0x2401) == 0x42);
  // the 1K of user RAM is mirrored over &C00
  memory.poke(0x3001, 0x5A);
  CHECK(memory.peek(0x3401) == 0x5A);
  CHECK(memory.peek(0x3801) == 0x5A);
  CHECK(memory.peek(0x3C01) == 0x5A);
  // the 16K pack is there and nothing above it
  memory.poke(0x7FFF, 0x99);
  CHECK(memory.peek(0x7FFF) == 0x99);
  CHECK(memory.peek(0x8000) == 0xFF);
  memory.poke(0x8000, 0x11);
  CHECK(memory.peek(0x8000) == 0xFF);
}

TEST_CASE("Jupiter Ace deterministic state replays the CPU and the ULA (local)", "[jupace][local]") {
  auto first = boot("Ace16K");
  auto second = boot("Ace16K");
  run(*first, 70);
  const auto state = first->save_state();
  type_line(*first, "6 7 * .");
  run(*first, 30);
  run(*second, 70);
  type_line(*second, "6 7 * .");
  run(*second, 30);
  CHECK(first->digest() == second->digest());
  second->load_state(state);
  type_line(*second, "6 7 * .");
  run(*second, 30);
  CHECK(first->digest() == second->digest());
  CHECK(first->save_state() == second->save_state());
}

TEST_CASE("Jupiter Ace state round-trips exactly (local)", "[jupace][local]") {
  auto session = boot("Ace32K");
  run(*session, 50);
  const auto state = session->save_state();
  type_line(*session, "6 7 * .");
  run(*session, 40);
  const auto digest = session->digest();
  session->load_state(state);
  type_line(*session, "6 7 * .");
  run(*session, 40);
  CHECK(session->digest() == digest);
}

TEST_CASE("Jupiter Ace keyboard: four rows as the machine has them", "[jupace]") {
  auto session = boot();
  const auto& controller = session->controller();
  const auto* osk = session->core().service<emu::OnScreenKeyboard>();
  REQUIRE(osk != nullptr);
  const auto rows = osk->keyboard_layout();
  REQUIRE(rows.size() == 4);
  CHECK(osk->keyboard_style().shape == "jupace");
  REQUIRE(rows[0].keys.size() == 10);
  CHECK(rows[0].keys.front().label == "1");
  CHECK(rows[0].keys[5].label == "6");  // the keys left to right, as on the machine, not in the matrix's order
  CHECK(rows[0].keys.back().label == "0");
  constexpr std::uint8_t kGraphics[8] = {0x02, 0x01, 0x03, 0x08, 0x0A, 0x09, 0x0B, 0x80}; // from the character RAM
  for (int key = 0; key < 8; ++key) {
    bool found = false;
    for (const auto& legend : rows[0].keys[static_cast<std::size_t>(key)].legends) {
      if (legend.place == emu::KeyLegend::Place::Middle) {
        CHECK(legend.graphic == kGraphics[key]);
        found = true;
      }
    }
    CHECK(found);
  }
  REQUIRE(rows[1].keys.size() == 10);
  CHECK(rows[1].keys.front().label == "Q");
  CHECK(rows[1].keys.back().label == "P");
  REQUIRE(rows[2].keys.size() == 10);
  CHECK(rows[2].keys.front().label == "A");
  CHECK(rows[2].keys.back().label == "ENTER");
  REQUIRE(rows[3].keys.size() == 10);
  CHECK(rows[3].keys.front().label == "SHIFT");
  CHECK(rows[3].keys[8].label == "SYMBOL SHIFT");
  CHECK(rows[3].keys.back().label == "SPACE");
  CHECK(rows[3].keys.back().width > 2.0f);
  // every key presses a control the controller has
  int keys = 0;
  for (const auto& row : rows) {
    for (const auto& key : row.keys) {
      CHECK(controller.find_button(key.control).has_value());
      ++keys;
    }
  }
  CHECK(keys == 40);
  CHECK(controller.find_button("Reset").has_value());
  CHECK(controller.find_button("Power").has_value());
  CHECK(controller.find_button("Play Tape").has_value());
}

TEST_CASE("Jupiter Ace LOAD reads a TOSEC tape through the ROM (local)", "[jupace][local]") {
  const auto path = kTosec / "Applications/[TAP]/DIVN (2007)(Lopes, Ricardo Fernandes)(PD)[3K]/"
                            "DIVN (2007)(Lopes, Ricardo Fernandes)(PD)[3K].tap";
  if (!std::filesystem::exists(path)) {
    SKIP("Local TOSEC Jupiter Ace tape is missing");
  }
  auto session = boot("Ace16K");
  run(*session, 60);
  const auto before = word_at(*session, 0x3C37);  // STKBOT, the end of the dictionary
  insert_tape(*session, path);
  type_line(*session, "load divn");
  press_tape_play(*session);
  auto& deck = *session->core().service<emu::TapeDeckStatus>();
  CHECK(deck.playing());
  int frames = 0;
  while (frames < 4000 && !screen_has(*session, "OK")) {
    run(*session, 10);
    frames += 10;
  }
  CAPTURE(frames);
  INFO(screen_text(*session));
  CHECK(screen_has(*session, "Dict: divn"));
  CHECK(screen_has(*session, "OK"));
  CHECK(word_at(*session, 0x3C37) > before);
}

TEST_CASE("Jupiter Ace SAVE records a Forth word and LOAD reads it on a fresh machine (local)",
          "[jupace][local]") {
  auto source = boot("Ace16K");
  run(*source, 60);

  auto* deck = source->core().service<emu::TapeDeckStatus>();
  auto* bay = source->core().service<emu::MediaBay>();
  REQUIRE(deck != nullptr);
  REQUIRE(bay != nullptr);
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  source->insert_media(deck->media_slot(), blank->image, "blank.csw");

  press_tape_control(*source, "Record Tape");
  CHECK(deck->tape_recording());
  type_line(*source, ": hi 42 . ;");
  run(*source, 30);
  type_line(*source, "SAVE hi");

  // The deck records until it's stopped; the ROM's SAVE of a short word takes a few seconds (its leaders, header
  // and data blocks), so give it ten.
  run(*source, 500);
  press_tape_control(*source, "Stop Tape");
  CHECK_FALSE(deck->tape_recording());

  const auto recorded = bay->written(deck->media_slot(), 0);
  REQUIRE(recorded.has_value());
  CHECK(recorded->extension == "csw");
  CHECK_FALSE(recorded->image.empty());

  auto target = boot("Ace16K");
  run(*target, 60);
  target->insert_media(deck->media_slot(), recorded->image, "hi.csw");
  type_line(*target, "LOAD hi");
  press_tape_play(*target);

  int frames = 0;
  while (frames < 4000 && !screen_has(*target, "OK")) {
    run(*target, 10);
    frames += 10;
  }
  CHECK(frames < 4000);
  INFO(screen_text(*target));
  CHECK(screen_has(*target, "OK"));

  type_line(*target, "hi");
  run(*target, 40);
  INFO(screen_text(*target));
  CHECK(screen_has(*target, "42"));
}

TEST_CASE("Jupiter Ace accelerated and real-time loads leave the same memory (local)", "[jupace][local]") {
  const auto path = kTosec / "Applications/[TAP]/DIVN (2007)(Lopes, Ricardo Fernandes)(PD)[3K]/"
                            "DIVN (2007)(Lopes, Ricardo Fernandes)(PD)[3K].tap";
  if (!std::filesystem::exists(path)) {
    SKIP("Local TOSEC Jupiter Ace tape is missing");
  }
  auto load = [&](bool accelerate) {
    auto session = boot("Ace16K", accelerate);
    run(*session, 60);
    insert_tape(*session, path);
    type_line(*session, "load divn");
    press_tape_play(*session);
    CHECK(session->core().service<emu::TapeDeckStatus>()->playing());
    int frames = 0;
    while (frames < (accelerate ? 4000 : 12000) && !screen_has(*session, "OK")) {
      run(*session, 10);
      frames += 10;
    }
    CAPTURE(accelerate);
    CAPTURE(frames);
    INFO(screen_text(*session));
    CHECK(screen_has(*session, "OK"));
    return loaded_memory(*session);
  };
  const auto fast = load(true);
  const auto real = load(false);
  std::string differences;
  int count = 0;
  for (std::size_t i = 0; i < fast.size() && i < real.size(); ++i) {
    if (fast[i] != real[i]) {
      const int address = i < 0x2000 ? static_cast<int>(0x2000 + i) : static_cast<int>(0x4000 + i - 0x2000);
      if (count < 20) {
        differences += " " + std::to_string(address) + ":" + std::to_string(fast[i]) + "/" + std::to_string(real[i]);
      }
      ++count;
    }
  }
  CAPTURE(count, differences);
  CHECK(count == 0);
}

TEST_CASE("Jupiter Ace BLOAD loads a bytes file from a TOSEC tape (local)", "[jupace][local]") {
  const auto path = kTosec / "Compilations/Games/[TAP]/Five Compact Games (1983)(Remsoft)(GB)[3K]/"
                            "Five Compact Games (1983)(Remsoft)(GB)[3K].tap";
  if (!std::filesystem::exists(path)) {
    SKIP("Local TOSEC Jupiter Ace tape is missing");
  }
  // the tape's SCREEN file: the 768 bytes after the block whose header names it
  const auto image = read_file(path);
  std::vector<std::uint8_t> screen_file;
  for (std::size_t pos = 0; pos + 2 <= image.size();) {
    const auto length = static_cast<std::size_t>(image[pos] | (image[pos + 1] << 8));
    pos += 2;
    if (pos + length > image.size()) {
      break;
    }
    const auto payload = std::span(image).subspan(pos, length);
    pos += length;
    if (length == 0x1A && std::string(payload.begin() + 1, payload.begin() + 11).starts_with("SCREEN")) {
      const auto next = static_cast<std::size_t>(image[pos] | (image[pos + 1] << 8));
      // a data block carries the checksum byte after its payload
      screen_file = std::vector<std::uint8_t>(image.begin() + static_cast<std::ptrdiff_t>(pos + 2),
                                              image.begin() + static_cast<std::ptrdiff_t>(pos + 2 + next - 1));
      break;
    }
  }
  REQUIRE(screen_file.size() == 768);

  auto session = boot("Ace16K");
  run(*session, 60);
  insert_tape(*session, path);
  const auto before = screen_text(*session);
  type_line(*session, "0 0 bload SCREEN");
  press_tape_play(*session);
  int frames = 0;
  while (frames < 8000 && !screen_has(*session, "OK")) {
    run(*session, 10);
    frames += 10;
  }
  CAPTURE(frames);
  INFO(screen_text(*session));
  CHECK(frames < 8000);
  CHECK(screen_text(*session) != before);
  // the file landed at &2000, the video RAM's front door: the screen is the file's, less the rows the ROM's
  // "OK" was printed over afterwards
  auto& memory = bus(*session);
  int matching = 0;
  for (int i = 4 * 32; i < 768; ++i) {
    matching += memory.peek(0x2000 + i) == screen_file[static_cast<std::size_t>(i)];
  }
  // one character of the file's picture is under the ROM's cursor afterwards
  CHECK(matching >= 630);
  const auto video = session->core().video();
  int white = 0;
  for (int y = 0; y < video.height; ++y) {
    white += static_cast<int>(std::ranges::count(video.row(y), 0xFFFFFFFFu));
  }
  CHECK(white > 1000);
}

TEST_CASE("Jupiter Ace loads a game from a .ace snapshot and shows its picture (local)", "[jupace][local]") {
  const auto path = kTosec / "Compilations/Games/[ACE]/Fish + Flutterer (1983)(Jupiter Cantab)(GB)(File 2 of 2)"
                            "[flutterer][3K]/"
                            "Fish + Flutterer (1983)(Jupiter Cantab)(GB)(File 2 of 2)[flutterer][3K].ace";
  if (!std::filesystem::exists(path)) {
    SKIP("Local TOSEC Jupiter Ace snapshot is missing");
  }
  auto session = boot("Ace16K");
  run(*session, 60);
  insert_snapshot(*session, read_file(path), path.filename().string());
  // the image lands on a booted machine: MAME's quickload waits a second first
  run(*session, 30);
  CHECK_FALSE(screen_has(*session, "flutterer"));
  run(*session, 90);
  INFO(screen_text(*session));
  CHECK(screen_has(*session, "load flutterer"));
  CHECK(screen_has(*session, "Dict: flutterer"));
  const auto video = session->core().video();
  int white = 0;
  for (int y = 0; y < video.height; ++y) {
    white += static_cast<int>(std::ranges::count(video.row(y), 0xFFFFFFFFu));
  }
  CHECK(white > 200);
  // the snapshot's "go" in the input buffer starts the game
  key(*session, "Key Enter");
  run(*session, 120);
  CHECK_FALSE(screen_has(*session, "load flutterer"));  // the game cleared the screen
}

TEST_CASE("A .ace snapshot is refused on the 3K machine (local)", "[jupace][local]") {
  const auto path = kTosec / "Compilations/Games/[ACE]/Fish + Flutterer (1983)(Jupiter Cantab)(GB)(File 2 of 2)"
                            "[flutterer][3K]/"
                            "Fish + Flutterer (1983)(Jupiter Cantab)(GB)(File 2 of 2)[flutterer][3K].ace";
  if (!std::filesystem::exists(path)) {
    SKIP("Local TOSEC Jupiter Ace snapshot is missing");
  }
  auto session = boot("Ace");
  CHECK_THROWS_AS(insert_snapshot(*session, read_file(path), "game.ace"), std::runtime_error);
}

TEST_CASE("Jupiter Ace speech add-on is off by default and fits when asked (local)", "[jupace][local]") {
  auto plain = boot("Ace16K");
  run(*plain, 10);
  // port &43 answers &FF with no speech board fitted
  CHECK(session_read_port(*plain, 0x43) == 0xFF);
  const auto* factory = cores::find_core("jupace");
  static host::FirmwareManager firmware(kLocal / "firmware", {});
  const auto declarations = factory->firmware();
  if (!firmware.resolve(declarations[2]).found()) {
    SKIP("Local SP0256-AL2 ROM is missing");
  }
  auto speech = boot("Ace16K", true, true);
  run(*speech, 10);
  // port &43's bit 0 is SBY: high while the chip is not talking
  CHECK((session_read_port(*speech, 0x43) & 0x01) != 0);
  CHECK(bus(*speech).peek(0x2000) == 0x20);  // the machine boots with the speech board as without it
}

TEST_CASE("Jupiter Ace LOAD reads a TOSEC WAV recording (local)", "[jupace][local]") {
  const auto path = kTosec / "Applications/[WAV]/DIVN (2007)(Lopes, Ricardo Fernandes)(PD)[3K]/"
                            "DIVN (2007)(Lopes, Ricardo Fernandes)(PD)[3K].wav";
  if (!std::filesystem::exists(path)) {
    SKIP("Local TOSEC Jupiter Ace recording is missing");
  }
  auto session = boot("Ace16K");
  run(*session, 60);
  const auto before = word_at(*session, 0x3C37);
  check_wav_tape(*session, path);
  CHECK(word_at(*session, 0x3C37) > before);
}

TEST_CASE("Jupiter Ace BEEP makes the speaker sound (local)", "[jupace][local]") {
  auto session = boot("Ace16K");
  run(*session, 60);
  type_line(*session, "100 10 beep");
  long peak = 0;
  for (int i = 0; i < 80; ++i) {
    run(*session, 1);
    for (const std::int16_t sample : session->core().audio().samples) {
      peak = std::max<long>(peak, std::abs(static_cast<long>(sample)));
    }
  }
  CAPTURE(peak);
  CHECK(peak > 500);  // the speaker's steps, band-limited
}

TEST_CASE("Jupiter Ace tape panel: the files on a .tap are listed (local)", "[jupace][local]") {
  const auto path = kTosec / "Applications/[TAP]/DIVN (2007)(Lopes, Ricardo Fernandes)(PD)[3K]/"
                            "DIVN (2007)(Lopes, Ricardo Fernandes)(PD)[3K].tap";
  if (!std::filesystem::exists(path)) {
    SKIP("Local TOSEC Jupiter Ace tape is missing");
  }
  auto session = boot("Ace16K");
  run(*session, 10);
  insert_tape(*session, path);
  auto* deck = session->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  CHECK(deck->loaded());
  const auto blocks = deck->block_details();
  REQUIRE(blocks.size() >= 2);
  CHECK(blocks[0].starts_program);
  CHECK(blocks[0].title == "Program: divn");
  CHECK(blocks[0].program_name == "divn");
  CHECK_FALSE(blocks[1].starts_program);
  CHECK(blocks[1].program_name == "divn");
  CHECK(blocks[1].title.starts_with("Data,"));
  CHECK(deck->loader().starts_with("ROM loader"));
  // the blocks() descriptions name the format's block
  CHECK(deck->blocks().size() == blocks.size());
}
