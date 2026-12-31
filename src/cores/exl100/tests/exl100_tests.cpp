// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Exelvision EXL 100 and Exeltel core: boot, the infrared keyboard, BASIC's answer, video, sound,
// media and savestates.

#include "common/sha1.h"
#include "cores/exl100/keyboard.h"
#include "cores/exl100/k7_format.h"
#include "cores/exl100/tms7042.h"
#include "cores/registry.h"
#include "cores/shared/tests/local_session.h"
#include "devices/storage/floppy/formats/exeldos/exeldos.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/frame_digest.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const auto kBasicRom =
    kLocal / "exl100/tosec-2025/Exelvision/EXL100/Applications/[ROM]/ExelBASIC (198x)(Exelvision)(FR)/"
             "ExelBASIC (198x)(Exelvision)(FR).rom";
const auto kTennisRom = kLocal / "exl100/tosec-2025/Exelvision/EXL100/Games/[ROM]/Tennis (198x)(Exelvision)(FR)/"
                                  "Tennis (198x)(Exelvision)(FR).rom";
const auto kHorlogeK7 = kLocal / "exl100/tosec-2025/Exelvision/EXL100/Demos/[K7]/Horloge (1984-12-04)(Exelvision)(FR)/"
                                  "Horloge (1984-12-04)(Exelvision)(FR).k7";
const auto kCrocodilesK7 =
    kLocal / "exl100/tosec-2025/Exelvision/EXL100/Games/[K7]/Crocodiles (19xx)(-)(FR)/Crocodiles (19xx)(-)(FR).k7";
const auto kBasicWav = kLocal / "exl100/tosec-2025/Exelvision/EXL100/Applications/[WAV]/ExelBASIC (198x)(Exelvision)(FR)/"
                                 "ExelBASIC (198x)(Exelvision)(FR).wav";
const auto kSwappedExeltel7042 = kLocal / "firmware/exl100/exl100_exeltel_exeltel_7042.bin";
const auto kGoodExl1007041 = kLocal / "firmware/exl100/exl100_exl100_7041.bin";

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

