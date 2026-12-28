// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/x68000/gamepads.h"
#include "cores/x68000/video.h"
#include "cores/x68000/x68000.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/media/media_files.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace vitrine::cores {
namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

host::SessionOptions options() {
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions result;
  result.firmware = manager.provider(x68000_factory().firmware());
  return result;
}

bool has_firmware() {
  const auto firmware = options().firmware;
  return firmware("x68000.ipl").has_value() && firmware("x68000.characters").has_value();
}

std::unique_ptr<host::Session> make(std::string_view model) {
  const auto& factory = x68000_factory();
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("model", std::string(model));
  return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options());
}

std::vector<std::uint8_t> load(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

// An image under the local X68000 folder, each of which is in a folder of its own.
std::filesystem::path find_image(const char* folder, std::string_view part) {
  std::error_code error;
  for (const auto& entry : std::filesystem::recursive_directory_iterator(kLocal / "x68000" / folder, error)) {
    if (entry.is_regular_file() && entry.path().filename().string().find(part) != std::string::npos) {
      return entry.path();
    }
  }
  return {};
}

void run(host::Session& session, int frames) {
  const auto input = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(input, {});
  }
}

int lit_pixels(host::Session& session) {
  const auto view = session.core().video();
  int count = 0;
  for (int y = 0; y < view.height; ++y) {
    count += static_cast<int>(std::ranges::count_if(view.row(y), [](std::uint32_t p) { return (p & 0xFFFFFF) != 0; }));
  }
  return count;
}

std::uint32_t peek(host::Session& session, std::uint32_t address, int bytes) {
  auto* memory = session.core().service<emu::MemoryDomains>()->main_memory();
  std::uint32_t value = 0;
  for (int i = 0; i < bytes; ++i) {
    value = value << 8 | memory->peek(address + static_cast<std::uint32_t>(i));
  }
  return value;
}

// A boot program: the words, at the front of an image of that size.
std::vector<std::uint8_t> boot_image(std::size_t bytes, std::size_t offset, std::initializer_list<int> words) {
  std::vector<std::uint8_t> image(bytes, 0);
  for (const int word : words) {
    image[offset++] = static_cast<std::uint8_t>(word >> 8);
    image[offset++] = static_cast<std::uint8_t>(word);
  }
  return image;
}

std::vector<std::uint8_t> written(host::Session& session, std::size_t slot) {
  const auto result = session.core().service<emu::MediaBay>()->written(slot, 0);
  return result.has_value() ? result->image : std::vector<std::uint8_t>{};
}

void type(host::Session& session, std::string_view text) {
  for (const char letter : text) {
    const std::string name = letter == ' ' ? "Key SPACE" : letter == '\n' ? "Key RETURN" : std::string("Key ") + letter;
    const auto button = session.core().controller().find_button(name);
    REQUIRE(button.has_value());
    auto input = session.make_input();
    input.set_pressed(*button, true);
    for (int i = 0; i < 4; ++i) {
      session.run_frame(input, {});
    }
    run(session, 6);
  }
}

std::vector<std::string> models() {
  std::vector<std::string> result;
  for (const auto& option : x68000_factory().sync_schema().find("model")->options) {
    result.push_back(option.value);
  }
  return result;
}

} // namespace

TEST_CASE("Each X68000 starts and asks for a disk (local)", "[x68000]") {
  if (!has_firmware()) {
    SKIP("Local X68000 ROMs unavailable");
  }
  for (const std::string& model : models()) {
    CAPTURE(model);
    auto session = make(model);
    // The SCSI machines' ROMs hold the SCSI bus in reset for seconds before they look for a disk.
    run(*session, model == "x68000" ? 400 : model == "x68030" ? 1700 : 1200);
    CHECK(lit_pixels(*session) > 2000);
    CHECK(session->core().refresh_rate().to_double() > 50.0);
    CHECK(session->core().refresh_rate().to_double() < 63.0);
  }
}

// A game as HFE and as SCP, and another as a KryoFlux dump's files (tests/data/local/x68000/flux).
TEST_CASE("The X68000 starts games from flux images (local)", "[x68000][flux]") {
  const auto folder = kLocal / "x68000/flux";
  if (!has_firmware() || !std::filesystem::is_directory(folder)) {
    SKIP("Local X68000 ROMs or flux images unavailable");
  }
  std::vector<std::filesystem::path> images;
  for (const auto& entry : std::filesystem::directory_iterator(folder)) {
    images.push_back(entry.is_directory() ? std::filesystem::directory_iterator(entry)->path() : entry.path());
  }
  std::ranges::sort(images);
  REQUIRE_FALSE(images.empty());
  for (const auto& image : images) {
    CAPTURE(image.filename().string());
    auto session = make("x68000");
    auto* bay = session->core().service<emu::MediaBay>();
    auto files = host::read_media_files(image, *bay, 0);
    REQUIRE(files.size() == 1);
    session->insert_media(0, std::move(files[0].data), files[0].name);
    run(*session, 900);
    CHECK(session->core().service<emu::DiskInfo>()->disk_report(0).has_value());
    CHECK(session->core().service<emu::DriveActivity>()->drives()[0].steps > 20);
  }
}

