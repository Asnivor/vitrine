// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/amiga/amiga_core.h"
#include "cores/amiga/sdmac.h"
#include "emu/services.h"
#include "host/core_settings.h"
#include "host/firmware/firmware_manager.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace vitrine;
using cores::amiga::ScsiHardDisk;
using cores::amiga::Sdmac;

const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const auto kDisks = kLocal / "amiga/a3000";
const auto kWorkbench204 = kDisks / "workbench/wb204/367813-01_workbench.adf";
const auto kWorkbench31 = kDisks / "workbench/wb31/370300-98_workbench.adf";
const auto kSuperKickstart = kDisks / "kick/sk204/367245-06_kickstart.adf";

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    SKIP("Missing the local file " + path.filename().string());
  }
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

std::unique_ptr<host::Session> boot(std::map<std::string, std::string> values) {
  const auto& factory = cores::amiga_factory();
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  values.try_emplace("model", "a3000");
  emu::SettingsValues sync(factory.sync_schema());
  std::vector<std::string> given;
  for (const auto& [key, value] : values) {
    sync.set_from_string(key, value);
    given.push_back(key);
  }
  host::apply_model_defaults(factory, sync, given);
  host::fit_to_model(factory, sync);
  std::string error;
  try {
    return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
  } catch (const std::exception& exception) {
    error = exception.what();
  }
  SKIP("Missing local Amiga firmware: " + error);
  return nullptr;
}

std::size_t slot(emu::MediaBay& bay, std::string_view id) {
  for (std::size_t i = 0; i < bay.slots().size(); ++i) {
    if (bay.slots()[i].id == id) {
      return i;
    }
  }
  FAIL("no slot " << id);
  return 0;
}

void run(host::Session& session, int frames) {
  const auto input = session.make_input();
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input, {frame == frames - 1, true});
  }
}

double share(host::Session& session, std::uint32_t colour) {
  const emu::VideoView view = session.core().video();
  std::size_t count = 0;
  for (int y = 0; y < view.height; ++y) {
    for (const std::uint32_t pixel : view.row(y)) {
      count += pixel == colour ? 1 : 0;
    }
  }
  return static_cast<double>(count) / (static_cast<double>(view.width) * view.height);
}

constexpr std::uint32_t kGrey = 0xFFAAAAAAu; // Workbench 2 and 3's background

} // namespace

TEST_CASE("Super DMAC: the registers, a DMA transfer to memory and its interrupt", "[amiga][sdmac]") {
  struct Memory {
    std::vector<std::uint8_t> bytes = std::vector<std::uint8_t>(4096);
    int stalled = 0;
  } memory;
  Sdmac dmac({&memory, [](void* m, std::uint32_t at) { return static_cast<Memory*>(m)->bytes[at & 4095]; },
              [](void* m, std::uint32_t at, std::uint8_t value) { static_cast<Memory*>(m)->bytes[at & 4095] = value; },
              [](void* m, int cycles) { static_cast<Memory*>(m)->stalled += cycles; }},
             false);
  std::vector<std::uint8_t> image(64 * 512);
  image[0] = 'D';
  image[1] = 'O';
  image[2] = 'S';
  image[3] = 1;
  dmac.attach(0, devices::ImageStore(image));
  std::int64_t clock = 0;
  dmac.reset(clock);
  const auto chip_write = [&](int reg, int value) {
    dmac.write8(0xDD0041, static_cast<std::uint8_t>(reg), clock);
    dmac.write8(0xDD0043, static_cast<std::uint8_t>(value), clock);
  };
  const auto wait_status = [&] {
    for (int i = 0; i < 100000 && !dmac.irq(); ++i) {
      clock += 100;
      dmac.run_to(clock);
    }
    REQUIRE(dmac.irq());
    CHECK((dmac.read8(0xDD001F, clock) & 0xD0) == 0xD0); // INT_F, INTS, INT_P
    dmac.write8(0xDD0041, 0x17, clock);
    return dmac.read8(0xDD0043, clock);
  };
  dmac.write16(0xDD000A, 0x0004, clock); // INTENA
  CHECK(wait_status() == 0x00);          // the reset's
  CHECK((dmac.read8(0xDD001F, clock) & 0xF1) == 0x01);
  dmac.write16(0xDD000C, 0x0000, clock);
  dmac.write16(0xDD000E, 0x0101, clock);
  CHECK(dmac.read16(0xDD000E, clock) == 0x0100); // even addresses only
  chip_write(0x01, 0x88);
  chip_write(0x15, 0);
  // READ of block 32, the partition's first: the 32 before are the made-up rigid disk block's
  for (const auto [reg, value] : std::map<int, int>{{3, 8}, {4, 0}, {5, 0}, {6, 32}, {7, 1}, {8, 0}}) {
    chip_write(reg, value);
  }
  chip_write(0x12, 0);
  chip_write(0x13, 2);
  chip_write(0x14, 0);
  chip_write(0x18, 0x09);
  dmac.write16(0xDD0012, 0, clock); // ST_DMA
  CHECK(wait_status() == 0x16);
  CHECK(memory.bytes[0x100] == 'D');
  CHECK(memory.bytes[0x103] == 1);
  CHECK(dmac.read16(0xDD000E, clock) == 0x0300);
  CHECK(memory.stalled == 128 * 5);
}

