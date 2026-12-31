// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/c128/c128.h"
#include "host/firmware/firmware_manager.h"
#include "host/media/media_files.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <map>

namespace {

using namespace vitrine;

const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware";

std::unique_ptr<host::Session> boot(const char* model, bool boot80 = false, const char* port1 = "Joystick") {
  if (!std::filesystem::exists(kLocal / "c128/kernal-318020-05.bin")) {
    SKIP("Local C128 firmware is unavailable");
  }
  const auto& factory = cores::c128_factory();
  static host::FirmwareManager manager(kLocal, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("model", std::string(model));
  sync.set("boot_80", boot80);
  sync.set("port1", std::string(port1));
  return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
}

void run(host::Session& session, int frames) {
  const auto idle = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(idle);
  }
}

void press(host::Session& session, const char* key, const char* modifier = nullptr) {
  auto input = session.make_input();
  const auto button = session.controller().find_button(key);
  REQUIRE(button.has_value());
  input.set_pressed(*button, true);
  if (modifier) {
    input.set_pressed(*session.controller().find_button(modifier), true);
  }
  for (int i = 0; i < 3; ++i) {
    session.run_frame(input);
  }
  run(session, 3);
}

std::string screen(emu::MemoryDomain& domain, unsigned start, unsigned size) {
  std::string out;
  for (unsigned i = 0; i < size; ++i) {
    const int v = domain.peek(start + i) & 0x7f;
    out += v == 0 ? '@' : v < 27 ? static_cast<char>('A' + v - 1) : v < 64 ? static_cast<char>(v) : '?';
  }
  return out;
}

// Runs until READY. is on the screen in `domain` (up to 12 s): with a 1571 fitted the KERNAL first looks for a boot
// disk, as a real C128 does, so READY. comes later than on a bare machine.
void until_ready(host::Session& session, emu::MemoryDomain& domain, unsigned start, unsigned size) {
  for (int frames = 0; frames < 600 && screen(domain, start, size).find("READY.") == std::string::npos; frames += 10) {
    run(session, 10);
  }
}

void type_c128(host::Session& session, std::string_view text) {
  for (const char c : text) {
    std::string key;
    const char* shift = nullptr;
    if (c == ' ') {
      key = "Key Space";
    } else if (c == '*') {
      key = "Key Asterisk";
    } else if (c == '"') {
      key = "Key 2";
      shift = "Key Left Shift";
    } else if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
      key = std::string("Key ") + c;
    } else if (c == '=') {
      key = "Key Equal";
    } else {
      continue;
    }
    press(session, key.c_str(), shift);
  }
}

} // namespace

TEST_CASE("C128 boots to BASIC 7 and types on every model (local)", "[c128]") {
  for (const auto* model : {"C128Pal", "C128Ntsc", "C128DPal", "C128DNtsc", "C128DCRPal", "C128DCRNtsc"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      auto& ram = *session->core().service<emu::MemoryDomains>()->main_memory();
      run(*session, 130);
      for (int frames = 130; frames < 480 && screen(ram, 0x400, 1000).find("READY.") == std::string::npos;
           frames += 10) {
        run(*session, 10);
      }
      const auto regs = session->core().service<emu::Debuggable>()->registers();
      INFO(session->core().service<emu::Disassembler>()->cpu_name() << " PC $" << std::hex << regs.back().value);
      const auto text = screen(ram, 0x400, 1000);
      INFO(text);
      REQUIRE(text.find("BASIC V7.0") != std::string::npos);
      REQUIRE(text.find("READY.") != std::string::npos);
      press(*session, "Key Slash", "Key Left Shift");
      press(*session, "Key 2");
      press(*session, "Key Equal");
      press(*session, "Key 2");
      press(*session, "Key Return");
      run(*session, 20);
      const auto after = screen(ram, 0x400, 1000);
      INFO(after);
      CHECK(after.find("-1") != std::string::npos);
    }
  }
}

