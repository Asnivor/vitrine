// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/pc88/firmware.h"
#include "cores/pc88/pc88.h"
#include "cores/pc88/video.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>

namespace {
using namespace vitrine;
constexpr const char* kModels[] = {"pc8001",    "pc8001mk2",   "pc8801mk2sr", "pc8801",   "pc8801mh",
                                   "pc8801mk2", "pc8801mk2fr", "pc8801mk2mr", "pc8801fa", "pc8801ma"};
const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

std::unique_ptr<host::Session> boot(const std::string& model) {
  const auto& factory = cores::pc88_factory();
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  const auto& chips = cores::pc88::chips(model);
  for (int index = 0; index < 6; ++index) {
    if (chips[index] && !options.firmware(std::string("pc88.") + chips[index])) {
      SKIP("Missing local firmware for " << model);
    }
  }
  if ((model == "pc8801mh" || model == "pc8801fa" || model == "pc8801ma") && !options.firmware("pc88.rhythm")) {
    SKIP("Missing local OPNA rhythm firmware");
  }
  if (!options.firmware("pc88.font")) {
    SKIP("Missing local NEC font");
  }
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("model", model);
  return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
}

void run(host::Session& session, int frames) {
  const auto input = session.make_input();
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input, {frame == frames - 1, true});
  }
}

std::string screen(host::Session& session) {
  auto* video = session.core().service<emu::MemoryDomains>()->find("System Bus");
  std::string text;
  const bool original = session.sync_settings().get_string("model").starts_with("pc8001");
  const int base = original ? 0xF300 : 0xF3C8;
  for (int row = 0; row < (original ? 20 : 25); ++row) {
    for (int column = 0; column < 80; column += original ? 2 : 1) {
      const int code = video->peek(base + row * 120 + column);
      text += code >= 32 && code < 127 ? static_cast<char>(code) : ' ';
    }
    text += '\n';
  }
  return text;
}

void press(host::Session& session, std::string key, bool shift = false) {
  auto input = session.make_input();
  if (shift) {
    input.set_pressed(session.controller().find_button("Key SHIFT").value(), true);
    for (int frame = 0; frame < 3; ++frame) {
      session.run_frame(input, {false, true});
    }
  }
  const bool control = key == "Play Tape" || key == "Record Tape" || key == "Reset" || key == "Power";
  input.set_pressed(session.controller().find_button(control ? key : "Key " + key).value(), true);
  for (int frame = 0; frame < 6; ++frame) {
    session.run_frame(input, {false, true});
  }
  run(session, 6);
}

void type(host::Session& session, std::string_view line) {
  for (char key : line) {
    if (key == '"') {
      press(session, "2", true);
    } else if (key == '*') {
      press(session, ":", true);
    } else {
      press(session, key == ' ' ? "SPACE" : std::string(1, key));
    }
  }
}

TEST_CASE("NEC BASIC reads the keyboard and replays a state (local)", "[pc88][pc88basic]") {
  for (const std::string model : kModels) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      run(*session, 180);
      press(*session, "RETURN");
      run(*session, 60);
      type(*session, "PRINT 6*7");
      press(*session, "RETURN");
      run(*session, 20);
      INFO(screen(*session));
      REQUIRE(screen(*session).find("42") != std::string::npos);
      const auto state = session->save_state();
      run(*session, 5);
      const auto expected = session->digest();
      session->load_state(state);
      run(*session, 5);
      CHECK(session->digest() == expected);
    }
  }
}

void command(host::Session& session, std::string_view text) {
  type(session, text);
  press(session, "RETURN");
  run(session, 15);
}

TEST_CASE("NEC cassette recording survives CSW export (local)", "[pc88][pc88record]") {
  for (const std::string model : {"pc8001", "pc8801mk2sr"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      run(*session, 200);
      command(*session, "");
      run(*session, 40);
      auto* tape = session->core().service<emu::TapeDeckStatus>();
      auto blank = tape->blank_tape();
      REQUIRE(blank);
      session->insert_media(0, blank->image, "blank.csw");
      command(*session, "10 PRINT 6*7");
      press(*session, "Record Tape");
      command(*session, model == "pc8001" ? "CSAVE \"X\"" : "SAVE \"CAS:X\"");
      run(*session, 650);
      INFO(screen(*session));
      REQUIRE_FALSE(tape->tape_recording());
      const auto written = session->written_media();
      REQUIRE(written.size() == 1);
      REQUIRE(written[0].image.size() > 500);
      session->insert_media(0, written[0].image, "readback.csw");
      session->core().service<emu::MediaBay>()->select(0, 1);
      command(*session, "NEW");
      command(*session, model == "pc8001" ? "CLOAD \"X\"" : "LOAD \"CAS:X\"");
      run(*session, 750);
      command(*session, "RUN");
      INFO(screen(*session));
      CHECK(screen(*session).find("42") != std::string::npos);
    }
  }
}

