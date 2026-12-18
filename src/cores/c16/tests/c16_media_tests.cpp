// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The C16 and Plus/4 load real software from each medium: program files, tapes (TAP) through the KERNAL, disks
// through a 1541 on the serial bus, cartridges. The ROMs and the media are local only (tests/data/local/firmware/c16,
// tests/data/local/c16); without them these skip.

#include "cores/c16/tape_media.h"
#include "cores/registry.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/media/media_files.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace vitrine;
namespace fs = std::filesystem;

fs::path local() { return fs::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local"; }
fs::path firmware_dir() { return local() / "firmware" / "c16"; }
fs::path media_dir() { return local() / "c16"; }

bool have_roms() { return fs::exists(firmware_dir() / "kernal-318004-05.bin"); }

host::SessionOptions options() {
  const auto* f = cores::find_core("c16");
  static host::FirmwareManager fw(firmware_dir(), fs::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  return o;
}

std::unique_ptr<host::Session> boot(const std::string& model, const std::string& drive, bool accelerate = true,
                                    bool autostart = true) {
  const auto* f = cores::find_core("c16");
  REQUIRE(f != nullptr);
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  sync.set("drive", drive);
  sync.set("accelerate_loaders", accelerate);
  sync.set("autostart", autostart);
  emu::SettingsValues settings(f->settings_schema());
  settings.set("display", std::string("Clean"));
  return std::make_unique<host::Session>(*f, sync, settings, options());
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

std::string screen(host::Session& s) {
  auto* bus = s.core().service<emu::MemoryDomains>()->find("System Bus");
  std::string out;
  for (int r = 0; r < 25; ++r) {
    for (int x = 0; x < 40; ++x) {
      int c = bus->peek(0x0C00 + static_cast<std::uint64_t>(r * 40 + x)) & 0x7F;
      c = c < 0x20 ? c + 0x40 : c;
      out.push_back(static_cast<char>(c));
    }
    out.push_back('\n');
  }
  return out;
}

// A medium from the local folder (a zip's first file of the slot's kinds, as the host takes it).
std::vector<std::uint8_t> read_file(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}

void insert(host::Session& s, std::size_t slot, const fs::path& p) {
  auto* bay = s.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  auto files = host::read_media_files(p, *bay, slot);
  REQUIRE_FALSE(files.empty());
  bay->insert(slot, std::move(files.front().data), files.front().name);
}

} // namespace

TEST_CASE("C16: a TAP loads through the KERNAL in real time (local, dev)", "[.c16dev]") {
  const auto tap = media_dir() / "tosec" / "TAP" / (std::getenv("C16TAP") ? std::getenv("C16TAP") : "Big Mac (1985)(Mastertronic).zip");
  if (!have_roms() || !fs::exists(tap)) {
    SKIP("no ROMs or tape");
  }
  auto s = boot("C16", "None", false);
  run(*s, 100);
  insert(*s, 0, tap);
  std::array<int, 8> hits{};
  auto* hooks = s->core().service<emu::ExecHooks>();
  hooks->set_exec_hook([&](std::uint64_t pc) {
    switch (pc) {
      case 0xE91D: ++hits[0]; break;
      case 0xE3EF: ++hits[1]; break;
      case 0xE3D3: ++hits[2]; break;
      case 0xE74B: ++hits[3]; break;
      case 0xE603: ++hits[4]; break;
      case 0xE8B7: ++hits[5]; break;
      case 0xE8BF: ++hits[6]; break;
      case 0xE8C7: ++hits[7]; break;
      default: break;
    }
  });
  const int n = std::getenv("C16N") ? std::atoi(std::getenv("C16N")) : 6;
  for (int i = 0; i < n; ++i) {
    for (int k = 0; k < 250; ++k) {
      run(*s, 1);
    }
    auto* deck = s->core().service<emu::TapeDeckStatus>();
    auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
    std::printf("hits calib %d watchdog %d stop %d receive %d restart %d err60 %d err10 %d ok %d\n", hits[0], hits[1], hits[2], hits[3], hits[4], hits[5], hits[6], hits[7]);
    std::printf("---- %d playing %d block %d pos %.1f $00=%02X $01=%02X\n%s", (i + 1) * 250, deck->playing() ? 1 : 0, deck->current_block(), deck->position_seconds(), bus->peek(0), bus->peek(1), screen(*s).c_str());
  }
}

namespace {
struct FakeHost : vitrine::devices::TapeHost {
  std::int64_t now = 0;
  [[nodiscard]] std::int64_t total_cycles() const override { return now; }
};
} // namespace

TEST_CASE("C16: a TAP's half waves play back from the deck to the cycle", "[c16]") {
  // a version 2 image: three half waves of 25, 53 and 105 (x 8 TAP cycles: the TED's single clock)
  std::vector<std::uint8_t> tap(20, 0);
  const char* sig = "C16-TAPE-RAW";
  std::copy(sig, sig + 12, tap.begin());
  tap[12] = 2;
  tap[13] = 2;
  for (const int v : {25, 25, 53, 53, 105, 105, 25, 25}) {
    tap.push_back(static_cast<std::uint8_t>(v));
  }
  tap[16] = static_cast<std::uint8_t>(tap.size() - 20);
  const double hz = 17'734'475.0 / 10.0;
  const auto halves = vitrine::cores::c16::c16_tap_half_waves(tap, hz);
  REQUIRE(halves.size() == 8);
  CHECK(halves[0] == 400);  // 25 x 8 TAP cycles, two double-clock cycles each
  CHECK(halves[2] == 848);
  CHECK(halves[4] == 1680);
  FakeHost host;
  vitrine::devices::TapeDeck deck(host, hz / 3'500'000.0);
  deck.load(vitrine::cores::c16::c16_tape_blocks(halves, hz));
  deck.play();
  bool level = deck.ear_bit(0);
  std::vector<std::int64_t> edges;
  std::int64_t last = 0;
  for (host.now = 1; host.now < 8000 && deck.playing(); ++host.now) {
    const bool l = deck.ear_bit(host.now);
    if (l != level) {
      edges.push_back(host.now - last);
      last = host.now;
      level = l;
    }
  }
  INFO(edges.size());
  REQUIRE(edges.size() >= 6);
  CHECK(edges[0] == 400);  // (the first half wave is low, as the deck starts)
  CHECK(edges[1] == 400);
  CHECK(edges[2] == 848);
  CHECK(edges[3] == 848);
  CHECK(edges[4] == 1680);
}
namespace {

// Types a line into the KERNAL's keyboard buffer ($0527, its count at $EF), as the core's autostart does.
void type_line(host::Session& s, const std::string& line) {
  auto* bus = s.core().service<emu::MemoryDomains>()->find("System Bus");
  for (std::size_t i = 0; i < line.size(); ++i) {
    bus->poke(0x0527 + i, static_cast<std::uint8_t>(line[i]));
  }
  bus->poke(0xEF, static_cast<std::uint8_t>(line.size()));
}

void press(host::Session& s, const char* button) {
  auto in = s.make_input();
  in.set_pressed(*s.controller().find_button(button), true);
  s.run_frame(in);
}

// LOADs the tape's first program through the KERNAL and returns the frames it took (0: not loaded in `limit`).
int load_tape(host::Session& s, const fs::path& tap, int limit) {
  run(s, 120);
  insert(s, 0, tap);
  type_line(s, "LOAD\r");
  press(s, "Play Tape");
  for (int f = 1; f <= limit; f += 10) {
    run(s, 10);
    const auto text = screen(s);
    const auto loading = text.find("LOADING");
    if (loading != std::string::npos && text.find("READY.", loading) != std::string::npos) {
      return f + 10;
    }
  }
  return 0;
}

std::vector<std::uint8_t> ram(host::Session& s) {
  auto* r = s.core().service<emu::MemoryDomains>()->find("Main RAM");
  std::vector<std::uint8_t> out(static_cast<std::size_t>(r->size()));
  for (std::size_t i = 0; i < out.size(); ++i) {
    out[i] = r->peek(i);
  }
  return out;
}

} // namespace

TEST_CASE("C16: a TAP loads through the KERNAL, and accelerated to the same bytes (local)", "[c16]") {
  const auto tap = media_dir() / "tosec" / "TAP" / "1000 Miles (1984)(CBM)(US).zip";
  if (!have_roms() || !fs::exists(tap)) {
    SKIP("The C16 ROMs or the tape (TOSEC's 1000 Miles) are not in tests/data/local");
  }
  auto fast = boot("Plus4", "None", true);
  const int fast_frames = load_tape(*fast, tap, 20000);
  REQUIRE(fast_frames > 0);
  auto slow = boot("Plus4", "None", false);
  const int slow_frames = load_tape(*slow, tap, 20000);
  REQUIRE(slow_frames > 0);
  WARN("accelerated " << fast_frames << " frames, real time " << slow_frames);
  CHECK(fast_frames * 3 < slow_frames);
  const auto a = ram(*fast), b = ram(*slow);
  // the program and BASIC's pointers to it
  const auto end = static_cast<std::size_t>(a[0x2D] | a[0x2E] << 8);
  CHECK(end > 0x1001);
  CHECK(std::equal(a.begin() + 0x1001, a.begin() + static_cast<std::ptrdiff_t>(end), b.begin() + 0x1001));
  CHECK(a[0x2D] == b[0x2D]);
  CHECK(a[0x2E] == b[0x2E]);
}
TEST_CASE("C16: trace a disk load (local, dev)", "[.c16dev2]") {
  const auto disk = std::getenv("C16MEDIA") ? fs::path(std::getenv("C16MEDIA")) : media_dir() / "tosec" / "D64" / "Atomino (1993)(Little Big Man)(HU)(en)(FW).zip";
  if (!have_roms() || !fs::exists(disk)) {
    SKIP("no ROMs or disk");
  }
  auto s = boot(std::getenv("C16MODEL") ? std::getenv("C16MODEL") : "Plus4", "1541II");
  run(*s, 120);
  insert(*s, std::getenv("C16SLOT") ? static_cast<std::size_t>(std::atoi(std::getenv("C16SLOT"))) : 1, disk);
  run(*s, std::getenv("C16N") ? std::atoi(std::getenv("C16N")) : 600);
  std::printf("%s", screen(*s).c_str());
  std::printf("$EF=%02X $CD=%02X\n", s->core().service<emu::MemoryDomains>()->find("System Bus")->peek(0xEF), s->core().service<emu::MemoryDomains>()->find("System Bus")->peek(0xCD));
  std::vector<std::string> ring(400);
  std::size_t at = 0;
  auto* tracer = s->core().service<emu::Tracer>();
  tracer->set_trace_sink([&](const emu::TraceLine& l) { ring[at++ % ring.size()] = l.disassembly + "  " + l.registers; });
  run(*s, std::getenv("C16T") ? std::atoi(std::getenv("C16T")) : 2);
  for (std::size_t i = 0; i < ring.size(); ++i) std::printf("T %s\n", ring[(at + i) % ring.size()].c_str());
  std::printf("%s", screen(*s).c_str());
}
TEST_CASE("C16: a cartridge in the C1 sockets is found by the KERNAL at power-on (local)", "[c16]") {
  const auto cart = media_dir() / "tosec" / "util-CRT" / "Financial Advisor (1984)(CBM)(US).zip";
  if (!have_roms() || !fs::exists(cart)) {
    SKIP("The ROMs or the cartridge (TOSEC's Financial Advisor) are not in tests/data/local");
  }
  auto s = boot("Plus4", "None");
  insert(*s, 1, cart);  // (the cartridge slot: no drive, so the second)
  run(*s, 150);
  const auto text = screen(*s);
  INFO(text);
  CHECK(text.find("THE FINANCIAL ADVISOR IS ON F2") != std::string::npos);
  auto* info = s->core().service<emu::CartridgeInfo>();
  REQUIRE(info != nullptr);
  CHECK(info->cartridge_report().has_value());
}
TEST_CASE("C16: a disk loads through a 1551 on the parallel cable (local)", "[c16]") {
  const auto disk = media_dir() / "tosec" / "D64" / "Atomino (1993)(Little Big Man)(HU)(en)(FW).zip";
  if (!have_roms() || !fs::exists(disk) || !fs::exists(firmware_dir() / "dos1551-318008-01.bin")) {
    SKIP("The ROMs or the disk (TOSEC's Atomino) are not in tests/data/local");
  }
  auto s = boot("Plus4", "1551");
  insert(*s, 1, disk);
  std::string text;
  int frames = 0;
  for (; frames < 4000 && text.find("FASTLOAD") == std::string::npos; frames += 25) {
    run(*s, 25);
    text = screen(*s);
  }
  INFO(text);
  WARN("the 1551 loaded Atomino's first program in " << frames << " frames");
  CHECK(text.find("DO YOU WANT FASTLOAD?") != std::string::npos);
}
// A survey of TOSEC's tapes: each loaded on a Plus/4 (accelerated, autostarted) for a while; what the screen shows.
TEST_CASE("C16: the TOSEC tape survey (local, dev)", "[.c16survey]") {
  const auto dir = media_dir() / "tosec" / "TAP";
  if (!have_roms() || !fs::exists(dir)) {
    SKIP("no ROMs or tapes");
  }
  const int frames = std::getenv("C16N") ? std::atoi(std::getenv("C16N")) : 3000;
  const int first = std::getenv("C16FIRST") ? std::atoi(std::getenv("C16FIRST")) : 0;
  const int count = std::getenv("C16COUNT") ? std::atoi(std::getenv("C16COUNT")) : 40;
  std::vector<fs::path> tapes;
  for (const auto& e : fs::directory_iterator(dir)) {
    tapes.push_back(e.path());
  }
  std::sort(tapes.begin(), tapes.end());
  for (int i = first; i < first + count && i < static_cast<int>(tapes.size()); ++i) {
    const auto& tap = tapes[static_cast<std::size_t>(i)];
    auto s = boot(std::getenv("C16MODEL") ? std::getenv("C16MODEL") : "Plus4", "None", std::getenv("C16SLOW") == nullptr);
    std::string found;
    try {
      insert(*s, 0, tap);
    } catch (const std::exception& e) {
      std::printf("SURVEY %d | %s | error: %s\n", i, tap.filename().string().c_str(), e.what());
      continue;
    }
    for (int f = 0; f < frames; f += 50) {
      run(*s, 50);
      const auto text = screen(*s);
      if (const auto at = text.find("FOUND "); at != std::string::npos && found.empty()) {
        found = text.substr(at + 6, 16);
      }
    }
    const auto text = screen(*s);
    std::string first_line;
    for (std::size_t r = 25; r-- > 0 && first_line.empty();) {
      auto line = text.substr(r * 41, 40);
      if (line.find_first_not_of(' ') != std::string::npos) first_line = line;  // (the last line written)
    }
    auto* deck = s->core().service<emu::TapeDeckStatus>();
    std::printf("SURVEY %d | %s | found [%s] | tape %.0f/%.0f s | screen [%s]\n", i, tap.filename().string().c_str(),
                found.c_str(), deck->position_seconds(), deck->length_seconds(), first_line.c_str());
    std::fflush(stdout);
  }
}
TEST_CASE("C16: BASIC's SOUND and VOL are heard (local)", "[c16]") {
  if (!have_roms()) {
    SKIP("The C16/Plus/4 ROMs are not in tests/data/local/firmware/c16");
  }
  auto s = boot("Plus4", "None");
  run(*s, 120);
  type_line(*s, "VOL8:SOUND1,600,90\r");
  std::int64_t energy = 0;
  int changes = 0;
  std::int16_t last = 0;
  for (int f = 0; f < 60; ++f) {
    run(*s, 1);
    for (const auto v : s->core().audio().samples) {
      energy += v < 0 ? -v : v;
      if (v != last) {
        ++changes;
        last = v;
      }
    }
  }
  CHECK(energy > 1'000'000);
  CHECK(changes > 1000);
}
TEST_CASE("C16: BASIC prints to a printer on the serial bus (local)", "[c16]") {
  if (!have_roms()) {
    SKIP("The C16/Plus/4 ROMs are not in tests/data/local/firmware/c16");
  }
  const auto* f = cores::find_core("c16");
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", std::string("Plus4"));
  sync.set("drive", std::string("1541II"));
  sync.set("printer", true);
  emu::SettingsValues settings(f->settings_schema());
  host::Session s(*f, sync, settings, options());
  run(s, 200);
  type_line(s, "OPEN4,4\r");
  run(s, 30);
  type_line(s, "PRINT#4,\"HELLO\"\r");
  std::string printed;
  auto* printer = s.core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  for (int i = 0; i < 120; ++i) {
    run(s, 1);
    for (const auto b : printer->printed()) printed.push_back(static_cast<char>(b));
  }
  INFO(printed);
  CHECK(printed.find("HELLO") != std::string::npos);
}
// Where a program goes before the machine resets: the last instructions' addresses (dev).
TEST_CASE("C16: what runs before a reset (local, dev)", "[.c16dev3]") {
  const auto media = fs::path(std::getenv("C16MEDIA") ? std::getenv("C16MEDIA") : "");
  if (!have_roms() || !fs::exists(media)) {
    SKIP("no ROMs or medium");
  }
  auto s = boot("Plus4", "None", std::getenv("C16SLOW") == nullptr);
  insert(*s, 0, media);
  std::vector<std::uint16_t> ring(256);
  std::size_t at = 0;
  bool stop = false;
  int frame = 0;
  s->core().service<emu::ExecHooks>()->set_step_hook([&](const emu::ExecHooks::Step& st) {
    if (stop) return;
    ring[at++ % ring.size()] = static_cast<std::uint16_t>(st.pc);
    if (st.pc == 0xFFF6 && frame > 200) stop = true;
  });
  bool gone = false;
  for (frame = 0; frame < 4000 && !stop; ++frame) {
    run(*s, 1);
    const bool banner = screen(*s).find("BASIC V3.5") != std::string::npos;
    if (frame > 200 && !banner) gone = true;
    if (gone && banner) stop = true;
  }
  std::printf("stopped %d at frame %d\n", stop ? 1 : 0, frame);
  for (std::size_t i = 0; i < ring.size(); ++i) std::printf("%04X ", ring[(at + i) % ring.size()]);
  std::printf("\n");
}
TEST_CASE("C16: a BASIC SAVE to a blank tape LOADs back on a fresh machine (local)", "[c16]") {
  if (!have_roms()) {
    SKIP("The C16 ROMs are not in tests/data/local");
  }
  // (autostart off: putting a tape in at READY. would type LOAD and RUN over the test's own typing)
  auto source = boot("Plus4", "None", false, false);
  run(*source, 120);
  auto* deck = source->core().service<emu::TapeDeckStatus>();
  auto* bay = source->core().service<emu::MediaBay>();
  REQUIRE(deck != nullptr);
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  source->insert_media(deck->media_slot(), blank->image, "blank.tap");
  type_line(*source, "10 ?42\r"); // (the keyboard buffer takes ten characters)
  run(*source, 30);
  press(*source, "Record Tape");
  run(*source, 5);
  REQUIRE(deck->tape_recording());
  type_line(*source, "SAVE\"T\"\r");
  run(*source, 1500);
  INFO(screen(*source));
  press(*source, "Stop Tape");
  run(*source, 5);
  const auto written = bay->written(deck->media_slot(), bay->current(deck->media_slot()).value_or(0));
  REQUIRE(written.has_value());

  auto target = boot("Plus4", "None", false, false);
  run(*target, 120);
  target->insert_media(deck->media_slot(), written->image, "saved.tap");
  type_line(*target, "LOAD\r");
  press(*target, "Play Tape");
  bool loaded = false;
  for (int f = 0; f < 3000 && !loaded; f += 10) {
    run(*target, 10);
    const auto text = screen(*target);
    const auto loading = text.find("LOADING");
    loaded = loading != std::string::npos && text.find("READY.", loading) != std::string::npos;
  }
  INFO(screen(*target));
  REQUIRE(loaded);
  type_line(*target, "RUN\r");
  run(*target, 30);
  INFO(screen(*target));
  CHECK(screen(*target).find("42") != std::string::npos);
}