TEST_CASE("C128 draws its 40-column screen from the character ROM (local)", "[c128]") {
  // The KERNAL leaves the 8502 port's bit 2 low, which shows the character ROM to the VIC (VICE's
  // mem_update_config). Read as RAM, the glyphs came out as solid noise. The border and the text are both
  // light green: in the middle of the picture the dark grey background must be the commonest colour.
  auto session = boot("C128Pal");
  run(*session, 300);
  const auto v = session->core().video();
  REQUIRE(v.width > 0);
  const auto border = v.row(2)[2];
  std::map<std::uint32_t, int> counts;
  for (int y = v.height / 4; y < v.height * 3 / 4; ++y) {
    const auto row = v.row(y);
    for (int x = v.width / 4; x < v.width * 3 / 4; ++x) {
      ++counts[row[x]];
    }
  }
  const auto most = std::max_element(counts.begin(), counts.end(),
                                     [](const auto& a, const auto& b) { return a.second < b.second; });
  CHECK(most->first != border);
}

TEST_CASE("C128 boots with the 80-column editor and replays exactly (local)", "[c128]") {
  auto session = boot("C128Pal", true);
  auto& vram = *session->core().service<emu::MemoryDomains>()->find("VDC RAM");
  until_ready(*session, vram, 0, 2000);
  CHECK(session->core().video().width == 720);
  const auto text = screen(vram, 0, 2000);
  INFO(text);
  REQUIRE(text.find("READY.") != std::string::npos);
  const auto saved = session->save_state();
  run(*session, 10);
  const auto expected = session->digest();
  const auto state = session->save_state();
  session->load_state(saved);
  REQUIRE(session->save_state() == saved);
  run(*session, 10);
  CHECK(session->digest() == expected);
  CHECK(session->save_state() == state);
}

TEST_CASE("C128 enters C64 mode with GO64 and with Commodore held at power-on (local)", "[c128]") {
  auto session = boot("C128Ntsc");
  auto& ram = *session->core().service<emu::MemoryDomains>()->main_memory();
  until_ready(*session, ram, 0x400, 1000);
  for (const auto* key : {"Key G", "Key O", "Key 6", "Key 4", "Key Return", "Key Y", "Key Return"}) {
    press(*session, key);
  }
  run(*session, 130);
  auto text = screen(ram, 0x400, 1000);
  INFO(text);
  REQUIRE(text.find("COMMODORE 64 BASIC V2") != std::string::npos);

  auto input = session->make_input();
  input.set_pressed(*session->controller().find_button("Power"), true);
  input.set_pressed(*session->controller().find_button("Key Commodore"), true);
  for (int i = 0; i < 20; ++i) {
    session->run_frame(input);
  }
  run(*session, 130);
  text = screen(ram, 0x400, 1000);
  INFO(text);
  CHECK(text.find("COMMODORE 64 BASIC V2") != std::string::npos);
}

TEST_CASE("C128 tape recording exposes a TAP blank and Record Tape control (local)", "[c128]") {
  auto session = boot("C128Pal");
  const auto* tape = session->core().service<emu::TapeDeckStatus>();
  REQUIRE(tape != nullptr);
  CHECK(tape->controls().record == "Record Tape");
  const auto blank = tape->blank_tape();
  REQUIRE(blank.has_value());
  CHECK(blank->extension == "tap");
  CHECK(blank->image.size() >= 20);
  CHECK_FALSE(tape->tape_recording());
}