std::vector<std::uint8_t> local_file(std::string_view filename) {
  const auto root = kLocal / "pc88/tosec/NEC";
  if (std::filesystem::exists(root)) {
    for (const auto& entry : std::filesystem::recursive_directory_iterator(root)) {
      if (entry.path().filename() == filename) {
        std::ifstream file(entry.path(), std::ios::binary);
        return {std::istreambuf_iterator<char>(file), {}};
      }
    }
  }
  SKIP("Missing local " << filename);
}

TEST_CASE("NEC disk BASIC saves and reloads from drive 2 on a fresh machine (local)", "[pc88][pc88save]") {
  const std::string name = "NEC PC-8801FR N88 BASIC v2.3 (19xx)(Microsoft).d88";
  const auto image = local_file(name);
  const auto start = [&](const auto& second) {
    auto session = boot("pc8801mk2sr");
    if (session->core().service<emu::MediaBay>()->slots().size() < 3) {
      SKIP("Missing disk firmware");
    }
    session->insert_media(1, image, name);
    session->insert_media(2, second, "work.d88");
    run(*session, 600);
    command(*session, "");
    run(*session, 100);
    return session;
  };
  auto session = start(image);
  INFO(screen(*session));
  command(*session, "10 PRINT 6*7");
  command(*session, "SAVE \"2:TEST42\"");
  run(*session, 400);
  INFO(screen(*session));
  const auto written = session->written_media();
  REQUIRE(written.size() == 1);
  auto restored = start(written[0].image);
  command(*restored, "LOAD \"2:TEST42\"");
  run(*restored, 300);
  command(*restored, "RUN");
  INFO(screen(*restored));
  CHECK(screen(*restored).find(" 42") != std::string::npos);
}

