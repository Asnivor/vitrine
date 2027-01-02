// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/amiga/amiga_core.h"
#include "cores/amiga/amiga_keyboard.h"
#include "cores/amiga/amiga_media.h"
#include "cores/amiga/whdload.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "emu/services.h"
#include "host/core_settings.h"
#include "host/firmware/firmware_manager.h"
#include "host/runner.h"
#include "host/session.h"
#include "support/temp_path.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace {

using namespace vitrine;
const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const auto kWorkbench13 = kLocal / "amiga/tosec/Commodore/Amiga/Operating Systems/Workbench" /
                          "Workbench v1.3 rev 34.20 (1988)(Commodore)(A500-A2000)(GB)(Disk 1 of 2)(Workbench)" /
                          "Workbench v1.3 rev 34.20 (1988)(Commodore)(A500-A2000)(GB)(Disk 1 of 2)(Workbench).adf";

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

std::vector<std::uint8_t> whdload_icon(std::initializer_list<std::string_view> tool_types) {
  std::vector<std::uint8_t> icon(78);
  icon[0] = 0xe3;
  icon[1] = 0x10;
  const auto put32 = [&](std::size_t at, std::uint32_t value) {
    icon[at] = static_cast<std::uint8_t>(value >> 24);
    icon[at + 1] = static_cast<std::uint8_t>(value >> 16);
    icon[at + 2] = static_cast<std::uint8_t>(value >> 8);
    icon[at + 3] = static_cast<std::uint8_t>(value);
  };
  put32(54, 1);
  icon.resize(82);
  put32(78, static_cast<std::uint32_t>((tool_types.size() + 1) * 4));
  for (std::string_view tool_type : tool_types) {
    const std::size_t at = icon.size();
    icon.resize(icon.size() + 4);
    put32(at, static_cast<std::uint32_t>(tool_type.size()));
    icon.insert(icon.end(), tool_type.begin(), tool_type.end());
  }
  return icon;
}

std::unique_ptr<host::Session> boot(const std::map<std::string, std::string>& sync_values = {}) {
  const auto& factory = cores::amiga_factory();
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  emu::SettingsValues sync(factory.sync_schema());
  std::vector<std::string> given;
  for (const auto& [key, value] : sync_values) {
    sync.set_from_string(key, value); // by the setting's type ("true" for a switch)
    given.push_back(key);
  }
  // each model's own defaults where the test didn't choose (the CD32's 2 MB of chip RAM, its pad), as the host does
  host::apply_model_defaults(factory, sync, given);
  host::fit_to_model(factory, sync);
  std::unique_ptr<host::Session> session;
  std::string error;
  try {
    session = std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
  } catch (const std::exception& exception) {
    error = exception.what();
  }
  if (!session) {
    SKIP("Missing local Amiga firmware: " + error);
  }
  return session;
}

// The media bay's slot with this id ("df0", "dh0", "cd"): its number moves with the drives fitted.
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

// The distinct colours in the picture.
std::set<std::uint32_t> colours(host::Session& session) {
  const emu::VideoView view = session.core().video();
  std::set<std::uint32_t> result;
  for (int y = 0; y < view.height; ++y) {
    for (const std::uint32_t pixel : view.row(y)) {
      result.insert(pixel);
    }
  }
  return result;
}

// The share of the picture in one colour.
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

} // namespace

TEST_CASE("Amiga: WHDLoad packs list every slave and the icon's name and options", "[amiga][amigawhd]") {
  const std::vector<cores::amiga::PackEntry> one{{"Game/One.Slave", {1}, false}};
  const auto single = cores::amiga::whdload_slaves(one);
  REQUIRE(single.size() == 1);
  CHECK(single[0].slave == "Game/One.Slave");
  CHECK(single[0].name == "One");
  CHECK(single[0].options == std::vector<std::string>{"Preload"});
  CHECK_FALSE(single[0].icon);

  const std::vector<cores::amiga::PackEntry> three{
      {"Game/A.Slave", {1}, false}, {"Game/A.info", whdload_icon({"SLAVE=A.Slave", "PRELOAD", "CUSTOM1=10"}), false},
      {"Game/B.Slave", {2}, false}, {"Game/B.info", whdload_icon({"SLAVE=B.Slave", "PAL"}), false},
      {"Game/C.Slave", {3}, false}, {"Game/C.info", whdload_icon({"SLAVE=C.Slave", "NTSC"}), false},
  };
  const auto choices = cores::amiga::whdload_slaves(three);
  REQUIRE(choices.size() == 3);
  CHECK(choices[0].name == "A");
  CHECK(choices[1].name == "B");
  CHECK(choices[2].name == "C");
  CHECK(choices[0].options == std::vector<std::string>{"PRELOAD", "CUSTOM1=10"});
  CHECK(choices[1].options == std::vector<std::string>{"PAL"});
  CHECK(choices[2].options == std::vector<std::string>{"NTSC"});
  CHECK(choices[0].icon);
  CHECK(choices[1].icon);
  CHECK(choices[2].icon);

  cores::amiga::WhdloadKit kit;
  kit.whdload.assign(5000, 0x4e);
  const auto default_disk = cores::amiga::whdload_disk(three, kit);
  CHECK(default_disk.slave == "Game/A.Slave");
  const auto second_disk = cores::amiga::whdload_disk(three, kit, "Game/B.Slave");
  CHECK(second_disk.slave == "Game/B.Slave");
  CHECK(second_disk.command.find("PAL") != std::string::npos);
}

TEST_CASE("Amiga 500: Kickstart 1.3 draws the insert-disk picture (local)", "[amiga][amigaboot]") {
  auto session = boot();
  run(*session, 300);
  // The hand and the disk: Kickstart 1.3's white background (colour 0 = 0xFFF) with black, blue and grey.
  const auto picture = colours(*session);
  CHECK(picture.size() >= 4);
  CHECK(share(*session, 0xFFFFFFFFu) > 0.5);
  CHECK(picture.contains(0xFF7777CCu)); // the disk's blue, 0x77C
}

TEST_CASE("Amiga: the borders are those outside the view, not the window the system opens above it (local)",
          "[amiga][crop]") {
  auto session = boot();
  emu::SettingsValues settings(cores::amiga_factory().settings_schema());
  settings.set("borders", std::string("crop"));
  session->put_settings(settings);
  run(*session, 600);
  // Kickstart 1.3's insert-disk screen: a 320-pixel view (640 here) at the standard place, 81/2C, of 200 or 256 lines.
  const auto used = session->core().video().used;
  INFO(used.w << "x" << used.h << "+" << used.x << "+" << used.y);
  CHECK(std::abs(used.x - 64) <= 4);
  CHECK(std::abs(used.w - 640) <= 4);
  CHECK(std::abs(used.y - 36) <= 4);
  CHECK((std::abs(used.h - 400) <= 4 || std::abs(used.h - 512) <= 4));
}

TEST_CASE("Amiga 500: an NTSC picture has its own 243 lines, on the same screen as PAL's 287 (local)",
          "[amiga][amigaboot]") {
  for (const char* video : {"pal", "ntsc"}) {
    auto session = boot({{"video", video}});
    const int rows = std::string_view(video) == "ntsc" ? 486 : 574;
    CHECK(session->core().video().height == rows);
    run(*session, 400);
    const auto picture = session->core().video();
    REQUIRE(picture.height == rows);
    CHECK(picture.virtual_height == 576);
    // Kickstart's screen is white to the edges, but for the last line, which a short frame hasn't
    for (const int row : {0, rows / 2, rows - 3}) {
      CHECK(picture.pixels[row * picture.pitch] == 0xFFFFFFFF);
    }
  }
}

TEST_CASE("Amiga 500: each Kickstart and model starts (local)", "[amiga][amigaboot]") {
  for (const auto& [model, kickstart] : std::map<std::string, std::string>{{"a500", "1.2"},
                                                                           {"a2000", "1.3"},
                                                                           {"a500plus", "2.04"},
                                                                           {"a600", "2.05-350"},
                                                                           {"a1200", "3.1-a1200"},
                                                                           {"a4000", "3.1-a4000"},
                                                                           {"cd32", "cd32"},
                                                                           {"cdtv", "1.3"},
                                                                           {"a1000", "1.2"}}) {
    auto session = boot({{"model", model}, {"kickstart", kickstart}});
    // the CD32's and CDTV's own start screens come after their drives' checks
    run(*session, model == "cd32" || model == "cdtv" ? 1500 : 400);
    INFO(model << " with Kickstart " << kickstart);
    CHECK(colours(*session).size() >= 4);
  }
}

