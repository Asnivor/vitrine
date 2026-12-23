// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/pc88va/graphics_memory.h"
#include "cores/pc88va/pc88va.h"
#include "cores/pc88va/sgp.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using Settings = std::vector<std::pair<std::string, std::string>>;

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

host::SessionOptions options() {
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions result;
  result.firmware = manager.provider(pc88va_factory().firmware());
  return result;
}

bool has_firmware() {
  const auto firmware = options().firmware;
  return std::ranges::all_of(pc88va_factory().firmware(), [&](const emu::FirmwareRequirement& file) {
    return !file.required || firmware(file.id).has_value();
  });
}

std::unique_ptr<host::Session> make(const Settings& settings) {
  const auto& factory = pc88va_factory();
  emu::SettingsValues sync(factory.sync_schema());
  for (const auto& [name, value] : settings) {
    sync.set_from_string(name, value);
  }
  return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options());
}

void run(host::Session& session, int frames) {
  const auto input = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(input, {});
  }
}

std::uint32_t peek(host::Session& session, std::uint32_t address) {
  return session.core().service<emu::MemoryDomains>()->find("RAM")->peek(address);
}

// The graphics processor with memory of its own to work in.
struct SgpRig {
  std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(0x80000);
  std::vector<std::uint8_t> font = std::vector<std::uint8_t>(0x50000);
  std::vector<std::uint8_t> characters = std::vector<std::uint8_t>(0x4000);
  std::vector<std::uint8_t> text = std::vector<std::uint8_t>(0x10000);
  std::vector<std::uint8_t> graphics = std::vector<std::uint8_t>(0x40000);
  pc88va::Sgp sgp{{ram, font, characters, text, graphics}};

  static constexpr std::uint32_t kList = 0x1000;

  void start(const std::vector<int>& words) {
    std::size_t at = kList;
    for (const int word : words) {
      ram[at] = static_cast<std::uint8_t>(word);
      ram[at + 1] = static_cast<std::uint8_t>(word >> 8);
      at += 2;
    }
    sgp.write(0, 0x00, 0);
    sgp.write(1, 0x10, 0);
    sgp.write(2, 0x00, 0);
    sgp.write(3, 0x00, 0);
    sgp.write(6, 0x01, 0);
  }
};

} // namespace

TEST_CASE("The PC-88VA's graphics memory writes four planes at once", "[pc88va]") {
  pc88va::GraphicsMemory memory;
  memory.write_port(0x510, 1);    // all planes at one address
  memory.write_port(0x518, 0x10); // plain writes
  memory.write_port(0x516, 0x0A); // but not to planes 1 and 3
  memory.write(0x123, 0x5A);
  CHECK(memory.bytes()[0x00123] == 0x5A);
  CHECK(memory.bytes()[0x10123] == 0x00);
  CHECK(memory.bytes()[0x20123] == 0x5A);
  CHECK(memory.bytes()[0x30123] == 0x00);

  // Compared with colour 5, every dot of the pattern is a match, and so is no other.
  memory.write_port(0x520, 0xFF);
  memory.write_port(0x524, 0xFF);
  memory.write_port(0x518, 0x30);
  CHECK(memory.read(0x123) == 0x5A);

  // An operation of "written and there": terms 3 and 7.
  memory.write_port(0x518, 0x00);
  memory.write_port(0x516, 0x0E);
  memory.write_port(0x560, 0x88);
  memory.write(0x123, 0x0F);
  CHECK(memory.bytes()[0x00123] == 0x0A);

  // The other half of each plane.
  memory.write_port(0x512, 1);
  memory.write_port(0x518, 0x10);
  memory.write(0x123, 0x77);
  CHECK(memory.bytes()[0x08123] == 0x77);
}

TEST_CASE("The PC-88VA's single plane combines bytes with a pattern", "[pc88va]") {
  pc88va::GraphicsMemory memory;
  memory.select_single_plane(true);
  memory.write_port(0x580, 0x08); // the pattern alone
  memory.write_port_word(0x590, 0x2211);
  memory.write_port(0x592, 0x33);
  memory.write(0x00010, 0xFF);
  memory.write(0x00011, 0xFF);
  memory.write(0x20010, 0xFF);
  memory.write(0x20011, 0xFF);
  CHECK(memory.bytes()[0x00010] == 0x11);
  CHECK(memory.bytes()[0x00011] == 0x22);
  CHECK(memory.bytes()[0x20010] == 0x33);
  CHECK(memory.bytes()[0x20011] == 0x33);
}

