// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Didaktik M and Kompakt, the Hobbit and MicroART's ATM Turbos (docs/zxspectrum.md). The hardware's tests run small
// programs in ROMs of their own; the rest needs the machines' ROMs, which are local only
// (tests/data/local/firmware/zxspectrum/clones), and skips without them.

#include "cores/registry.h"
#include "cores/shared/tests/local_session.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;

namespace {

using Bytes = std::vector<std::uint8_t>;

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
constexpr std::array<const char*, 6> kModels = {"DidaktikM", "DidaktikKompakt", "Hobbit",
                                                "AtmTurbo1", "AtmTurbo2",       "AtmTurbo2Plus"};
constexpr std::array<std::string_view, 9> kFirmware = {"zx.romdidaktikm", "zx.romdidaktikkompakt", "zx.romhobbit",
                                                       "zx.romatm1",      "zx.romatm2",            "zx.romatm2plus",
                                                       "zx.atmfont",      "zx.d80",                "zx.romtrdos"};
constexpr std::size_t kRomPage = 0x4000;
constexpr int kBootFrames = 250;
constexpr std::uint32_t kColour = 0x00FFFFFF;

const emu::CoreFactory& zx() {
  const auto* factory = cores::find_core("zxspectrum");
  REQUIRE(factory != nullptr);
  return *factory;
}

host::FirmwareManager& firmware() {
  static host::FirmwareManager manager(kLocal / "firmware", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  return manager;
}

bool have_firmware() {
  return std::ranges::count_if(zx().firmware(), [](const emu::FirmwareRequirement& requirement) {
           return std::ranges::find(kFirmware, requirement.id) != kFirmware.end() &&
                  firmware().resolve(requirement).found();
         }) == static_cast<std::ptrdiff_t>(kFirmware.size());
}

host::SessionOptions local_options() {
  host::SessionOptions chosen;
  chosen.firmware = firmware().provider(zx().firmware());
  return chosen;
}

// Every ROM filled with NOPs but for `program`, at the start of the machine's last 16K page.
host::SessionOptions program_options(const Bytes& program, std::size_t rom_size) {
  host::SessionOptions chosen;
  chosen.firmware = [program, rom_size](std::string_view id) -> std::optional<Bytes> {
    if (!id.starts_with("zx.rom") || id == "zx.romtrdos") {
      return Bytes(id == "zx.atmfont" ? 0x800 : kRomPage, 0x00);
    }
    Bytes image(rom_size, 0x00);
    std::ranges::copy(program, image.end() - static_cast<std::ptrdiff_t>(kRomPage));
    return image;
  };
  return chosen;
}

emu::SettingsValues sync_for(const std::string& model) {
  emu::SettingsValues sync(zx().sync_schema());
  sync.set("machine", model);
  return sync;
}

std::unique_ptr<host::Session> machine(const std::string& model, const host::SessionOptions& options) {
  return std::make_unique<host::Session>(zx(), sync_for(model), emu::SettingsValues(zx().settings_schema()), options);
}

void run(host::Session& session, int frames) {
  const auto idle = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(idle);
  }
}

void press(host::Session& session, std::initializer_list<const char*> names) {
  auto input = session.make_input();
  for (const auto* name : names) {
    const auto button = session.controller().find_button(name);
    INFO(name);
    REQUIRE(button.has_value());
    input.set_pressed(*button, true);
  }
  for (int i = 0; i < 4; ++i) {
    session.run_frame(input);
  }
  run(session, 8);
}

emu::MemoryDomain& domain(host::Session& session, std::string_view name) {
  auto* found = session.core().service<emu::MemoryDomains>()->find(name);
  INFO(name);
  REQUIRE(found != nullptr);
  return *found;
}

std::uint64_t cpu_register(host::Session& session, std::string_view name) {
  for (const auto& value : session.core().service<emu::Debuggable>()->registers()) {
    if (value.name == name) {
      return value.value;
    }
  }
  FAIL("no register " << name);
  return 0;
}

// How many times a frame the program's loop goes round, counted in HL.
int loops_in_frame(host::Session& session) {
  run(session, 3);
  const auto before = cpu_register(session, "HL");
  run(session, 1);
  return static_cast<int>((cpu_register(session, "HL") - before) & 0xFFFF);
}

// The screen as 24 lines of characters, read with a font at &3D00 of `rom_name`.
std::string screen_text(host::Session& session, std::string_view rom_name, std::string_view screen) {
  const auto& rom = domain(session, rom_name);
  const auto& ram = domain(session, screen);
  std::string out;
  for (int row = 0; row < 24; ++row) {
    std::string line;
    for (int column = 0; column < 32; ++column) {
      char found = '?';
      for (int glyph = 0; glyph < 96 && found == '?'; ++glyph) {
        bool same = true;
        for (int y = 0; y < 8 && same; ++y) {
          const auto address = static_cast<std::uint64_t>(((row & 0x18) << 8) | (y << 8) | ((row & 7) << 5) | column);
          same = rom.peek(static_cast<std::uint64_t>(0x3D00 + glyph * 8 + y)) == ram.peek(address);
        }
        if (same) {
          found = static_cast<char>(' ' + glyph);
        }
      }
      line += found;
    }
    while (!line.empty() && line.back() == ' ') {
      line.pop_back();
    }
    out += line + "\n";
  }
  return out;
}

void append(Bytes& program, std::initializer_list<int> code) {
  for (const int byte : code) {
    program.push_back(static_cast<std::uint8_t>(byte));
  }
}

// LD BC,port : LD A,value : OUT (C),A
void output(Bytes& program, int port, int value) {
  append(program, {0x01, port & 0xFF, port >> 8, 0x3E, value, 0xED, 0x79});
}

// LD A,value : LD (address),A
void store(Bytes& program, int address, int value) {
  append(program, {0x3E, value, 0x32, address & 0xFF, address >> 8});
}

constexpr int kAtmRomSize = 0x10000;

// Turns an ATM Turbo 2's memory manager on: this ROM page at 0, then RAM pages 5 and 2 and `top_page`; `control` is
// port &77's data. DOS's ports stay in reach.
Bytes atm2_start(int top_page, int control) {
  Bytes program{0xF3};
  output(program, 0x00F7, 0x3C);
  output(program, 0x40F7, 0x7A);
  output(program, 0x80F7, 0x7D);
  output(program, 0xC0F7, 0x40 | (~top_page & 0x3F));
  output(program, 0x0177, control);
  return program;
}

constexpr std::initializer_list<int> kStop = {0x18, 0xFE};
constexpr std::initializer_list<int> kCount = {0x23, 0x18, 0xFD};  // loop: INC HL : JR loop

} // namespace