TEST_CASE("Amiga 500: Kickstart reads the controls every frame once it is up (local)", "[amiga][amigalag]") {
  // Lag frames are the ones in which nothing read the controls. Kickstart's input handler reads the mouse counters
  // every vertical blank once exec is running, so the insert-disk screen has none; the reset and memory check
  // before it are lag frames.
  auto session = boot();
  const auto input = session->make_input();
  int lagged_early = 0;
  int lagged_late = 0;
  for (int frame = 0; frame < 400; ++frame) {
    const bool lagged = session->run_frame(input, {false, true}).lagged;
    if (lagged && frame < 10) {
      ++lagged_early;
    }
    if (lagged && frame >= 300) {
      ++lagged_late;
    }
  }
  CHECK(lagged_early > 0);
  CHECK(lagged_late == 0);
}

TEST_CASE("Amiga 500: 600 frames give 12 seconds of audio at 50 Hz (local)", "[amiga][amigasound]") {
  auto session = boot();
  std::size_t samples = 0;
  const auto input = session->make_input();
  for (int frame = 0; frame < 600; ++frame) {
    session->run_frame(input, {false, true});
    samples += session->core().audio().frames();
  }
  CHECK(samples > 48000 * 12 - 960);
  CHECK(samples < 48000 * 12 + 960);
}

TEST_CASE("Amiga 500: the state round-trips and replays deterministically (local)", "[amiga][amigastate]") {
  auto session = boot();
  run(*session, 120);
  const auto state = session->save_state();
  run(*session, 60);
  const auto expected = session->digest();
  session->load_state(state);
  run(*session, 60);
  CHECK(session->digest() == expected);
}

TEST_CASE("Amiga 500: Workbench 1.3 boots from DF0 to the CLI (local)", "[amiga][amigadisk][.slow]") {
  if (!std::filesystem::exists(kWorkbench13)) {
    SKIP("Missing the local Workbench 1.3 disk");
  }
  auto session = boot();
  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  bay->add(0, read_file(kWorkbench13), kWorkbench13.filename().string());
  run(*session, 1500);
  // The AmigaDOS window on Workbench 1.3's blue (0x05A) background.
  CHECK(share(*session, 0xFF0055AAu) > 0.2);
}

TEST_CASE("Amiga keyboard: every key has a raw code, a place on the on-screen keyboard and a unique name",
          "[amiga][amigakeys]") {
  std::set<std::string> names;
  std::set<std::uint8_t> codes;
  for (const auto& key : cores::amiga::keys()) {
    CHECK(names.insert(key.control).second);
    CHECK(codes.insert(key.raw_code).second);
    CHECK(key.raw_code <= 0x67);
  }
  std::set<std::string> placed;
  for (const auto& row : cores::amiga::keyboard_layout()) {
    for (const auto& cap : row.keys) {
      if (!cap.control.empty()) {
        placed.insert(cap.control);
      }
    }
  }
  CHECK(placed == names);
  for (const auto& [control, host] : cores::amiga::default_bindings()) {
    CHECK((names.contains(control) || control.starts_with("P1 Mouse ") || control.starts_with("P2 ")));
  }
}

TEST_CASE("Amiga: an IPF becomes an extended ADF whose tracks hold AmigaDOS sectors (local)", "[amiga][amigaipf]") {
  const auto path = kLocal / "amiga/ipf/Datastorm.ipf";
  if (!std::filesystem::exists(path)) {
    SKIP("Missing the local Datastorm IPF");
  }
  const auto ipf = read_file(path);
  REQUIRE(devices::is_ipf(ipf));
  const auto disk = devices::flux_from_ipf(ipf);
  const auto eadf = cores::amiga::eadf_from_flux(disk);
  REQUIRE(eadf.size() > 12);
  CHECK(std::string(eadf.begin(), eadf.begin() + 8) == "UAE-1ADF");
  const int tracks = (eadf[10] << 8) | eadf[11];
  CHECK(tracks >= 160);
  // Track 0: the first entry's bit count, then its bits; AmigaDOS writes 11 sectors, each after a 0x4489 0x4489 sync.
  const auto be32 = [&](std::size_t at) {
    return (std::uint32_t{eadf[at]} << 24) | (std::uint32_t{eadf[at + 1]} << 16) | (std::uint32_t{eadf[at + 2]} << 8) |
           eadf[at + 3];
  };
  // Each track in the image; AmigaDOS writes 11 sectors a track, each after a 0x4489 0x4489 sync, and the
  // header and data checksums (the XOR of the odd/even MFM longwords, masked) must hold.
  std::size_t offset = 12 + 12 * static_cast<std::size_t>(tracks);
  int bad_tracks = 0;
  std::string report;
  for (int track = 0; track < 160; ++track) {
    const std::uint32_t bytes = be32(12 + 12 * static_cast<std::size_t>(track) + 4);
    const std::uint32_t bits = be32(12 + 12 * static_cast<std::size_t>(track) + 8);
    const auto bit = [&](std::uint32_t at) { return (eadf[offset + (at % bits) / 8] >> (7 - (at % bits) % 8)) & 1; };
    const auto mfm_long = [&](std::uint32_t at) {
      std::uint32_t value = 0;
      for (int index = 0; index < 32; ++index) {
        value = (value << 1) | static_cast<std::uint32_t>(bit(at + static_cast<std::uint32_t>(index)));
      }
      return value;
    };
    int good = 0;
    int syncs = 0;
    std::uint32_t window = 0;
    for (std::uint32_t at = 0; at < bits; ++at) {
      window = (window << 1) | static_cast<std::uint32_t>(bit(at));
      if (window != 0x44894489u) {
        continue;
      }
      ++syncs;
      const std::uint32_t start = at + 1; // the info longword's odd half
      std::uint32_t header = 0;
      for (int index = 0; index < 10; ++index) {
        header ^= mfm_long(start + static_cast<std::uint32_t>(index) * 32);
      }
      const auto decode = [&](std::uint32_t at_odd) {
        return ((mfm_long(at_odd) & 0x55555555u) << 1) | (mfm_long(at_odd + 32) & 0x55555555u);
      };
      std::uint32_t data = 0;
      for (int index = 0; index < 256; ++index) {
        data ^= mfm_long(start + 14 * 32 + static_cast<std::uint32_t>(index) * 32);
      }
      if ((header & 0x55555555u) == decode(start + 10 * 32) && (data & 0x55555555u) == decode(start + 12 * 32)) {
        ++good;
      }
    }
    const bool in_image = disk.track(track / 2, track % 2) != nullptr;
    if (!in_image) {
      CHECK(good == 0); // an unformatted track: noise, no sectors
      offset += bytes;
      continue;
    }
    if (track < 4 || good != 11) {
      report += "track " + std::to_string(track) + ": " + std::to_string(bits) + " bits, " + std::to_string(syncs) +
                " syncs, " + std::to_string(good) + " good\n";
    }
    bad_tracks += good == 11 ? 0 : 1;
    offset += bytes;
  }
  INFO(report);
  CHECK(bad_tracks == 0);
}

TEST_CASE("Amiga: a disk of a PC or an Atari ST goes into the drive (local)", "[amiga][amigaipf]") {
  // every track nothing but an address mark of the PC's format, three times A1 and FE, again and again
  constexpr int kTracks = 160, kMarks = 500, kBytes = kMarks * 24;
  std::vector<std::uint8_t> image{'U', 'A', 'E', '-', '1', 'A', 'D', 'F', 0, 0, 0, kTracks};
  const auto put32 = [&](std::uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8) {
      image.push_back(static_cast<std::uint8_t>(value >> shift));
    }
  };
  for (int track = 0; track < kTracks; ++track) {
    put32(1); // as it is on the disk, and not AmigaDOS's
    put32(kBytes);
    put32(kBytes * 8);
  }
  constexpr std::array<std::uint8_t, 8> kMark{0x44, 0x89, 0x44, 0x89, 0x44, 0x89, 0x55, 0x54};
  for (int mark = 0; mark < kTracks * kMarks; ++mark) {
    image.insert(image.end(), kMark.begin(), kMark.end());
    image.insert(image.end(), 24 - kMark.size(), 0xAA);
  }
  auto session = boot();
  auto* const bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  session->insert_media(slot(*bay, "df0"), image, "st.adf", "st.adf"); // which never came back once
  run(*session, 5);
  CHECK(bay->slots()[slot(*bay, "df0")].id == "df0");
}

