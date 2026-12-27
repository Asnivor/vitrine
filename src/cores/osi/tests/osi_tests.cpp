// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/osi/video.h"
#include "cores/osi/firmware.h"
#include "cores/registry.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

std::unique_ptr<host::Session> boot(const std::string& model,
                                    std::vector<std::pair<std::string, std::string>> extra = {}) {
  const auto* factory = cores::find_core("osi");
  REQUIRE(factory != nullptr);
  static host::FirmwareManager firmware(kLocal / "firmware", {});
  host::SessionOptions options;
  options.firmware = firmware.provider(factory->firmware());
  emu::SettingsValues sync(factory->sync_schema());
  sync.set("model", model);
  for (const auto& [key, value] : factory->model_sync_defaults(model)) {
    sync.set(key, value);
  }
  for (const auto& [key, value] : extra) {
    if (key == "tape_output") {
      continue;
    }
    sync.set_from_string(key, value);
  }
  emu::SettingsValues settings(factory->settings_schema());
  for (const auto& [key, value] : extra) {
    if (key == "tape_output") {
      settings.set_from_string(key, value);
    }
  }
  try {
    return std::make_unique<host::Session>(*factory, sync, settings, options);
  } catch (const std::runtime_error& e) {
    if (std::string_view(e.what()).starts_with("The Ohio Scientific core needs")) {
      SKIP(e.what());
    }
    throw;
  }
}

void run(host::Session& session, int frames, emu::RunFlags flags = {false, true}) {
  const auto input = session.make_input();
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input, flags);
  }
}

void button(host::Session& session, std::string_view name, int hold = 4, int release = 4) {
  auto input = session.make_input();
  const auto index = session.controller().find_button(name);
  REQUIRE(index.has_value());
  input.set_pressed(*index, true);
  for (int frame = 0; frame < hold; ++frame) {
    session.run_frame(input);
  }
  input.set_pressed(*index, false);
  for (int frame = 0; frame < release; ++frame) {
    session.run_frame(input);
  }
}

void shifted_button(host::Session& session, std::string_view name, int hold = 4, int release = 4) {
  auto input = session.make_input();
  const auto shift = session.controller().find_button("Key Left Shift");
  const auto index = session.controller().find_button(name);
  REQUIRE(shift.has_value());
  REQUIRE(index.has_value());
  input.set_pressed(*shift, true);
  for (int frame = 0; frame < 2; ++frame) {
    session.run_frame(input);
  }
  input.set_pressed(*index, true);
  for (int frame = 0; frame < hold; ++frame) {
    session.run_frame(input);
  }
  input.set_pressed(*index, false);
  input.set_pressed(*shift, false);
  for (int frame = 0; frame < release; ++frame) {
    session.run_frame(input);
  }
}

void type(host::Session& session, std::string_view text) {
  for (const char c : text) {
    if (c == ' ') {
      button(session, "Key Space");
    } else if (c == '*') {
      shifted_button(session, "Key Colon");
    } else if (c == '"') {
      shifted_button(session, "Key 2");
    } else if (c == '!') {
      shifted_button(session, "Key 1");
    } else if (c == '=') {
      shifted_button(session, "Key Minus");
    } else if (c == '+') {
      shifted_button(session, "Key Semicolon");
    } else if (c == '-') {
      button(session, "Key Minus");
    } else if (c == '.') {
      button(session, "Key Period");
    } else if (c == ',') {
      button(session, "Key Comma");
    } else if (c == '/') {
      button(session, "Key Slash");
    } else if (c == ':') {
      button(session, "Key Colon");
    } else if (c == ';') {
      button(session, "Key Semicolon");
    } else {
      button(session, std::string("Key ") + static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    }
  }
}

void press_return(host::Session& session) { button(session, "Key Return"); }

void shift_lock(host::Session& session) { button(session, "Key Shift Lock"); }

std::string screen_text(host::Session& session, int columns = 0) {
  auto* domains = session.core().service<emu::MemoryDomains>();
  auto* video = domains->find("Video RAM");
  REQUIRE(video != nullptr);
  const auto& model = session.sync_settings().get_string("model");
  if (columns == 0) {
    columns = model == "UK101" ? 64 : 32;
  }
  std::string text;
  for (int row = 0; row < 1024 / columns; ++row) {
    for (int col = 0; col < columns; ++col) {
      const auto code = video->peek(static_cast<std::uint64_t>(row * columns + col));
      text.push_back(code >= 32 && code < 127 ? static_cast<char>(code) : ' ');
    }
    text.push_back('\n');
  }
  return text;
}

bool screen_has(host::Session& session, std::string_view words, int columns = 0) {
  return screen_text(session, columns).find(words) != std::string::npos;
}

} // namespace

