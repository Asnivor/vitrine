// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Philips VG-5000 core: every model boots its BASIC (local firmware), takes typing, and replays
// deterministically; states round-trip. The local firmware and TOSEC media make the tests skip when absent.

#include "cores/registry.h"
#include "cores/vg5000/machine.h"
#include "cores/vg5000/tape.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace vitrine;

std::filesystem::path firmware_dir() {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / "firmware" / "vg5000";
}

bool have_roms() { return std::filesystem::exists(firmware_dir() / "vg5k_vg5k11.bin"); }

host::SessionOptions options() {
  const auto* f = cores::find_core("vg5000");
  static host::FirmwareManager fw(firmware_dir(), std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  return o;
}

std::unique_ptr<host::Session> boot(const std::string& model = "Basic11", const std::string& ram = "24K",
                                    bool accelerate = true, int tape_volume = 0) {
  const auto* f = cores::find_core("vg5000");
  REQUIRE(f != nullptr);
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  sync.set("ram", ram);
  sync.set("accelerate_loaders", accelerate);
  emu::SettingsValues settings(f->settings_schema());
  settings.set("tape_volume", tape_volume);
  return std::make_unique<host::Session>(*f, sync, settings, options());
}

void run(host::Session& session, int frames, bool render = true) {
  const auto idle = session.make_input();
  emu::RunFlags flags;
  flags.render_video = render;
  flags.render_audio = render;
  for (int i = 0; i < frames; ++i) {
    session.run_frame(idle, flags);
  }
}

// The 16K video RAM as the EF9345 sees it.
std::vector<std::uint8_t> video_ram(host::Session& session) {
  auto* memory = session.core().service<emu::MemoryDomains>();
  REQUIRE(memory != nullptr);
  auto* vram = memory->find("Video RAM");
  REQUIRE(vram != nullptr);
  std::vector<std::uint8_t> out(static_cast<std::size_t>(vram->size()));
  for (std::size_t i = 0; i < out.size(); ++i) {
    out[i] = vram->peek(i);
  }
  return out;
}

int lit_pixels(host::Session& session) {
  const auto v = session.core().video();
  const auto backdrop = v.row(0)[0];
  int n = 0;
  for (int y = 0; y < v.height; ++y) {
    for (const auto p : v.row(y)) {
      n += p != backdrop;
    }
  }
  return n;
}


// Presses keys together for a few frames.
void press(host::Session& session, std::initializer_list<std::string> names, int frames = 4) {
  auto input = session.make_input();
  for (const auto& name : names) {
    const auto button = session.controller().find_button(name);
    REQUIRE(button.has_value());
    input.set_pressed(*button, true);
  }
  emu::RunFlags plain;
  plain.render_video = false;
  plain.render_audio = false;
  for (int i = 0; i < frames; ++i) {
    session.run_frame(input, plain);
  }
  for (int i = 0; i < 4; ++i) {
    session.run_frame(session.make_input(), plain);
  }
}

void type_text(host::Session& session, const std::string& text) {
  for (const char c : text) {
    if (c == ' ') {
      press(session, {"Key Space"});
    } else if (c == '\n') {
      press(session, {"Key Return"});
    } else if (c == '*') {
      press(session, {"Key Shift", "Key Colon"});
    } else if (c == '"') {
      press(session, {"Key Shift", "Key 3"}); // (the VG5000's " is on the 3)
    } else {
      press(session, {std::string("Key ") + c});
    }
  }
}

// Whether the 16x40 screen's character plane holds `text` (the bytes are the ASCII codes).
bool screen_has(host::Session& session, const std::string& text) {
  auto vram = video_ram(session);
  std::vector<std::uint8_t> needle(text.begin(), text.end());
  for (std::size_t i = 0; i + needle.size() <= vram.size(); ++i) {
    if (std::equal(needle.begin(), needle.end(), vram.begin() + static_cast<std::ptrdiff_t>(i))) {
      return true;
    }
  }
  return false;
}

std::filesystem::path local() {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local";
}

std::filesystem::path k7_application() {
  return local() / "vg5000" / "tosec-2025" / "Philips" / "VG 5000" / "Applications" /
         "Affichage des Polices EF9345 (2006-04-11)(Daniel Coulom)" /
         "Affichage des Polices EF9345 (2006-04-11)(Daniel Coulom).k7";
}

std::filesystem::path k7_game() {
  return local() / "vg5000" / "tosec-2025" / "Philips" / "VG 5000" / "Games" / "[K7]" /
         "Space Invaders (1985)(Carl Hervier)" / "Space Invaders (1985)(Carl Hervier).k7";
}

std::filesystem::path wav_game() {
  return local() / "vg5000" / "tosec-2025" / "Philips" / "VG 5000" / "Games" / "[WAV]" /
         "ROBIX for VG5000 (2022-10-06)(Possamai, Christophe)" /
         "ROBIX for VG5000 (2022-10-06)(Possamai, Christophe).wav";
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// Types CLOAD and waits for the ROM to play the tape and stop at its end. Returns the frames the load took,
// or -1 if the tape never stopped, and copies the RAM and video RAM at that moment.
int cload(host::Session& session, const std::filesystem::path& tape, int limit,
          std::vector<std::uint8_t>* ram_out = nullptr, std::vector<std::uint8_t>* vram_out = nullptr) {
  session.insert_media(0, read_file(tape), tape.filename().string());
  type_text(session, "CLOAD\n");
  auto* deck = session.core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  bool started = false;
  const int begin = static_cast<int>(session.core().counters().frame);
  emu::RunFlags plain;
  plain.render_video = false;
  plain.render_audio = false;
  for (int i = 0; i < limit; ++i) {
    session.run_frame(session.make_input(), plain);
    if (deck->playing()) {
      started = true;
    } else if (started) {
      const int frames = static_cast<int>(session.core().counters().frame) - begin;
      if (ram_out != nullptr || vram_out != nullptr) {
        auto* memory = session.core().service<emu::MemoryDomains>();
        REQUIRE(memory != nullptr);
        if (ram_out != nullptr) {
          auto* domain = memory->find("RAM");
          REQUIRE(domain != nullptr);
          ram_out->resize(static_cast<std::size_t>(domain->size()));
          for (std::size_t a = 0; a < ram_out->size(); ++a) {
            (*ram_out)[a] = domain->peek(a);
          }
        }
        if (vram_out != nullptr) {
          *vram_out = video_ram(session);
        }
      }
      return frames;
    }
  }
  return -1;
}

std::uint32_t pixel(host::Session& session, int x, int y) {
  return session.core().video().row(y)[static_cast<std::size_t>(x)] & 0x00FFFFFFu;
}

} // namespace

TEST_CASE("VG5000: every model boots to BASIC (local)", "[vg5000][local]") {
  if (!have_roms()) {
    SKIP("The VG-5000 firmware is not in tests/data/local/firmware/vg5000");
  }
  for (const char* model : {"Basic11", "Basic10"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      run(*session, 120);
      CHECK(session->core().counters().frame == 120);
      CHECK(lit_pixels(*session) > 100);
    }
  }
}


TEST_CASE("VG5000: the prompt answers a typed line on every model (local)", "[vg5000][local]") {
  if (!have_roms()) {
    SKIP("The VG-5000 firmware is not in tests/data/local/firmware/vg5000");
  }
  for (const char* model : {"Basic11", "Basic10"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      run(*session, 120);
      CHECK(screen_has(*session, "Ok!"));
      type_text(*session, "PRINT 6*7\n");
      run(*session, 40, false);
      CHECK(screen_has(*session, "42"));
    }
  }
}

TEST_CASE("VG5000: LPRINT goes to the printer (local)", "[vg5000][local]") {
  if (!have_roms()) {
    SKIP("The VG-5000 firmware is not in tests/data/local/firmware/vg5000");
  }
  auto session = boot("Basic11");
  run(*session, 120);
  type_text(*session, "LPRINT 6*7");
  auto* printer = session->core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  auto input = session->make_input();
  input.set_pressed(*session->controller().find_button("Key Return"), true);
  std::string printed;
  for (int frame = 0; frame < 60; ++frame) {
    session->run_frame(frame < 4 ? input : session->make_input());
    printed.append(printer->printed().begin(), printer->printed().end());
  }
  CHECK(printed.find("42") != std::string::npos);
}

TEST_CASE("VG5000: RAM expansion options boot (local)", "[vg5000][local]") {
  if (!have_roms()) {
    SKIP("The VG-5000 firmware is not in tests/data/local/firmware/vg5000");
  }
  for (const char* ram : {"24K", "40K", "56K"}) {
    DYNAMIC_SECTION(ram) {
      auto session = boot("Basic11", ram);
      run(*session, 60);
      CHECK(session->core().counters().frame == 60);
      auto* memory = session->core().service<emu::MemoryDomains>();
      REQUIRE(memory != nullptr);
      auto* bus = memory->find("System Bus");
      REQUIRE(bus != nullptr);
      // The expansion RAM is read/write where fitted.
      bus->poke(0x8000, 0x5A);
      const bool fitted = std::string(ram) != "24K";
      CHECK((bus->peek(0x8000) == 0x5A) == fitted);
      if (std::string(ram) == "56K") {
        bus->poke(0xFFFF, 0xA5);
        CHECK(bus->peek(0xFFFF) == 0xA5);
      }
    }
  }
}


TEST_CASE("VG5000: CLOAD loads a TOSEC .k7 through the ROM and the game shows its title (local)", "[vg5000][local]") {
  if (!have_roms() || !std::filesystem::exists(k7_game())) {
    SKIP("The VG-5000 firmware or TOSEC tapes are not in tests/data/local");
  }
  auto session = boot();
  run(*session, 120);
  const int frames = cload(*session, k7_game(), 1500);
  REQUIRE(frames > 0);
  run(*session, 120);  // the program starts and draws its title screen
  CHECK(screen_has(*session, "COPYRIGHT 1985"));
  // The EF9345's border is yellow and the game's screen green; the picture is the active 492 x 270 pixels.
  CHECK(session->core().video().width == 492);
  CHECK(session->core().video().height == 270);
  CHECK(pixel(*session, 0, 0) == 0xFFFF00u);
  CHECK(pixel(*session, 10, 10) == 0xFFFF00u);
  CHECK(pixel(*session, 246, 135) == 0x00FF00u);
}

TEST_CASE("VG5000: accelerated loading gives the same memory as real time (local)", "[vg5000][local]") {
  if (!have_roms() || !std::filesystem::exists(k7_application())) {
    SKIP("The VG-5000 firmware or TOSEC tapes are not in tests/data/local");
  }
  auto fast = boot("Basic11", "24K", true);
  run(*fast, 120);
  std::vector<std::uint8_t> fast_ram, fast_vram;
  const int fast_frames = cload(*fast, k7_application(), 1500, &fast_ram, &fast_vram);
  REQUIRE(fast_frames > 0);

  auto real = boot("Basic11", "24K", false);
  run(*real, 120);
  std::vector<std::uint8_t> real_ram, real_vram;
  const int real_frames = cload(*real, k7_application(), 2500, &real_ram, &real_vram);
  REQUIRE(real_frames > 0);

  CHECK(fast_ram == real_ram);
  CHECK(fast_vram == real_vram);
  CHECK(fast_frames < real_frames);
}

TEST_CASE("VG5000: Play and Stop Tape drive the deck, and the ROM's relay starts it (local)", "[vg5000][local]") {
  if (!have_roms() || !std::filesystem::exists(k7_application())) {
    SKIP("The VG-5000 firmware or TOSEC tapes are not in tests/data/local");
  }
  auto session = boot();
  run(*session, 120);
  auto* deck = session->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  session->insert_media(0, read_file(k7_application()), k7_application().filename().string());
  CHECK(deck->loaded());
  CHECK(deck->blocks().size() >= 2);
  CHECK_FALSE(deck->playing());
  press(*session, {"Play Tape"});
  CHECK(deck->playing());
  press(*session, {"Stop Tape"});
  CHECK_FALSE(deck->playing());
  // CLOAD starts the tape itself through the cassette relay on port &AF bit 1.
  type_text(*session, "CLOAD\n");
  bool started = false;
  emu::RunFlags plain;
  plain.render_video = false;
  plain.render_audio = false;
  for (int i = 0; i < 120 && !started; ++i) {
    session->run_frame(session->make_input(), plain);
    started = deck->playing();
  }
  CHECK(started);
}

TEST_CASE("VG5000: a BASIC SAVE to a blank tape loads back on a fresh machine (local)", "[vg5000][tape][local]") {
  if (!have_roms()) {
    SKIP("The VG-5000 firmware is not in tests/data/local");
  }

  auto session = boot("Basic11", "24K", false);
  run(*session, 120);
  type_text(*session, "10 PRINT 42\n");
  run(*session, 120);

  auto* deck = session->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  session->insert_media(0, blank->image, "blank." + blank->extension);

  press(*session, {"Record Tape"});
  type_text(*session, "CSAVE\"T\"\n");
  press(*session, {"Key Return"});

  bool save_started = false;
  for (int frame = 0; frame < 4000; ++frame) {
    run(*session, 1);
    if (deck->tape_recording()) {
      save_started = true;
    }
    if (save_started && !deck->tape_recording()) {
      break;
    }
  }
  REQUIRE(save_started);
  press(*session, {"Stop Tape"});

  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const auto written = bay->written(0, 0);
  REQUIRE(written.has_value());

  auto fresh = boot("Basic11", "24K", false);
  run(*fresh, 120);
  fresh->insert_media(0, written->image, "saved." + written->extension);
  auto* fresh_deck = fresh->core().service<emu::TapeDeckStatus>();
  REQUIRE(fresh_deck != nullptr);
  type_text(*fresh, "CLOAD\"T\"\n");
  press(*fresh, {"Play Tape"});

  bool load_started = false;
  bool load_finished = false;
  for (int frame = 0; frame < 4000; ++frame) {
    run(*fresh, 1);
    if (fresh_deck->playing()) {
      load_started = true;
    }
    if (load_started && !fresh_deck->playing()) {
      load_finished = true;
      break;
    }
  }
  press(*fresh, {"Stop Tape"});
  CHECK(load_finished);
  type_text(*fresh, "RUN\n");
  run(*fresh, 120);
  const auto text_ram = video_ram(*fresh);
  std::string text;
  text.reserve(text_ram.size());
  for (const auto c : text_ram) {
    text.push_back(c >= 0x20 && c < 0x7F ? static_cast<char>(c) : '.');
  }
  INFO(text);
  CHECK(screen_has(*fresh, "42"));
}

TEST_CASE("VG5000: the tape slot reads WAV and CSW recordings (local)", "[vg5000][local]") {
  if (!have_roms() || !std::filesystem::exists(wav_game())) {
    SKIP("The VG-5000 firmware or TOSEC tapes are not in tests/data/local");
  }
  auto session = boot();
  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const auto wav = read_file(wav_game());
  REQUIRE_FALSE(wav.empty());
  const auto index = bay->add(0, wav, wav_game().filename().string());
  REQUIRE(bay->queue(0).size() == index + 1);
  auto* deck = session->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  CHECK(deck->loaded());
  CHECK(deck->length_seconds() > 1.0);
  // A CSW written from the .k7 signal is accepted too.
  const auto k7 = read_file(k7_application());
  const auto blocks = cores::vg5000::read_k7(k7, "test.k7");
  const auto csw = vitrine::devices::write_csw(blocks);
  const auto csw_index = bay->add(0, csw, "test.csw");
  CHECK(csw_index == index + 1);
  CHECK(bay->queue(0).size() == index + 2);
  bay->select(0, csw_index);
  CHECK(deck->loaded());
  CHECK(deck->blocks().size() >= 1);
  CHECK(deck->length_seconds() > 1.0);
}

TEST_CASE("VG5000: 600 frames give 12 seconds of audio", "[vg5000][local]") {
  if (!have_roms()) {
    SKIP("The VG-5000 firmware is not in tests/data/local/firmware/vg5000");
  }
  auto session = boot();
  {
    const auto idle = session->make_input();
    emu::RunFlags flags;
    flags.render_video = false;
    for (int i = 0; i < 600; ++i) {
      session->run_frame(idle, flags);
    }
  }
  // 50 frames a second at 48 kHz: 960 samples a frame, 576,000 in 600 frames.
  CHECK(session->core().audio().frames() == 960);
  CHECK(static_cast<std::uint64_t>(session->core().audio().frames()) * 600 == 576'000);
}

TEST_CASE("VG5000: cassette monitor audio follows the cosmetic setting", "[vg5000]") {
  devices::TapeBlock wave;
  for (int i = 0; i < 100; ++i) {
    wave.add_period(278, (i & 1) != 0);
  }

  const auto energy = [&](int tape_volume) {
    cores::vg5000::Config config;
    config.rom.assign(0x4000, 0);
    config.charset.assign(0x2000, 0);
    config.tape_volume = tape_volume;
    cores::vg5000::Machine machine(std::move(config));
    machine.deck().load({wave});
    machine.deck().play();
    std::int64_t out = 0;
    for (int frame = 0; frame < 4; ++frame) {
      machine.execute_frame(false);
      for (const std::int16_t sample : machine.end_audio_frame()) {
        out += std::abs(static_cast<int>(sample));
      }
    }
    return out;
  };

  CHECK(energy(0) == 0);
  CHECK(energy(100) > 0);
}

TEST_CASE("VG5000: cassette monitor setting does not enter machine state (local)", "[vg5000][local]") {
  if (!have_roms()) {
    SKIP("The VG-5000 firmware is not in tests/data/local/firmware/vg5000");
  }
  auto off = boot("Basic11", "24K", true, 0);
  auto on = boot("Basic11", "24K", true, 100);
  run(*off, 20);
  run(*on, 20);
  CHECK(off->save_state() == on->save_state());
}

TEST_CASE("VG5000: a run is deterministic and a state replays", "[vg5000][local]") {
  if (!have_roms()) {
    SKIP("The VG-5000 firmware is not in tests/data/local/firmware/vg5000");
  }
  auto a = boot();
  run(*a, 80);
  const auto state = a->save_state();
  run(*a, 80);
  const auto expected = a->digest();

  auto b = boot();
  run(*b, 160);
  CHECK(b->digest() == expected);

  auto c = boot();
  c->load_state(state);
  run(*c, 80);
  CHECK(c->digest() == expected);
}