TEST_CASE("C128 BASIC SAVE and LOAD round-trip on tape (local)", "[c128][local]") {
  auto source = boot("C128Pal");
  auto& ram = *source->core().service<emu::MemoryDomains>()->main_memory();
  until_ready(*source, ram, 0x400, 1000);

  const auto* tape = source->core().service<emu::TapeDeckStatus>();
  REQUIRE(tape != nullptr);
  const auto blank = tape->blank_tape();
  REQUIRE(blank.has_value());
  source->insert_media(1, blank->image, "blank.tap");
  press(*source, "Record Tape");
  CHECK(tape->tape_recording());

  type_c128(*source, "10 PRINT 6*7");
  press(*source, "Key Return");
  type_c128(*source, "SAVE \"T\"");
  press(*source, "Key Return");
  run(*source, 2400);
  press(*source, "Stop Tape");
  CHECK_FALSE(tape->tape_recording());

  const auto& bay = *source->core().service<emu::MediaBay>();
  const auto recorded = bay.written(1, 0);
  REQUIRE(recorded.has_value());
  CHECK(recorded->extension == "tap");

  auto fresh = boot("C128Pal");
  auto& fresh_ram = *fresh->core().service<emu::MemoryDomains>()->main_memory();
  until_ready(*fresh, fresh_ram, 0x400, 1000);
  fresh->insert_media(1, recorded->image, "saved.tap");
  press(*fresh, "Play Tape");
  type_c128(*fresh, "LOAD \"T\"");
  press(*fresh, "Key Return");
  run(*fresh, 2400);
  press(*fresh, "Stop Tape");
  type_c128(*fresh, "RUN");
  press(*fresh, "Key Return");
  run(*fresh, 300);
  const auto text = screen(fresh_ram, 0x400, 1000);
  INFO(text);
  CHECK(text.find("42") != std::string::npos);
}

TEST_CASE("C128 C64-mode BASIC SAVE and LOAD round-trip on tape (local)", "[c128][local]") {
  auto source = boot("C128Pal");
  auto& ram = *source->core().service<emu::MemoryDomains>()->main_memory();
  until_ready(*source, ram, 0x400, 1000);
  for (const auto* key : {"Key G", "Key O", "Key 6", "Key 4", "Key Return", "Key Y", "Key Return"}) {
    press(*source, key);
  }
  run(*source, 130);
  REQUIRE(screen(ram, 0x400, 1000).find("COMMODORE 64 BASIC V2") != std::string::npos);

  const auto* tape = source->core().service<emu::TapeDeckStatus>();
  REQUIRE(tape != nullptr);
  const auto blank = tape->blank_tape();
  REQUIRE(blank.has_value());
  source->insert_media(1, blank->image, "blank.tap");
  press(*source, "Record Tape");

  type_c128(*source, "10 PRINT 6*7");
  press(*source, "Key Return");
  type_c128(*source, "SAVE \"T\"");
  press(*source, "Key Return");
  run(*source, 2400);
  press(*source, "Stop Tape");

  const auto& bay = *source->core().service<emu::MediaBay>();
  const auto recorded = bay.written(1, 0);
  REQUIRE(recorded.has_value());

  auto fresh = boot("C128Pal");
  auto& fresh_ram = *fresh->core().service<emu::MemoryDomains>()->main_memory();
  until_ready(*fresh, fresh_ram, 0x400, 1000);
  for (const auto* key : {"Key G", "Key O", "Key 6", "Key 4", "Key Return", "Key Y", "Key Return"}) {
    press(*fresh, key);
  }
  run(*fresh, 130);
  fresh->insert_media(1, recorded->image, "saved.tap");
  press(*fresh, "Play Tape");
  type_c128(*fresh, "LOAD \"T\"");
  press(*fresh, "Key Return");
  run(*fresh, 2400);
  press(*fresh, "Stop Tape");
  type_c128(*fresh, "RUN");
  press(*fresh, "Key Return");
  run(*fresh, 300);
  const auto text = screen(fresh_ram, 0x400, 1000);
  INFO(text);
  CHECK(text.find("42") != std::string::npos);
}

TEST_CASE("C128 queues a double-sided disk and round-trips its write protection (local)", "[c128]") {
  if (!std::filesystem::exists(kLocal / "c128/dos1571-310654-05.bin")) {
    SKIP("Local 1571 firmware is unavailable");
  }
  auto session = boot("C128DPal");
  session->insert_media(0, std::vector<std::uint8_t>(1366 * 256), "blank.d71");
  auto& media = *session->core().service<emu::MediaBay>();
  CHECK(media.current(0) == 0);
  CHECK(media.write_protected(0) == false);
  session->set_write_protected(0, true);
  run(*session, 1);
  const auto saved = session->save_state();
  session->set_write_protected(0, false);
  session->eject_media(0);
  CHECK_FALSE(media.current(0));
  session->load_state(saved);
  CHECK(media.current(0) == 0);
  CHECK(media.write_protected(0) == true);
  CHECK(session->save_state() == saved);
}