TEST_CASE("The PC-88VA's graphics processor copies dots", "[pc88va]") {
  SgpRig rig;
  rig.ram[0x2000] = 0xA0; // dots 0 and 2 of a one-bit source
  // Three dots into a 16-colour screen from its second dot, in colour 7, the clear dots left alone.
  rig.graphics[0x100] = 0x12;
  rig.graphics[0x101] = 0x34;
  rig.start({0x0004, 0x0000, 3, 1, 2, 0x2000, 0x0000, // the source
             0x0005, 0x0011, 3, 1, 4, 0x0100, 0x0020, // the destination
             0x0006, 0x0007, 0x0007, 0x0105, 0x0001});
  CHECK(rig.graphics[0x100] == 0x17);
  CHECK(rig.graphics[0x101] == 0x37);
  CHECK(rig.sgp.read(6) == 1);
  CHECK_FALSE(rig.sgp.interrupt());

  // It is busy until the time it has taken is over, and then interrupts if it was asked to.
  rig.sgp.write(4, 0x04, 0);
  rig.sgp.run_to(rig.sgp.next_event());
  CHECK(rig.sgp.read(6) == 0);
  CHECK(rig.sgp.interrupt());
  rig.sgp.write(4, 0x00, 0);
  CHECK_FALSE(rig.sgp.interrupt());
}

TEST_CASE("The PC-88VA's graphics processor repeats a pattern and clears", "[pc88va]") {
  SgpRig rig;
  rig.ram[0x2000] = 0x12;
  rig.start({0x0004, 0x0001, 2, 1, 2, 0x2000, 0x0000, // two dots of 16 colours
             0x0005, 0x0001, 6, 2, 8, 0x0200, 0x0020, // over six by two
             0x0008, 0x0005,                          // copied as they are
             0x0006, 0xBEEF, 0x000A, 0x0300, 0x0020, 2, 0, 0x0001});
  for (const std::size_t address : {0x200U, 0x201U, 0x202U, 0x208U, 0x20AU}) {
    CAPTURE(address);
    CHECK(rig.graphics[address] == 0x12);
  }
  CHECK(rig.graphics[0x203] == 0x00);
  CHECK(rig.graphics[0x300] == 0xEF);
  CHECK(rig.graphics[0x303] == 0xBE);
  CHECK(rig.graphics[0x304] == 0x00);
}

TEST_CASE("The PC-88VA starts and shows a picture (local)", "[pc88va]") {
  if (!has_firmware()) {
    SKIP("Local PC-88VA ROMs unavailable");
  }
  auto session = make({});
  run(*session, 900);
  const auto view = session->core().video();
  CHECK(view.width == 640);
  CHECK(view.height == 400);
  const auto first = view.pixels[0];
  const auto size = static_cast<std::ptrdiff_t>(view.pitch) * view.height;
  CHECK(std::any_of(view.pixels, view.pixels + size, [&](std::uint32_t pixel) { return pixel != first; }));
}

TEST_CASE("The PC-88VA replays exactly from a state (local)", "[pc88va]") {
  if (!has_firmware()) {
    SKIP("Local PC-88VA ROMs unavailable");
  }
  auto session = make({});
  run(*session, 300);
  const auto state = session->save_state();
  run(*session, 200);
  const auto expected = session->save_state();
  session->load_state(state);
  run(*session, 200);
  CHECK(session->save_state() == expected);
}

TEST_CASE("The PC-88VA starts a disk in either model (local)", "[pc88va]") {
  if (!has_firmware()) {
    SKIP("Local PC-88VA ROMs unavailable");
  }
  constexpr std::uint32_t kLoadedAt = 0x30000;
  constexpr std::uint32_t kMark = 0x200;
  // 77 cylinders of 8 sectors of 1024 bytes a side. The first is loaded at 3000:0000 and run.
  std::vector<std::uint8_t> image(77 * 2 * 8 * 1024);
  // It also looks for memory behind the text memory, as BASIC does, and keeps what it reads there at 0202.
  const std::vector<std::uint8_t> code{
      0xFA,                                     // cli
      0xBA, 0x52, 0x01, 0xB8, 0x01, 0x41, 0xEF, // mov dx,0152h; mov ax,4101h; out dx,ax: the text memory at A0000
      0xB8, 0xFF, 0xBF, 0x8E, 0xC0,             // mov ax,0BFFFh; mov es,ax
      0xB8, 0x5A, 0xA5, 0x26, 0xA3, 0x00, 0x00, // mov ax,0A55Ah; mov [es:0],ax
      0x26, 0xA1, 0x00, 0x00,                   // mov ax,[es:0]
      0x2E, 0xA3, 0x02, 0x02,                   // mov [cs:0202h],ax
      0x2E, 0xC7, 0x06, 0x00, 0x02, 0xA5, 0x5A, // mov word [cs:0200h],5AA5h
      0xEB, 0xFE,                               // jmp $
  };
  std::ranges::copy(code, image.begin());
  for (const char* model : {"va2", "va"}) {
    CAPTURE(model);
    auto session = make({{"model", model}});
    session->insert_media(0, image, "boot.hdm");
    run(*session, 900);
    CHECK(peek(*session, kLoadedAt + kMark) == 0xA5);
    CHECK(peek(*session, kLoadedAt + kMark + 1) == 0x5A);
    CHECK(peek(*session, kLoadedAt + kMark + 2) == 0xFF);
    CHECK(peek(*session, kLoadedAt + kMark + 3) == 0xFF);
  }
}

} // namespace vitrine::cores