TEST_CASE("OSI models boot to their monitor prompt (local)", "[osi]") {
  for (const std::string model : {"Superboard II", "Challenger 1P", "UK101"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      run(*session, 180);
      const auto text = screen_text(*session);
      INFO(text);
      if (model == "UK101") {
        CHECK((text.find("Monitor") != std::string::npos || text.find("(C)old") != std::string::npos ||
               text.find("Select") != std::string::npos));
      } else {
        CHECK(text.find("C/W/M") != std::string::npos);
      }
    }
  }
}

TEST_CASE("OSI BASIC answers PRINT 6*7 on every model (local)", "[osi][osibasic]") {
  for (const std::string model : {"Superboard II", "Challenger 1P", "UK101"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      run(*session, 180);
      shift_lock(*session);
      type(*session, "C");
      press_return(*session);
      run(*session, 150);
      INFO(screen_text(*session));
      press_return(*session); // MEMORY SIZE? default
      run(*session, 90);
      press_return(*session); // TERMINAL WIDTH? default
      run(*session, 120);
      type(*session, "PRINT 6*7");
      press_return(*session);
      run(*session, 30);
      const auto text = screen_text(*session);
      INFO(text);
      REQUIRE(text.find("42") != std::string::npos);
    }
  }
}

#include "cores/osi/cassette.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <cstdio>
#include <fstream>
#include <iterator>

namespace {

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    return {};
  }
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

} // namespace

TEST_CASE("OSI KCS .lod waveform carries its bytes both ways", "[osi]") {
  const std::string text = ".0200/A9 00\rFF\r.0200G\r";
  const std::vector<std::uint8_t> bytes(text.begin(), text.end());
  const auto blocks = cores::osi::read_lod(bytes, "test");
  CHECK(cores::osi::decode_lod(blocks) == bytes);
  const auto wav = cores::osi::write_wav(blocks);
  const auto reread = devices::read_wav(wav);
  CHECK(cores::osi::decode_lod(reread) == bytes);
}

TEST_CASE("OSI monitor L loads a TOSEC .lod (local)", "[osi][ositape]") {
  const auto path = kLocal / "osi/tosec/Ohio Scientific/Challenger 1P/Games/Cross Chase (2020-04-02)(Caruso, "
                             "Fabrizio)[8K][tiny]/Cross Chase (2020-04-02)(Caruso, Fabrizio)[8K][tiny].lod";
  auto bytes = read_file(path);
  if (bytes.empty()) {
    SKIP("No local OSI TOSEC .lod");
  }
  auto session = boot("Challenger 1P");
  run(*session, 180);
  shift_lock(*session);
  session->insert_media(0, std::move(bytes), path.filename().string());
  button(*session, "Key M");
  run(*session, 30);
  button(*session, "Key L");
  run(*session, 5);
  button(*session, "Play Tape", 4, 2);
  const auto idle = session->make_input();
  int frames = 0;
  for (; frames < 3000; ++frames) {
    session->run_frame(idle, {false, false});
    if (frames > 60 && (frames % 30) == 0 && screen_has(*session, "CROSS CHASE")) {
      break;
    }
  }
  INFO("frames used " << frames);
  run(*session, 60);
  const auto text = screen_text(*session);
  INFO(text);
  CHECK(text.find("CROSS") != std::string::npos);
}

namespace {

void boot_basic(host::Session& session) {
  run(session, 180);
  shift_lock(session);
  type(session, "C");
  press_return(session);
  run(session, 150);
  press_return(session);
  run(session, 90);
  press_return(session);
  run(session, 120);
}

} // namespace