bool have_firmware(const std::string& model, const std::string& bios = "FR") {
  const auto* factory = cores::find_core("exl100");
  static host::FirmwareManager manager(kLocal / "firmware", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  const auto check = [&](const char* id) {
    for (const auto& requirement : factory->firmware()) {
      if (requirement.id == id) {
        return manager.resolve(requirement).found();
      }
    }
    return false;
  };
  if (model == "Exeltel") {
    return check("exl100.exeltel.main") && check("exl100.exeltel.sub") &&
           check(bios == "ES" ? "exl100.exeltel.es" : "exl100.exeltel.fr") && check("exl100.speech");
  }
  return check("exl100.main") && check("exl100.sub");
}

std::unique_ptr<host::Session> boot(const std::string& model = "EXL100", const std::string& bios = "FR",
                                    const std::string& disk_unit = "none", const std::string& exelmemoire = "none") {
  const auto* factory = cores::find_core("exl100");
  REQUIRE(factory != nullptr);
  static host::FirmwareManager manager(kLocal / "firmware", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions options;
  options.firmware = manager.provider(factory->firmware());
  emu::SettingsValues sync(factory->sync_schema());
  sync.set("model", model);
  sync.set("bios", bios);
  for (const auto& [key, value] : factory->model_sync_defaults(model)) {
    sync.set(key, value);
  }
  sync.set("model", model);
  sync.set("bios", bios);
  sync.set("disk_unit", disk_unit);
  sync.set("exelmemoire", exelmemoire);
  return cores::start_or_skip(*factory, sync, options);
}

void run(host::Session& session, int frames) {
  const auto input = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(input);
  }
}

// Presses a key: the infrared keyboard's transmitter scans every 25 ms and repeats at 90 ms, so the key
// is held for one frame more than a scan period and released for long enough to send its release code.
void press(host::Session& session, const std::string& name, int hold = 5, int release = 12) {
  const auto button = session.controller().find_button(name);
  REQUIRE(button.has_value());
  auto input = session.make_input();
  input.set_pressed(*button, true);
  for (int i = 0; i < hold; ++i) {
    session.run_frame(input);
  }
  input.set_pressed(*button, false);
  for (int i = 0; i < release; ++i) {
    session.run_frame(input);
  }
}

void type(host::Session& session, const std::string& text) {
  for (const char c : text) {
    if (c == ' ') {
      press(session, "Key Space");
    } else if (c == '\n') {
      press(session, "Key Enter");
    } else if (c == '"') {
      // ExelBASIC's shifted 3 key; SHIFT is a sticky modifier on this keyboard.
      press(session, "Key SHIFT");
      press(session, "Key 3");
    } else if (c == '(' || c == ')' || c == ',' || c == ';') {
      press(session, "Key SHIFT");
      press(session, c == '(' ? "Key 5" : c == ')' ? "Key #" : c == ',' ? "Key ?" : "Key .");
    } else {
      press(session, std::string("Key ") + c);
    }
  }
}

// The EXL 100 BASIC screen as VRAM holds it: its name table is at BAPA &77FE, 25 rows of 40 cells of
// (attribute, character) with an 82-byte stride (the trailing CM4 byte and a gap after each row).
std::string basic_screen(host::Session& session) {
  auto* vram = session.core().service<emu::MemoryDomains>()->find("VRAM");
  REQUIRE(vram != nullptr);
  std::string text;
  for (int row = 0; row < 25; ++row) {
    for (int column = 0; column < 40; ++column) {
      const auto address = static_cast<std::uint64_t>(0x77fe + row * 82 + 1 + column * 2);
      const auto value = vram->peek(address);
      text += value >= 32 && value < 127 ? static_cast<char>(value) : ' ';
    }
    text += '\n';
  }
  return text;
}

// The Exeltel system ROM's text screen: its name table is at VRAM &2000, 25 rows of 40 cells of
// (attribute, character) with an 80-byte stride. Codes below 32 are the Exeltel system's
// accented character codes (0x11 is e-acute, etc.), left as spaces for the substring checks.
std::string exeltel_screen(host::Session& session) {
  auto* vram = session.core().service<emu::MemoryDomains>()->find("VRAM");
  REQUIRE(vram != nullptr);
  std::string text;
  for (int row = 0; row < 25; ++row) {
    for (int column = 0; column < 40; ++column) {
      const auto address = static_cast<std::uint64_t>(0x2000 + row * 80 + column * 2 + 1);
      const auto value = vram->peek(address);
      text += value >= 32 && value < 127 ? static_cast<char>(value) : ' ';
    }
    text += '\n';
  }
  return text;
}

// Exeltel's pop-up messages are drawn from a scratch name table inside VRAM (not the main one
// at &2000), so search the whole VRAM for the ASCII text at the cell strides the TMS3556 uses.
bool vram_has_text(host::Session& session, const std::string& text) {
  auto* vram = session.core().service<emu::MemoryDomains>()->find("VRAM");
  REQUIRE(vram != nullptr);
  std::vector<std::uint8_t> bytes(0x10000);
  for (std::uint64_t address = 0; address < bytes.size(); ++address) {
    bytes[static_cast<std::size_t>(address)] = vram->peek(address);
  }
  for (std::size_t stride = 1; stride <= 4; ++stride) {
    for (std::size_t base = 0; base + stride * text.size() <= bytes.size(); ++base) {
      bool match = true;
      for (std::size_t i = 0; i < text.size(); ++i) {
        if (bytes[base + i * stride] != static_cast<std::uint8_t>(text[i])) {
          match = false;
          break;
        }
      }
      if (match) {
        return true;
      }
    }
  }
  return false;
}

std::unique_ptr<host::Session> boot_basic() {
  auto session = boot();
  session->insert_media(0, read_file(kBasicRom), kBasicRom.filename().string(), kBasicRom.string());
  run(*session, 180);
  return session;
}

} // namespace

TEST_CASE("EXL 100 .k7: a clean encoded recording returns the same bytes", "[exl100][tape_write]") {
  std::vector<std::uint8_t> image(256, 0x55);
  const auto blocks = cores::exl100::read_exelvision_k7(image);
  const auto written = cores::exl100::write_exelvision_k7(blocks);
  REQUIRE(written.has_value());
  CHECK(*written == image);
}

TEST_CASE("EXL 100 .k7: a damaged recording stays CSW", "[exl100][tape_write][damage]") {
  devices::TapeBlock block;
  block.recorded = true;
  block.type = devices::TapeBlockType::DirectRecording;
  block.add_period(100, true);
  block.add_period(100, false);
  CHECK_FALSE(cores::exl100::write_exelvision_k7(std::span<const devices::TapeBlock>{&block, 1}).has_value());
}

TEST_CASE("EXL 100 boots ExelBASIC and answers PRINT 6*7 with 42 (local)", "[exl100]") {
  if (!have_firmware("EXL100") || !std::filesystem::exists(kBasicRom)) {
    SKIP("Missing local EXL 100 firmware or ExelBASIC cartridge");
  }
  auto session = boot_basic();
  const auto initial = basic_screen(*session);
  INFO(initial);
  REQUIRE(initial.find("RADIAN") != std::string::npos);
  type(*session, "PRINT 6*7\n");
  run(*session, 60);
  const auto output = basic_screen(*session);
  INFO(output);
  REQUIRE(output.find("42") != std::string::npos);
}

