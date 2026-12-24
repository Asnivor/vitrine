// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Acorn's Systems 1 to 5: the keyboard's encoder, and with the ROMs (tests/data/local/firmware/acornsys; without them
// these skip) every model's start, its keys, its tape and its disks.

#include "common/long_path.h"
#include "cores/acornsys/keyboard.h"
#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
namespace acorn = cores::acornsys;

std::filesystem::path local() { return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local"; }
std::filesystem::path firmware_dir() { return local() / "firmware" / "acornsys"; }

bool have_roms() {
  for (const char* name : {"acrnsys1.bin", "syscos40.ic7", "tosdos-s3.ic7", "sys5f_iss1.ic11"}) {
    if (!std::filesystem::exists(firmware_dir() / name)) {
      return false;
    }
  }
  return true;
}

constexpr const char* kNoRoms = "The Acorn System ROMs are not in tests/data/local/firmware/acornsys";

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream file(long_path(path), std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

std::size_t slot_of(host::Session& session, const std::string& id) {
  auto* bay = session.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  std::size_t slot = 0;
  while (slot < bay->slots().size() && bay->slots()[slot].id != id) {
    ++slot;
  }
  REQUIRE(slot < bay->slots().size());
  return slot;
}

std::unique_ptr<host::Session> boot(const std::string& model, int frames = 100, const std::string& memory = "own",
                                    const std::filesystem::path& disk = {}) {
  const auto* factory = cores::find_core("acornsys");
  REQUIRE(factory != nullptr);
  static host::FirmwareManager firmware(firmware_dir(), std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions options;
  options.firmware = firmware.provider(factory->firmware());
  emu::SettingsValues sync(factory->sync_schema());
  sync.set("model", model);
  sync.set("memory", memory);
  auto session =
      std::make_unique<host::Session>(*factory, sync, emu::SettingsValues(factory->settings_schema()), options);
  if (!disk.empty()) {
    session->insert_media(slot_of(*session, "drive_0"), read_file(disk), disk.filename().string());
  }
  for (int i = 0; i < frames; ++i) {
    session->run_frame(session->make_input());
  }
  return session;
}

std::uint8_t peek(host::Session& session, std::uint64_t address) {
  return session.core().service<emu::MemoryDomains>()->find("System Bus")->peek(address);
}

// The text on the screen: the 40-column card's 1K at &0400, or the 80-column card's 2K at &1000.
std::string screen(host::Session& session, bool vdu80 = false) {
  const std::uint64_t base = vdu80 ? 0x1000 : 0x0400;
  const std::uint64_t size = vdu80 ? 0x800 : 0x400;
  std::string text;
  for (std::uint64_t i = 0; i < size; ++i) {
    const char c = static_cast<char>(peek(session, base + i) & 0x7F);
    text += c >= ' ' && c < 0x7F ? c : ' ';
  }
  return text;
}

void type(host::Session& session, std::string_view script, int after = 20) {
  host::Typist typist(session.core(), "acornsys");
  typist.type(script);
  while (typist.busy()) {
    auto input = session.make_input();
    typist.fill(input);
    session.run_frame(input);
  }
  for (int i = 0; i < after; ++i) {
    session.run_frame(session.make_input());
  }
}

} // namespace

TEST_CASE("Acorn System keyboard: codes, the locks and the strobe", "[acornsys]") {
  constexpr std::int64_t kHz = 1'000'000;
  acorn::Keyboard keyboard(kHz);
  std::array<bool, 72> held{};
  const auto key = [&](std::string_view name) -> bool& {
    for (std::size_t i = 0; i < acorn::keys().size(); ++i) {
      if (name == acorn::keys()[i].control) {
        return held[i];
      }
    }
    FAIL("no key " << name);
    return held[0];
  };
  std::int64_t now = 0;
  const auto press = [&](std::string_view name) {
    now += 20'000;
    key(name) = true;
    keyboard.set_keys(held, now);
    const std::uint8_t code = keyboard.read(now);
    key(name) = false;
    now += 20'000;
    keyboard.set_keys(held, now);
    CHECK(keyboard.read(now) == (code | 0x80));  // the code stays when the key has gone
    return code;
  };
  CHECK((keyboard.read(0) & 0x80) != 0);
  CHECK(press("Key A") == 'A');  // CAPS LOCK is down at first
  CHECK(press("Key 1") == '1');
  press("Key CAPS LOCK");
  CHECK(press("Key A") == 'a');
  key("Key Left SHIFT") = true;
  CHECK(press("Key A") == 'A');
  CHECK(press("Key Colon") == '*');
  key("Key Left SHIFT") = false;
  key("Key CTRL") = true;
  CHECK(press("Key L") == 0x0C);
  key("Key CTRL") = false;

  // held for more than half a second, the strobe goes up and down
  key("Key X") = true;
  keyboard.set_keys(held, now);
  CHECK((keyboard.read(now + kHz / 2 - 1) & 0x80) == 0);
  CHECK((keyboard.read(now + kHz / 2) & 0x80) != 0);
  CHECK((keyboard.read(now + kHz / 2 + kHz / 20) & 0x80) == 0);
}

TEST_CASE("Acorn System 1: the monitor shows eight points and takes keys (local)", "[acornsys]") {
  if (!have_roms()) {
    SKIP(kNoRoms);
  }
  auto session = boot("system1");
  for (std::uint64_t digit = 0; digit < 8; ++digit) {
    CHECK(peek(*session, 0x0010 + digit) == 0x80);
  }
  // the digits are lit: there is red in the picture where there was none
  const auto view = session->core().video();
  int red = 0;
  for (int i = 0; i < view.width * view.height; ++i) {
    const std::uint32_t pixel = view.pixels[i];
    red += ((pixel >> 16) & 0xFF) > 230 && ((pixel >> 8) & 0xFF) < 90 ? 1 : 0;
  }
  CHECK(red > 40);
  // M 0200, then the byte 5A
  type(*session, "M0200");
  type(*session, "M5A");
  CHECK(peek(*session, 0x0200) == 0x5A);
}

TEST_CASE("Acorn Systems 2 to 5: each starts at its operating system's prompt (local)", "[acornsys]") {
  if (!have_roms()) {
    SKIP(kNoRoms);
  }
  struct Case {
    const char* model;
    const char* title;
  };
  for (const Case& c : {Case{"system2", "Acorn Cos"}, Case{"system3", "Acorn Dos"}, Case{"system4", "Acorn Dos"},
                        Case{"system5", "Acorn Dos"}}) {
    INFO(c.model);
    const bool vdu80 = std::string(c.model) == "system5";
    // the DOS looks at the disk before it greets, and stops at an error without one
    const auto disk = local() / "acornsys" / "System 3 Utilities (198x)(Acorn)(GB).ssd";
    const bool looks = std::string(c.model) != "system2";
    if (looks && !std::filesystem::exists(disk)) {
      continue;
    }
    auto session = looks ? boot(c.model, 200, "own", disk) : boot(c.model);
    const auto text = screen(*session, vdu80);
    INFO(text);
    CHECK(text.find(c.title) != std::string::npos);
    CHECK(text.find('*') != std::string::npos);
    type(*session, "HELLO");
    CHECK(screen(*session, vdu80).find("HELLO") != std::string::npos);
    CHECK(session->core().audio().samples.size() >= 2 * 958);
  }
}

TEST_CASE("Acorn System 3: a disk's catalogue, and BASIC from it (local)", "[acornsys]") {
  const auto disk = local() / "acornsys" / "System 3 Utilities (198x)(Acorn)(GB).ssd";
  if (!have_roms() || !std::filesystem::exists(disk)) {
    SKIP("The Acorn System ROMs or the Utilities disk are not in tests/data/local");
  }
  auto session = boot("system3", 200, "own", disk);
  type(*session, "CAT\n", 200);
  INFO(screen(*session));
  CHECK(screen(*session).find("FPBASIC") != std::string::npos);
  type(*session, "FPBASIC\n", 300);
  type(*session, "PRINT 6*7\n", 50);
  INFO(screen(*session));
  CHECK(screen(*session).find("42") != std::string::npos);
}

TEST_CASE("Acorn System 5: a disk's catalogue (local)", "[acornsys]") {
  const auto disk = local() / "acornsys" / "System BBC BASIC (198x)(Acorn)(GB).ssd";
  if (!have_roms() || !std::filesystem::exists(disk)) {
    SKIP("The Acorn System ROMs or the BBC BASIC disk are not in tests/data/local");
  }
  auto session = boot("system5", 200, "own", disk);
  type(*session, "CAT\n", 200);
  INFO(screen(*session, true));
  CHECK(screen(*session, true).find("SBASIC3") != std::string::npos);
}

TEST_CASE("Acorn System 2: memory saved on tape loads again (local)", "[acornsys]") {
  if (!have_roms()) {
    SKIP(kNoRoms);
  }
  auto source = boot("system2");
  auto* ram = source->core().service<emu::MemoryDomains>()->find("RAM card");
  for (std::uint64_t i = 0; i < 0x40; ++i) {
    ram->poke(0x100 + i, static_cast<std::uint8_t>(i * 7 + 3));
  }
  const auto blank = source->core().service<emu::TapeDeckStatus>()->blank_tape();
  REQUIRE(blank.has_value());
  source->insert_media(slot_of(*source, "tape"), blank->image, "blank.csw");
  type(*source, "SAVE \"T\" 2100 2140\n");
  INFO(screen(*source));
  type(*source, "{Record Tape}~20 ", 1200);
  type(*source, "{Stop Tape}");
  const auto recorded = source->core().service<emu::MediaBay>()->written(slot_of(*source, "tape"), 0);
  REQUIRE(recorded.has_value());

  auto session = boot("system2");
  session->insert_media(slot_of(*session, "tape"), recorded->image, "saved.csw");
  type(*session, "LOAD \"T\"\n");
  type(*session, " {Play}{Tape}", 50);
  INFO(screen(*session));
  bool same = true;
  for (std::uint64_t i = 0; i < 0x40; ++i) {
    same = same && peek(*session, 0x2100 + i) == static_cast<std::uint8_t>(i * 7 + 3);
  }
  CHECK(same);
}

TEST_CASE("Acorn System: a state saved half way plays on the same (local)", "[acornsys]") {
  if (!have_roms()) {
    SKIP(kNoRoms);
  }
  for (const char* model : {"system1", "system2", "system3", "system5"}) {
    INFO(model);
    auto session = boot(model, 80);
    const auto state = session->save_state();
    type(*session, "M12", 60);
    const auto expected = session->digest();
    session->load_state(state);
    type(*session, "M12", 60);
    CHECK(session->digest() == expected);
  }
}