TEST_CASE("OSI BASIC SAVE/LIST records a tape that LOADs and RUNs (local)", "[osi][osirecord]") {
  auto writer = boot("Challenger 1P");
  boot_basic(*writer);
  type(*writer, "10 PRINT 6*7");
  press_return(*writer);
  run(*writer, 30);
  auto* tape = writer->core().service<emu::TapeDeckStatus>();
  auto blank = tape->blank_tape();
  REQUIRE(blank);
  writer->insert_media(0, blank->image, std::string("blank.") + blank->extension);
  button(*writer, "Record Tape");
  type(*writer, "SAVE");
  press_return(*writer);
  run(*writer, 60);
  type(*writer, "LIST");
  press_return(*writer);
  run(*writer, 500);
  button(*writer, "Stop Tape");
  const auto written = writer->written_media();
  REQUIRE(written.size() == 1);
  CHECK(written.front().extension == "wav");
  REQUIRE(written.front().image.size() > 1000);
  const auto blocks = devices::read_wav(written.front().image);
  const auto text = cores::osi::decode_lod(blocks);
  const std::string tape_text(text.begin(), text.end());
  INFO("tape text: [" << tape_text << "]");
  CHECK(tape_text.find("10 PRINT 6*7") != std::string::npos);

  // The same recording written as the .lod text the ACIA carried.
  const auto* factory = cores::find_core("osi");
  emu::SettingsValues lod_settings(factory->settings_schema());
  lod_settings.set("tape_output", "lod");
  writer->put_settings(lod_settings);
  const auto written_lod = writer->written_media();
  REQUIRE(written_lod.size() == 1);
  CHECK(written_lod.front().extension == "lod");
  const std::string lod_text(written_lod.front().image.begin(), written_lod.front().image.end());
  CHECK(lod_text.find("10 PRINT 6*7") != std::string::npos);

  const auto load_and_run = [](std::vector<std::uint8_t> image, const std::string& name) {
    auto reader = boot("Challenger 1P");
    boot_basic(*reader);
    reader->insert_media(0, std::move(image), name);
    type(*reader, "LOAD");
    press_return(*reader);
    run(*reader, 10);
    button(*reader, "Play Tape", 4, 2);
    const auto idle = reader->make_input();
    bool loaded = false;
    for (int frame = 0; frame < 600; ++frame) {
      reader->run_frame(idle, {false, false});
      if (frame > 30 && screen_has(*reader, "10 PRINT 6*7")) {
        loaded = true;
        break;
      }
    }
    INFO("reader screen after load:\n" << screen_text(*reader));
    REQUIRE(loaded);
    run(*reader, 40);
    button(*reader, "Key Space"); // back to the keyboard from the ACIA input
    press_return(*reader);
    run(*reader, 20);
    type(*reader, "RUN");
    press_return(*reader);
    run(*reader, 60);
    const auto screen = screen_text(*reader);
    INFO("reader screen after RUN:\n" << screen);
    CHECK(screen.find("42") != std::string::npos);
  };
  load_and_run(written.front().image, "readback.wav");
  load_and_run(written_lod.front().image, "readback.lod");
  load_and_run(devices::write_csw(blocks), "readback.csw");
}

namespace {

long audio_energy(const std::vector<std::int16_t>& samples) {
  long energy = 0;
  for (const auto sample : samples) {
    energy += sample >= 0 ? sample : -sample;
  }
  return energy;
}

std::vector<std::int16_t> frame_audio(host::Session& session, const emu::InputFrame& input) {
  session.run_frame(input, {false, true});
  const auto samples = session.core().audio().samples;
  return {samples.begin(), samples.end()};
}

} // namespace