TEST_CASE("The X68000 replays exactly from a state (local)", "[x68000]") {
  if (!has_firmware()) {
    SKIP("Local X68000 ROMs unavailable");
  }
  const auto disk = find_image("games", "Gradius");
  for (const std::string& model : models()) {
    CAPTURE(model);
    auto session = make(model);
    if (!disk.empty()) {
      session->insert_media(0, load(disk), disk.filename().string());
    }
    run(*session, 500);
    const auto state = session->save_state();
    const auto play = [&] {
      auto input = session->make_input();
      for (int i = 0; i < 400; ++i) {
        input.set_pressed(i % input.button_count(), i % 7 < 3);
        session->run_frame(input, {});
      }
      return session->digest();
    };
    const auto first = play();
    session->load_state(state);
    CHECK(play() == first);
  }
}

// The program writes itself to sector 9 of the disk, then keeps reading the mouse and the joystick.
TEST_CASE("An X68000 boot disk saves a sector and reads the mouse and joystick (local)", "[x68000]") {
  if (!has_firmware()) {
    SKIP("Local X68000 ROMs unavailable");
  }
  const auto image = boot_image(77 * 2 * 8 * 1024, 0,
                                {
                                    0x6002, 0x4E71,                         // bra.s past the padding
                                    0x43F9, 0x0000, 0x2000,                 // lea $2000,a1
                                    0x7045,                                 // _B_WRITE
                                    0x323C, 0x9070,                         // drive 0, MFM, with retries and a seek
                                    0x243C, 0x0300, 0x0101,                 // 1024 bytes, cylinder 0, head 1, sector 1
                                    0x263C, 0x0000, 0x0400,                 // 1024 bytes
                                    0x4E4F, 0x23C0, 0x0000, 0x3000,         // trap #15; its result to $3000
                                    0x33FC, 0x00FE, 0x00E8, 0xE006,         // HRL on
                                    0x33F9, 0x00E8, 0xE006, 0x0000, 0x300A, // reads back to $300A
                                    0x7070, 0x4E4F, 0x7071, 0x4E4F,         // _MS_INIT, _MS_CURON
                                    0x7074, 0x4E4F, 0x23C0, 0x0000, 0x3004, // _MS_GETDT, the movement and buttons, to $3004
                                    0x1039, 0x00E9, 0xA001,                 // joystick 1
                                    0x13C0, 0x0000, 0x3008,                 // to $3008
                                    0x60E8,                                 // bra.s to _MS_GETDT
                                });
  auto session = make("x68000");
  session->insert_media(0, image, "boot.xdf");
  run(*session, 600);
  REQUIRE((peek(*session, 0x3000, 4) & 0xC0000000) == 0);
  CHECK((peek(*session, 0x300A, 2) & 0x000A) == 0x000A);
  const auto saved = written(*session, 0);
  REQUIRE(saved.size() >= image.size());
  const auto report = session->core().service<emu::DiskInfo>()->disk_report(0);
  REQUIRE(report.has_value());
  CHECK(report->cylinders == 77);
  CHECK(report->sides == 2);
  // Whatever header the format has, the sector is there twice, the second time eight sectors on.
  const auto first = std::search(saved.begin(), saved.end(), image.begin(), image.begin() + 1024);
  REQUIRE(saved.end() - first >= 9 * 1024);
  CHECK(std::equal(image.begin(), image.begin() + 1024, first + 8 * 1024));

  CHECK(peek(*session, 0x3004, 4) == 0);
  CHECK(peek(*session, 0x3008, 1) == 0xFF);
  auto input = session->make_input();
  input.set_axis(*session->core().controller().find_axis("Mouse X"), 5);
  input.set_axis(*session->core().controller().find_axis("Mouse Y"), -3);
  input.set_pressed(*session->core().controller().find_button("P1 Left"), true);
  input.set_pressed(*session->core().controller().find_button("P1 B"), true);
  for (int i = 0; i < 10; ++i) {
    session->run_frame(input, {});
  }
  // The ROM asks the mouse on a timer of its own, so a report holds the movement of one frame or two.
  const std::uint64_t moved = peek(*session, 0x3004, 4);
  CHECK((moved == 0x05FD0000 || moved == 0x0AFA0000));
  CHECK(peek(*session, 0x3008, 1) == 0xBB);
}