TEST_CASE("Amiga 3000: a bare partition gets a rigid disk block that describes all of it", "[amiga][sdmac]") {
  std::vector<std::uint8_t> image(1760 * 512, 0x11);
  image[0] = 'D';
  image[1] = 'O';
  image[2] = 'S';
  image[3] = 0;
  ScsiHardDisk disk(devices::ImageStore(image), 1);
  CHECK(disk.blocks() == 1760 + 32);
  std::array<std::uint8_t, 512> block{};
  const auto value = [&](std::size_t index) {
    return static_cast<std::uint32_t>(block[index * 4]) << 24 | static_cast<std::uint32_t>(block[index * 4 + 1]) << 16 |
           static_cast<std::uint32_t>(block[index * 4 + 2]) << 8 | block[index * 4 + 3];
  };
  const auto sum = [&] {
    std::uint32_t total = 0;
    for (std::size_t index = 0; index < 64; ++index) {
      total += value(index);
    }
    return total;
  };
  disk.read_block(0, block);
  CHECK(value(0) == 0x5244534B);
  CHECK(sum() == 0);
  disk.read_block(1, block);
  CHECK(value(0) == 0x50415254);
  CHECK(sum() == 0);
  CHECK(block[39] == '1');
  CHECK((value(32 + 10) - value(32 + 9) + 1) * value(32 + 5) == 1760);
  disk.read_block(32, block);
  CHECK(block[0] == 'D');
  // a whole disk is left as it is
  image[0] = 'R';
  image[1] = 'D';
  image[2] = 'S';
  image[3] = 'K';
  CHECK(ScsiHardDisk(devices::ImageStore(image), 0).blocks() == 1760);
}

TEST_CASE("Amiga 3000: the ROM Kickstarts reach their boot picture (local)", "[amiga][amiga3000]") {
  for (const char* kickstart : {"2.04-a3000", "3.1-a3000"}) {
    INFO(kickstart);
    auto session = boot({{"kickstart", kickstart}});
    run(*session, 1200);
    const auto view = session->core().video();
    CHECK(view.rows_per_line == 1); // the display enhancer, on the 1950
    CHECK(share(*session, view.row(4)[4]) < 0.95);
  }
}

TEST_CASE("Amiga 3000 and 4000: Kickstart leaves the battery-backed clock as it was set (local)", "[amiga][amiga3000]") {
  for (const char* model : {"a3000", "a4000"}) {
    INFO(model);
    auto session = boot({{"model", model}, {"rtc_start", "1994-06-15 15:30:00"}});
    run(*session, 600);
    // the RP5C01's year, units and tens, in the time bank (1978 if Kickstart reset the clock)
    auto* domains = session->core().service<emu::MemoryDomains>();
    REQUIRE(domains != nullptr);
    emu::MemoryDomain* bus = nullptr;
    for (auto* domain : domains->domains()) {
      if (domain->name() == "System Bus") {
        bus = domain;
      }
    }
    REQUIRE(bus != nullptr);
    bus->poke(0xDC0000 + 0xD * 4 + 3, 8); // (Kickstart leaves the alarm bank selected)
    CHECK((bus->peek(0xDC0000 + 0xB * 4 + 3) & 15) == 4);
    CHECK((bus->peek(0xDC0000 + 0xC * 4 + 3) & 15) == 9);
  }
}