TEST_CASE("Exeltel starts its system ROM, talks to the I/O CPU and drives the speech chip (local)", "[exl100]") {
  if (!have_firmware("Exeltel")) {
    SKIP("Missing local Exeltel firmware");
  }
  auto session = boot("Exeltel");
  auto* decoder = session->core().service<emu::Disassembler>();
  REQUIRE(decoder != nullptr);
  CHECK(decoder->cpu_name() == "TMS7040");
  bool heard = false;
  const auto input = session->make_input();
  for (int frame = 0; frame < 600; ++frame) {
    session->run_frame(input);
    for (const std::int16_t sample : session->core().audio().samples) {
      heard = heard || sample != 0;
    }
  }
  // The rebuilt TMS7042 and the 0200-7FFF paging take the French system ROM past its signature
  // check and into its start-up speech; the I/O CPU and the TMS5220 run it.
  const auto registers = session->core().service<emu::Debuggable>()->registers();
  const auto pc = std::ranges::find_if(registers, [](const emu::RegisterValue& r) { return r.name == "PC"; });
  REQUIRE(pc != registers.end());
  CHECK(pc->value != 0);
  CHECK(heard);
  CHECK(session->core().counters().frame == 600);
}

TEST_CASE("Exeltel rebuilds the TMS7042 from the address-swapped dump and a good TMS7041 (local)", "[exl100]") {
  if (!std::filesystem::exists(kSwappedExeltel7042) || !std::filesystem::exists(kGoodExl1007041)) {
    SKIP("Missing local Exeltel TMS7042/7041 dumps");
  }
  const auto from_swapped = cores::exl100::build_tms7042(read_file(kSwappedExeltel7042));
  const auto from_good = cores::exl100::build_tms7042(read_file(kGoodExl1007041));
  CHECK(from_swapped == from_good);
  // The same image as MiSTer's hacer_7042.py (CRC32 36b83bf1).
  CHECK(sha1_hex(std::as_bytes(std::span(from_swapped))) == "1f8378ffd758bf8340e17066938e0ff51a350ccd");
}

TEST_CASE("Exeltel boots its French system ROM to the menu and answers the keyboard (local)", "[exl100]") {
  if (!have_firmware("Exeltel")) {
    SKIP("Missing local Exeltel firmware");
  }
  auto session = boot("Exeltel");
  run(*session, 900);
  const auto menu = exeltel_screen(*session);
  INFO(menu);
  REQUIRE(menu.find("MODE LOCAL") != std::string::npos);
  REQUIRE(menu.find("Terminal") != std::string::npos);
  REQUIRE(menu.find("Exelquad") != std::string::npos);
  const auto state = session->save_state();
  // Down five times reaches Terminal; Enter opens its submenu.
  for (int i = 0; i < 5; ++i) {
    press(*session, "Key Down");
  }
  press(*session, "Key Enter");
  run(*session, 10);
  const auto terminal_menu = exeltel_screen(*session);
  INFO(terminal_menu);
  REQUIRE(terminal_menu.find("ANSI 80 colonnes") != std::string::npos);
  // Back at the menu, Exelquad asks for the Exelmemoire cartridge (no CROS ROM is local).
  session->load_state(state);
  for (int i = 0; i < 6; ++i) {
    press(*session, "Key Down");
  }
  press(*session, "Key Enter");
  run(*session, 60);
  REQUIRE(vram_has_text(*session, "EXELMEMOIRE"));
  REQUIRE(vram_has_text(*session, "appuyez"));
}

TEST_CASE("EXL 100: a joystick sends the channel that the manual gives", "[exl100]") {
  using cores::exl100::stick_channel;
  CHECK(stick_channel(0) == -1);
  CHECK(stick_channel(1) == 1);           // up
  CHECK(stick_channel(1 | 8) == 33);      // up and right: O
  CHECK(stick_channel(2 | 4) == 35);      // down and left: <
  CHECK(stick_channel(16) == 6);          // the button: a space
  CHECK(stick_channel(16 | 4) == 6);      // with left: the same
  CHECK(stick_channel(16 | 2) == 7);      // with down: _
  CHECK(stick_channel(16 | 1 | 4) == 38); // with up and left: N
  CHECK(stick_channel(16 | 1 | 8) == 39); // with up and right: G
  CHECK(stick_channel(1u << 16) == 31);   // the pad's #
}