TEST_CASE("The X68000s start from SASI and SCSI hard disks and write to them (local)", "[x68000]") {
  if (!has_firmware()) {
    SKIP("Local X68000 ROMs unavailable");
  }
  SECTION("SASI") {
    const auto image = boot_image(10'441'728, 0,
                                  {
                                      0x6002, 0x4E71, 0x43F9, 0x0000, 0x2000, // lea $2000,a1
                                      0x7045, 0x323C, 0x8000,                 // _B_WRITE, SASI unit 0
                                      0x243C, 0x0000, 0x0010,                 // record 16
                                      0x263C, 0x0000, 0x0100,                 // 256 bytes
                                      0x4E4F, 0x23FC, 0x5836, 0x384B, 0x0000, 0x3004, 0x60FE,
                                  });
    auto session = make("x68000");
    session->insert_media(2, image, "disk.hdf");
    run(*session, 900);
    REQUIRE(peek(*session, 0x3004, 4) == 0x5836384B);
    const auto saved = written(*session, 2);
    REQUIRE(saved.size() == image.size());
    CHECK(std::equal(image.begin(), image.begin() + 256, saved.begin() + 16 * 256));
  }
  SECTION("SCSI") {
    auto image = boot_image(20 * 1024 * 1024, 1024,
                            {
                                0x6002, 0x4E71, 0x43F9, 0x0000, 0x2000, // lea $2000,a1
                                0x70F5, 0x7222,                         // _SCSIDRV, _S_WRITE
                                0x243C, 0x0000, 0x0010,                 // block 16
                                0x263C, 0x0000, 0x0001, 0x7800, 0x7A01, // one block, ID 0, of 512 bytes
                                0x4E4F, 0x23FC, 0x5836, 0x384B, 0x0000, 0x3004, 0x60FE,
                            });
    constexpr std::string_view kSignature = "X68SCSI1";
    std::ranges::copy(kSignature, image.begin());
    image[8] = 2;
    image[11] = 1;
    for (const char* model : {"super", "xvi", "x68030"}) {
      CAPTURE(model);
      auto session = make(model);
      session->insert_media(2, image, "disk.hds");
      run(*session, 1500);
      REQUIRE(peek(*session, 0x3004, 4) == 0x5836384B);
      const auto saved = written(*session, 2);
      REQUIRE(saved.size() == image.size());
      CHECK(std::equal(image.begin() + 1024, image.begin() + 1536, saved.begin() + 16 * 512));
    }
  }
}

TEST_CASE("Human68k takes a typed line and makes a folder on its disk (local)", "[x68000]") {
  const auto disk = find_image("os", "3.02");
  if (!has_firmware() || disk.empty()) {
    SKIP("Local X68000 ROMs or Human68k unavailable");
  }
  // Human68k keeps the case, and typed without a shift key the name is in small letters.
  constexpr std::string_view kName = "vitrine ";
  for (const std::string& model : models()) {
    CAPTURE(model);
    auto session = make(model);
    session->insert_media(0, load(disk), disk.filename().string());
    run(*session, 3000);
    type(*session, "MD VITRINE\n");
    run(*session, 600);
    const auto saved = written(*session, 0);
    CHECK(std::search(saved.begin(), saved.end(), kName.begin(), kName.end()) != saved.end());
  }
}

