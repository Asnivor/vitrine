// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Exidy Sorcerer core: the monitor boots and answers typed commands; Standard BASIC in a ROM-PAC answers a
// typed line; a run is deterministic and a savestate halfway carries on to the same frames; the cassette and a
// snapshot load from the local media.

#include "cores/registry.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/tape/formats/sorcerer_tape/sorcerer_tape.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/media/media_files.h"
#include "host/session.h"

#include <array>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;

namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

bool have_firmware() {
  const auto* f = cores::find_core("sorcerer");
  host::FirmwareManager fw(kLocal / "firmware", {});
  for (const auto& r : f->firmware()) {
    if (r.required && !fw.resolve(r).found()) {
      return false;
    }
  }
  return true;
}

std::unique_ptr<host::Session> boot(const std::string& model = "Sorcerer",
                                    std::initializer_list<std::pair<const char*, const char*>> sync = {},
                                    std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  const auto* f = cores::find_core("sorcerer");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(kLocal / "firmware", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync_values(f->sync_schema());
  sync_values.set("model", model);
  for (const auto& [k, v] : f->model_sync_defaults(model)) {
    sync_values.set(k, v);
  }
  for (const auto& [k, v] : sync) {
    sync_values.set_from_string(k, v);
  }
  emu::SettingsValues settings_values(f->settings_schema());
  settings_values.set("display", "Clean");
  for (const auto& [k, v] : settings) {
    settings_values.set_from_string(k, v);
  }
  return std::make_unique<host::Session>(*f, sync_values, settings_values, o);
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

// Presses keys together for a few frames (a shift goes down a frame before the rest, as a typist's does).
void press(host::Session& s, std::initializer_list<std::string> names, int frames = 4) {
  auto in = s.make_input();
  for (const auto& n : names) {
    const auto b = s.controller().find_button(n);
    REQUIRE(b.has_value());
    if (n.find("Shift") != std::string::npos) {
      in.set_pressed(*b, true);
    }
  }
  s.run_frame(in);
  for (const auto& n : names) {
    in.set_pressed(*s.controller().find_button(n), true);
  }
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in);
  }
  run(s, 4);
}

// Types on the Sorcerer's keyboard (capitals, digits, space, and the shifted symbols the tests use).
void type(host::Session& s, const std::string& text) {
  for (const char c : text) {
    if (c == '\n') {
      press(s, {"Key Return"});
    } else if (c == ' ') {
      press(s, {"Key Space"});
    } else if (c == '*') {
      press(s, {"Key Shift", "Key Colon"});
    } else if (c == '+') {
      press(s, {"Key Shift", "Key Semicolon"});
    } else if (c == '.') {
      press(s, {"Key Period"});
    } else if (c == ',') {
      press(s, {"Key Comma"});
    } else if (c == '-') {
      press(s, {"Key Minus"});
    } else if (c == '=') {
      press(s, {"Key Shift", "Key Minus"});
    } else if (c == '/') {
      press(s, {"Key Slash"});
    } else if (c >= 'A' && c <= 'Z') {
      press(s, {"Key Shift", std::string("Key ") + c});
    } else {
      press(s, {std::string("Key ") + c});
    }
  }
}

// The screen's characters (the 64 x 30 screen at &F080) as text, for looking for output.
std::string screen_text(host::Session& s) {
  auto* domains = s.core().service<emu::MemoryDomains>();
  auto* d = domains->find("Video RAM");
  REQUIRE(d != nullptr);
  std::string out;
  for (int row = 0; row < 30; ++row) {
    for (int column = 0; column < 64; ++column) {
      const auto code = d->peek(0x80 + static_cast<std::uint64_t>(row) * 64 + static_cast<std::uint64_t>(column));
      out += (code >= 0x20 && code < 0x7F) ? static_cast<char>(code) : ' ';
    }
    out += '\n';
  }
  return out;
}

int non_blank(host::Session& s) {
  const auto v = s.core().video();
  int n = 0;
  for (int y = 0; y < v.height; ++y) {
    for (const auto p : v.row(y)) {
      n += (p & 0xFFFFFF) != 0;
    }
  }
  return n;
}

// The frames until the monitor's prompt has been printed, or -1 within `limit`.
int frames_to_prompt(host::Session& s, int limit) {
  const auto idle = s.make_input();
  for (int frame = 0; frame < limit; ++frame) {
    s.run_frame(idle);
    if (screen_text(s).find('>') != std::string::npos) {
      return frame;
    }
  }
  return -1;
}

// The screen's last line with something on it, trimmed (CP/M leaves the rest of its 30 lines blank).
std::string last_screen_line(host::Session& s) {
  const auto text = screen_text(s);
  for (int row = 29; row >= 0; --row) {
    std::string line = text.substr(static_cast<std::size_t>(row) * 65, 64);
    const auto first = line.find_first_not_of(' ');
    if (first == std::string::npos) {
      continue;
    }
    const auto last = line.find_last_not_of(' ');
    return line.substr(first, last - first + 1);
  }
  return {};
}