TEST_CASE("C128 quick loads a TOSEC program into native RAM (local)", "[c128]") {
  auto session = boot("C128Pal");
  const auto root = kLocal.parent_path() / "c128/tosec";
  if (!std::filesystem::exists(root)) {
    SKIP("Local C128 TOSEC media are unavailable");
  }
  std::filesystem::path archive;
  for (const auto& file : std::filesystem::recursive_directory_iterator(root)) {
    if (file.path().filename() == "Invaders 128 (19xx)(Spiceware)[b].zip") {
      archive = file.path();
      break;
    }
  }
  if (archive.empty()) {
    SKIP("The local Invaders 128 archive is unavailable");
  }
  auto& bay = *session->core().service<emu::MediaBay>();
  const auto slot = host::media_slot_for(archive, bay);
  REQUIRE(slot.has_value());
  auto media = host::read_media_files(archive, bay, *slot).front();
  REQUIRE(media.data.size() > 32);
  const auto start = static_cast<std::uint16_t>(media.data[0] | (media.data[1] << 8));
  const std::vector<std::uint8_t> first(media.data.begin() + 2, media.data.begin() + 32);
  auto& ram = *session->core().service<emu::MemoryDomains>()->main_memory();
  session->insert_media(*slot, std::move(media.data), std::move(media.name));
  until_ready(*session, ram, 0x400, 1000);
  run(*session, 30);
  for (std::size_t i = 0; i < first.size(); ++i) {
    CHECK(ram.peek(start + i) == first[i]);
  }
}

TEST_CASE("C128 quick loads and runs a BASIC 7 program (local)", "[c128]") {
  auto session = boot("C128Pal");
  std::vector<std::uint8_t> program{
      0x01, 0x1c, // PRG load address: $1C01
      0x09, 0x1c, // next BASIC line address
      0x0a, 0x00, // line number 10
      0x99,       // PRINT
      '6',  0xac, '7',
      0x00,       // end of BASIC line
      0x00, 0x00, // end of BASIC program
  };
  session->insert_media(4, std::move(program), "test.prg");
  auto& ram = *session->core().service<emu::MemoryDomains>()->main_memory();
  until_ready(*session, ram, 0x400, 1000);
  run(*session, 300);
  const auto text = screen(ram, 0x400, 1000);
  INFO(text);
  CHECK(text.find("42") != std::string::npos);
  CHECK(ram.peek(0x1210) == 0x0c);
  CHECK(ram.peek(0x1211) == 0x1c);
}

TEST_CASE("C128 paddles and the 1351 mouse in port 1, as BASIC 7 reads them (local)", "[c128][paddles]") {
  // 10 PRINT POT(1);JOY(1):GOTO 10
  const std::vector<std::uint8_t> program{0x01, 0x1c, 0x16, 0x1c, 0x0a, 0x00, 0x99, 0xce, 0x02, '(',  '1',  ')', ';',
                                          0xcf, '(',  '1',  ')',  ':',  0x89, ' ',  '1',  '0',  0x00, 0x00, 0x00};
  const auto printed = [&program](const char* port1, auto&& hold) {
    auto session = boot("C128Pal", false, port1);
    session->insert_media(4, program, "test.prg");
    auto& ram = *session->core().service<emu::MemoryDomains>()->main_memory();
    auto input = session->make_input();
    until_ready(*session, ram, 0x400, 1000);
    run(*session, 100);
    hold(*session, input); // (not while it starts: port 1's lines are some of the keyboard's too)
    for (int i = 0; i < 300; ++i) {
      session->run_frame(input);
    }
    return screen(ram, 0x400, 1000);
  };
  const auto paddles = printed("Paddles", [](host::Session& session, emu::InputFrame& input) {
    input.set_axis(*session.controller().find_axis("P1 Paddle X"), 55); // a count of 200, and 256 with the button
    input.set_pressed(*session.controller().find_button("P1 Paddle X Fire"), true);
  });
  INFO(paddles);
  CHECK(paddles.find(" 456  7 ") != std::string::npos); // the button is the joystick's left line
  const auto mouse = printed("Mouse", [](host::Session& session, emu::InputFrame& input) {
    input.set_pressed(*session.controller().find_button("P1 Mouse Left"), true);
  });
  INFO(mouse);
  CHECK(mouse.find(" 0  128 ") != std::string::npos); // and the mouse's its fire line
}