TEST_CASE("EXL 100: BASIC reads both joysticks at once (local)", "[exl100]") {
  if (!have_firmware("EXL100") || !std::filesystem::exists(kBasicRom)) {
    SKIP("Missing local EXL 100 firmware or ExelBASIC cartridge");
  }
  auto session = boot_basic();
  type(*session, "10 CALL KEY1(A,B)\n20 CALL KEY2(C,D)\n30 PRINT A;C\n40 GOTO 10\nRUN\n");
  const auto hold = [&](std::initializer_list<const char*> names) {
    auto input = session->make_input();
    for (const char* name : names) {
      const auto button = session->controller().find_button(name);
      REQUIRE(button);
      input.set_pressed(*button, true);
    }
    for (int i = 0; i < 60; ++i) {
      session->run_frame(input);
    }
    // The last whole line.
    const auto screen = basic_screen(*session);
    std::string last;
    for (std::size_t at = 0; at + 41 <= screen.size(); at += 41) {
      std::istringstream line(screen.substr(at, 40));
      int a = 0, c = 0;
      if (line >> a >> c) {
        last = std::to_string(a) + " " + std::to_string(c);
      }
    }
    INFO(screen);
    return last;
  };
  CHECK(hold({}) == "255 0"); // (0 until the second one is first used)
  CHECK(hold({"P1 Up"}) == "128 0");
  CHECK(hold({"P1 Up", "P1 Right"}) == "79 0"); // from one direction to the next, without letting go
  CHECK(hold({"P2 Left"}) == "255 131");
  CHECK(hold({"P1 Down", "P2 Right", "P2 Fire"}) == "130 32");
  CHECK(hold({"P1 Fire", "P2 7"}) == "32 55");
  CHECK(hold({}) == "255 255");
}

TEST_CASE("EXL 100 on-screen keyboard covers every key in the real rows", "[exl100]") {
  const auto* factory = cores::find_core("exl100");
  REQUIRE(factory != nullptr);
  const auto layout = cores::exl100::keyboard_rows();
  REQUIRE(layout.size() == 5);
  int count = 0;
  bool space_wide = false;
  for (const auto& row : layout) {
    int any = 0;
    for (const auto& key : row.keys) {
      if (!key.control.empty()) {
        ++any;
        ++count;
        CHECK(factory->default_bindings().contains(key.control));
        CHECK(!key.label.empty());
        if (key.control == "Key Space") {
          space_wide = key.width == 8.0f;
        }
        if (key.control == "Key 1" || key.control == "Key 3" || key.control == "Key 0") {
          CHECK(!key.alt.empty());
        }
      }
    }
    CHECK(any > 0);
  }
  CHECK(space_wide);
  CHECK(count == static_cast<int>(cores::exl100::matrix_keys().size()));
  CHECK(count == 61);
}

TEST_CASE("EXL 100 text screen, border, sizes and services are all present (local)", "[exl100]") {
  if (!have_firmware("EXL100") || !std::filesystem::exists(kBasicRom)) {
    SKIP("Missing local EXL 100 firmware or ExelBASIC cartridge");
  }
  auto session = boot_basic();
  const auto video = session->core().video();
  CHECK(video.width == 336);
  CHECK(video.height == 252);
  CHECK(video.virtual_width == 336);
  CHECK(video.virtual_height == 252);
  CHECK(session->core().refresh_rate().num == 50);
  CHECK(session->core().refresh_rate().den == 1);
  // The text screen's cyan background, white letters and border colours are distinct pixels.
  std::set<std::uint32_t> colours;
  for (int y = 0; y < video.height; ++y) {
    for (int x = 0; x < video.width; ++x) {
      colours.insert(video.row(y)[static_cast<std::size_t>(x)]);
    }
  }
  CHECK(colours.size() >= 3);
  auto* domains = session->core().service<emu::MemoryDomains>();
  REQUIRE(domains != nullptr);
  CHECK(domains->domains().size() == 3);
  auto* bus = domains->find("System Bus");
  auto* ram = domains->find("RAM");
  auto* vram = domains->find("VRAM");
  REQUIRE(bus != nullptr);
  REQUIRE(ram != nullptr);
  REQUIRE(vram != nullptr);
  CHECK(bus->size() == 0x10000);
  CHECK(ram->size() == 2048);
  CHECK(vram->size() == 0x10000);
  CHECK(bus->endian() == emu::Endian::Big);
  const auto saved = bus->peek(0xc000);
  bus->poke(0xc123, 0x5a);
  CHECK(bus->peek(0xc123) == 0x5a);
  bus->poke(0xc123, saved);
  auto* osk = session->core().service<emu::OnScreenKeyboard>();
  REQUIRE(osk != nullptr);
  CHECK(osk->keyboard_style().shape == "exl100");
  auto* media = session->core().service<emu::MediaBay>();
  REQUIRE(media != nullptr);
  CHECK(media->slots().size() == 2);
  CHECK(media->slots()[0].id == "cart");
  CHECK(media->slots()[1].id == "tape");
}