// The program sends a note through the MIDI card and counts the card's timer interrupts, one a millisecond, at $3000.
TEST_CASE("An X68000's MIDI card sends and interrupts (local)", "[x68000][midi_module]") {
  if (!has_firmware()) {
    SKIP("Local X68000 ROMs unavailable");
  }
  const auto image = boot_image(77 * 2 * 8 * 1024, 0,
                                {
                                    0x6002, 0x4E71,                 // bra.s past the padding
                                    0x42B8, 0x3000,                 // clr.l $3000.w
                                    0x41F9, 0x00EA, 0xFA00,         // lea $EAFA00,a0
                                    0x21FC, 0x0000, 0x207C, 0x0238, // the handler at vector $8E
                                    0x117C, 0x0080, 0x0003,         // move.b #$80,3(a0): reset
                                    0x117C, 0x0000, 0x0003,         // group 0
                                    0x117C, 0x0080, 0x0009,         // R04, the vectors from $80
                                    0x117C, 0x0080, 0x000D,         // R06, the general timer's interrupt
                                    0x117C, 0x0004, 0x0003,         // group 4
                                    0x117C, 0x0008, 0x0009,         // R44, 31,250 baud
                                    0x117C, 0x0005, 0x0003,         // group 5
                                    0x117C, 0x0001, 0x000B,         // R55, transmit
                                    0x117C, 0x0090, 0x000D,         // R56, the note
                                    0x117C, 0x003C, 0x000D,         //
                                    0x117C, 0x0064, 0x000D,         //
                                    0x117C, 0x0006, 0x0003,         // group 6
                                    0x117C, 0x0002, 0x000D,         // R66, a CLKM of 1 MHz
                                    0x117C, 0x0008, 0x0003,         // group 8
                                    0x117C, 0x007D, 0x0009,         // R84, 125 times 8 us
                                    0x117C, 0x0080, 0x000B,         // R85, load it
                                    0x46FC, 0x2300, 0x60FE,         // let level 4 in and wait
                                    0x52B8, 0x3000,                 // the handler: addq.l #1,$3000.w
                                    0x117C, 0x0080, 0x0007,         // R03, clear it
                                    0x4E73,                         // rte
                                });
  const auto& factory = x68000_factory();
  for (const char* model : {"x68000", "x68030"}) {
    CAPTURE(model);
    emu::SettingsValues sync(factory.sync_schema());
    sync.set("model", std::string(model));
    CHECK(make(model)->core().service<emu::MidiOut>() == nullptr);
    sync.set("midi", true);
    emu::SettingsValues settings(factory.settings_schema());
    settings.set_from_string("midi_module", "None");
    host::Session session(factory, sync, settings, options());
    session.insert_media(0, image, "boot.xdf");
    auto* midi = session.core().service<emu::MidiOut>();
    REQUIRE(midi != nullptr);
    std::vector<int> sent;
    const auto input = session.make_input();
    for (int i = 0; i < 600; ++i) {
      session.run_frame(input, {});
      for (const auto& byte : midi->midi_sent()) {
        sent.push_back(byte.value);
      }
    }
    CHECK(sent == std::vector{0x90, 0x3C, 0x64});
    const auto before = peek(session, 0x3000, 4);
    REQUIRE(before > 0);
    run(session, 60);
    const double seconds = 60.0 / session.core().refresh_rate().to_double();
    const double counted = peek(session, 0x3000, 4) - before;
    CHECK(counted > seconds * 1000 - 20);
    CHECK(counted < seconds * 1000 + 20);
  }
}

TEST_CASE("The X68000's raster interrupt comes on each of two rasters in a row", "[x68000]") {
  x68000::Video video;
  constexpr std::uint32_t kRasterCompare = 0x12;
  // Falling edges seen by the MFP, with a handler that asks for the next raster in the middle of each.
  const auto matches = [&](int first, int count) {
    video.write_crtc(kRasterCompare, static_cast<std::uint16_t>(first), 0xFFFF, video.next_event() - 1);
    int next = first + 1;
    int edges = 0;
    bool last = false;
    const std::uint32_t field = video.fields();
    while (video.fields() < field + 2) {
      video.run_to(video.next_event());
      if (video.raster_match() && !last) {
        ++edges;
        if (edges < count) {
          video.write_crtc(kRasterCompare, static_cast<std::uint16_t>(next++), 0xFFFF, video.next_event() - 1);
          CHECK_FALSE(video.raster_match());
        } else {
          video.write_crtc(kRasterCompare, 0x3FF, 0xFFFF, video.next_event() - 1);
        }
      }
      last = video.raster_match();
    }
    return edges;
  };
  CHECK(matches(100, 1) == 1);
  CHECK(matches(100, 5) == 5);
}

TEST_CASE("The X68000's six-button pad gives its extra buttons on the third pulse", "[x68000]") {
  using x68000::Gamepads;
  emu::ControllerDefinition controller("X68000");
  Gamepads pads(controller, Gamepads::Kind::SixButton, Gamepads::Kind::Joystick);
  emu::InputFrame input(controller);
  for (const char* name : {"P1 Up", "P1 A", "P1 B", "P1 X", "P1 Mode"}) {
    input.set_pressed(*controller.find_button(name), true);
  }
  pads.update(input);
  std::int64_t time = 10'000'000;
  // Low: up, down, two lines tied low, A and Start. High: the directions, B and C.
  CHECK((pads.read(0, time) & 0x6F) == 0x42);
  pads.set_common(0, true, time);
  CHECK((pads.read(0, time) & 0x6F) == 0x4E);
  for (int pulse = 0; pulse < 3; ++pulse) {
    pads.set_common(0, false, time += 1000);
    CHECK((pads.read(0, time) & 0x0F) == (pulse == 2 ? 0x00 : 0x02));
    pads.set_common(0, true, time += 1000);
  }
  CHECK((pads.read(0, time) & 0x0F) == 0x03);
  // After 1.5 ms the pad has forgotten the pulses.
  CHECK((pads.read(0, time + 400'000) & 0x0F) == 0x0E);
}

} // namespace vitrine::cores