TEST_CASE("C128 starts on the Z80 and exposes 8722 bank and page translation (local)", "[c128]") {
  auto session = boot("C128Pal");
  auto& core = session->core();
  auto& debug = *core.service<emu::Disassembler>();
  auto& domains = *core.service<emu::MemoryDomains>();
  auto& bus = *domains.find("System Bus");
  auto& bank0 = *domains.find("RAM Bank 0");
  auto& bank1 = *domains.find("RAM Bank 1");
  CHECK(debug.cpu_name() == "Z80");
  CHECK(bus.peek(0) == 0x3e);
  run(*session, 12);
  REQUIRE(debug.cpu_name() == "8502");

  bus.poke(0xff00, 0x7e);
  bus.poke(0x2000, 0x23);
  CHECK(bank1.peek(0x2000) == 0x23);
  bus.poke(0xd506, 0x04);
  bus.poke(0x0200, 0x45);
  CHECK(bank0.peek(0x0200) == 0x45);
  bus.poke(0xd508, 1);
  bus.poke(0xd507, 0x31);
  bus.poke(0x44, 0x67);
  CHECK(bank1.peek(0x3144) == 0x67);
  bus.poke(0xd50a, 1);
  bus.poke(0xd509, 0x32);
  bus.poke(0x1fc, 0x89);
  CHECK(bank1.peek(0x32fc) == 0x89);
  bus.poke(0xd501, 0x3e);
  bus.poke(0xff01, 0);
  CHECK(bus.peek(0xff00) == 0x3e);
  bus.poke(0x2000, 0x9a);
  CHECK(bank0.peek(0x2000) == 0x9a);
  CHECK(bank1.peek(0x2000) == 0x23);
}

TEST_CASE("C128 starts CP/M 3 from its system disk, and DIR lists it (local)", "[c128]") {
  const auto disk = kLocal.parent_path() / "c128/cpm/cpm.system.6228151676.d64";
  if (!std::filesystem::exists(disk)) {
    SKIP("The CP/M system disk is unavailable");
  }
  auto session = boot("C128Pal", true);
  auto media = host::read_media_files(disk, *session->core().service<emu::MediaBay>(), 0).front();
  session->insert_media(0, std::move(media.data), std::move(media.name));
  auto& vdc = *session->core().service<emu::MemoryDomains>()->find("VDC RAM");
  // CP/M's own characters are in ASCII.
  const auto shown = [&] {
    std::string text;
    for (unsigned i = 0; i < 2000; ++i) {
      const auto c = static_cast<char>(vdc.peek(i));
      text += c >= 0x20 && c < 0x7f ? c : ' ';
    }
    return text;
  };
  for (int i = 0; i < 40 && shown().find("A>") == std::string::npos; ++i) {
    run(*session, 100);
  }
  INFO(shown());
  REQUIRE(shown().find("A>") != std::string::npos);
  type_c128(*session, "DIR");
  press(*session, "Key Return");
  run(*session, 600);
  const auto text = shown();
  INFO(text);
  CHECK(text.find("CP/M 3.0") != std::string::npos);
  CHECK(text.find("CPM+     SYS") != std::string::npos);
}