bool cpm_at_prompt(host::Session& s) {
  const auto line = last_screen_line(s);
  return line.find('>') != std::string::npos && line.size() <= 4;
}

// Frames until CP/M next shows its A> prompt at the bottom of the screen.
bool run_to_cpm_prompt(host::Session& s, int limit) {
  for (int frame = 0; frame < limit; frame += 5) {
    run(s, 5);
    if (cpm_at_prompt(s)) {
      return true;
    }
  }
  return false;
}

} // namespace

TEST_CASE("Sorcerer: every model boots to the monitor's prompt (local)", "[sorcerer][local]") {
  if (!have_firmware()) {
    SKIP("the Sorcerer ROMs are not in tests/data/local/firmware");
  }
  for (const char* model : {"Sorcerer", "SorcererII"}) {
    INFO(model);
    auto s = boot(model);
    CHECK(frames_to_prompt(*s, 300) >= 0);
    CHECK(non_blank(*s) > 20);
  }
}

TEST_CASE("Sorcerer: each local monitor ROM boots to a prompt", "[sorcerer][local][monitor]") {
  if (!have_firmware()) {
    SKIP("the Sorcerer ROMs are not in tests/data/local/firmware");
  }
  const std::pair<const char*, std::array<const char*, 2>> monitors[] = {
      {"EXMON 1.1", {"sorcerer.exm011_1", "sorcerer.exm011_2"}},
      {"EXMON 1.2", {"sorcerer.exmon12_1", "sorcerer.exmon12_2"}},
      {"DWMON 2.2A", {"sorcerer.dwmon22a_1", "sorcerer.dwmon22a_2"}},
      {"DWMON 2.2C", {"sorcerer.dwmon22c_1", "sorcerer.dwmon22c_2"}},
      {"DDMON 1.3", {"sorcerer.ddmon13_1", "sorcerer.ddmon13_2"}},
      {"ADSMON", {"sorcerer.adsmon_1", "sorcerer.adsmon_2"}},
      {"TVI-MON C V1.5", {"sorcerer.tvimonc15_1", "sorcerer.tvimonc15_2"}},
      {"ESAG 1.3/B", {"sorcerer.esag13b_right", "sorcerer.esag13b_left"}},
      {"Standard Monitor 658 ver 1.3/C", {"sorcerer.smn65813c_1", "sorcerer.smn65813c_2"}},
  };
  const auto* factory = cores::find_core("sorcerer");
  REQUIRE(factory != nullptr);
  host::FirmwareManager firmware(kLocal / "firmware", {});
  const auto wanted = factory->firmware();
  for (const auto& [monitor, ids] : monitors) {
    DYNAMIC_SECTION(monitor) {
      bool present = true;
      for (const char* id : ids) {
        const auto requirement =
            std::ranges::find_if(wanted, [id](const emu::FirmwareRequirement& r) { return r.id == id; });
        REQUIRE(requirement != wanted.end());
        if (!firmware.resolve(*requirement).found()) {
          present = false;
        }
      }
      if (!present) {
        SKIP("this monitor ROM is not in tests/data/local/firmware/sorcerer");
      }
      auto s = boot("SorcererII", {{"model", "SorcererII"}, {"monitor", monitor}});
      CHECK(frames_to_prompt(*s, 300) >= 0);
    }
  }
}

TEST_CASE("Sorcerer: a missing monitor ROM names its firmware id", "[sorcerer][monitor]") {
  const auto* factory = cores::find_core("sorcerer");
  REQUIRE(factory != nullptr);
  emu::SettingsValues sync(factory->sync_schema());
  sync.set_from_string("model", "SorcererII");
  sync.set_from_string("monitor", "EXMON 1.2");
  host::SessionOptions options;
  options.firmware = [](std::string_view id) -> std::optional<std::vector<std::uint8_t>> {
    if (id == "sorcerer.exmon12_1") {
      return std::nullopt;
    }
    if (id == "sorcerer.exchr1") {
      return std::vector<std::uint8_t>(0x400);
    }
    return std::vector<std::uint8_t>(0x800);
  };
  try {
    host::Session session(*factory, sync, emu::SettingsValues(factory->settings_schema()), options);
    CHECK(false);
  } catch (const std::runtime_error& error) {
    CHECK(std::string_view(error.what()).find("sorcerer.exmon12_1") != std::string_view::npos);
  }
}

TEST_CASE("Sorcerer: the monitor answers a typed command (local)", "[sorcerer][local]") {
  if (!have_firmware()) {
    SKIP("the Sorcerer ROMs are not in tests/data/local/firmware");
  }
  auto s = boot();
  REQUIRE(frames_to_prompt(*s, 300) >= 0);
  run(*s, 30);
  const auto before = screen_text(*s);
  CHECK(before.find('>') != std::string::npos);
  const int lit_before = non_blank(*s);
  type(*s, "DU 0\n");
  run(*s, 40);
  INFO(screen_text(*s));
  CHECK(non_blank(*s) > lit_before);
}