// The T34VG1 holds each access to memory until its slot in four T-states: INC HL (6) and JR (12) take 20, not 18.
TEST_CASE("Spectrum clones: the Didaktik M's gate array holds every access to memory", "[zx][clones]") {
  Bytes program{0xF3};
  append(program, kCount);
  constexpr int kFrame = 256 * 312;
  auto didaktik = machine("DidaktikM", program_options(program, kRomPage));
  const int held = loops_in_frame(*didaktik);
  CHECK(held >= kFrame / 20 - 1);
  CHECK(held <= kFrame / 20 + 1);
  const auto rate = didaktik->core().refresh_rate();
  CHECK(static_cast<double>(rate.num) / static_cast<double>(rate.den) > 50.0);
  CHECK(static_cast<double>(rate.num) / static_cast<double>(rate.den) < 50.1);

  auto hobbit = machine("Hobbit", program_options(program, kRomPage));  // (no contention)
  const int unheld = loops_in_frame(*hobbit);
  CHECK(unheld >= 69888 / 18 - 1);
  CHECK(unheld <= 69888 / 18 + 1);
}

TEST_CASE("Spectrum clones: the ATM Turbo 2's memory manager, speed and palette", "[zx][clones]") {
  constexpr int kSpectrumMode = 0x03;
  constexpr int kTurbo = 0x08;
  for (const bool turbo : {false, true}) {
    INFO("turbo " << turbo);
    // Page 32 is a 2+'s second half megabyte; a Turbo 2 has 32 pages, so there it is page 0.
    auto program = atm2_start(32, kSpectrumMode | (turbo ? kTurbo : 0));
    store(program, 0xC000, 0x5A);
    output(program, 0xFFFE, 0x02);  // the border: colour 2
    append(program, {0x3E, 0xEF, 0xD3, 0xFF});  // LD A,&EF : OUT (&FF),A: strong green, nothing else
    append(program, kCount);
    auto plus = machine("AtmTurbo2Plus", program_options(program, kAtmRomSize));
    const int loops = loops_in_frame(*plus);
    const int expected = 448 * 312 / (turbo ? 18 : 36);
    CHECK(loops >= expected - 1);
    CHECK(loops <= expected + 1);
    CHECK(domain(*plus, "RAM - BANK 32").peek(0) == 0x5A);
    CHECK(domain(*plus, "RAM - BANK 0").peek(0) != 0x5A);
    CHECK((plus->core().video().row(4)[4] & kColour) == 0x00AA00);

    auto two = machine("AtmTurbo2", program_options(program, kAtmRomSize));
    run(*two, 3);
    CHECK(domain(*two, "RAM - BANK 0").peek(0) == 0x5A);
  }
}