TEST_CASE("OSI frame rate, audio length and sound generators (local)", "[osi][osisound]") {
  for (const std::string model : {"Superboard II", "Challenger 1P", "UK101"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      const auto idle = session->make_input();
      std::uint64_t total = 0;
      for (int frame = 0; frame < 600; ++frame) {
        session->run_frame(idle, {false, true});
        total += session->core().audio().frames();
      }
      const bool uk = model == "UK101";
      CHECK(session->core().refresh_rate() == Rational{uk ? 50u : 60u, 1});
      CHECK(total == (uk ? 12u : 10u) * 48000u);
    }
  }

  // The Superboard II's DAC on the keyboard latch, gated by the Sound toggle.
  {
    auto session = boot("Superboard II");
    const auto idle = session->make_input();
    CHECK(audio_energy(frame_audio(*session, idle)) == 0);
    button(*session, "Sound");
    long energy = 0;
    for (int frame = 0; frame < 10; ++frame) {
      energy += audio_energy(frame_audio(*session, idle));
    }
    INFO("Superboard II DAC energy " << energy);
    CHECK(energy > 1000);
  }

  // The Challenger 1P's 630 board tone generator (F7C0 data, F7E0 bit 1 enable).
  {
    auto session = boot("Challenger 1P");
    const auto idle = session->make_input();
    auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
    CHECK(audio_energy(frame_audio(*session, idle)) == 0);
    bus->poke(0xF7C0, 0x80);
    bus->poke(0xF7E0, 0x02);
    long energy = 0;
    for (int frame = 0; frame < 10; ++frame) {
      energy += audio_energy(frame_audio(*session, idle));
    }
    INFO("Challenger tone energy " << energy);
    CHECK(energy > 1000);
  }

  // The UK101 has no sound hardware: silence.
  {
    auto session = boot("UK101");
    const auto idle = session->make_input();
    long energy = 0;
    for (int frame = 0; frame < 10; ++frame) {
      energy += audio_energy(frame_audio(*session, idle));
    }
    CHECK(energy == 0);
  }
}

TEST_CASE("OSI machines save and replay deterministically (local)", "[osi][osistate]") {
  for (const std::string model : {"Superboard II", "Challenger 1P", "UK101"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      run(*session, 120, {true, true});
      const auto state = session->save_state();
      run(*session, 30, {true, true});
      const auto expected = session->digest();
      session->load_state(state);
      run(*session, 30, {true, true});
      CHECK(session->digest() == expected);
      CHECK(session->core().counters().frame == 150);
    }
  }
}

TEST_CASE("OSI keyboard, on-screen layout and defaults (local)", "[osi]") {
  for (const std::string model : {"Superboard II", "Challenger 1P", "UK101"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      const auto* osk = session->core().service<emu::OnScreenKeyboard>();
      REQUIRE(osk != nullptr);
      CHECK(osk->keyboard_style().shape == "osi");
      const auto rows = osk->keyboard_layout();
      CHECK(rows.size() == 5);
      std::size_t keys = 0;
      for (const auto& row : rows) {
        for (const auto& key : row.keys) {
          if (!key.control.empty()) {
            ++keys;
            INFO(key.control);
            CHECK(session->controller().find_button(key.control).has_value());
          }
        }
      }
      CHECK(keys == 52);
      const bool uk = model == "UK101";
      CHECK(session->controller().find_button(uk ? "Key Caret" : "Key Line Feed").has_value());
      CHECK(session->controller().find_button(uk ? "Key Line Feed" : "Key Caret").has_value() == false);
      for (const char* name : {"Key Shift Lock", "Key Left Shift", "Key Right Shift", "Key Space", "Key Return",
                               "Key Esc", "Key Ctrl", "Key Repeat", "Key Rub Out", "Key A", "Key 0"}) {
        INFO(name);
        CHECK(session->controller().find_button(name).has_value());
      }
      CHECK(session->controller().find_button("Reset").has_value());
      CHECK(session->controller().find_button("Power").has_value());
      CHECK(session->controller().find_button("Play Tape").has_value());
      CHECK(session->controller().find_button("Record Tape").has_value());
      CHECK(session->controller().find_button(uk ? "Sound" : "Sound").has_value() == !uk);
      const auto bindings = cores::find_core("osi")->default_bindings();
      CHECK(bindings.at("Key Q") == "Q");
      CHECK(bindings.at("Key Shift Lock") == "CapsLock");
      CHECK(bindings.at("Key Return") == "Return");
      CHECK(bindings.at("Key Space") == "Space");
    }
  }
}