TEST_CASE("EXL 100 debugger services trace, disassemble and hook without changing the machine (local)", "[exl100]") {
  if (!have_firmware("EXL100") || !std::filesystem::exists(kBasicRom)) {
    SKIP("Missing local EXL 100 firmware or ExelBASIC cartridge");
  }
  auto session = boot();
  session->insert_media(0, read_file(kBasicRom), kBasicRom.filename().string(), kBasicRom.string());
  auto* decoder = session->core().service<emu::Disassembler>();
  auto* tracer = session->core().service<emu::Tracer>();
  auto* hooks = session->core().service<emu::ExecHooks>();
  REQUIRE(decoder != nullptr);
  REQUIRE(tracer != nullptr);
  REQUIRE(hooks != nullptr);
  CHECK(decoder->cpu_name() == "TMS7020");
  CHECK(decoder->pc_register() == "PC");
  CHECK(tracer->trace_header().find("TMS7020") != std::string::npos);

  int execs = 0;
  int steps = 0;
  int trace_lines = 0;
  int ram_reads = 0;
  int ram_writes = 0;
  bool external_ram_write = false;
  int port_writes = 0;
  bool saw_port_b = false;
  hooks->set_exec_hook([&](std::uint64_t pc) {
    ++execs;
    CHECK_FALSE(decoder->disassemble(pc).text.empty());
  });
  CHECK(hooks->set_step_hook([&](const emu::ExecHooks::Step& step) {
    ++steps;
    CHECK((step.pc != 0 || step.interrupt));
  }));
  CHECK(hooks->set_port_write_hook([&](std::uint64_t port, std::uint8_t) {
    ++port_writes;
    if (port == 0x106) {
      saw_port_b = true;
    }
  }));
  CHECK(hooks->set_ram_access_hook([&](std::uint64_t address, bool write) {
    if (write) {
      ++ram_writes;
      if (address >= 0xc000 && address <= 0xc7ff) {
        external_ram_write = true;
      }
    } else {
      ++ram_reads;
    }
  }));
  tracer->set_trace_sink([&](const emu::TraceLine& line) {
    ++trace_lines;
    CHECK(!line.disassembly.empty());
  });
  run(*session, 60);
  CHECK(execs > 0);
  CHECK(steps == execs);
  CHECK(trace_lines > 0);
  CHECK(ram_reads > 0);
  CHECK(ram_writes > 0);
  CHECK(external_ram_write);
  CHECK(port_writes > 0);
  CHECK(saw_port_b);

  hooks->set_exec_hook({});
  CHECK(hooks->set_step_hook({}));
  CHECK(hooks->set_port_write_hook({}));
  CHECK(hooks->set_ram_access_hook({}));
  tracer->set_trace_sink({});
  const int before_exec = execs;
  const int before_trace = trace_lines;
  run(*session, 10);
  CHECK(execs == before_exec);
  CHECK(trace_lines == before_trace);
}

TEST_CASE("EXL 100 savestate replays the same video and audio", "[exl100]") {
  if (!have_firmware("EXL100")) {
    SKIP("Missing local EXL 100 firmware");
  }
  auto session = boot();
  run(*session, 90);
  type(*session, "PRINT 6*7\n");
  const auto state = session->save_state();
  const auto frame_at_save = session->core().counters().frame;
  const auto input = session->make_input();
  std::vector<host::FrameDigest> first;
  for (int i = 0; i < 45; ++i) {
    session->run_frame(input);
    first.push_back(session->digest());
  }
  const auto state_after = session->save_state();
  session->load_state(state);
  CHECK(session->core().counters().frame == frame_at_save);
  CHECK(session->save_state() == state);
  std::vector<host::FrameDigest> second;
  for (int i = 0; i < 45; ++i) {
    session->run_frame(input);
    second.push_back(session->digest());
  }
  REQUIRE(first.size() == second.size());
  for (std::size_t i = 0; i < first.size(); ++i) {
    INFO("frame " << i);
    CHECK(first[i] == second[i]);
  }
  CHECK(session->save_state() == state_after);
}

TEST_CASE("EXL 100 makes 12 seconds of 48 kHz stereo sound in 600 frames (local)", "[exl100]") {
  if (!have_firmware("EXL100") || !std::filesystem::exists(kBasicRom)) {
    SKIP("Missing local EXL 100 firmware or ExelBASIC cartridge");
  }
  auto session = boot();
  session->insert_media(0, read_file(kBasicRom), kBasicRom.filename().string(), kBasicRom.string());
  const auto input = session->make_input();
  std::size_t frames_played = 0;
  bool heard = false;
  for (int i = 0; i < 600; ++i) {
    session->run_frame(input);
    const auto audio = session->core().audio();
    CHECK(audio.frames() == 960); // 48000 Hz / 50 Hz
    frames_played += audio.frames();
    for (const std::int16_t sample : audio.samples) {
      heard = heard || sample != 0;
    }
  }
  CHECK(frames_played == 576000);
  CHECK(frames_played == 12u * 48000u);
  CHECK(heard);
}

TEST_CASE("EXL 100 loads Horloge from a K7 tape and lists it (local)", "[exl100]") {
  if (!have_firmware("EXL100") || !std::filesystem::exists(kBasicRom) || !std::filesystem::exists(kHorlogeK7)) {
    SKIP("Missing local EXL 100 firmware, ExelBASIC cartridge or Horloge K7");
  }
  auto session = boot_basic();
  session->insert_media(1, read_file(kHorlogeK7), kHorlogeK7.filename().string(), kHorlogeK7.string());
  type(*session, "LOAD\"1\"\n");
  run(*session, 30);
  press(*session, "Key ESC");
  press(*session, "Play Tape");
  run(*session, 1200);
  type(*session, "LIST\n");
  run(*session, 120);
  const auto screen = basic_screen(*session);
  INFO(screen);
  REQUIRE(screen.find("GOTO 450") != std::string::npos);
  REQUIRE(screen.find("CALL POKE") != std::string::npos);
}