TEST_CASE("Amiga 3000: the 1.4 boot ROM starts Kickstart 2.04 from the SuperKickstart disk (local)",
          "[amiga][amiga3000][.slow]") {
  const auto disk = read_file(kSuperKickstart);
  const auto workbench = read_file(kWorkbench204);
  auto session = boot({{"kickstart", "1.4-a3000"}});
  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  bay->add(slot(*bay, "df0"), disk, "kickstart.adf");
  run(*session, 1000);
  // the menu asks which Kickstart, and from where: "Floppy" under "Kickstart 2.x"
  const auto& definition = session->core().controller();
  auto input = session->make_input();
  input.set_axis(definition.find_axis("P1 Mouse X").value(), 10);
  input.set_axis(definition.find_axis("P1 Mouse Y").value(), 2);
  for (int frame = 0; frame < 18; ++frame) {
    session->run_frame(input, {false, true});
  }
  run(*session, 32);
  input = session->make_input();
  input.set_pressed(definition.find_button("P1 Mouse Left").value(), true);
  for (int frame = 0; frame < 6; ++frame) {
    session->run_frame(input, {false, true});
  }
  run(*session, 2000);
  bay->select(slot(*bay, "df0"), bay->add(slot(*bay, "df0"), workbench, "workbench.adf"));
  run(*session, 4000);
  CHECK(share(*session, kGrey) > 0.5);
}

TEST_CASE("Amiga 3000: Workbench 2.04 and 3.1 start from a floppy disk and from a SCSI disk (local)",
          "[amiga][amiga3000][.slow]") {
  struct Boot {
    const char* kickstart;
    std::filesystem::path disk;
    const char* drive;
    const char* cpu_speed;
  };
  // At 16 MHz the SCSI interrupt falls inside exec's Wait(), whose user mode write the data cache's supervisor
  // entry has to give way to.
  const std::array<Boot, 6> boots = {{{"2.04-a3000", kWorkbench204, "df0", "25"},
                                      {"2.04-a3000", kWorkbench204, "dh0", "25"},
                                      {"3.1-a3000", kWorkbench31, "df0", "25"},
                                      {"3.1-a3000", kWorkbench31, "dh0", "25"},
                                      {"2.04-a3000", kWorkbench204, "dh0", "16"},
                                      {"3.1-a3000", kWorkbench31, "dh0", "16"}}};
  for (const auto& [kickstart, path, drive, cpu_speed] : boots) {
    INFO(kickstart << " " << drive << " " << cpu_speed << " MHz");
    const auto image = read_file(path);
    auto session = boot({{"kickstart", kickstart}, {"cpu_speed", cpu_speed}});
    auto* bay = session->core().service<emu::MediaBay>();
    REQUIRE(bay != nullptr);
    bay->add(slot(*bay, drive), image, "workbench");
    run(*session, 4000);
    CHECK(share(*session, kGrey) > 0.5);
    const auto state = session->save_state();
    run(*session, 60);
    const auto expected = session->digest();
    session->load_state(state);
    run(*session, 60);
    CHECK(session->digest() == expected);
  }
}

TEST_CASE("Amiga 3000: each speed and memory size replays deterministically (local)", "[amiga][amiga3000]") {
  const auto& factory = cores::amiga_factory();
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  for (const bool full : {false, true}) {
    emu::SettingsValues sync(factory.sync_schema());
    sync.set("model", full ? "a3000t" : "a3000");
    host::apply_model_defaults(factory, sync);
    if (full) {
      sync.set_from_string("cpu_speed", "16");
      sync.set_from_string("motherboard_ram", "16384");
      sync.set_from_string("zorro3_ram", "16384");
      sync.set_from_string("scsi_cd", "true");
    }
    host::fit_to_model(factory, sync);
    host::DeterminismReport report;
    try {
      report = host::verify_determinism(factory, sync, 300, 1, options);
    } catch (const std::exception& error) {
      SKIP(std::string("Missing local Amiga firmware: ") + error.what());
    }
    INFO(report.check << " at frame " << report.frame << ": " << report.detail);
    CHECK(report.passed);
  }
}