TEST_CASE("OSI: every column of the display is inside the picture", "[osi][osivideo]") {
  cores::osi::Video video(60);
  const std::vector<std::uint8_t> screen(1024, 0), font(2048, 0xFF);
  for (int frame = 0; frame < 30; ++frame) {
    video.render(cores::osi::Model::Superboard, false, false, screen, {}, font, true);
    video.present(true);
  }
  const auto view = video.view();
  const auto* row = view.pixels + (view.height / 2) * view.pitch;
  CHECK(row[31] == 0xFF000000u);
  CHECK(row[32] != 0xFF000000u);
  CHECK(row[543] != 0xFF000000u);
  CHECK(row[544] == 0xFF000000u);
}

TEST_CASE("OSI video has the machine's border, aspect and colour modes (local)", "[osi][osivideo]") {
  auto session = boot("Superboard II");
  run(*session, 180, {true, true});
  {
    const auto view = session->core().video();
    CHECK(view.width == 576);
    CHECK(view.height == 576);
    CHECK(view.virtual_width == 576);
    CHECK(view.virtual_height == 432);
    CHECK(view.rows_per_line == 2);
    const auto* picture = view.pixels;
    int white = 0;
    bool border_clean = true;
    for (int y = 0; y < view.height; ++y) {
      for (int x = 0; x < view.width; ++x) {
        const auto colour = picture[y * view.pitch + x];
        if (colour != 0xFF000000u) {
          ++white;
          // the active picture is 512 x 256 dots at x 32..543 and buffer rows 26..537 (two rows a line,
          // the three sync lines before it)
          if (x < 32 || x >= view.width - 32 || y < 26 || y >= 26 + 512) {
            border_clean = false;
          }
        }
      }
    }
    CHECK(white > 50);
    CHECK(border_clean);
  }

  // The Challenger 1P's colour RAM and its 64 x 16 mode through the 630 control register.
  auto colour = boot("Challenger 1P");
  run(*colour, 60, {true, true});
  auto* bus = colour->core().service<emu::MemoryDomains>()->find("System Bus");
  auto* video_ram = colour->core().service<emu::MemoryDomains>()->find("Video RAM");
  auto* colour_ram = colour->core().service<emu::MemoryDomains>()->find("Colour RAM");
  REQUIRE(video_ram != nullptr);
  REQUIRE(colour_ram != nullptr);
  for (int i = 0; i < 1024; ++i) {
    video_ram->poke(static_cast<std::uint64_t>(i), 0x20);
    colour_ram->poke(static_cast<std::uint64_t>(i), 0x00);
  }
  video_ram->poke(1, '#');
  colour_ram->poke(1, 0x06); // pen 5: olive green, not inverted
  bus->poke(0xD800, 0x02);   // colour enable, 32 x 32
  run(*colour, 1, {true, true});
  {
    const auto view = colour->core().video();
    int olive = 0;
    bool olive_in_cell = false;
    for (int y = 0; y < view.height; ++y) {
      for (int x = 0; x < view.width; ++x) {
        if (view.pixels[y * view.pitch + x] == 0xFF008000u) {
          ++olive;
          // 32-column mode: column 1 is 16 dots wide, starting at x = 32 + 16
          if (x >= 32 + 16 && x < 32 + 32 && y >= 26 && y < 26 + 16) {
            olive_in_cell = true;
          }
        }
      }
    }
    INFO("olive pixels " << olive);
    CHECK(olive > 4);
    CHECK(olive_in_cell);
  }
  // 64 x 16: the character at offset 1 is 8 dots wide and 16 scanlines tall.
  for (int i = 0; i < 1024; ++i) {
    video_ram->poke(static_cast<std::uint64_t>(i), 0x20);
  }
  video_ram->poke(1, '#');
  bus->poke(0xD800, 0x01); // 64 x 16, monochrome
  run(*colour, 1, {true, true});
  {
    const auto view = colour->core().video();
    int white_in_cell = 0;
    int white_outside = 0;
    for (int y = 0; y < view.height; ++y) {
      for (int x = 0; x < view.width; ++x) {
        if (view.pixels[y * view.pitch + x] != 0xFF000000u) {
          if (x >= 32 + 8 && x < 32 + 16 && y >= 26 && y < 26 + 32) {
            ++white_in_cell;
          } else {
            ++white_outside;
          }
        }
      }
    }
    INFO("64-col white in cell " << white_in_cell << " outside " << white_outside);
    CHECK(white_in_cell > 10);
    CHECK(white_outside == 0);
  }
}