TEST_CASE("NEC SSG pins, KANA lamp and sound reach the host", "[pc88][pc88ports]") {
  for (const std::string model : {"pc8801mk2sr", "pc8801mh"}) {
    DYNAMIC_SECTION(model) {
      const auto& factory = cores::pc88_factory();
      host::FirmwareManager manager(kLocal / "firmware", {});
      const auto provider = manager.provider(factory.firmware());
      const bool rhythm = model == "pc8801mh";
      if (rhythm && !provider("pc88.rhythm")) {
        SKIP("Missing local OPNA rhythm firmware");
      }
      const auto& chips = cores::pc88::chips(model);
      host::SessionOptions options;
      options.firmware = [&](std::string_view id) -> std::optional<std::vector<std::uint8_t>> {
        if (id == "pc88.rhythm") {
          return provider("pc88.rhythm");
        }
        if (id == "pc88.font") {
          return std::vector<std::uint8_t>(2048);
        }
        if (id.find("bank") != std::string_view::npos) {
          return std::vector<std::uint8_t>(8192);
        }
        if (id != std::string("pc88.") + chips[0] && id != std::string("pc88.") + chips[1]) {
          return std::nullopt;
        }
        // Read SSG A and B into work RAM, then enable just one sound source.
        std::vector<std::uint8_t> rom = {0x3E, 14, 0xD3, 0x44, 0xDB, 0x45, 0x32, 0, 0x90,
                                         0x3E, 15, 0xD3, 0x44, 0xDB, 0x45, 0x32, 1, 0x90};
        if (rhythm) {
          // Maximum total level, bass drum in both channels, key on.
          rom.insert(rom.end(), {0x3E, 0x11, 0xD3, 0x44, 0x3E, 0x3F, 0xD3, 0x45, 0x3E, 0x18, 0xD3, 0x44,
                                 0x3E, 0xDF, 0xD3, 0x45, 0x3E, 0x10, 0xD3, 0x44, 0x3E, 1,    0xD3, 0x45});
        } else {
          rom.insert(rom.end(), {0x3E, 0x20, 0xD3, 0x40});
        }
        rom.push_back(0x76);
        rom.resize(32768);
        return rom;
      };
      emu::SettingsValues sync(factory.sync_schema());
      sync.set("model", model);
      host::Session session(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
      auto input = session.make_input();
      for (const auto* key : {"P1 Up", "P1 Fire 2", "Key KANA"}) {
        input.set_pressed(session.controller().find_button(key).value(), true);
      }
      session.run_frame(input, {true, true});
      auto* bus = session.core().service<emu::MemoryDomains>()->find("System Bus");
      CHECK(bus->peek(0x9000) == 0xFE);
      CHECK(bus->peek(0x9001) == 0xFD);
      auto* keyboard = session.core().service<emu::OnScreenKeyboard>();
      CHECK(keyboard->lit_keys() == std::vector<std::string>{"Key KANA"});
      const auto state = session.save_state();
      run(session, 1);
      const auto samples = session.core().audio().samples;
      const std::vector<std::int16_t> expected(samples.begin(), samples.end());
      CHECK(std::ranges::any_of(expected, [](int sample) { return sample != 0; }));
      session.load_state(state);
      run(session, 1);
      CHECK(std::ranges::equal(expected, session.core().audio().samples));
    }
  }
}

TEST_CASE("NEC disk BASIC boots from a 2HD disk (local)", "[pc88][pc88hd]") {
  auto session = boot("pc8801mh");
  if (session->core().service<emu::MediaBay>()->slots().size() < 3) {
    SKIP("Missing disk firmware");
  }
  const std::string name = "NEC PC-8801MR N88 BASIC v2.3 (19xx)(Microsoft).d88";
  session->insert_media(1, local_file(name), name);
  run(*session, 600);
  INFO(screen(*session));
  CHECK(screen(*session).find("Disk version") != std::string::npos);
}

TEST_CASE("NEC BASIC reads TOSEC cassettes through the USART (local)", "[pc88][pc88load]") {
  SECTION("PC-8001 monitor reads a CMT machine code block") {
    auto session = boot("pc8001");
    const std::string name = "Mazy (2020)(Inufuto)(JP).cmt";
    const auto image = local_file(name);
    REQUIRE(image.size() >= 6 + 255);
    session->insert_media(0, image, name);
    run(*session, 150);
    command(*session, "");
    run(*session, 35);
    command(*session, "MON");
    command(*session, "L");
    run(*session, 650);
    // Address record 3A C1 00 3F, followed by 3A FF and 255 data bytes.
    auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
    for (int index = 0; index < 255; ++index) {
      REQUIRE(bus->peek(0xC100 + index) == image[6 + index]);
    }
  }
  SECTION("N88-BASIC lists the T88 loader") {
    auto session = boot("pc8801mk2sr");
    const std::string name = "3156 Coro Coro (1985-10)(Square)(JP).t88";
    session->insert_media(0, local_file(name), name);
    run(*session, 150);
    command(*session, "");
    run(*session, 35);
    command(*session, "LOAD \"CAS:\"");
    run(*session, 540);
    command(*session, "LIST");
    run(*session, 40);
    INFO(screen(*session));
    CHECK(screen(*session).find("3156 Coro Coro") != std::string::npos);
  }
}

TEST_CASE("PC-80S31 loads Tetris and starts OPN playback (local)", "[pc88][pc88game]") {
  int notes = 0;
  int selected = 0;
  auto session = boot("pc8801mk2sr");
  if (session->core().service<emu::MediaBay>()->slots().size() < 3) {
    SKIP("Missing disk firmware");
  }
  const std::string name = "Tetris (1988)(BPS).d88";
  session->insert_media(1, local_file(name), name);
  auto* hooks = session->core().service<emu::ExecHooks>();
  hooks->set_port_write_hook([&](std::uint64_t port, std::uint8_t data) {
    if ((port & 255) == 0x44) {
      selected = data;
    } else if ((port & 255) == 0x45 && selected == 0x28 && (data & 0xF0) != 0) {
      ++notes; // YM2203 register 28, operator key on
    }
  });
  run(*session, 200);
  const auto state = session->save_state();
  run(*session, 10);
  const auto expected = session->digest();
  session->load_state(state);
  run(*session, 10);
  REQUIRE(session->digest() == expected);
  run(*session, 1290);
  CHECK(notes > 5);
  CHECK(std::ranges::any_of(session->core().audio().samples, [](int sample) { return sample != 0; }));
}

// Tokenised 10 PRINT 6*7, as emitted by CSAVE and SAVE "CAS:X".
// N-BASIC stores a link into RAM where N88-BASIC stores a relative link.
std::vector<std::uint8_t> arithmetic_tape(bool n_basic, bool tagged) {
  std::vector<std::uint8_t> header(10, 0xD3);
  header.insert(header.end(), {'x', 0, 0, 0, 0, 0});
  std::vector<std::uint8_t> body{0x0B, 0, 10, 0, 0x91, 0x20, 0x17, 0xF5, 0x18};
  if (n_basic) {
    body[0] = 0x2B;
    body[1] = 0x80;
  }
  body.resize(20);
  if (!tagged) {
    header.insert(header.end(), body.begin(), body.end());
    return header;
  }
  constexpr char kSignature[] = "PC-8801 Tape Image(T88)";
  std::vector<std::uint8_t> image(std::begin(kSignature), std::end(kSignature));
  int tick = 0;
  const auto word = [&](int value) {
    image.push_back(static_cast<std::uint8_t>(value));
    image.push_back(static_cast<std::uint8_t>(value >> 8));
  };
  const auto tag = [&](int id, int length, int duration) {
    word(id);
    word(length);
    word(tick);
    word(tick >> 16);
    word(duration);
    word(duration >> 16);
    tick += duration;
  };
  tag(0x102, 8, 4800);
  for (const auto& bytes : {header, body}) {
    tag(0x103, 8, 4800);
    const auto size = static_cast<int>(bytes.size());
    tag(0x101, size + 12, size * (n_basic ? 88 : 44));
    word(size);
    word(n_basic ? 0xCC : 0x1CC);
    image.insert(image.end(), bytes.begin(), bytes.end());
  }
  tag(0x103, 8, 4800);
  word(0);
  word(0);
  return image;
}

TEST_CASE("NEC ROM loaders accept raw and tagged programs (local)", "[pc88][pc88serial]") {
  for (const std::string model : kModels) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      const bool n_basic = model.starts_with("pc8001");
      run(*session, 180);
      command(*session, "");
      run(*session, 45);
      for (const bool tagged : {false, true}) {
        INFO("T88 = " << tagged);
        session->insert_media(0, arithmetic_tape(n_basic, tagged), tagged ? "test.t88" : "test.cmt");
        if (tagged) {
          session->core().service<emu::MediaBay>()->select(0, 1);
        }
        command(*session, "NEW");
        command(*session, n_basic ? "CLOAD \"X\"" : "LOAD \"CAS:\"");
        run(*session, 390);
        command(*session, "RUN");
        INFO(screen(*session));
        REQUIRE(screen(*session).find(" 42") != std::string::npos);
        command(*session, "CLS");
      }
    }
  }
}

