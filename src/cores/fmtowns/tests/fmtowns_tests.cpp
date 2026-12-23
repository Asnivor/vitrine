// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/fmtowns/cd_drive.h"
#include "cores/fmtowns/clock.h"
#include "cores/fmtowns/fmtowns.h"
#include "cores/fmtowns/scsi.h"
#include "cores/fmtowns/sprites.h"
#include "cores/fmtowns/video.h"
#include "devices/storage/optical/cd_image/cd_bundle.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/media/media_files.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace vitrine::cores {
namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

host::SessionOptions options() {
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions result;
  result.firmware = manager.provider(fmtowns_factory().firmware());
  return result;
}

bool has_firmware() {
  const auto firmware = options().firmware;
  return firmware("fmtowns.system").has_value() && firmware("fmtowns.system-ux").has_value() &&
         firmware("fmtowns.system-hr").has_value() && firmware("fmtowns.marty-1").has_value();
}

std::unique_ptr<host::Session> make(std::string_view model) {
  const auto& factory = fmtowns_factory();
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("model", std::string(model));
  return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options());
}

std::vector<std::uint8_t> load(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

// A disc under the local folder, each of which is in a folder of its own.
std::filesystem::path find_disc(std::string_view folder) {
  std::error_code error;
  for (const auto& entry : std::filesystem::directory_iterator(kLocal / "fmtowns/chd" / folder, error)) {
    if (entry.path().extension() == ".chd") {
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

int colours(host::Session& session) {
  const auto view = session.core().video();
  std::vector<std::uint32_t> seen;
  for (int y = 0; y < view.height; y += 2) {
    const auto row = view.row(y);
    seen.insert(seen.end(), row.begin(), row.end());
  }
  std::ranges::sort(seen);
  return static_cast<int>(std::ranges::distance(seen.begin(), std::ranges::unique(seen).begin()));
}

// Types a line on the keyboard, in lower case, and RETURN.
void type(host::Session& session, std::string_view text) {
  const auto press = [&](const std::string& key) {
    auto input = session.make_input();
    const auto index = session.core().controller().find_button("Key " + key);
    REQUIRE(index.has_value());
    input.set_pressed(*index, true);
    for (int i = 0; i < 5; ++i) {
      session.run_frame(input, {});
    }
    run(session, 5);
  };
  for (const char letter : text) {
    press(letter == ' ' ? "SPACE" : std::string(1, static_cast<char>(std::toupper(letter))));
  }
  press("RETURN");
}

// The text screen's plain characters, a line after another.
std::string text_screen(host::Session& session) {
  constexpr std::uint32_t kText = 0xC8000;
  auto* bus = session.core().service<emu::MemoryDomains>()->find("System Bus");
  std::string text;
  for (std::uint32_t cell = 0; cell < 80 * 25; ++cell) {
    const std::uint8_t letter = bus->peek(kText + cell * 2);
    text += letter >= 0x20 && letter < 0x7F ? static_cast<char>(letter) : ' ';
  }
  return text;
}

std::vector<std::string> models() {
  std::vector<std::string> result;
  for (const auto& option : fmtowns_factory().sync_schema().find("model")->options) {
    result.push_back(option.value);
  }
  return result;
}

} // namespace

TEST_CASE("Each FM Towns starts from its ROM (local)", "[fmtowns]") {
  if (!has_firmware()) {
    SKIP("Local FM Towns ROMs unavailable");
  }
  for (const std::string& model : models()) {
    CAPTURE(model);
    auto session = make(model);
    int seen = 0;
    for (int i = 0; i < 6; ++i) { // the maker's logo, which the Marty takes away again
      run(*session, 100);
      seen = std::max(seen, colours(*session));
    }
    CHECK(seen >= 2);
    CHECK(session->core().refresh_rate().to_double() > 50.0);
    CHECK(session->core().refresh_rate().to_double() < 63.0);
  }
}

TEST_CASE("The FM Towns replays exactly from a state (local)", "[fmtowns]") {
  if (!has_firmware()) {
    SKIP("Local FM Towns ROMs unavailable");
  }
  const auto disc = find_disc("splatth");
  for (const std::string& model : models()) {
    CAPTURE(model);
    auto session = make(model);
    if (!disc.empty()) {
      session->insert_media(0, load(disc), disc.filename().string());
    }
    run(*session, 900);
    const auto state = session->save_state();
    const auto play = [&] {
      auto input = session->make_input();
      for (int i = 0; i < 500; ++i) {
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

TEST_CASE("The FM Towns' DOS answers a typed line (local)", "[fmtowns]") {
  const auto archive = kLocal / "fmtowns/mame-sl/fmtowns_flop_orig/msdos31l36.zip";
  if (!has_firmware() || !std::filesystem::exists(archive)) {
    SKIP("Local FM Towns ROMs or MS-DOS disks unavailable");
  }
  auto session = make("towns");
  auto disks = host::read_media_files(archive, *session->core().service<emu::MediaBay>(), 1);
  REQUIRE_FALSE(disks.empty());
  session->insert_media(1, std::move(disks.front()));
  run(*session, 1300);
  REQUIRE(text_screen(*session).find("A>") != std::string::npos);
  type(*session, "ver");
  run(*session, 100);
  const std::string text = text_screen(*session);
  const auto line = text.find("A>ver");
  REQUIRE(line != std::string::npos);
  CHECK(text.find("MS-DOS version 3.10", line) != std::string::npos);
}

// The page tables are looked through for each line of a trace, which once took time from the machine.
TEST_CASE("Neither a trace nor loading a state changes what the FM Towns does (local)", "[fmtowns]") {
  const auto disc = find_disc("splatth");
  if (!has_firmware() || disc.empty()) {
    SKIP("Local FM Towns ROMs or disc unavailable");
  }
  auto session = make("towns");
  session->insert_media(0, load(disc), disc.filename().string());
  run(*session, 1500); // the game's program, with paging on
  const auto state = session->save_state();
  run(*session, 4);
  const auto alone = session->save_state();
  session->load_state(state);
  int lines = 0;
  auto* tracer = session->core().service<emu::Tracer>();
  tracer->set_trace_sink([&](const emu::TraceLine&) { ++lines; });
  run(*session, 4);
  tracer->set_trace_sink({});
  CHECK(lines > 1000);
  const bool unchanged = session->save_state() == alone; // not in the CHECK: a state is too much to print
  CHECK(unchanged);
}

namespace fmtowns {
namespace {

// A disk whose bytes say where they are.
class PatternDisk final : public devices::ScsiMedium {
public:
  [[nodiscard]] std::uint32_t blocks() const override { return 64; }
  void read_block(std::uint32_t block, std::span<std::uint8_t, kBlock> data) override {
    std::ranges::fill(data, static_cast<std::uint8_t>(block));
  }
  void write_block(std::uint32_t, std::span<const std::uint8_t, kBlock>) override {}
};

} // namespace

TEST_CASE("The FM Towns' SCSI registers read a block", "[fmtowns]") {
  PatternDisk disk;
  Scsi scsi;
  scsi.reset();
  std::int64_t time = kMillisecond;
  const auto wait_for = [&](int status) {
    for (int i = 0; i < 100'000; ++i) {
      time += kMicrosecond;
      if ((scsi.read(0xC32, time, &disk) & 0xF8) == status) {
        return true;
      }
    }
    return false;
  };
  scsi.write(0xC30, 0x01, time, &disk); // ID 0
  scsi.write(0xC32, 0x84, time, &disk); // SEL
  CHECK((scsi.read(0xC32, time, &disk) & 0x08) != 0);
  scsi.write(0xC32, 0xC2, time, &disk); // interrupts and DMA
  for (const int byte : {0x08, 0x00, 0x00, 0x05, 0x01, 0x00}) { // READ(6), block 5
    REQUIRE(wait_for(0x98));
    CHECK(scsi.interrupt());
    scsi.write(0xC30, static_cast<std::uint8_t>(byte), time, &disk);
    CHECK_FALSE(scsi.interrupt());
  }
  for (int i = 0; i < 512; ++i) {
    REQUIRE(wait_for(0xC8));
    REQUIRE(scsi.data_request());
    REQUIRE(scsi.dma_read(time, &disk) == 5);
  }
  REQUIRE(wait_for(0xD8));
  CHECK(scsi.read(0xC30, time, &disk) == 0); // GOOD
  REQUIRE(wait_for(0xF8));
  CHECK(scsi.read(0xC30, time, &disk) == 0);
  CHECK((scsi.read(0xC32, time, &disk) & 0x08) == 0);
}

TEST_CASE("The FM Towns' CD drive answers its commands", "[fmtowns]") {
  std::vector<std::uint8_t> image(2048 * 1000);
  for (std::size_t sector = 0; sector < 1000; ++sector) {
    std::fill_n(image.begin() + static_cast<std::ptrdiff_t>(sector * 2048), 2048, static_cast<std::uint8_t>(sector));
  }
  CdDrive drive(75);
  drive.reset();
  drive.insert(devices::optical::cd_from_image(image));
  std::int64_t time = kMillisecond;
  const auto send = [&](int command, std::initializer_list<int> parameters) {
    for (const int value : parameters) {
      drive.write(0x4C4, static_cast<std::uint8_t>(value), time);
    }
    for (std::size_t i = parameters.size(); i < 8; ++i) {
      drive.write(0x4C4, 0, time);
    }
    drive.write(0x4C2, static_cast<std::uint8_t>(command), time);
  };
  const auto pass = [&](std::int64_t for_time) {
    time += for_time;
    drive.run_to(time);
  };
  const auto answer = [&] {
    std::array<int, 4> bytes{};
    for (int& byte : bytes) {
      byte = drive.read(0x4C2, time);
    }
    return bytes;
  };
  drive.write(0x4C0, 0x03, time); // both interrupts on

  SECTION("a changed disc is told once") {
    send(0xA0, {}); // the state, with a status
    pass(kMillisecond);
    CHECK(answer() == std::array{0x21, 8, 0, 0});
    // The second status of that answer isn't left for the next command's.
    send(0xA0, {});
    pass(kMillisecond);
    CHECK(answer() == std::array{0, 0, 0, 0});
    CHECK((drive.read(0x4C0, time) & 0x02) == 0);
  }
  SECTION("a seek leaves it ready, and its interrupts come apart") {
    send(0xA0, {});
    pass(kMillisecond);
    send(0x60, {0x00, 0x08, 0x00}); // sector 450
    CHECK((drive.read(0x4C0, time) & 0x01) == 0);
    pass(kMillisecond);
    CHECK_FALSE(drive.interrupt());
    pass(4 * kMillisecond);
    CHECK(drive.interrupt());
    CHECK((drive.read(0x4C0, time) & 0x01) != 0);
  }
  SECTION("a seek to where the head is takes time too") {
    send(0xA0, {});
    pass(kMillisecond);
    CHECK(answer() == std::array{0x21, 8, 0, 0});
    send(0x60, {0x00, 0x02, 0x00}); // sector 0
    pass(5 * kMillisecond);
    CHECK(answer() == std::array{0, 0, 0, 0});
    CHECK((drive.read(0x4C0, time) & 0x02) == 0); // its end isn't there for the next command to find
    pass(20 * kMillisecond);
    CHECK(answer() == std::array{4, 0, 0, 0});
  }
  SECTION("sectors are read to the end that was asked for") {
    send(0xA0, {});
    pass(kMillisecond);
    drive.write(0x4C0, 0xC3, time);
    send(0x62, {0x00, 0x02, 0x05, 0x00, 0x02, 0x06}); // sectors 5 and 6
    std::vector<int> seen;
    for (int i = 0; i < 3000 && seen.size() < 2; ++i) {
      pass(kMillisecond);
      if ((drive.read(0x4C0, time) & 0xC0) != 0) {
        drive.write(0x4C0, 0xC3, time);
      }
      while ((drive.read(0x4C0, time) & 0x02) != 0) {
        if (answer()[0] == 0x22) {
          drive.write(0x4C6, 0x08, time); // through the port
          seen.push_back(drive.read(0x4C4, time));
          for (int byte = 1; byte < 2048; ++byte) {
            CHECK(drive.read(0x4C4, time) == seen.back());
          }
        }
      }
    }
    CHECK(seen == std::vector{5, 6});
  }
}

TEST_CASE("The FM Towns' sprites are drawn into the page that doesn't show", "[fmtowns]") {
  std::vector<std::uint8_t> pages(0x40000);
  std::vector<std::uint8_t> memory(Sprites::kMemoryBytes);
  const auto put_word = [&](std::size_t address, int value) {
    memory[address] = static_cast<std::uint8_t>(value);
    memory[address + 1] = static_cast<std::uint8_t>(value >> 8);
  };
  constexpr std::size_t kLast = 1023 * 8;
  put_word(kLast, 20);             // X
  put_word(kLast + 2, 10);         // Y
  put_word(kLast + 4, 0x100);      // pattern 256, not turned
  put_word(kLast + 6, 0x8000 | 0x200); // sixteen colours, palette 512
  memory[0x8000] = 0x02;           // the first dot is colour 2, the second colour 0
  put_word(0x4000 + 2 * 2, 0x1234);
  Sprites sprites(pages, memory, 75'000);
  sprites.reset();
  const auto set = [&](int address, int value) {
    sprites.write_address(static_cast<std::uint8_t>(address));
    sprites.write_data(static_cast<std::uint8_t>(value));
  };
  set(0, 0xFF); // from the last sprite on
  set(1, 0x83);
  std::ranges::fill(pages, std::uint8_t{0x80});
  sprites.vertical_sync(0);
  CHECK(sprites.busy());
  sprites.run_to(10 * kMillisecond);
  CHECK_FALSE(sprites.busy());
  const std::size_t page = static_cast<std::size_t>(sprites.page()) * 0x20000;
  const std::size_t dot = page + (10 * 256 + 20) * 2;
  CHECK((pages[dot] | pages[dot + 1] << 8) == 0x1234);
  CHECK(pages[dot + 3] == 0x80);
  CHECK(sprites.display_offset() == 0x20000 - page);

  // Turned off, a page already begun is finished all the same; no other is.
  sprites.vertical_sync(20 * kMillisecond);
  set(1, 0x03);
  sprites.run_to(40 * kMillisecond);
  CHECK_FALSE(sprites.busy());
  sprites.vertical_sync(60 * kMillisecond);
  CHECK_FALSE(sprites.busy());
}

TEST_CASE("The FM Towns' video memory has one mask and two windows", "[fmtowns]") {
  Video video(75'000);
  video.reset();
  for (int address = 0; address < 2; ++address) {
    video.write_mask_address(static_cast<std::uint8_t>(address));
    video.write_mask(0, address == 0 ? 0x0F : 0xFF);
    video.write_mask(1, 0xFF);
  }
  video.write_masked(0, 0xAA);
  CHECK(video.memory()[0] == 0x0A);
  video.write_masked(1, 0xAA);
  CHECK(video.memory()[1] == 0xAA);
  // The one-layer window takes its double words from the two layers in turn.
  CHECK(Video::interleaved(0) == 0);
  CHECK(Video::interleaved(5) == 0x40001);
  CHECK(Video::interleaved(8) == 4);
  CHECK(Video::interleaved(0x7FFFF) == 0x7FFFF);
}

} // namespace fmtowns
} // namespace vitrine::cores