TEST_CASE("OSI accelerated and real-time loads give the same memory (local)", "[osi][ositape]") {
  std::vector<std::uint8_t> image; // a monitor load record: JMP 0200 plus a 96-byte pattern
  image.push_back(0x4C);
  image.push_back(0x00);
  image.push_back(0x02);
  for (int i = 0; i < 96; ++i) {
    image.push_back(static_cast<std::uint8_t>((i * 37 + 11) & 0xFF));
  }
  std::string text = ".0200/";
  auto hex = [](std::uint8_t value) {
    static constexpr const char* kDigits = "0123456789ABCDEF";
    return std::string{kDigits[value >> 4], kDigits[value & 0x0F]};
  };
  for (const auto byte : image) {
    text += hex(byte);
    text += '\r';
  }
  text += ".0200G\r";
  const std::vector<std::uint8_t> tape_text(text.begin(), text.end());

  const auto loaded = [&](bool accelerate) {
    auto session = boot("Challenger 1P", {{"accelerate", accelerate ? "true" : "false"}});
    run(*session, 180, {false, false});
    shift_lock(*session);
    session->insert_media(0, tape_text, "accel.lod");
    button(*session, "Key M");
    run(*session, 20, {false, false});
    button(*session, "Key L");
    run(*session, 5, {false, false});
    button(*session, "Play Tape");
    auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
    const auto idle = session->make_input();
    bool done = false;
    for (int frame = 0; frame < 800; ++frame) {
      session->run_frame(idle, {false, false});
      bool all = true;
      for (int i = 0; i < 96 && all; ++i) {
        all = bus->peek(0x0203 + static_cast<std::uint64_t>(i)) == image[3 + static_cast<std::size_t>(i)];
      }
      if (all) {
        done = true;
        break;
      }
    }
    INFO(std::string("accelerate ") + (accelerate ? "on" : "off") << " loaded " << done);
    REQUIRE(done);
    std::vector<std::uint8_t> memory;
    for (int i = 0; i < 96; ++i) {
      memory.push_back(bus->peek(0x0203 + static_cast<std::uint64_t>(i)));
    }
    return memory;
  };
  const auto fast = loaded(true);
  const auto real_time = loaded(false);
  CHECK(fast == real_time);
}

TEST_CASE("OSI settings: RAM sizes, BASIC and monitor choices (local)", "[osi]") {
  for (const int kb : {4, 8, 16, 20, 32}) {
    INFO(kb << " KB");
    auto session = boot("Superboard II", {{"ram", std::to_string(kb)}});
    auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
    CHECK(bus->size() == 0x10000);
    const auto top = static_cast<std::uint64_t>(kb) * 1024 - 1;
    bus->poke(top, 0x5A);
    CHECK(bus->peek(top) == 0x5A);
    if (kb < 32) {
      bus->poke(top + 1, 0xA5);
      CHECK(bus->peek(top + 1) != 0xA5);
    }
    auto* main_ram = session->core().service<emu::MemoryDomains>()->main_memory();
    CHECK(main_ram->size() == static_cast<std::size_t>(kb) * 1024);
  }
  {
    auto fixed = boot("Superboard II", {{"basic", "Fixed"}});
    run(*fixed, 180, {false, false});
    CHECK(screen_has(*fixed, "C/W/M"));
  }
  {
    auto proto = boot("UK101", {{"monitor", "MONUK02 32x32"}});
    run(*proto, 180, {false, false});
    CHECK(proto->core().counters().frame == 180);
    auto* video = proto->core().service<emu::MemoryDomains>()->find("Video RAM");
    bool wrote = false;
    for (int i = 0; i < 1024; ++i) {
      const auto code = video->peek(static_cast<std::uint64_t>(i));
      wrote |= code != 0 && code != 0x20;
    }
    CHECK(wrote);
  }
}