TEST_CASE("Sorcerer: a run is deterministic and a savestate halfway replays it (local)", "[sorcerer][local]") {
  if (!have_firmware()) {
    SKIP("the Sorcerer ROMs are not in tests/data/local/firmware");
  }
  auto a = boot();
  run(*a, 100);
  const auto state = a->save_state();
  run(*a, 100);
  const auto expected = a->digest();

  auto b = boot();
  run(*b, 200);
  CHECK(b->digest() == expected);

  auto c = boot();
  c->load_state(state);
  run(*c, 100);
  CHECK(c->digest() == expected);
}

namespace {

// Standard BASIC is four 2K files in the local TOSEC set; the ROM-PAC is the four in order at &C000.
std::vector<std::uint8_t> standard_basic() {
  const auto dir = kLocal / "sorcerer/tosec";
  std::vector<std::uint8_t> pac;
  for (const char* name :
       {"Standard BASIC C000H-C7FFH (1979)(Exidy Inc.)/Standard BASIC C000H-C7FFH (1979)(Exidy Inc.).bin",
        "Standard BASIC C800H-CFFFH (1979)(Exidy Inc.)/Standard BASIC C800H-CFFFH (1979)(Exidy Inc.).bin",
        "Standard BASIC D000H-D7FFH (1979)(Exidy Inc.)/Standard BASIC D000H-D7FFH (1979)(Exidy Inc.).bin",
        "Standard BASIC D800H-DFFFH (1979)(Exidy Inc.)/Standard BASIC D800H-DFFFH (1979)(Exidy Inc.).bin"}) {
    const auto part = read_file(dir / name);
    REQUIRE(part.size() == 0x800);
    pac.insert(pac.end(), part.begin(), part.end());
  }
  return pac;
}

} // namespace

TEST_CASE("Sorcerer: Standard BASIC in a ROM-PAC runs a typed line (local)", "[sorcerer][local]") {
  if (!have_firmware()) {
    SKIP("the Sorcerer ROMs are not in tests/data/local/firmware");
  }
  auto pac = standard_basic();
  REQUIRE(pac.size() == 0x2000);
  auto s = boot();
  REQUIRE(frames_to_prompt(*s, 300) >= 0);
  s->insert_media(1, std::move(pac), "Standard BASIC.bin");
  run(*s, 10);
  type(*s, "PP\n");
  run(*s, 120);
  INFO(screen_text(*s));
  type(*s, "PRINT 6*7\n");
  run(*s, 120);
  INFO(screen_text(*s));
  CHECK(screen_text(*s).find("42") != std::string::npos);
}

namespace {

const std::filesystem::path kTape = kLocal / "sorcerer/tapes/Fastgammon (Face A).wav";

std::unique_ptr<host::Session> boot_with_basic() {
  auto pac = standard_basic();
  auto s = boot();
  REQUIRE(frames_to_prompt(*s, 300) >= 0);
  s->insert_media(1, std::move(pac), "Standard BASIC.bin");
  run(*s, 10);
  type(*s, "PP\n");
  run(*s, 150);
  return s;
}

} // namespace

TEST_CASE("Sorcerer: the local tape is parsed (local)", "[sorcerer][tape][local]") {
  if (!have_firmware() || !std::filesystem::exists(kTape)) {
    SKIP("the Sorcerer ROMs or the Fastgammon tape are not in tests/data/local");
  }
  auto s = boot();
  REQUIRE(frames_to_prompt(*s, 300) >= 0);
  s->insert_media(0, read_file(kTape), kTape.filename().string());
  const auto* deck = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  CHECK(deck->loaded());
  INFO(deck->length_seconds());
  for (const auto& b : deck->block_details()) {
    INFO(b.type << " / " << b.title);
  }
  CHECK(deck->length_seconds() > 1.0);
}

TEST_CASE("Sorcerer: BASIC reads the local tape with CLOAD (local)", "[sorcerer][tape][local]") {
  if (!have_firmware() || !std::filesystem::exists(kTape)) {
    SKIP("the Sorcerer ROMs or the Fastgammon tape are not in tests/data/local");
  }
  auto s = boot_with_basic();
  s->insert_media(0, read_file(kTape), kTape.filename().string());
  const int lit_before = non_blank(*s);
  type(*s, "CLOAD\n");
  run(*s, 60);
  const auto* deck = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  INFO("tape " << deck->position_seconds() << " of " << deck->length_seconds());
  // CLOAD turns the cassette's motor on (the deck plays), and the UART receives the recording's data
  CHECK(deck->playing());
  run(*s, 500);
  INFO(screen_text(*s));
  CHECK(deck->position_seconds() > 1.0);
  CHECK(non_blank(*s) != lit_before);
}