TEST_CASE("EXL 100 loads and runs the Crocodiles game from a K7 tape (local)", "[exl100]") {
  if (!have_firmware("EXL100") || !std::filesystem::exists(kBasicRom) || !std::filesystem::exists(kCrocodilesK7)) {
    SKIP("Missing local EXL 100 firmware, ExelBASIC cartridge or Crocodiles K7");
  }
  auto session = boot_basic();
  session->insert_media(1, read_file(kCrocodilesK7), kCrocodilesK7.filename().string(), kCrocodilesK7.string());
  type(*session, "LOAD\"1\"\n");
  run(*session, 30);
  press(*session, "Key ESC");
  press(*session, "Play Tape");
  run(*session, 1000);
  type(*session, "RUN\n");
  run(*session, 300);
  const auto screen = basic_screen(*session);
  INFO(screen);
  REQUIRE(screen.find("CROCODILES") != std::string::npos);
}

TEST_CASE("EXL 100 loads an ExelBASIC program from a WAV tape (local)", "[exl100]") {
  if (!have_firmware("EXL100") || !std::filesystem::exists(kBasicRom) || !std::filesystem::exists(kBasicWav)) {
    SKIP("Missing local EXL 100 firmware, ExelBASIC cartridge or WAV");
  }
  auto session = boot_basic();
  session->insert_media(1, read_file(kBasicWav), kBasicWav.filename().string(), kBasicWav.string());
  type(*session, "LOAD\"1\"\n");
  run(*session, 30);
  press(*session, "Key ESC");
  press(*session, "Play Tape");
  run(*session, 800);
  type(*session, "LIST\n");
  run(*session, 120);
  const auto screen = basic_screen(*session);
  INFO(screen);
  REQUIRE(screen.find("FIN DU DUMP") != std::string::npos);
}

TEST_CASE("EXL 100 saves an ExelBASIC program to tape and loads it back (local)", "[exl100]") {
  if (!have_firmware("EXL100") || !std::filesystem::exists(kBasicRom)) {
    SKIP("Missing local EXL 100 firmware or ExelBASIC cartridge");
  }
  auto source = boot_basic();
  auto* bay = source->core().service<emu::MediaBay>();
  auto* deck = source->core().service<emu::TapeDeckStatus>();
  REQUIRE(bay != nullptr);
  REQUIRE(deck != nullptr);
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  source->insert_media(deck->media_slot(), blank->image, "blank.csw");
  type(*source, "10 PRINT 6*7\n");
  press(*source, "Record Tape");
  REQUIRE(deck->tape_recording());
  type(*source, "SAVE\"1\"\n");
  run(*source, 30);
  press(*source, "Key ESC");  // (as for LOAD: the cassette prompt waits for it)
  run(*source, 900);
  INFO(basic_screen(*source));
  press(*source, "Stop Tape");
  const auto written = bay->written(deck->media_slot(), bay->current(deck->media_slot()).value_or(0));
  REQUIRE(written.has_value());
  CHECK(written->extension == "csw");

  // a fresh machine loads it as it loads a real tape (LOAD"1", ESC, Play)
  auto target = boot_basic();
  target->insert_media(deck->media_slot(), written->image, "saved.csw");
  type(*target, "LOAD\"1\"\n");
  run(*target, 30);
  press(*target, "Key ESC");
  press(*target, "Play Tape");
  run(*target, 900);
  type(*target, "RUN\n");
  run(*target, 60);
  const auto screen = basic_screen(*target);
  INFO(screen);
  CHECK(screen.find("42") != std::string::npos);
}

TEST_CASE("EXL 100 loads a cartridge and draws its graphics title screen (local)", "[exl100]") {
  if (!have_firmware("EXL100") || !std::filesystem::exists(kTennisRom)) {
    SKIP("Missing local EXL 100 firmware or Tennis cartridge");
  }
  auto session = boot();
  session->insert_media(0, read_file(kTennisRom), kTennisRom.filename().string(), kTennisRom.string());
  run(*session, 300);
  const auto video = session->core().video();
  std::set<std::uint32_t> colours;
  const auto& pixels = video;
  for (int y = 0; y < pixels.height; ++y) {
    for (int x = 0; x < pixels.width; ++x) {
      colours.insert(pixels.row(y)[static_cast<std::size_t>(x)]);
    }
  }
  INFO("colours " << colours.size());
  REQUIRE(colours.size() >= 5);
  // The graphics title screen uses both halves of the TMS3556 display: text cells and bitmap planes.
  auto* vram = session->core().service<emu::MemoryDomains>()->find("VRAM");
  REQUIRE(vram != nullptr);
  std::set<std::uint8_t> vram_values;
  for (std::uint64_t address = 0; address < 0x10000; ++address) {
    vram_values.insert(vram->peek(address));
  }
  CHECK(vram_values.size() >= 8);
}