TEST_CASE("PC-88 high resolution divides monochrome lines between planes", "[pc88][pc88video]") {
  using Video = cores::pc88::Video;
  Video video(true);
  video.reset();
  video.control_ = 0x08; // Graphics enabled, monochrome, 400 lines
  video.mask_ = 1;
  std::fill_n(video.gram_.begin(), Video::kPlane, 0xFF);
  const auto draw = [&] {
    for (int raster = 0; raster < video.lines(); ++raster) {
      video.line(raster, true);
    }
    video.end_frame();
    return video.view();
  };
  draw();
  auto view = draw();
  const int x = view.width / 2;
  const int y = view.height / 4;
  CHECK(view.row(y)[x] == 0xFFFFFFFF);
  CHECK(view.row(3 * y)[x] == 0xFF000000);
  std::fill_n(video.gram_.begin() + Video::kPlane, Video::kPlane, 0xFF);
  view = draw();
  CHECK(view.row(3 * y)[x] == 0xFFFFFFFF);
  video.control_ = 0x19; // Colour, 200 lines
  video.palette(3, 0x38, true);
  video.palette(3, 0x47, true);
  view = draw();
  CHECK(view.row(y)[x] == 0xFFFFFF00);
  CHECK(view.row(3 * y)[x] == 0xFFFFFF00);
}

} // namespace