TEST_CASE("OSI debug services, media slots and launcher info (local)", "[osi][osidebug]") {
  const auto* factory = cores::find_core("osi");
  REQUIRE(factory != nullptr);
  CHECK(factory->info().id == "osi");
  CHECK(factory->info().maker == "Ohio Scientific");
  CHECK(factory->info().description.find("Superboard II") != std::string::npos);
  CHECK(factory->info().description.find("Challenger 1P") != std::string::npos);
  CHECK(factory->info().description.find("UK101") != std::string::npos);
  CHECK(factory->model_sync_defaults("Challenger 1P").at("ram") == emu::SettingValue{std::string("8")});
  CHECK(factory->model_sync_defaults("Superboard II").at("ram") == emu::SettingValue{std::string("4")});

  auto session = boot("Challenger 1P");
  auto* domains = session->core().service<emu::MemoryDomains>();
  REQUIRE(domains != nullptr);
  CHECK(domains->main_memory()->name() == "RAM");
  CHECK(domains->main_memory()->size() == 8 * 1024);
  for (const char* name :
       {"RAM", "System Bus", "Video RAM", "Colour RAM", "BASIC ROM", "Monitor ROM", "Character ROM"}) {
    INFO(name);
    CHECK(domains->find(name) != nullptr);
  }
  CHECK(domains->find("System Bus")->size() == 0x10000);

  auto* media = session->core().service<emu::MediaBay>();
  REQUIRE(media != nullptr);
  const auto slots = media->slots();
  REQUIRE(slots.size() == 1);
  CHECK(slots[0].id == "tape");
  CHECK(std::ranges::find(slots[0].extensions, "lod") != slots[0].extensions.end());
  CHECK(std::ranges::find(slots[0].extensions, "wav") != slots[0].extensions.end());
  CHECK(std::ranges::find(slots[0].extensions, "csw") != slots[0].extensions.end());

  auto* disassembler = session->core().service<emu::Disassembler>();
  REQUIRE(disassembler != nullptr);
  CHECK(disassembler->cpu_name() == "6502");
  CHECK(disassembler->pc_register() == "PC");
  const auto decoded = disassembler->disassemble(0xFF00);
  INFO(decoded.text);
  CHECK(!decoded.text.empty());
  CHECK(decoded.length == 1);

  auto* hooks = session->core().service<emu::ExecHooks>();
  REQUIRE(hooks != nullptr);
  int execs = 0;
  int steps = 0;
  std::vector<std::uint64_t> port_writes;
  std::vector<std::pair<std::uint64_t, bool>> ram_accesses;
  hooks->set_exec_hook([&](std::uint64_t) { ++execs; });
  CHECK(hooks->set_step_hook([&](const emu::ExecHooks::Step&) { ++steps; }));
  CHECK(hooks->set_port_write_hook([&](std::uint64_t address, std::uint8_t) { port_writes.push_back(address); }));
  CHECK(hooks->set_ram_access_hook(
      [&](std::uint64_t address, bool write) { ram_accesses.emplace_back(address, write); }));
  auto* tracer = session->core().service<emu::Tracer>();
  REQUIRE(tracer != nullptr);
  int traced = 0;
  tracer->set_trace_sink([&](const emu::TraceLine& line) {
    if (!line.disassembly.empty()) {
      ++traced;
    }
  });
  run(*session, 5, {false, false});
  CHECK(execs > 0);
  CHECK(steps == execs);
  CHECK(traced == execs);
  CHECK(!port_writes.empty());
  CHECK(std::ranges::find(port_writes, std::uint64_t{0xDF00}) != port_writes.end());
  CHECK(!ram_accesses.empty());
  for (const auto& [address, write] : ram_accesses) {
    const bool in_ram = address < 8 * 1024 || (address >= 0xD000 && address < 0xD800);
    INFO("hook address " << std::hex << address << (write ? " write" : " read"));
    CHECK(in_ram);
  }
  tracer->set_trace_sink({});
  hooks->set_exec_hook({});
  hooks->set_step_hook({});
  hooks->set_port_write_hook({});
  hooks->set_ram_access_hook({});
}
