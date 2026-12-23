// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/fmtowns/clock.h"
#include "cores/fmtowns/fmtowns.h"
#include "cores/fmtowns/scsi.h"
#include "cores/fmtowns/video.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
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