// Mode 0: two dots to the byte, from page 1, page 5, and each one's upper half in turn; mode 2: a bitmap and a byte of
// two colours for each eight half dots.
TEST_CASE("Spectrum clones: the ATM Turbo 2's 320 by 200 and 640 by 200 pictures", "[zx][clones]") {
  constexpr std::uint32_t kBlue = 0x0000AA;
  constexpr std::uint32_t kRed = 0xAA0000;
  constexpr std::uint32_t kGreen = 0x00AA00;
  constexpr int kLeft = (48 - 32) * 2;
  // the row that starts with `expected` where the wide picture does
  const auto shows = [](host::Session& session, const std::vector<std::uint32_t>& expected) {
    const auto& video = session.core().video();
    for (int y = 0; y < video.height; ++y) {
      const auto row = video.row(y);
      bool same = true;
      for (std::size_t x = 0; x < expected.size() && same; ++x) {
        same = (row[static_cast<std::size_t>(kLeft) + x] & kColour) == expected[x];
      }
      if (same) {
        return true;
      }
    }
    return false;
  };
  {
    auto program = atm2_start(1, 0x00);
    store(program, 0xC000, 0x0A);  // red, blue
    store(program, 0x4000, 0x21);  // blue, green
    store(program, 0xE000, 0x14);  // green, red
    append(program, kStop);
    auto session = machine("AtmTurbo2Plus", program_options(program, kAtmRomSize));
    run(*session, 3);
    CHECK(shows(*session, {kRed, kRed, kBlue, kBlue, kBlue, kBlue, kGreen, kGreen, kGreen, kGreen, kRed, kRed}));
  }
  {
    auto program = atm2_start(1, 0x02);
    store(program, 0xC000, 0x0A);  // red on blue
    store(program, 0x4000, 0xA5);
    append(program, kStop);
    auto session = machine("AtmTurbo2Plus", program_options(program, kAtmRomSize));
    run(*session, 3);
    CHECK(shows(*session, {kRed, kBlue, kRed, kBlue, kBlue, kRed, kBlue, kRed}));
  }
}

TEST_CASE("Spectrum clones: the ATM Turbo 2 reads its hard disk", "[zx][clones]") {
  auto program = atm2_start(0, 0x03);
  append(program, {
                      0x3E, 0x01, 0xD3, 0x4F,              // one sector
                      0x3E, 0x03, 0xD3, 0x6F,              // sector 3
                      0xAF, 0xD3, 0x8F, 0xD3, 0xAF,        //
                      0x3E, 0xE0, 0xD3, 0xCF,              // the master, by block address
                      0x3E, 0x20, 0xD3, 0xEF,              // read
                      0xDB, 0xEF, 0xE6, 0x88, 0xFE, 0x08,  // wait: IN A,(&EF) : AND &88 : CP 8
                      0x20, 0xF8,                          // JR NZ,wait
                      0xAF, 0xDB, 0x0F, 0x6F,              // XOR A : IN A,(&0F) : LD L,A
                      0x3E, 0x01, 0xDB, 0x0F, 0x67,        // LD A,1 : IN A,(&0F) : LD H,A (port &010F)
                  });
  append(program, kStop);
  auto session = machine("AtmTurbo2", program_options(program, kAtmRomSize));
  Bytes image(1024 * 1024, 0x00);
  image[3 * 512] = 0x34;
  image[3 * 512 + 1] = 0x12;
  const auto slots = session->core().service<emu::MediaBay>()->slots();
  const auto hdd = std::ranges::find(slots, "hdd", &emu::MediaSlot::id);
  REQUIRE(hdd != slots.end());
  session->insert_media(static_cast<std::size_t>(hdd - slots.begin()), image, "disk.img");
  run(*session, 60);
  CHECK(cpu_register(*session, "HL") == 0x1234);
}

TEST_CASE("Spectrum clones: the Didaktik M and Kompakt start and answer a typed line (local)", "[zx][clones][local]") {
  if (!have_firmware()) {
    SKIP("the clones' ROMs are local only (tests/data/local/firmware/zxspectrum/clones)");
  }
  for (const char* model : {"DidaktikM", "DidaktikKompakt"}) {
    INFO(model);
    auto session = cores::start_or_skip(zx(), sync_for(model), local_options());
    run(*session, kBootFrames);
    const auto banner = screen_text(*session, "ROM", "RAM - BANK 0 (Screen)");
    for (const auto& keys : {std::initializer_list<const char*>{"Key P"},
                             {"Key 6"},
                             {"Key Symbol Shift", "Key B"},
                             {"Key 7"},
                             {"Key Return"}}) {
      press(*session, keys);
    }
    run(*session, 20);
    const auto text = screen_text(*session, "ROM", "RAM - BANK 0 (Screen)");
    INFO("at the start:\n" << banner << "\nthen:\n" << text);
    CHECK(text.starts_with("42\n"));
  }
}

TEST_CASE("Spectrum clones: the Didaktik M, Hobbit and ATM Turbos are deterministic (local)",
          "[zx][clones][determinism][local]") {
  if (!have_firmware()) {
    SKIP("the clones' ROMs are local only");
  }
  for (const char* model : kModels) {
    INFO(model);
    const auto report = host::verify_determinism(zx(), sync_for(model), 300, 7, local_options());
    INFO(report.check << " at frame " << report.frame << ": " << report.detail);
    CHECK(report.passed);
  }
}