TEST_CASE("EXL 100 metadata, firmware declarations and media queue", "[exl100]") {
  const auto* factory = cores::find_core("exl100");
  REQUIRE(factory != nullptr);
  CHECK(factory->info().id == "exl100");
  CHECK(factory->info().maker == "Exelvision");
  CHECK(factory->info().description.find("EXL 100") != std::string::npos);
  CHECK(factory->info().description.find("Exeltel") != std::string::npos);
  const auto* model = factory->sync_schema().find("model");
  REQUIRE(model != nullptr);
  CHECK(model->default_value == emu::SettingValue{std::string("EXL100")});
  const auto keys = factory->per_model_sync_keys();
  CHECK(std::ranges::find(keys, std::string("bios")) != keys.end());
  CHECK(factory->model_sync_defaults("Exeltel").at("bios") == emu::SettingValue{std::string("FR")});
  const auto& firmware = factory->firmware();
  CHECK(firmware.size() == 14);
  for (const auto& requirement : firmware) {
    REQUIRE(!requirement.known_dumps.empty());
    for (const auto& dump : requirement.known_dumps) {
      CHECK(dump.sha1.size() == 40);
      CHECK(std::ranges::all_of(dump.sha1, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }));
    }
  }
  // The K7 reader turns the byte stream into the deck's two-tone signal and the media bay queues it.
  auto session = boot();
  auto* media = session->core().service<emu::MediaBay>();
  REQUIRE(media != nullptr);
  std::vector<std::uint8_t> k7(300, 0x55);
  k7[0x80] = 0x12;
  const auto first = media->add(1, k7, "test.k7");
  CHECK(first == 0);
  CHECK(media->current(1) == std::optional<std::size_t>(0));
  CHECK(media->queue(1).size() == 1);
  const auto second = media->add(1, k7, "second.k7");
  CHECK(second == 1);
  media->select(1, std::nullopt);
  CHECK(!media->current(1).has_value());
  media->select(1, second);
  CHECK(media->current(1) == std::optional<std::size_t>(second));
  media->remove(1, second);
  CHECK(media->queue(1).size() == 1);
  CHECK(!media->current(1).has_value());
  media->select(1, 0);
  CHECK(media->current(1) == std::optional<std::size_t>(0));
}

TEST_CASE("The EXL 100 and the Exeltel start ExelDOS from an Exeldisk, and list a disk", "[exl100]") {
  const std::string model = GENERATE("EXL100", "Exeltel");
  const auto disk = read_file(kLocal / "exl100/disks/games.fd");
  if (disk.empty()) {
    SKIP("no local disk");
  }
  auto session = boot(model, "FR", "200");
  auto* bay = session->core().service<emu::MediaBay>();
  const auto slots = bay->slots();
  bay->insert(static_cast<std::size_t>(std::ranges::find(slots, "disk1", &emu::MediaSlot::id) - slots.begin()), disk,
              "games.fd");
  run(*session, model == "EXL100" ? 900 : 1500);
  CHECK(vram_has_text(*session, "EXELDOS"));
  type(*session, "DIR\n");
  run(*session, 300);
  CHECK(vram_has_text(*session, "KONG"));

  const auto state = session->save_state();
  const auto digests = [&] {
    std::vector<host::FrameDigest> all;
    for (int i = 0; i < 100; ++i) {
      session->run_frame(session->make_input());
      all.push_back(session->digest());
    }
    return all;
  };
  const auto first = digests();
  session->load_state(state);
  CHECK(digests() == first);
}

TEST_CASE("ExelBASIC saves a program to the Exeldisk, and loads it back", "[exl100]") {
  const auto disk = read_file(kLocal / "exl100/disks/slide.fd");
  const auto basic = read_file(kBasicRom);
  if (disk.empty() || basic.empty()) {
    SKIP("no local disk");
  }
  auto session = boot("EXL100", "FR", "200");
  auto* bay = session->core().service<emu::MediaBay>();
  bay->insert(0, basic, "basic.rom");
  bay->insert(2, disk, "slide.fd");
  run(*session, 900);
  type(*session, "ROM 4\n");
  run(*session, 200);
  type(*session, "10 PRINT 6*7\nSAVE \"100.ZZ.BAS\"\n");
  run(*session, 500);
  const auto written = bay->written(2, 0);
  REQUIRE(written.has_value());
  CHECK(written->extension == "fd");
  const auto files = devices::exeldos_files(written->image);
  CHECK(std::ranges::any_of(files, [](const auto& f) { return f.name == "ZZ" && f.extension == "BAS"; }));
  CHECK(files.size() == devices::exeldos_files(disk).size() + 1);
  type(*session, "NEW\nLOAD \"100.ZZ.BAS\"\n");
  run(*session, 400);
  type(*session, "RUN\n");
  run(*session, 60);
  CHECK(basic_screen(*session).find(" 42 ") != std::string::npos);
}