namespace {
const std::filesystem::path kSnapshot =
    kLocal / "sorcerer/tosec/Galaxian (1978)(Exidy Inc.)/Galaxian (1978)(Exidy Inc.).snp";
}

TEST_CASE("Sorcerer: a .snp snapshot restores the game (local)", "[sorcerer][local]") {
  if (!have_firmware() || !std::filesystem::exists(kSnapshot)) {
    SKIP("the Sorcerer ROMs or the Galaxian snapshot are not in tests/data/local");
  }
  auto s = boot();
  run(*s, 30);
  s->insert_media(2, read_file(kSnapshot), kSnapshot.filename().string());
  run(*s, 30);
  CHECK(non_blank(*s) > 100);
  auto* dbg = s->core().service<emu::Debuggable>();
  REQUIRE(dbg != nullptr);
  bool has_pc = false;
  for (const auto& r : dbg->registers()) {
    if (r.name == "PC" && r.value != 0) {
      has_pc = true;
    }
  }
  CHECK(has_pc);

  // the state round-trips
  const auto state = s->save_state();
  s->load_state(state);
  CHECK(s->save_state() == state);
}

namespace {
const std::filesystem::path kCpmZip =
    kLocal / "sorcerer/mame-sl/sorcerer_flop/sorcerer_flop/cpm.zip";

bool have_disk_firmware() {
  if (!have_firmware()) {
    return false;
  }
  const auto* f = cores::find_core("sorcerer");
  host::FirmwareManager fw(kLocal / "firmware", {});
  for (const auto& r : f->firmware()) {
    if ((r.id == "sorcerer.diskboot" || r.id == "sorcerer.videodisk") && !fw.resolve(r).found()) {
      return false;
    }
  }
  return true;
}

std::unique_ptr<host::Session> boot_disk() {
  static host::FirmwareManager fw(kLocal / "firmware", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  const auto* f = cores::find_core("sorcerer");
  REQUIRE(f != nullptr);
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync_values(f->sync_schema());
  sync_values.set("model", "Sorcerer");
  sync_values.set("disk", "Micropolis");
  for (const auto& [k, v] : f->model_sync_defaults("Sorcerer")) {
    sync_values.set(k, v);
  }
  emu::SettingsValues settings_values(f->settings_schema());
  settings_values.set("display", "Clean");
  auto s = std::make_unique<host::Session>(*f, sync_values, settings_values, o);
  auto* bay = s->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const auto files = host::read_media_files(kCpmZip, *bay, 3);
  REQUIRE_FALSE(files.empty());
  s->insert_media(3, files.front().data, files.front().name);
  return s;
}

// Boots CP/M from the inserted disk (GO BC00 at the monitor's prompt) to its A> prompt.
bool boot_cpm(host::Session& s) {
  if (frames_to_prompt(s, 300) < 0) {
    return false;
  }
  run(s, 30);
  type(s, "GO BC00\n");
  return run_to_cpm_prompt(s, 3000);
}
} // namespace

TEST_CASE("Sorcerer: CP/M boots from the Micropolis disk (local)", "[sorcerer][local]") {
  if (!have_disk_firmware() || !std::filesystem::exists(kCpmZip)) {
    SKIP("the Sorcerer disk firmware or the CP/M disks are not in tests/data/local");
  }
  auto s = boot_disk();
  REQUIRE(frames_to_prompt(*s, 300) >= 0);
  run(*s, 30);
  type(*s, "GO BC00\n");
  REQUIRE(run_to_cpm_prompt(*s, 3000));
  INFO(screen_text(*s));
  CHECK(screen_text(*s).find("CP/M") != std::string::npos);

  auto* drives = s->core().service<emu::DriveActivity>();
  REQUIRE(drives != nullptr);
  const auto list = drives->drives();
  REQUIRE(list.size() == 4);
  CHECK(list[0].kind == "5.25inch");
  CHECK(list[0].disk);
  CHECK(list[0].motor);
  CHECK(list[0].steps > 0);

  auto* info = s->core().service<emu::DiskInfo>();
  REQUIRE(info != nullptr);
  REQUIRE(info->disk_drives() == 4);
  const auto report = info->disk_report(0);
  REQUIRE(report.has_value());
  CHECK(report->filesystem == "CP/M");
  CHECK(report->layout == "16 sectors of 256 bytes");
  bool has_diskcopy = false;
  for (const auto& f : report->files) {
    has_diskcopy = has_diskcopy || f.name == "DISKCOPY.COM";
  }
  CHECK(has_diskcopy);

  type(*s, "DIR\n");
  REQUIRE(run_to_cpm_prompt(*s, 1200));
  INFO(screen_text(*s));
  CHECK(screen_text(*s).find("A: ") != std::string::npos);
  CHECK(screen_text(*s).find("EXBASIC") != std::string::npos);

  auto* bay = s->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  CHECK_FALSE(bay->written(3, 0).has_value());

  type(*s, "SAVE 1 TEST.DAT\n");
  REQUIRE(run_to_cpm_prompt(*s, 600));
  INFO(screen_text(*s));
  const auto written = bay->written(3, 0);
  REQUIRE(written.has_value());
  CHECK(written->extension == "dsk");
  CHECK(written->image.size() == 332640);
  const auto saved_report = devices::analyse_disk(devices::load_disk_image(written->image));
  bool has_test = false;
  for (const auto& f : saved_report.files) {
    if (f.name == "TEST.DAT") {
      has_test = true;
      CHECK(f.size == 256);
    }
  }
  CHECK(has_test);

  // Read the saved file back after a reset: a fresh machine booted from the written disk sees it.
  auto readback = boot_disk();
  readback->insert_media(3, written->image, "written.dsk");
  REQUIRE(frames_to_prompt(*readback, 300) >= 0);
  run(*readback, 30);
  type(*readback, "GO BC00\n");
  REQUIRE(run_to_cpm_prompt(*readback, 3000));
  type(*readback, "DIR TEST.DAT\n");
  REQUIRE(run_to_cpm_prompt(*readback, 600));
  INFO(screen_text(*readback));
  CHECK(screen_text(*readback).find("TEST.DAT") != std::string::npos);
}

TEST_CASE("Sorcerer: a program runs from the CP/M disk (local)", "[sorcerer][local]") {
  if (!have_disk_firmware() || !std::filesystem::exists(kCpmZip)) {
    SKIP("the Sorcerer disk firmware or the CP/M disks are not in tests/data/local");
  }
  auto s = boot_disk();
  REQUIRE(frames_to_prompt(*s, 300) >= 0);
  run(*s, 30);
  type(*s, "GO BC00\n");
  REQUIRE(run_to_cpm_prompt(*s, 3000));
  const int lit_before = non_blank(*s);
  type(*s, "MAZE\n");
  run(*s, 60);
  INFO(screen_text(*s));
  CHECK(screen_text(*s).find("Enter level of play") != std::string::npos);
  type(*s, "0\n");
  run(*s, 120);
  INFO(screen_text(*s));
  CHECK(non_blank(*s) > lit_before);
}

TEST_CASE("Sorcerer: the disk interface is deterministic and savestates replay (local)", "[sorcerer][local]") {
  if (!have_disk_firmware() || !std::filesystem::exists(kCpmZip)) {
    SKIP("the Sorcerer disk firmware or the CP/M disks are not in tests/data/local");
  }
  auto a = boot_disk();
  REQUIRE(boot_cpm(*a));
  const auto state = a->save_state();
  run(*a, 60);
  const auto expected = a->digest();

  auto b = boot_disk();
  REQUIRE(boot_cpm(*b));
  run(*b, 60);
  CHECK(b->digest() == expected);

  auto c = boot_disk();
  c->load_state(state);
  run(*c, 60);
  CHECK(c->digest() == expected);
}

TEST_CASE("Sorcerer: a written disk is part of the savestate (local)", "[sorcerer][local]") {
  if (!have_disk_firmware() || !std::filesystem::exists(kCpmZip)) {
    SKIP("the Sorcerer disk firmware or the CP/M disks are not in tests/data/local");
  }
  auto s = boot_disk();
  REQUIRE(boot_cpm(*s));
  auto* bay = s->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const auto before = s->save_state();
  CHECK_FALSE(bay->written(3, 0).has_value());

  type(*s, "SAVE 1 TEST.DAT\n");
  REQUIRE(run_to_cpm_prompt(*s, 600));
  REQUIRE(bay->written(3, 0).has_value());
  const auto after = s->save_state();

  s->load_state(before);
  CHECK_FALSE(bay->written(3, 0).has_value());
  s->load_state(after);
  const auto back = bay->written(3, 0);
  REQUIRE(back.has_value());
  const auto report = devices::analyse_disk(devices::load_disk_image(back->image));
  bool has_test = false;
  for (const auto& f : report.files) {
    has_test = has_test || f.name == "TEST.DAT";
  }
  CHECK(has_test);
}

TEST_CASE("Sorcerer: the video/disk unit's boot ROM and drives are fitted (local)", "[sorcerer][local]") {
  if (!have_disk_firmware() || !std::filesystem::exists(kCpmZip)) {
    SKIP("the Sorcerer disk firmware or the CP/M disks are not in tests/data/local");
  }
  auto s = boot_disk();
  REQUIRE(frames_to_prompt(*s, 300) >= 0);
  auto* domains = s->core().service<emu::MemoryDomains>();
  REQUIRE(domains != nullptr);
  auto* bus = domains->find("System Bus");
  REQUIRE(bus != nullptr);
  CHECK(bus->peek(0xBC00) == 0xF3);  // the Micropolis boot ROM's first instruction (DI)
  CHECK(bus->peek(0xBF00) == 0x31);  // the video/disk unit's (LD SP, 0100h)

  auto* bay = s->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  bool have_video_a = false;
  for (const auto& slot : bay->slots()) {
    if (slot.id == "video_a") {
      have_video_a = true;
      CHECK(std::find(slot.extensions.begin(), slot.extensions.end(), "dsk") != slot.extensions.end());
    }
  }
  CHECK(have_video_a);

  const auto files = host::read_media_files(kCpmZip, *bay, 5);
  REQUIRE_FALSE(files.empty());
  s->insert_media(5, files.front().data, files.front().name);
  auto* drives = s->core().service<emu::DriveActivity>();
  REQUIRE(drives != nullptr);
  const auto list = drives->drives();
  REQUIRE(list.size() == 4);
  CHECK(list[2].disk);
  auto* info = s->core().service<emu::DiskInfo>();
  REQUIRE(info != nullptr);
  const auto report = info->disk_report(2);
  REQUIRE(report.has_value());
  CHECK(report->filesystem == "CP/M");
}

TEST_CASE("Sorcerer: the CRT monitor locks and shows the prompt (local)", "[sorcerer][local]") {
  if (!have_firmware()) {
    SKIP("the Sorcerer ROMs are not in tests/data/local/firmware");
  }
  auto s = boot("Sorcerer", {}, {{"display", "Monitor"}});
  run(*s, 200);
  const auto v = s->core().video();
  INFO(v.width << "x" << v.height << " virtual " << v.virtual_width << "x" << v.virtual_height);
  CHECK(v.width > 200);
  CHECK(v.height > 100);
  CHECK(v.virtual_width == v.width * 1); // (the monitor's own picture, 4:3 through virtual_height)
  int lit = 0;
  for (int y = 0; y < v.height; ++y) {
    for (const auto p : v.row(y)) {
      lit += (p & 0xFFFFFF) != 0;
    }
  }
  CHECK(lit > 20);
}

TEST_CASE("Sorcerer: Extended BASIC in the ROM-PAC starts (local)", "[sorcerer][local]") {
  if (!have_firmware()) {
    SKIP("the Sorcerer ROMs are not in tests/data/local/firmware");
  }
  const auto pac =
      read_file(kLocal / "sorcerer/tosec/Extended Basic (19xx)(Exidy Inc.)/Extended Basic (19xx)(Exidy Inc.).bin");
  if (pac.size() != 0x2000) {
    SKIP("Extended BASIC is not in tests/data/local");
  }
  auto s = boot();
  REQUIRE(frames_to_prompt(*s, 300) >= 0);
  s->insert_media(1, pac, "Extended Basic.bin");
  run(*s, 10);
  type(*s, "PP\n");
  run(*s, 150);
  INFO(screen_text(*s));
  CHECK(screen_text(*s).find("READY") != std::string::npos);
}

TEST_CASE("Sorcerer: monitor SAVE writes CSW and LOAD restores memory (local)", "[sorcerer][tape][record][local]") {
  if (!have_firmware()) {
    SKIP("the Sorcerer ROMs are not in tests/data/local/firmware");
  }
  auto s = boot();
  REQUIRE(frames_to_prompt(*s, 300) >= 0);
  auto* memory = s->core().service<emu::MemoryDomains>()->main_memory();
  REQUIRE(memory != nullptr);
  for (std::uint64_t i = 0; i < 0x100; ++i) {
    memory->poke(0x0100 + i, static_cast<std::uint8_t>((i * 37u + 11u) & 0xFFu));
  }
  auto* bay = s->core().service<emu::MediaBay>();
  auto* deck = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(bay != nullptr);
  REQUIRE(deck != nullptr);
  REQUIRE(deck->blank_tape().has_value());
  s->insert_media(0, deck->blank_tape()->image, "blank.csw");
  press(*s, {"Record Tape"});

  type(*s, "SAVE TEST 100 1FF\n");
  run(*s, 600);
  INFO(screen_text(*s));
  press(*s, {"Stop Tape"});
  const auto written = bay->written(0, bay->current(0).value_or(0));
  REQUIRE(written.has_value());
  CHECK(written->extension == "csw");
  CHECK_FALSE(written->image.empty());

  auto readback = boot();
  REQUIRE(frames_to_prompt(*readback, 300) >= 0);
  readback->insert_media(0, written->image, "written.csw");
  press(*readback, {"Play Tape"});
  type(*readback, "LOAD TEST\n");
  run(*readback, 600);
  auto* readback_memory = readback->core().service<emu::MemoryDomains>()->main_memory();
  REQUIRE(readback_memory != nullptr);
  for (std::uint64_t i = 0; i < 0x100; ++i) {
    CHECK(readback_memory->peek(0x0100 + i) == static_cast<std::uint8_t>((i * 37u + 11u) & 0xFFu));
  }
}

// A .tape image: the bytes SAVE sends, which the slot turns into the signal the monitor reads.
TEST_CASE("Sorcerer: the monitor loads a .tape image (local)", "[sorcerer][tape][local]") {
  if (!have_firmware()) {
    SKIP("the Sorcerer ROMs are not in tests/data/local/firmware");
  }
  std::vector<std::uint8_t> header{'T', 'E', 'S', 'T', ' ', 0x55, 0, 0x2C, 1, 0, 1, 0, 0, 0, 0, 0}; // 300 bytes, to &0100
  std::vector<std::uint8_t> tape(100);
  tape.push_back(1);
  tape.insert(tape.end(), header.begin(), header.end());
  tape.push_back(devices::sorcerer_tape_check(header));
  tape.insert(tape.end(), 100, 0);
  tape.push_back(1);
  std::vector<std::uint8_t> data;
  for (unsigned i = 0; i < 300; ++i) {
    data.push_back(static_cast<std::uint8_t>(i * 37 + 11));
  }
  for (const auto& block : {std::span(data).first(256), std::span(data).subspan(256)}) {
    tape.insert(tape.end(), block.begin(), block.end());
    tape.push_back(devices::sorcerer_tape_check(block));
  }
  auto s = boot();
  REQUIRE(frames_to_prompt(*s, 300) >= 0);
  s->insert_media(0, tape, "test.tape"); // LOAD's motor starts it
  type(*s, "LOAD TEST\n");
  run(*s, 900);
  INFO(screen_text(*s));
  const auto* memory = s->core().service<emu::MemoryDomains>()->main_memory();
  REQUIRE(memory != nullptr);
  std::size_t wrong = 0;
  for (std::size_t i = 0; i < data.size(); ++i) {
    wrong += memory->peek(0x0100 + i) != data[i] ? 1 : 0;
  }
  CHECK(wrong == 0);
}

TEST_CASE("Sorcerer: monitor SAVE and LOAD at 300 baud (SET T=1) (local)", "[sorcerer][tape][record][local]") {
  if (!have_firmware()) {
    SKIP("the Sorcerer ROMs are not in tests/data/local/firmware");
  }
  auto s = boot();
  REQUIRE(frames_to_prompt(*s, 300) >= 0);
  auto* memory = s->core().service<emu::MemoryDomains>()->main_memory();
  REQUIRE(memory != nullptr);
  for (std::uint64_t i = 0; i < 0x100; ++i) {
    memory->poke(0x0100 + i, static_cast<std::uint8_t>((i * 37u + 11u) & 0xFFu));
  }
  auto* bay = s->core().service<emu::MediaBay>();
  auto* deck = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(bay != nullptr);
  REQUIRE(deck != nullptr);
  REQUIRE(deck->blank_tape().has_value());
  s->insert_media(0, deck->blank_tape()->image, "blank.csw");
  press(*s, {"Record Tape"});

  type(*s, "SET T=1\n");
  type(*s, "SAVE TEST 100 1FF\n");
  run(*s, 2400);
  INFO(screen_text(*s));
  press(*s, {"Stop Tape"});
  const auto written = bay->written(0, bay->current(0).value_or(0));
  REQUIRE(written.has_value());
  CHECK(written->extension == "csw");
  CHECK_FALSE(written->image.empty());
  // 300 baud: 8 or 16 half-cycles a bit, not 1 or 2 (the same save at 1200 baud is about 18 KB of CSW)
  CHECK(written->image.size() > 60000);

  auto readback = boot();
  REQUIRE(frames_to_prompt(*readback, 300) >= 0);
  readback->insert_media(0, written->image, "written.csw");
  press(*readback, {"Play Tape"});
  type(*readback, "SET T=1\n");
  type(*readback, "LOAD TEST\n");
  run(*readback, 2400);
  auto* readback_memory = readback->core().service<emu::MemoryDomains>()->main_memory();
  REQUIRE(readback_memory != nullptr);
  for (std::uint64_t i = 0; i < 0x100; ++i) {
    CHECK(readback_memory->peek(0x0100 + i) == static_cast<std::uint8_t>((i * 37u + 11u) & 0xFFu));
  }
}

TEST_CASE("Sorcerer: BASIC CSAVE and CLOAD round trip (local)", "[sorcerer][tape][record][local]") {
  if (!have_firmware()) {
    SKIP("the Sorcerer ROMs are not in tests/data/local/firmware");
  }
  auto s = boot_with_basic();
  type(*s, "10 REM TAPEOK\n");
  run(*s, 30);
  auto* bay = s->core().service<emu::MediaBay>();
  auto* deck = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(bay != nullptr);
  REQUIRE(deck != nullptr);
  REQUIRE(deck->blank_tape().has_value());
  s->insert_media(0, deck->blank_tape()->image, "blank.csw");
  press(*s, {"Record Tape"});

  type(*s, "CSAVE\n");
  run(*s, 900);
  press(*s, {"Stop Tape"});
  const auto written = bay->written(0, bay->current(0).value_or(0));
  REQUIRE(written.has_value());
  CHECK(written->extension == "csw");

  auto readback = boot_with_basic();
  readback->insert_media(0, written->image, "written.csw");
  press(*readback, {"Play Tape"});
  type(*readback, "CLOAD\n");
  run(*readback, 900);
  type(*readback, "LIST\n");
  run(*readback, 120);
  INFO(screen_text(*readback));
  CHECK(screen_text(*readback).find("TAPEOK") != std::string::npos);
}

TEST_CASE("Sorcerer: tape recording savestate halfway is stable (local)",
          "[sorcerer][tape][record][savestate][local]") {
  if (!have_firmware()) {
    SKIP("the Sorcerer ROMs are not in tests/data/local/firmware");
  }
  auto s = boot_with_basic();
  type(*s, "10 REM STATETAPE\n");
  run(*s, 30);
  auto* bay = s->core().service<emu::MediaBay>();
  auto* deck = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(bay != nullptr);
  REQUIRE(deck != nullptr);
  REQUIRE(deck->blank_tape().has_value());
  s->insert_media(0, deck->blank_tape()->image, "blank.csw");
  press(*s, {"Record Tape"});
  type(*s, "CSAVE\n");
  run(*s, 120);
  const auto halfway = s->save_state();
  run(*s, 900);
  press(*s, {"Stop Tape"});
  const auto expected = bay->written(0, bay->current(0).value_or(0));
  REQUIRE(expected.has_value());

  s->load_state(halfway);
  run(*s, 900);
  press(*s, {"Stop Tape"});
  const auto replayed = bay->written(0, bay->current(0).value_or(0));
  REQUIRE(replayed.has_value());
  CHECK(replayed->image == expected->image);
}

// The whole of Fastgammon's first program from the recording: CLOAD to READY with no CRC error. The tape is a
// monitor machine-code file (&01F0, 0x1980 bytes, not a tokenized BASIC program), so after CLOAD its banner is in
// RAM at &01F0 + &1310 = &1500.
TEST_CASE("Sorcerer: Fastgammon loads from its recording with no CRC error (local)", "[sorcerer][tape][local]") {
  if (!have_firmware() || !std::filesystem::exists(kTape)) {
    SKIP("the Sorcerer ROMs or the Fastgammon tape are not in tests/data/local");
  }
  auto s = boot_with_basic();
  s->insert_media(0, read_file(kTape), kTape.filename().string());
  type(*s, "CLOAD\n");
  std::string text;
  for (int second = 0; second < 240; ++second) {
    run(*s, 60);
    text = screen_text(*s);
    if (text.find("ERROR") != std::string::npos || text.rfind("READY") > text.find("CLOAD")) {
      break;
    }
  }
  INFO(text);
  CHECK(text.find("ERROR") == std::string::npos);
  CHECK(text.find("FOUND - FGAM") != std::string::npos);
  const auto* memory = s->core().service<emu::MemoryDomains>()->main_memory();
  REQUIRE(memory != nullptr);
  constexpr std::string_view kBanner = "> > > F A S T G A M M O N > > >";
  std::string banner;
  for (std::uint64_t i = 0; i < kBanner.size(); ++i) {
    banner += static_cast<char>(memory->peek(0x1500 + i));
  }
  CHECK(banner == kBanner);
}

TEST_CASE("Sorcerer: the video/disk unit's ports are decoded by their low half alone", "[sorcerer]") {
  const auto* factory = cores::find_core("sorcerer");
  REQUIRE(factory != nullptr);
  host::SessionOptions options;
  options.firmware = [](std::string_view id) -> std::optional<std::vector<std::uint8_t>> {
    if (id == "sorcerer.exmo1_1") {
      // LD A,&55; OUT (&29),A; INC A; IN A,(&29); LD (&2000),A; JR $: A is on the other half of the address
      std::vector<std::uint8_t> rom{0x3E, 0x55, 0xD3, 0x29, 0x3C, 0xDB, 0x29, 0x32, 0x00, 0x20, 0x18, 0xFE};
      rom.resize(0x800);
      return rom;
    }
    const bool boot_rom = id == "sorcerer.diskboot" || id == "sorcerer.videodisk";
    return std::vector<std::uint8_t>(boot_rom ? 0x100 : id == "sorcerer.exchr1" ? 0x400 : 0x800);
  };
  emu::SettingsValues sync(factory->sync_schema());
  sync.set_from_string("disk", "Micropolis");
  host::Session session(*factory, sync, emu::SettingsValues(factory->settings_schema()), options);
  run(session, 1);
  CHECK(session.core().service<emu::MemoryDomains>()->main_memory()->peek(0x2000) == 0x55);
}