TEST_CASE("Amiga 500: Insanity Fight boots from its IPF to the language menu (local)", "[amiga][amigaipf]") {
  const auto path = kLocal / "amiga/ipf/Insanity Fight (1987)(Microdeal)(de-en).ipf";
  if (!std::filesystem::exists(path)) {
    SKIP("Missing the local Insanity Fight IPF");
  }
  auto session = boot();
  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  bay->add(0, read_file(path), path.filename().string());
  run(*session, 1500);
  // Kickstart's insert-disk picture has 4 colours; the game's star field and logo many more.
  CHECK(colours(*session).size() > 16);
}

TEST_CASE("Amiga 500: Datastorm's loader reads its tracks across their gaps (local)", "[amiga][amigaipf]") {
  // It reads 12 sectors in one go and looks for the sync marks at whole words: those after the gap are there only when
  // each mark begins a new word.
  const auto path = kLocal / "amiga/ipf/Datastorm.ipf";
  if (!std::filesystem::exists(path)) {
    SKIP("Missing the local Datastorm IPF");
  }
  auto session = boot();
  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  bay->add(0, read_file(path), path.filename().string());
  run(*session, 3400);
  CHECK(colours(*session).size() > 16); // its title picture
}

TEST_CASE("Amiga: the exec hook and the trace see every instruction while set (local)", "[amiga]") {
  auto session = boot();
  auto* hooks = session->core().service<emu::ExecHooks>();
  auto* tracer = session->core().service<emu::Tracer>();
  REQUIRE(hooks != nullptr);
  REQUIRE(tracer != nullptr);
  std::uint64_t executed = 0;
  std::uint64_t traced = 0;
  bool rom = false;
  hooks->set_exec_hook([&](std::uint64_t address) {
    ++executed;
    rom = rom || address >= 0xF80000;
  });
  tracer->set_trace_sink([&](const emu::TraceLine& line) { traced += line.disassembly.empty() ? 0 : 1; });
  run(*session, 2);
  CHECK(executed > 1000); // Kickstart's start-up
  CHECK(traced == executed);
  CHECK(rom);
  hooks->set_exec_hook({});
  tracer->set_trace_sink({});
  const auto before = executed;
  run(*session, 2);
  CHECK(executed == before);
}