namespace {

std::size_t slot_of(host::Session& session, std::string_view id) {
  const auto slots = session.core().service<emu::MediaBay>()->slots();
  return static_cast<std::size_t>(std::ranges::find(slots, id, &emu::MediaSlot::id) - slots.begin());
}

} // namespace

TEST_CASE("The Exelmemoire keeps a program that BASIC writes, and a medium in it has its own", "[exl100]") {
  const auto basic = read_file(kBasicRom);
  if (basic.empty()) {
    SKIP("no local ExelBASIC");
  }
  auto session = boot("EXL100", "FR", "none", "16k");
  auto* bay = session->core().service<emu::MediaBay>();
  auto* battery = session->core().service<emu::SaveRam>();
  REQUIRE(battery != nullptr);
  bay->insert(0, basic, "basic.rom");
  run(*session, 400);
  type(*session, "CALL POKE(40000,77)\n");
  run(*session, 60);
  const auto kept = battery->save_ram();
  REQUIRE(kept.size() == 16384);
  CHECK(kept[40000 - 0x8000] == 77);

  const std::vector<std::uint8_t> program(300, 0x8C);
  const std::size_t slot = slot_of(*session, "cram");
  bay->insert(slot, program, "p.cram");
  CHECK(battery->save_ram() == kept);
  CHECK_FALSE(bay->written(slot, 0).has_value());
  const auto state = session->save_state();
  bay->select(slot, std::nullopt);
  CHECK(battery->save_ram() == kept);
  session->load_state(state);
  CHECK(bay->current(slot) == std::optional<std::size_t>(0));
  CHECK(battery->save_ram() == kept);
}

TEST_CASE("The EXL 100 starts a game in an Exelmemoire (local)", "[exl100]") {
  const auto root = kLocal / "exl100/tosec-2025/Exelvision/Exeltel/Games";
  if (!std::filesystem::exists(root)) {
    SKIP("no local games");
  }
  std::vector<std::uint8_t> game;
  for (const auto& entry : std::filesystem::recursive_directory_iterator(root / "[BKP]")) {
    if (entry.path().extension() == ".bkp" && entry.path().filename().string().starts_with("Pindo")) {
      game = read_file(entry.path());
    }
  }
  REQUIRE_FALSE(game.empty());
  auto session = boot("EXL100", "FR", "none", "16k");
  session->core().service<emu::MediaBay>()->insert(slot_of(*session, "cram"), game, "pindo.bkp");
  run(*session, 900);
  CHECK(vram_has_text(*session, "FACILE"));
}

TEST_CASE("The Spanish Exeltel comes to its menu with an Exelmemoire (local)", "[exl100]") {
  if (!std::filesystem::exists(kLocal / "firmware/exl100/exelmemoire_16k.rom")) {
    SKIP("no local CROS");
  }
  auto session = boot("Exeltel", "ES", "none", "16k");
  run(*session, 1500);
  CHECK(vram_has_text(*session, "CONEXION"));
}

TEST_CASE("The 64K Exelmemoire's other half is the Exeltel's page 0 (local)", "[exl100]") {
  if (!std::filesystem::exists(kLocal / "firmware/exl100/exelmemoire_64k.rom")) {
    SKIP("no local CROS 1.1");
  }
  auto session = boot("Exeltel", "ES", "none", "64k");
  run(*session, 300);
  CHECK(vram_has_text(*session, "CONEXION"));
  const auto kept = session->core().service<emu::SaveRam>()->save_ram();
  REQUIRE(kept.size() == 65536);
  // CROS keeps its registers there, and the machine starts again with what the battery kept
  CHECK(std::ranges::any_of(std::span(kept).subspan(0x8200, 0x100), [](std::uint8_t b) { return b != 0; }));
  auto again = boot("Exeltel", "ES", "none", "64k");
  again->core().service<emu::SaveRam>()->load_save_ram(kept);
  run(*again, 300);
  CHECK(vram_has_text(*again, "CONEXION"));
}

TEST_CASE("The Exeltel starts ExelBASIC from its cartridge slot (local)", "[exl100]") {
  const auto basic = read_file(kBasicRom);
  if (basic.empty()) {
    SKIP("no local ExelBASIC");
  }
  auto session = boot("Exeltel");
  session->core().service<emu::MediaBay>()->insert(0, basic, "basic.rom");
  run(*session, 900);
  type(*session, "PRINT 6*7\n");
  run(*session, 60);
  CHECK(basic_screen(*session).find(" 42 ") != std::string::npos);
}
