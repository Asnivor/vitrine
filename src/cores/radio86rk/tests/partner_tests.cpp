// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Partner 01.01 (local firmware): its monitor, BASIC in ROM, a tape, CP/M from a disk, the colour board, and
// states.

#include "cores/radio86rk/partner.h"
#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;

const std::filesystem::path kRoot = VITRINE_SOURCE_DIR;
const std::filesystem::path kLocal = kRoot / "tests/data/local";
const std::filesystem::path kMedia = kLocal / "radio86rk/partner";

std::unique_ptr<host::Session> boot(bool disks = true, bool colour_board = true) {
  const auto* factory = cores::find_core("radio86rk");
  REQUIRE(factory != nullptr);
  static host::FirmwareManager firmware(kLocal / "firmware", kRoot / "firmware");
  host::SessionOptions options;
  options.firmware = firmware.provider(factory->firmware());
  for (const auto& needed : cores::radio86rk::partner_firmware()) {
    if (!options.firmware(needed.id)) {
      SKIP("Missing local firmware " << needed.id);
    }
  }
  emu::SettingsValues sync(factory->sync_schema());
  sync.set("model", std::string(cores::radio86rk::kPartnerModel));
  sync.set("disks", disks);
  sync.set("colour_board", colour_board);
  return std::make_unique<host::Session>(*factory, sync, emu::SettingsValues(factory->settings_schema()), options);
}

void run(host::Session& session, int frames) {
  const auto idle = session.make_input();
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(idle);
  }
}

void tap(host::Session& session, const std::string& name) {
  constexpr int kHold = 4;
  auto input = session.make_input();
  const auto button = session.controller().find_button(name);
  REQUIRE(button.has_value());
  input.set_pressed(*button, true);
  for (int frame = 0; frame < kHold; ++frame) {
    session.run_frame(input);
  }
  run(session, kHold);
}

void type(host::Session& session, std::string_view text) {
  for (const char character : text) {
    if (character == '\n') {
      tap(session, "Key Enter");
    } else if (character == ' ') {
      tap(session, "Key Space");
    } else {
      tap(session, std::string("Key ") + character);
    }
  }
}

emu::MemoryDomain& bus(host::Session& session) {
  auto* domain = session.core().service<emu::MemoryDomains>()->find("System Bus");
  REQUIRE(domain != nullptr);
  return *domain;
}

// The monitor's screen: 30 rows of 78 characters, with the attributes' codes among them.
std::string screen_text(host::Session& session) {
  constexpr int kPicture = 0x76D0;
  constexpr int kRows = 30;
  constexpr int kColumns = 78;
  const auto& memory = bus(session);
  std::string text;
  for (int row = 0; row < kRows; ++row) {
    for (int column = 0; column < kColumns; ++column) {
      const auto value = memory.peek(static_cast<std::uint64_t>(kPicture + row * kColumns + column));
      text += value >= 0x20 && value < 0x7F ? static_cast<char>(value) : ' ';
    }
    text += '\n';
  }
  return text;
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  if (!std::filesystem::exists(path)) {
    SKIP("Missing local file " << path.string());
  }
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::size_t slot_taking(host::Session& session, std::string_view extension) {
  const auto slots = session.core().service<emu::MediaBay>()->slots();
  for (std::size_t index = 0; index < slots.size(); ++index) {
    for (const auto& taken : slots[index].extensions) {
      if (taken == extension) {
        return index;
      }
    }
  }
  FAIL("no slot takes " << extension);
  return 0;
}

std::size_t colours_shown(host::Session& session) {
  const auto view = session.core().video();
  const std::set<std::uint32_t> colours(view.pixels,
                                        view.pixels + static_cast<std::ptrdiff_t>(view.width) * view.height);
  return colours.size();
}

} // namespace

TEST_CASE("The Partner's monitor starts and its frames follow the 8275", "[radio86rk][partner][local]") {
  auto session = boot();
  run(*session, 120);
  const auto text = screen_text(*session);
  INFO(text);
  CHECK(text.find("->") != std::string::npos);
  CHECK(colours_shown(*session) == 2);
  // 98 characters and 310 lines at 1.5 MHz
  const auto rate = session->core().refresh_rate();
  CHECK(rate.num * 364'560 == rate.den * 18'000'000);
}

TEST_CASE("The Partner's BASIC starts from its ROM", "[radio86rk][partner][local]") {
  auto session = boot();
  run(*session, 120);
  type(*session, "B\n");
  run(*session, 150);
  type(*session, "PRINT 6\n");
  type(*session, "PRINT 123\n");
  run(*session, 50);
  const auto text = screen_text(*session);
  INFO(text);
  const auto typed = text.find("PRINT 123");
  REQUIRE(typed != std::string::npos);
  CHECK(text.find("123", typed + 9) != std::string::npos);
}

TEST_CASE("The Partner loads a tape", "[radio86rk][partner][local]") {
  const std::string name = "Klad v1.4 (1987)(Pujsis-Pujshe E.I.).rkp";
  const auto image = read_file(kMedia / name);
  constexpr std::size_t kHeader = 4; // the first and last addresses, high byte first
  REQUIRE(image.size() > kHeader);
  auto session = boot();
  run(*session, 120);
  session->insert_media(slot_taking(*session, "rkp"), image, name);
  type(*session, "I\n");
  tap(*session, "Play Tape");
  const int first = (image[0] << 8) | image[1];
  const int last = (image[2] << 8) | image[3];
  const auto matches = [&] {
    for (int address = first; address <= last; ++address) {
      if (bus(*session).peek(static_cast<std::uint64_t>(address)) !=
          image[kHeader + static_cast<std::size_t>(address - first)]) {
        return false;
      }
    }
    return true;
  };
  constexpr int kLongest = 3000;
  int frames = 0;
  while (!matches() && frames < kLongest) {
    run(*session, 10);
    frames += 10;
  }
  INFO(screen_text(*session));
  CHECK(matches());
}

TEST_CASE("The Partner starts CP/M from its disk", "[radio86rk][partner][local]") {
  const auto image = read_file(kMedia / "disk1.cpm");
  auto session = boot();
  session->insert_media(slot_taking(*session, "cpm"), image, "disk1.cpm");
  run(*session, 120);
  type(*session, "E2\n");
  run(*session, 700);
  INFO(screen_text(*session));
  // CP/M's jump to its warm start, and the BDOS's
  constexpr int kJump = 0xC3;
  CHECK(bus(*session).peek(0) == kJump);
  CHECK(bus(*session).peek(5) == kJump);
}

TEST_CASE("The Partner without its modules has no disk drives", "[radio86rk][partner][local]") {
  auto session = boot(false, false);
  run(*session, 120);
  CHECK(screen_text(*session).find("->") != std::string::npos);
  CHECK(session->core().service<emu::MediaBay>()->slots().size() == 1);
}

TEST_CASE("The Partner's states replay the same", "[radio86rk][partner][local]") {
  auto session = boot();
  session->insert_media(slot_taking(*session, "cpm"), read_file(kMedia / "disk1.cpm"), "disk1.cpm");
  run(*session, 120);
  type(*session, "E2\n");
  run(*session, 20); // with the disk turning
  const auto state = session->save_state();
  run(*session, 120);
  const auto expected = session->digest();
  session->load_state(state);
  run(*session, 120);
  CHECK(session->digest() == expected);
}