TEST_CASE(
    "Amiga: the step hook gives the stack pointer and the interrupts taken, as the jukebox's ripper needs (local)",
    "[amiga]") {
  auto session = boot();
  run(*session, 300); // Kickstart up, its vertical blank interrupt running
  auto* hooks = session->core().service<emu::ExecHooks>();
  auto* memory = session->core().service<emu::MemoryDomains>();
  REQUIRE(hooks != nullptr);
  REQUIRE(memory != nullptr);
  emu::MemoryDomain* bus = memory->find("System Bus");
  REQUIRE(bus != nullptr);
  // the 68000's autovectors, levels 1 to 7 (0x64 to 0x7C): where an interrupt's handler starts
  std::set<std::uint64_t> handlers;
  for (std::uint64_t vector = 0x64; vector <= 0x7C; vector += 4) {
    handlers.insert(static_cast<std::uint64_t>(bus->peek(vector)) << 24 | bus->peek(vector + 1) << 16 |
                    bus->peek(vector + 2) << 8 | bus->peek(vector + 3));
  }
  std::uint64_t steps = 0;
  std::uint64_t interrupts = 0;
  std::uint64_t in_handlers = 0;
  bool sp_even = true;
  std::uint64_t supervisor_sr = 0;
  REQUIRE(hooks->set_step_hook([&](const emu::ExecHooks::Step& step) {
    ++steps;
    sp_even = sp_even && step.sp % 2 == 0 && step.sp != 0;
    if (step.interrupt) {
      ++interrupts;
      in_handlers += handlers.contains(step.pc) ? 1 : 0;
      // the exception frame on the supervisor stack: the status register as it was, then the return address
      const auto sr = static_cast<std::uint64_t>(bus->peek(step.sp)) << 8 | bus->peek(step.sp + 1);
      supervisor_sr += (sr & 0x0700) < 0x0700 ? 1 : 0;
    }
  }));
  run(*session, 50);
  hooks->set_step_hook({});
  CHECK(steps > 10'000);
  CHECK(interrupts >= 50); // at least the vertical blank's, every frame
  CHECK(in_handlers == interrupts);
  CHECK(supervisor_sr == interrupts);
  CHECK(sp_even);
}

TEST_CASE("Amiga CD32: no keyboard as sold, one on the AUX socket when chosen (local)", "[amiga][amigacd32]") {
  {
    auto session = boot({{"model", "cd32"}});
    CHECK_FALSE(session->controller().find_button("Key A"));
    CHECK(session->core().service<emu::OnScreenKeyboard>() == nullptr);
  }
  auto session = boot({{"model", "cd32"}, {"aux_keyboard", "true"}});
  CHECK(session->controller().find_button("Key A"));
  CHECK(session->core().service<emu::OnScreenKeyboard>() != nullptr);
  // the other models keep theirs, whatever the setting says
  auto a1200 = boot({{"model", "a1200"}});
  CHECK(a1200->controller().find_button("Key A"));
}

TEST_CASE("Amiga 500: Workbench 1.3 boots from an HDF in DH0, and the state carries the disk (local)",
          "[amiga][amigahdf][.slow]") {
  if (!std::filesystem::exists(kWorkbench13)) {
    SKIP("Missing the local Workbench 1.3 disk");
  }
  auto session = boot();
  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const auto slots = bay->slots();
  REQUIRE(slots.size() == 3); // DF0, DF1 (two drives, the default) and the hard disk
  CHECK(slots[2].id == "dh0");
  // A floppy image is an OFS volume, and an HDF without an RDB is a bare partition: the same bytes.
  bay->add(slot(*bay, "dh0"), read_file(kWorkbench13), "workbench13.hdf");
  run(*session, 1500);
  // The Workbench screen (0x05A blue) with its title bar: the startup-sequence ran from DH0.
  CHECK(share(*session, 0xFF0055AAu) > 0.5);
  const auto state = session->save_state();
  run(*session, 60);
  const auto expected = session->digest();
  session->load_state(state);
  run(*session, 60);
  CHECK(session->digest() == expected);
}

// A state holds what was written to a disk, however large the disk is.
TEST_CASE("Amiga: a hard disk goes back with a state, whether it was written before it or after it (local)",
          "[amiga][amigahdf]") {
  if (!std::filesystem::exists(kWorkbench13)) {
    SKIP("Missing the local Workbench 1.3 disk");
  }
  // Twice the size that vAmiga's own snapshot holds.
  constexpr std::size_t kSize = std::size_t{200} * 1024 * 1024;
  auto disk = read_file(kWorkbench13);
  const auto other = disk;
  disk.resize(kSize);
  auto session = boot();
  auto* bay = session->core().service<emu::MediaBay>();
  const auto dh0 = slot(*bay, "dh0");
  bay->add(dh0, std::move(disk), "large.hdf");
  run(*session, 200);
  const auto state = session->save_state();
  CHECK(state.size() < kSize / 20);
  run(*session, 400);
  const auto expected = session->digest();
  const auto later = session->save_state();
  // Another disk in between: the state brings its own back.
  bay->add(dh0, other, "small.hdf");
  session->select_media(dh0, 1);
  run(*session, 50);
  session->load_state(state);
  CHECK(bay->current(dh0) == 0);
  run(*session, 400);
  CHECK(session->digest() == expected);
  CHECK((session->save_state().size() == later.size()));
}

TEST_CASE("Amiga 500: after a reset the hard disk boots again (its controller is found anew) (local)",
          "[amiga][amigahdf][.slow]") {
  if (!std::filesystem::exists(kWorkbench13)) {
    SKIP("Missing the local Workbench 1.3 disk");
  }
  auto session = boot();
  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  bay->add(slot(*bay, "dh0"), read_file(kWorkbench13), "workbench13.hdf");
  run(*session, 1500);
  REQUIRE(share(*session, 0xFF0055AAu) > 0.5);
  // the Reset key (as Ctrl-Amiga-Amiga, or a program's RESET instruction: LoadModule reboots so) pulls the reset line,
  // and the autoconfig boards are configured again; the hard disk's controller with them
  auto input = session->make_input();
  const auto reset = session->controller().find_button("Reset");
  REQUIRE(reset);
  input.set_pressed(*reset, true);
  session->run_frame(input);
  input.set_pressed(*reset, false);
  run(*session, 1500);
  CHECK(share(*session, 0xFF0055AAu) > 0.5); // Workbench again, not Kickstart's insert-disk picture
}

TEST_CASE("Amiga 500: a hard disk read from its file boots, replays from a state, and its file is left alone (local)",
          "[amiga][amigahdf][.slow]") {
  if (!std::filesystem::exists(kWorkbench13)) {
    SKIP("Missing the local Workbench 1.3 disk");
  }
  // the same bytes as the test above, as a file the core reads as the machine goes (an image of gigabytes is not
  // read into memory: Session::add_media_file)
  const auto file = std::filesystem::temp_directory_path() / "vitrine-amiga-streamed.hdf";
  const auto bytes = read_file(kWorkbench13);
  {
    std::ofstream out(file, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }
  {
    auto session = boot();
    auto* bay = session->core().service<emu::MediaBay>();
    REQUIRE(bay != nullptr);
    session->insert_media_file(slot(*bay, "dh0"), file, "streamed.hdf");
    REQUIRE(session->media().size() == 1);
    CHECK(session->media()[0].sha1.starts_with(host::kSampledMediaPrefix));
    CHECK(session->media()[0].image.empty());
    run(*session, 1500);
    CHECK(share(*session, 0xFF0055AAu) > 0.5); // the Workbench screen: the startup-sequence ran from DH0
    const auto state = session->save_state();
    run(*session, 60);
    const auto expected = session->digest();
    session->load_state(state);
    run(*session, 60);
    CHECK(session->digest() == expected);
    // the machine's media history replays onto a fresh one (a movie's media), the file again by its path
    auto again = boot();
    again->replay_media(session->media_history(), session->media());
    auto* again_bay = again->core().service<emu::MediaBay>();
    REQUIRE(again_bay != nullptr);
    CHECK(again_bay->queue(slot(*again_bay, "dh0")) == std::vector<std::string>{"streamed.hdf"});
  }
  CHECK(read_file(file) == bytes); // never written back
  std::filesystem::remove(file);
}

// A blank 1 MB hard disk image read from its file, and whatever is kept beside it, gone afterwards.
struct StreamedImage {
  std::filesystem::path path = test::temp_path("amiga-changes.hdf");
  std::vector<std::uint8_t> original = std::vector<std::uint8_t>(1024 * 1024);
  StreamedImage() {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(original.data()), static_cast<std::streamsize>(original.size()));
  }
  ~StreamedImage() {
    std::error_code ec;
    for (const char* suffix : {"", ".vtd", ".vtd.bak"}) {
      std::filesystem::remove(std::filesystem::path(path) += suffix, ec);
    }
  }
};

// The machine with that image in DH0, its changes kept; `poke` writes to the disk as the machine's controller does.
struct KeptMachine {
  std::unique_ptr<host::Session> session = boot();
  emu::MediaBay* bay = session->core().service<emu::MediaBay>();
  std::size_t dh0 = slot(*bay, "dh0");

  explicit KeptMachine(const StreamedImage& image, bool write_image = false) {
    session->set_image_changes({true, write_image});
    session->insert_media_file(dh0, image.path, "changes.hdf");
  }
  void poke(std::uint64_t offset, std::uint8_t value) {
    bay->write_file_part(dh0, offset, std::vector<std::uint8_t>(512, value));
  }
  // The byte at an offset the machine has written, if it has.
  [[nodiscard]] std::optional<std::uint8_t> written(std::uint64_t offset) const {
    std::optional<std::uint8_t> found;
    bay->file_parts(dh0, [&](std::uint64_t at, std::span<const std::uint8_t> bytes) {
      if (offset >= at && offset < at + bytes.size()) {
        found = bytes[static_cast<std::size_t>(offset - at)];
      }
    });
    return found;
  }
};

TEST_CASE("Amiga: a large hard disk's changes are kept beside it (local)", "[amiga][amigahdf][imagechanges]") {
  const StreamedImage image;
  const auto kept = host::image_changes_path(image.path);
  {
    KeptMachine machine(image);
    CHECK(machine.bay->file_writes(machine.dh0) == 0); // opening it writes nothing
    machine.session->save_image_changes(true);
    CHECK_FALSE(std::filesystem::exists(kept)); // nothing to keep yet
    machine.poke(8192, 0x11);
    machine.session->save_image_changes(false); // it has just written: wait
    CHECK_FALSE(std::filesystem::exists(kept));
    machine.session->save_image_changes(false); // and now it has stopped
    CHECK(std::filesystem::exists(kept));
  }
  CHECK(read_file(image.path) == image.original);

  SECTION("they are back in the next session, and after an eject") {
    KeptMachine machine(image);
    CHECK(machine.written(8192) == 0x11);
    machine.poke(8192, 0x22);
    machine.session->eject_media(machine.dh0);
    machine.session->select_media(machine.dh0, 0);
    CHECK(machine.written(8192) == 0x22);
  }
  SECTION("a loaded state's disk is the one kept, the newer one beside it as a backup") {
    KeptMachine machine(image);
    const auto state = machine.session->save_state();
    machine.poke(8192, 0x33);
    machine.session->load_state(state); // (which keeps the 0x33 first)
    CHECK(machine.written(8192) == 0x11);
    machine.session->save_image_changes(true);
    CHECK(host::load_image_changes(kept)->parts.at(0).bytes.at(0) == 0x11);
    CHECK(host::load_image_changes(std::filesystem::path(kept) += ".bak")->parts.at(0).bytes.at(0) == 0x33);
  }
  SECTION("a movie carries them, and neither it nor its playback changes them") {
    host::Movie movie;
    {
      KeptMachine machine(image);
      machine.session->start_recording("test");
      run(*machine.session, 2);
      machine.poke(16384, 0x44);
      machine.session->save_image_changes(true);
      movie = machine.session->movie()->movie();
    }
    CHECK(movie.anchor_state.has_value());
    CHECK(host::load_image_changes(kept)->parts.size() == 1);
    KeptMachine machine(image);
    machine.poke(8192, 0x55); // a later session's, kept as the movie starts
    machine.session->start_playback(movie, {});
    CHECK(machine.written(8192) == 0x11);
    machine.session->stop_movie();
    machine.poke(8192, 0x66);
    machine.session->save_image_changes(true);
    CHECK(host::load_image_changes(kept)->parts.at(0).bytes.at(0) == 0x55);
  }
  SECTION("written into the image only when asked") {
    {
      KeptMachine machine(image);
      machine.session->write_images();
      CHECK(read_file(image.path) == image.original);
    }
    KeptMachine machine(image, true);
    machine.session->write_images();
    CHECK_FALSE(std::filesystem::exists(kept));
    auto expected = image.original;
    std::fill_n(expected.begin() + 8192, 512, std::uint8_t{0x11});
    CHECK(read_file(image.path) == expected);
  }
  SECTION("changes made to another image are neither used nor overwritten") {
    auto other = image.original;
    other[0] = 1;
    std::ofstream(image.path, std::ios::binary)
        .write(reinterpret_cast<const char*>(other.data()), static_cast<std::streamsize>(other.size()));
    const auto before = read_file(kept);
    KeptMachine machine(image);
    CHECK_FALSE(machine.written(8192));
    machine.poke(0, 0x77);
    machine.session->save_image_changes(true);
    CHECK(read_file(kept) == before);
  }
}

TEST_CASE("Amiga 500: a state taken at the Workbench restores exactly and replays its picture and sound (local)",
          "[amiga][amigastate][.slow]") {
  if (!std::filesystem::exists(kWorkbench13)) {
    SKIP("Missing the local Workbench 1.3 disk");
  }
  auto session = boot();
  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  bay->add(0, read_file(kWorkbench13), kWorkbench13.filename().string());
  run(*session, 1500);
  const auto state = session->save_state();
  std::vector<host::FrameDigest> expected;
  for (int frame = 0; frame < 60; ++frame) {
    run(*session, 1);
    expected.push_back(session->digest());
  }
  session->load_state(state);
  // The same machine gives the same bytes: nothing outside the machine (the host's clock, the last picture drawn)
  // is in the state.
  CHECK(session->save_state() == state);
  // vAmiga's audio pipeline (samplers, filters, volumes) is in the state too, so the sound replays exactly.
  for (int frame = 0; frame < 60; ++frame) {
    run(*session, 1);
    const auto digest = session->digest();
    INFO("frame " << frame);
    REQUIRE(digest.video == expected[static_cast<std::size_t>(frame)].video);
    REQUIRE(digest.audio == expected[static_cast<std::size_t>(frame)].audio);
  }
}

TEST_CASE("Amiga: every model replays deterministically from a state under random input (local)",
          "[amiga][amigastate]") {
  const auto& factory = cores::amiga_factory();
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  // The input devices' state (the keys held, the mouse, the joystick) and the clock are in the state; the A2000's
  // and A500 Plus's clock counts emulated time.
  for (const char* model : {"a500", "a1000", "a500plus", "a600", "a2000", "a1200", "a4000", "cd32", "cdtv"}) {
    emu::SettingsValues sync(factory.sync_schema());
    sync.set("model", model);
    host::apply_model_defaults(factory, sync); // as the host gives each model (the CD32's 2 MB, its pad)
    host::fit_to_model(factory, sync);
    host::DeterminismReport report;
    try {
      report = host::verify_determinism(factory, sync, 300, 1, options);
    } catch (const std::exception& error) {
      SKIP(std::string("Missing local Amiga firmware: ") + error.what());
    }
    INFO(model << ": " << report.check << " at frame " << report.frame << ": " << report.detail);
    CHECK(report.passed);
  }
}

namespace {

const auto kWhdloadPacks = kLocal / "amiga/whdload/packs";

std::string entry_names(const std::vector<cores::amiga::PackEntry>& entries) {
  std::string names;
  for (const auto& entry : entries) {
    names += entry.path + "\n";
  }
  return names;
}

} // namespace

TEST_CASE("Amiga: a WHDLoad pack unpacks from LHA and zip, and its icon names the slave (local)", "[amiga][amigawhd]") {
  const auto lha_path = kWhdloadPacks / "Lemmings_v1.5_Files_2089.lha";
  const auto zip_files = kWhdloadPacks / "x/Datastorm";
  if (!std::filesystem::exists(lha_path)) {
    SKIP("Missing the local WHDLoad packs");
  }
  const auto lha = read_file(lha_path);
  REQUIRE(cores::amiga::is_lha(lha));
  const auto entries = cores::amiga::unpack_lha(lha);
  REQUIRE(entries);
  INFO(entry_names(*entries));
  CHECK(std::ranges::count_if(*entries, [](const cores::amiga::PackEntry& e) { return !e.directory; }) == 166);
  const auto slave = std::ranges::find_if(
      *entries, [](const cores::amiga::PackEntry& e) { return e.path == "LemmingsFiles/LemmingsFiles.Slave"; });
  REQUIRE(slave != entries->end());
  CHECK(slave->data.size() == 2036);
  const auto icon = std::ranges::find_if(
      *entries, [](const cores::amiga::PackEntry& e) { return e.path == "LemmingsFiles/LemmingsFiles.info"; });
  REQUIRE(icon != entries->end());
  const auto tool_types = cores::amiga::icon_tool_types(icon->data);
  CHECK(std::ranges::find(tool_types, std::string("SLAVE=LemmingsFiles.Slave")) != tool_types.end());

  // The files as a zip gives them, kept together, come back the same.
  std::vector<emu::NamedFile> files;
  for (const auto& entry : *entries) {
    files.push_back({entry.path + (entry.directory ? "/" : ""), entry.data});
  }
  const auto pack = cores::amiga::pack_from_files(files);
  REQUIRE(pack);
  const auto again = cores::amiga::unpack_pack(*pack);
  REQUIRE(again);
  CHECK(again->size() == entries->size());
  CHECK(again->front().data == entries->front().data);
  // A folder survives the round trip, even with nothing in it (a game's save folder).
  files.push_back({"LemmingsFiles/saves/", {}});
  const auto with_folder = cores::amiga::unpack_pack(*cores::amiga::pack_from_files(files));
  REQUIRE(with_folder);
  CHECK(std::ranges::any_of(
      *with_folder, [](const cores::amiga::PackEntry& e) { return e.directory && e.path == "LemmingsFiles/saves"; }));
  // Without a slave it isn't a pack.
  const std::vector<emu::NamedFile> no_slave{{"readme.txt", entries->front().data}};
  CHECK_FALSE(cores::amiga::pack_from_files(no_slave));
}

TEST_CASE("Amiga: a WHDLoad pack's disk is the same every time and starts the icon's slave (local)",
          "[amiga][amigawhd]") {
  const auto lha_path = kWhdloadPacks / "Lemmings_v1.5_Files_2089.lha";
  if (!std::filesystem::exists(lha_path)) {
    SKIP("Missing the local WHDLoad packs");
  }
  const auto entries = cores::amiga::unpack_lha(read_file(lha_path));
  REQUIRE(entries);
  cores::amiga::WhdloadKit kit;
  kit.whdload.assign(5000, 0x4E);
  const auto first = cores::amiga::whdload_disk(*entries, kit);
  const auto second = cores::amiga::whdload_disk(*entries, kit);
  CHECK(first.hdf == second.hdf);
  CHECK(first.hdf.size() % 16384 == 0);
  CHECK(first.slave == "LemmingsFiles/LemmingsFiles.Slave");
  CHECK(first.command.find("\"LemmingsFiles.Slave\"") != std::string::npos);
  CHECK(first.command.find("PRELOAD") != std::string::npos);
  // An FFS root ("DOS\1").
  CHECK(first.hdf[0] == 'D');
  CHECK(first.hdf[3] == 1);
  // No slave: refused.
  const std::vector<cores::amiga::PackEntry> nothing{{"ReadMe", {1, 2, 3}}};
  CHECK_THROWS(cores::amiga::whdload_disk(nothing, kit));
}

TEST_CASE("Amiga 600: a WHDLoad pack in DH0 boots into the game (local)", "[amiga][amigawhd][.slow]") {
  const auto lha_path = kWhdloadPacks / "Lemmings_v1.5_Files_2089.lha";
  if (!std::filesystem::exists(lha_path)) {
    SKIP("Missing the local WHDLoad packs");
  }
  auto session = boot({{"model", "a600"}, {"fast_ram", "2048"}});
  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  bay->add(slot(*bay, "dh0"), read_file(lha_path), lha_path.filename().string());
  run(*session, 1500);
  // The Psygnosis owl and Lemmings' menu are far more colourful than Kickstart's or the Shell's screens.
  CHECK(colours(*session).size() > 12);
}

TEST_CASE("Amiga 500: an empty drive's polling clicks count as head steps (local)", "[amiga][amigasound]") {
  auto session = boot();
  auto* activity = session->core().service<emu::DriveActivity>();
  REQUIRE(activity != nullptr);
  run(*session, 100);
  const auto before = activity->drives().front().steps;
  run(*session, 500);
  const auto drives = activity->drives();
  CHECK_FALSE(drives.front().disk);
  // Kickstart steps the head out and back every few seconds to see whether a disk has gone in.
  CHECK(drives.front().steps >= before + 2);
}

TEST_CASE("Amiga 500: a WHDLoad pack on Kickstart 1.3 is refused with the WHDLoad preset offered (local)",
          "[amiga][amigawhd]") {
  const auto lha_path = kWhdloadPacks / "Lemmings_v1.5_Files_2089.lha";
  if (!std::filesystem::exists(lha_path)) {
    SKIP("Missing the local WHDLoad packs");
  }
  auto session = boot();
  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  std::string preset;
  try {
    bay->add(slot(*bay, "dh0"), read_file(lha_path), lha_path.filename().string());
  } catch (const emu::MediaNeedsConfig& need) {
    preset = need.preset();
  }
  CHECK(preset == "whdload");
  CHECK(bay->queue(1).empty()); // refused before it joined the queue
  // the preset exists and is a machine that can take it
  const auto presets = cores::amiga_factory().presets();
  CHECK(std::ranges::any_of(presets, [](const emu::MachinePreset& p) { return p.id == "whdload"; }));
}

TEST_CASE("Amiga: the presets are machines each model can be, and are recognised", "[amiga]") {
  const auto& factory = cores::amiga_factory();
  for (const auto& preset : factory.presets()) {
    emu::SettingsValues sync(factory.sync_schema());
    REQUIRE(host::apply_preset(factory, sync, preset.id));
    INFO(preset.id);
    CHECK(host::fit_to_model(factory, sync).empty());
    CHECK(host::matching_preset(factory, sync) == preset.id);
  }
}

TEST_CASE("Amiga CD32: Fly Harder boots from its CD to its story screens (local)", "[amiga][amigacd32][.slow]") {
  const auto dir = kLocal / "amiga/cd32";
  const auto cue = dir / "Fly Harder (Europe).cue";
  const auto bin = dir / "Fly Harder (Europe).bin";
  if (!std::filesystem::exists(cue) || !std::filesystem::exists(bin)) {
    SKIP("Missing the local CD32 disc");
  }
  auto session = boot({{"model", "cd32"}});
  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  std::size_t cd = bay->slots().size();
  for (std::size_t i = 0; i < bay->slots().size(); ++i) {
    if (bay->slots()[i].id == "cd") {
      cd = i;
    }
  }
  REQUIRE(cd < bay->slots().size());
  const auto cue_bytes = read_file(cue);
  const auto bin_bytes = read_file(bin);
  const std::vector<emu::NamedFile> files{{cue.filename().string(), cue_bytes}, {bin.filename().string(), bin_bytes}};
  auto bundle = bay->merge_files(cd, files);
  REQUIRE(bundle);
  bay->add(cd, std::move(*bundle), "Fly Harder (Europe)");
  // the drive spins up (8.8 s), the TOC is read, the game loads at single speed
  run(*session, 2600);
  CHECK(colours(*session).size() > 16);
  // a state with the drive mid-read restores and replays exactly
  const auto state = session->save_state();
  run(*session, 60);
  const auto expected = session->digest();
  session->load_state(state);
  run(*session, 60);
  CHECK(session->digest() == expected);
}

TEST_CASE("Amiga 500: the four-player adapter's sticks reach the CIAs as the CPU reads them (local)",
          "[amiga][amigaports]") {
  auto session = boot({{"parallel", "4player"}});
  // A boot block that copies CIA-A's port B (the parallel data lines) to $100 and CIA-B's port A (BUSY, POUT, SEL)
  // to $101, round and round: move.b $BFE101,$100; move.b $BFD000,$101; bra.s back.
  std::vector<std::uint8_t> disk(901120, 0);
  const std::vector<std::uint8_t> code{0x13, 0xF9, 0x00, 0xBF, 0xE1, 0x01, 0x00, 0x00, 0x01, 0x00, 0x13,
                                       0xF9, 0x00, 0xBF, 0xD0, 0x00, 0x00, 0x00, 0x01, 0x01, 0x60, 0xEA};
  disk[0] = 'D';
  disk[1] = 'O';
  disk[2] = 'S';
  disk[10] = 0x03;
  disk[11] = 0x70; // the root block, 880
  std::copy(code.begin(), code.end(), disk.begin() + 12);
  std::uint32_t sum = 0;
  for (std::size_t i = 0; i < 1024; i += 4) {
    const std::uint32_t word = (std::uint32_t{disk[i]} << 24) | (std::uint32_t{disk[i + 1]} << 16) |
                               (std::uint32_t{disk[i + 2]} << 8) | disk[i + 3];
    const std::uint32_t before = sum;
    sum += word;
    sum += sum < before ? 1 : 0; // the carry wraps round
  }
  sum = ~sum;
  for (int i = 0; i < 4; ++i) {
    disk[4 + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(sum >> (24 - 8 * i));
  }
  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  bay->add(0, disk, "ports.adf");
  auto* memory = session->core().service<emu::MemoryDomains>();
  REQUIRE(memory != nullptr);
  emu::MemoryDomain* bus = memory->find("System Bus");
  REQUIRE(bus != nullptr);

  run(*session, 400);
  CHECK(bus->peek(0x100) == 0xFF);
  CHECK((bus->peek(0x101) & 0x05) == 0x05);

  auto input = session->make_input();
  const auto press = [&](const char* name) {
    const auto button = session->controller().find_button(name);
    REQUIRE(button);
    input.set_pressed(*button, true);
  };
  press("P3 Up");
  press("P3 Fire");
  press("P4 Right");
  session->run_frame(input, {true, true});
  session->run_frame(input, {true, true});
  CHECK(bus->peek(0x100) == 0x7E);          // P3's up on bit 0, P4's right on bit 7
  CHECK((bus->peek(0x101) & 0x05) == 0x01); // P3's fire pulls SEL low, BUSY stays high
}

// The CDTV's own CD player, with a disc of a silent track and a loud one.
TEST_CASE("Amiga CDTV: the remote control plays an audio CD (local)", "[amiga][amigacdtv]") {
  auto session = boot({{"model", "cdtv"}});
  constexpr std::size_t kTrack = 2352 * 75 * 30;
  std::vector<std::uint8_t> sound(kTrack * 2);
  for (std::size_t i = kTrack; i < sound.size(); i += 2) { // a square wave
    sound[i + 1] = (i / 400) % 2 != 0 ? 0x30 : 0xD0;
  }
  constexpr std::string_view kCue = "FILE \"a.bin\" BINARY\n  TRACK 01 AUDIO\n    INDEX 01 00:00:00\n"
                                    "  TRACK 02 AUDIO\n    INDEX 01 00:30:00\n";
  const std::vector<std::uint8_t> cue(kCue.begin(), kCue.end());
  const std::vector<emu::NamedFile> files{{"disc.cue", cue}, {"a.bin", sound}};
  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const std::size_t cd = slot(*bay, "cd");
  auto bundle = bay->merge_files(cd, files);
  REQUIRE(bundle.has_value());
  session->insert_media(cd, std::move(*bundle), "disc");
  run(*session, 1000);
  const auto press = [&](const char* control) {
    auto input = session->make_input();
    input.set_pressed(*session->controller().find_button(control), true);
    for (int frame = 0; frame < 5; ++frame) {
      session->run_frame(input, {true, true});
    }
    run(*session, 100);
  };
  const auto loud = [&] {
    const auto samples = session->core().audio().samples;
    return std::ranges::any_of(samples, [](std::int16_t sample) { return sample > 2000; });
  };
  press("Remote Play");
  CHECK_FALSE(loud());
  press("Remote Forward");
  CHECK(loud());
  press("Remote Play"); // pause
  CHECK_FALSE(loud());
  press("Remote Play");
  CHECK(loud());
  press("Remote Stop");
  CHECK_FALSE(loud());
  press("Key Keypad 2"); // the remote's number keys are the keypad's
  press("Key Keypad Enter");
  CHECK(loud());
}

TEST_CASE("Amiga CDTV: Turrican boots from its CHD to the title screen (local)", "[amiga][amigacdtv][.slow]") {
  const auto chd = kLocal / "amiga/cdtv/Turrican (Germany).chd";
  if (!std::filesystem::exists(chd)) {
    SKIP("Missing the local CDTV disc");
  }
  auto session = boot({{"model", "cdtv"}});
  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  std::size_t cd = bay->slots().size();
  for (std::size_t i = 0; i < bay->slots().size(); ++i) {
    if (bay->slots()[i].id == "cd") {
      cd = i;
    }
  }
  REQUIRE(cd < bay->slots().size());
  bay->add(cd, read_file(chd), "Turrican (Germany)");
  // the CDTV's start screen, its drive's check, the game loading at single speed through the DMAC
  run(*session, 900);
  CHECK(colours(*session).size() > 16);
  // a state with the drive mid-read restores and replays exactly
  const auto state = session->save_state();
  run(*session, 60);
  const auto expected = session->digest();
  session->load_state(state);
  run(*session, 60);
  CHECK(session->digest() == expected);
}

TEST_CASE("Amiga CD32, CDTV and A570: their NVRAM is kept between sessions as save RAM (local)",
          "[amiga][amigasaveram]") {
  for (const auto& [model, name, size] : std::vector<std::tuple<std::string, std::string, std::size_t>>{
           {"cd32", "CD32-nvram", 1024}, {"cdtv", "CDTV-nvram", 16384}, {"a570", "A570-nvram", 2048}}) {
    INFO(model);
    auto session = model == "a570" ? boot({{"model", "a500"}, {"cd_drive", "a570"}}) : boot({{"model", model}});
    auto* save_ram = session->core().service<emu::SaveRam>();
    REQUIRE(save_ram != nullptr);
    CHECK(save_ram->save_ram_name() == name);
    std::vector<std::uint8_t> data(size);
    for (std::size_t i = 0; i < size; ++i) {
      data[i] = static_cast<std::uint8_t>(i * 13 + 5);
    }
    save_ram->load_save_ram(data);
    CHECK(save_ram->save_ram() == data);
    // a file of the wrong size is a fresh battery
    save_ram->load_save_ram(std::vector<std::uint8_t>(7, 0xAA));
    CHECK(save_ram->save_ram() == std::vector<std::uint8_t>(size, 0));
  }
  // the other models have none
  auto a500 = boot();
  CHECK(a500->core().service<emu::SaveRam>() == nullptr);
}

TEST_CASE("Amiga CD32: Pinball Fantasies plays its CD audio without the ROM overlay coming back (local)",
          "[amiga][amigacd32][.slow]") {
  const auto chd = kLocal / "amiga/cd32/Pinball Fantasies (Europe).chd";
  if (!std::filesystem::exists(chd)) {
    SKIP("Missing the local CD32 disc");
  }
  auto session = boot({{"model", "cd32"}});
  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  std::size_t cd = bay->slots().size();
  for (std::size_t i = 0; i < bay->slots().size(); ++i) {
    if (bay->slots()[i].id == "cd") {
      cd = i;
    }
  }
  REQUIRE(cd < bay->slots().size());
  bay->add(cd, read_file(chd), "Pinball Fantasies (Europe)");
  // The cd.device raises CIA-A's PA0 to play (on the CD32 the CD audio's mute); taken as the overlay, it put Kickstart
  // back over the vectors and the stack, and the game crashed at about frame 1117.
  run(*session, 2200);
  auto* memory = session->core().service<emu::MemoryDomains>();
  REQUIRE(memory != nullptr);
  emu::MemoryDomain* bus = memory->find("System Bus");
  REQUIRE(bus != nullptr);
  const auto vector = [&](std::uint32_t address) {
    return std::uint32_t{bus->peek(address)} << 24 | std::uint32_t{bus->peek(address + 1)} << 16 |
           std::uint32_t{bus->peek(address + 2)} << 8 | bus->peek(address + 3);
  };
  CHECK((vector(0x20) & 0xFF000000u) == 0); // the privilege violation vector points somewhere real
  CHECK(colours(*session).size() > 16);     // the table menu
}

namespace {

// A bootable ADF whose boot block is `code` (DOS, its checksum, the root block at 880).
std::vector<std::uint8_t> boot_disk(const std::vector<std::uint8_t>& code) {
  std::vector<std::uint8_t> disk(901120, 0);
  disk[0] = 'D';
  disk[1] = 'O';
  disk[2] = 'S';
  disk[10] = 0x03;
  disk[11] = 0x70;
  std::copy(code.begin(), code.end(), disk.begin() + 12);
  std::uint32_t sum = 0;
  for (std::size_t i = 0; i < 1024; i += 4) {
    const std::uint32_t word = (std::uint32_t{disk[i]} << 24) | (std::uint32_t{disk[i + 1]} << 16) |
                               (std::uint32_t{disk[i + 2]} << 8) | disk[i + 3];
    const std::uint32_t before = sum;
    sum += word;
    sum += sum < before ? 1 : 0;
  }
  sum = ~sum;
  for (int i = 0; i < 4; ++i) {
    disk[4 + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(sum >> (24 - 8 * i));
  }
  return disk;
}

} // namespace

TEST_CASE("Amiga 600: a programmed 31 kHz beam (productivity) shows on a multisync, not on a 15 kHz monitor (local)",
          "[amiga][amigaprod]") {
  auto session = boot({{"model", "a600"}});
  // lea $DFF000,a0; interrupts and DMA off; COLOR00 red; HTOTAL $71 (114 DMA cycles a line, 31.1 kHz); VTOTAL $20C
  // (525 lines); BEAMCON0 $1BA8 (VARVBEN, LOLDIS, VARVSYEN, VARHSYEN, VARBEAMEN, PAL); then round and round.
  const std::vector<std::uint8_t> code{0x41, 0xF9, 0x00, 0xDF, 0xF0, 0x00, 0x31, 0x7C, 0x7F, 0xFF, 0x00,
                                       0x9A, 0x31, 0x7C, 0x7F, 0xFF, 0x00, 0x96, 0x31, 0x7C, 0x0F, 0x00,
                                       0x01, 0x80, 0x31, 0x7C, 0x00, 0x71, 0x01, 0xC0, 0x31, 0x7C, 0x02,
                                       0x0C, 0x01, 0xC8, 0x31, 0x7C, 0x1B, 0xA8, 0x01, 0xDC, 0x60, 0xFE};
  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  bay->add(0, boot_disk(code), "productivity.adf");
  run(*session, 400);
  const auto red = [](const emu::VideoView& view) {
    int count = 0;
    for (int y = 0; y < view.height; ++y) {
      count += static_cast<int>(std::ranges::count(view.row(y), 0xFFFF0000u));
    }
    return count;
  };
  // a line a row, 525 of them, at 3,546,895 / (114 x 525) = 59.26 Hz
  const auto view = session->core().video();
  CHECK(view.rows_per_line == 1);
  CHECK(view.height == 525);
  const auto rate = session->core().refresh_rate();
  CHECK(rate.num * 100 / rate.den == 5926);
  CHECK(red(view) == 0); // the A600's 15 kHz monitor shows nothing of it

  emu::SettingsValues settings(cores::amiga_factory().settings_schema());
  settings.set("monitor", "1960");
  session->put_settings(settings);
  run(*session, 2);
  CHECK(red(session->core().video()) > 400 * 500);

  // a state taken on the programmed beam restores it and replays exactly
  const auto state = session->save_state();
  run(*session, 30);
  const auto expected = session->digest();
  session->load_state(state);
  run(*session, 30);
  CHECK(session->digest() == expected);
}

TEST_CASE("Amiga 600: a programmed beam interlaced draws each field on its own rows (local)", "[amiga][amigaprod]") {
  auto session = boot({{"model", "a600"}});
  // as the productivity test's boot block, with BPLCON0 $0204 (LACE) as well
  const std::vector<std::uint8_t> code{0x41, 0xF9, 0x00, 0xDF, 0xF0, 0x00, 0x31, 0x7C, 0x7F, 0xFF, 0x00, 0x9A, 0x31,
                                       0x7C, 0x7F, 0xFF, 0x00, 0x96, 0x31, 0x7C, 0x0F, 0x00, 0x01, 0x80, 0x31, 0x7C,
                                       0x02, 0x04, 0x01, 0x00, 0x31, 0x7C, 0x00, 0x71, 0x01, 0xC0, 0x31, 0x7C, 0x02,
                                       0x0C, 0x01, 0xC8, 0x31, 0x7C, 0x1B, 0xA8, 0x01, 0xDC, 0x60, 0xFE};
  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  bay->add(0, boot_disk(code), "interlace.adf");
  emu::SettingsValues settings(cores::amiga_factory().settings_schema());
  settings.set("monitor", "1960");
  session->put_settings(settings);
  run(*session, 400);
  const auto view = session->core().video();
  CHECK(view.rows_per_line == 2);
  CHECK(view.height == 2 * 525);
  // both fields' rows are drawn: red in the first two rows of the picture's middle
  const int y = view.height / 2;
  CHECK(std::ranges::count(view.row(y), 0xFFFF0000u) > 400);
  CHECK(std::ranges::count(view.row(y + 1), 0xFFFF0000u) > 400);
}

TEST_CASE("Amiga: programmed horizontal blanking, on AGA with ECSENA and EXTBLKEN only (local)", "[amiga][amigaprod]") {
  // The productivity boot block with BPLCON0 $0201 (ECSENA), BPLCON3 $0C01 (EXTBLKEN), HBSTRT $0032 and HBSTOP $004B,
  // and VBSTRT $0000, VBSTOP $0019 (Kickstart 3.1 leaves VBSTRT at 1, which with VARVBEN blanks the whole frame):
  // blanking from Denise's position 400 to 600 (super-hires steps), texels 256 to 456 (Denise counts from 144 at
  // texel 0). The monitor centres the 114-cycle line, so the picture starts 72 texels before the line: columns 328 to
  // 528 are black on the A1200. ECS Denise has no HBSTRT/HBSTOP: the A600 shows them red.
  const std::vector<std::uint8_t> code{0x41, 0xF9, 0x00, 0xDF, 0xF0, 0x00, // lea $DFF000,a0
                                       0x31, 0x7C, 0x7F, 0xFF, 0x00, 0x9A, // INTENA off
                                       0x31, 0x7C, 0x7F, 0xFF, 0x00, 0x96, // DMACON off
                                       0x31, 0x7C, 0x0F, 0x00, 0x01, 0x80, // COLOR00 red
                                       0x31, 0x7C, 0x02, 0x01, 0x01, 0x00, // BPLCON0 COLOR, ECSENA
                                       0x31, 0x7C, 0x0C, 0x01, 0x01, 0x06, // BPLCON3 EXTBLKEN
                                       0x31, 0x7C, 0x00, 0x32, 0x01, 0xC4, // HBSTRT
                                       0x31, 0x7C, 0x00, 0x4B, 0x01, 0xC6, // HBSTOP
                                       0x31, 0x7C, 0x00, 0x00, 0x01, 0xCC, // VBSTRT
                                       0x31, 0x7C, 0x00, 0x19, 0x01, 0xCE, // VBSTOP
                                       0x31, 0x7C, 0x00, 0x71, 0x01, 0xC0, // HTOTAL
                                       0x31, 0x7C, 0x02, 0x0C, 0x01, 0xC8, // VTOTAL
                                       0x31, 0x7C, 0x1B, 0xA8, 0x01, 0xDC, // BEAMCON0
                                       0x60, 0xFE};
  for (const char* model : {"a1200", "a600"}) {
    INFO(model);
    auto session = boot({{"model", model}});
    auto* bay = session->core().service<emu::MediaBay>();
    REQUIRE(bay != nullptr);
    bay->add(0, boot_disk(code), "blanking.adf");
    emu::SettingsValues settings(cores::amiga_factory().settings_schema());
    settings.set("monitor", "1960");
    session->put_settings(settings);
    run(*session, 400);
    const auto view = session->core().video();
    REQUIRE(view.rows_per_line == 1);
    const auto row = view.row(view.height / 2);
    CHECK(row[250] == 0xFFFF0000u); // left of the band (Denise draws this short line from about column 210)
    CHECK(row[650] == 0xFFFF0000u); // right of it
    const bool aga = std::string(model) == "a1200";
    CHECK((row[340] == 0xFFFF0000u) == !aga);
    CHECK((row[515] == 0xFFFF0000u) == !aga);
  }
}

namespace {

// A minimal Amiga executable (a hunk file): one code hunk that writes red to COLOR00 for ever.
std::vector<std::uint8_t> red_executable() {
  return {
      0x00, 0x00, 0x03, 0xF3,             // HUNK_HEADER
      0x00, 0x00, 0x00, 0x00,             // no resident library names
      0x00, 0x00, 0x00, 0x01,             // one hunk
      0x00, 0x00, 0x00, 0x00,             // first
      0x00, 0x00, 0x00, 0x00,             // last
      0x00, 0x00, 0x00, 0x04,             // its size in longs
      0x00, 0x00, 0x03, 0xE9,             // HUNK_CODE
      0x00, 0x00, 0x00, 0x04,             // four longs
      0x41, 0xF9, 0x00, 0xDF, 0xF1, 0x80, // lea $dff180,a0
      0x30, 0xBC, 0x0F, 0x00,             // loop: move.w #$0f00,(a0)
      0x60, 0xFA,                         // bra.s loop
      0x4E, 0x71, 0x4E, 0x71,             // nop, nop
      0x00, 0x00, 0x03, 0xF2,             // HUNK_END
  };
}

} // namespace

TEST_CASE("Amiga 500: an executable in DF0 goes on a bootable disk that runs it (local)", "[amiga][amigadisk]") {
  auto session = boot();
  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  CHECK(std::ranges::find(bay->slots()[0].extensions, "exe") != bay->slots()[0].extensions.end());
  bay->add(0, red_executable(), "red.exe");
  run(*session, 900);
  // Kickstart 1.3 boots the disk, its startup-sequence runs the program, which paints the background red.
  CHECK(share(*session, 0xFFFF0000u) > 0.3);
}

TEST_CASE("Amiga 500: a 720 KB PC disk image (.img) goes in; other sizes are refused (local)", "[amiga][amigadisk]") {
  auto session = boot();
  auto* bay = session->core().service<emu::MediaBay>();
  auto* activity = session->core().service<emu::DriveActivity>();
  REQUIRE(bay != nullptr);
  REQUIRE(activity != nullptr);
  CHECK(std::ranges::find(bay->slots()[0].extensions, "img") != bay->slots()[0].extensions.end());
  std::vector<std::uint8_t> pc_disk(737280, 0xF6); // a freshly formatted PC disk's filler
  bay->add(0, pc_disk, "blank.img");
  run(*session, 50);
  CHECK(activity->drives().front().disk);

  std::string error;
  try {
    bay->add(1, std::vector<std::uint8_t>(1474560, 0xF6), "hd.img");
  } catch (const std::exception& refused) {
    error = refused.what();
  }
  CHECK(error.find("720 KB") != std::string::npos);
}

TEST_CASE("Amiga 500 with the A570: Turrican boots from its CDTV disc to the title screen (local)",
          "[amiga][amigacdtv][.slow]") {
  const auto chd = kLocal / "amiga/cdtv/Turrican (Germany).chd";
  if (!std::filesystem::exists(chd)) {
    SKIP("Missing the local CDTV disc");
  }
  auto session = boot({{"model", "a500"}, {"cd_drive", "a570"}});
  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  bay->add(slot(*bay, "cd"), read_file(chd), "Turrican (Germany)");
  // Kickstart 1.3 finds the A570's ROM at 0xF00000, which boots the disc through the DMAC
  run(*session, 1200);
  CHECK(colours(*session).size() > 16);
  const auto state = session->save_state();
  run(*session, 60);
  const auto expected = session->digest();
  session->load_state(state);
  run(*session, 60);
  CHECK(session->digest() == expected);
}

TEST_CASE("Amiga: the A570 is offered on the A500 and A500 Plus only, and its preset is one", "[amiga]") {
  const auto& factory = cores::amiga_factory();
  emu::SettingsValues sync(factory.sync_schema());
  REQUIRE(host::apply_preset(factory, sync, "a500-a570"));
  CHECK(sync.get_string("cd_drive") == "a570");
  CHECK(host::fit_to_model(factory, sync).empty());
  sync.set_from_string("model", "a600");
  host::fit_to_model(factory, sync);
  CHECK(sync.get_string("cd_drive") == "none");
}

TEST_CASE("Amiga 1000: Kickstart 1.3 in the writable control store draws the insert-disk picture (local)",
          "[amiga][amigaboot]") {
  auto session = boot({{"model", "a1000"}});
  run(*session, 300);
  CHECK(share(*session, 0xFFFFFFFFu) > 0.5);
  CHECK(colours(*session).contains(0xFF7777CCu)); // Kickstart 1.3's disk, as on the A500
  // a reset keeps the Kickstart, as the machine's WOM did
  auto input = session->make_input();
  const auto reset = session->controller().find_button("Reset");
  REQUIRE(reset);
  input.set_pressed(*reset, true);
  session->run_frame(input);
  input.set_pressed(*reset, false);
  run(*session, 300);
  CHECK(colours(*session).contains(0xFF7777CCu));
}

TEST_CASE("Amiga 1000: the boot ROM asks for the Kickstart disk and loads Kickstart from it (local)",
          "[amiga][amigaboot]") {
  auto session = boot({{"model", "a1000"}, {"kickstart", "disk"}});
  run(*session, 600);
  // the boot ROM waits for the Kickstart disk (on a grey screen): not Kickstart 1.3's insert-disk picture
  CHECK_FALSE(colours(*session).contains(0xFF7777CCu));
  // a Kickstart disk: "KICK" in the first block, the 256 KB image from the second
  static host::FirmwareManager manager(kLocal / "firmware", {});
  const auto provider = manager.provider(cores::amiga_factory().firmware());
  const auto kickstart = provider("amiga.kick13");
  REQUIRE(kickstart.has_value());
  std::vector<std::uint8_t> disk(901120, 0);
  std::copy_n("KICK", 4, disk.begin());
  std::copy(kickstart->begin(), kickstart->end(), disk.begin() + 512);
  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  bay->add(0, disk, "Kickstart 1.3.adf");
  run(*session, 1200);
  CHECK(colours(*session).contains(0xFF7777CCu)); // Kickstart 1.3 started: its insert-disk picture
}
