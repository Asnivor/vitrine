// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Coleco Adam core (tag [adam]): firmware declarations, boot to SmartWRITER and typing, SmartBASIC from a
// DDP answering PRINT 6*7 = 42, SmartBASIC from a disk with a SAVE written back to the image, a ColecoVision
// cartridge to its title screen with sound, the controllers / keyboard / on-screen keyboard, sound length,
// savestates and determinism.

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace vitrine;

namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const std::filesystem::path kFirmware = kLocal / "firmware";
const std::filesystem::path kAdamMedia = kLocal / "adam/tosec/Coleco/ColecoVision ADAM";
const std::filesystem::path kCartMedia = kLocal / "adam/tosec/Coleco/ColecoVision/Games";
const std::filesystem::path kSmartBasicDdp =
    kAdamMedia / "Applications/[DDP]/SmartBASIC v1.0 (1983)(Coleco)/SmartBASIC v1.0 (1983)(Coleco).ddp";
const std::filesystem::path kSmartBasicDsk =
    kAdamMedia / "Applications/[DSK]/SmartBasic v1.0 (1983)(Coleco - LMI)/SmartBasic v1.0 (1983)(Coleco - LMI).dsk";
const std::filesystem::path kDonkeyKong = kCartMedia / "Donkey Kong (1982)(Coleco)/Donkey Kong (1982)(Coleco).bin";

host::FirmwareManager& firmware() {
  static host::FirmwareManager fw(kFirmware, {});
  return fw;
}

host::SessionOptions options_for(const emu::CoreFactory& f) {
  host::SessionOptions o;
  o.firmware = firmware().provider(f.firmware());
  return o;
}

bool have_required_firmware(const emu::CoreFactory& f) {
  for (const auto& req : f.firmware()) {
    if (req.required && !firmware().provider(f.firmware())(req.id)) {
      return false;
    }
  }
  return true;
}

std::unique_ptr<host::Session> boot(const std::string& fdc = "160K") {
  const auto* f = cores::find_core("adam");
  REQUIRE(f != nullptr);
  if (!have_required_firmware(*f)) {
    SKIP("Missing local Adam firmware (the core's required ROMs are not in tests/data/local/firmware)");
  }
  emu::SettingsValues sync(f->sync_schema());
  sync.set("fdc", fdc);
  try {
    return std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), options_for(*f));
  } catch (const std::exception& e) {
    SKIP("Local Adam firmware cannot start the core: " << e.what());
  }
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::vector<std::uint8_t> media_file(const std::filesystem::path& p) {
  if (!std::filesystem::exists(p)) {
    SKIP("The local file " << p.string() << " is absent");
  }
  auto bytes = read_file(p);
  if (bytes.empty()) {
    SKIP("The local file " << p.string() << " is empty");
  }
  return bytes;
}

emu::MemoryDomain* domain(host::Session& s, std::string_view name) {
  auto* d = s.core().service<emu::MemoryDomains>();
  return d != nullptr ? d->find(name) : nullptr;
}

// The screen's text as the VDP shows it: its name table (register 2), 24 rows of 40 in the text mode (not used
// here) or 32 in the Graphics I mode the Adam's BASIC and OS use, each row padded to 40.
std::string screen_text(host::Session& s) {
  auto* vram = domain(s, "VRAM");
  auto* regs = domain(s, "VDP Registers");
  REQUIRE(vram != nullptr);
  REQUIRE(regs != nullptr);
  const bool text_mode = (regs->peek(1) & 0x10) != 0;
  const std::uint64_t base = static_cast<std::uint64_t>(regs->peek(2) & 0x0F) << 10;
  const std::uint64_t width = text_mode ? 40 : 32;
  std::string out;
  for (std::uint64_t row = 0; row < 24; ++row) {
    for (std::uint64_t col = 0; col < 40; ++col) {
      const auto c = col < width ? vram->peek((base + row * width + col) & 0x3FFF) : ' ';
      out += c >= 0x20 && c < 0x7F ? static_cast<char>(c) : ' ';
    }
    out += '\n';
  }
  return out;
}

bool has_line(const std::string& screen, std::string_view want) {
  std::size_t pos = 0;
  while (pos < screen.size()) {
    auto end = screen.find('\n', pos);
    if (end == std::string::npos) {
      end = screen.size();
    }
    std::string line = screen.substr(pos, end - pos);
    while (!line.empty() && line.back() == ' ') {
      line.pop_back();
    }
    const auto first = line.find_first_not_of(' ');
    if (first != std::string::npos && line.substr(first) == want) {
      return true;
    }
    pos = end + 1;
  }
  return false;
}

bool wait_for(host::Session& s, const std::function<bool()>& ready, int max_frames, int chunk = 30) {
  for (int done = 0; done < max_frames; done += chunk) {
    run(s, chunk);
    if (ready()) {
      return true;
    }
  }
  return false;
}

// A single key: held 4 frames and released 6, so the keyboard's 6801 scans it.
void tap(host::Session& s, const std::string& control) {
  auto in = s.make_input();
  const auto button = s.controller().find_button(control);
  REQUIRE(button.has_value());
  in.set_pressed(*button, true);
  for (int i = 0; i < 4; ++i) {
    s.run_frame(in);
  }
  run(s, 6);
}

// SHIFT held a few frames before and after the key, as a person typing a shifted character.
void tap_shifted(host::Session& s, const std::string& control) {
  const auto shift = s.controller().find_button("Key SHIFT");
  const auto button = s.controller().find_button(control);
  REQUIRE(shift.has_value());
  REQUIRE(button.has_value());
  auto in = s.make_input();
  in.set_pressed(*shift, true);
  for (int i = 0; i < 3; ++i) {
    s.run_frame(in);
  }
  in.set_pressed(*button, true);
  for (int i = 0; i < 4; ++i) {
    s.run_frame(in);
  }
  in.set_pressed(*button, false);
  for (int i = 0; i < 3; ++i) {
    s.run_frame(in);
  }
  run(s, 6);
}

void type_line(host::Session& s, const std::string& text) {
  for (const char c : text) {
    if (c == '\n') {
      tap(s, "Key RETURN");
    } else if (c == ' ') {
      tap(s, "Key Space");
    } else if (c == '*') {
      tap_shifted(s, "Key 8");
    } else if (c == '"') {
      tap_shifted(s, "Key Quote");
    } else if (std::isdigit(static_cast<unsigned char>(c))) {
      tap(s, std::string("Key ") + c);
    } else if (std::isupper(static_cast<unsigned char>(c))) {
      tap_shifted(s, std::string("Key ") + c);
    } else if (std::islower(static_cast<unsigned char>(c))) {
      tap(s, std::string("Key ") + static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    } else {
      FAIL("type_line: no key for '" << c << "'");
    }
  }
  tap(s, "Key RETURN");
  run(s, 20);
}

void press(host::Session& s, std::initializer_list<std::string> names, int frames = 4) {
  auto in = s.make_input();
  for (const auto& n : names) {
    in.set_pressed(*s.controller().find_button(n), true);
  }
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in);
  }
  run(s, 4);
}

std::uint64_t screen_hash(host::Session& s) {
  const auto v = s.core().video();
  std::uint64_t h = 1469598103934665603ull;
  for (int y = 0; y < v.height; ++y) {
    const auto row = v.row(y);
    for (int x = 0; x < v.width; ++x) {
      h ^= row[static_cast<std::size_t>(x)];
      h *= 1099511628211ull;
    }
  }
  return h;
}

std::int32_t audio_peak(host::Session& s) {
  const auto samples = s.core().audio().samples;
  std::int32_t peak = 0;
  for (const auto v : samples) {
    peak = std::max(peak, std::abs(static_cast<int>(v)));
  }
  return peak;
}

} // namespace

TEST_CASE("Coleco Adam firmware: every file is declared with a verified SHA-1 and the required ones resolve (local)",
          "[adam]") {
  const auto* f = cores::find_core("adam");
  REQUIRE(f != nullptr);
  CHECK(f->info().id == "adam");
  CHECK(f->info().name == "Coleco Adam");
  CHECK(f->info().maker == "Coleco");
  CHECK(f->info().on_launcher);
  const auto reqs = f->firmware();
  REQUIRE(!reqs.empty());
  std::vector<std::string> ids;
  int required = 0;
  for (const auto& r : reqs) {
    INFO(r.id);
    CHECK_FALSE(r.id.empty());
    CHECK_FALSE(r.description.empty());
    CHECK(std::find(ids.begin(), ids.end(), r.id) == ids.end());
    ids.push_back(r.id);
    REQUIRE(!r.known_dumps.empty());
    for (const auto& d : r.known_dumps) {
      CHECK(d.sha1.size() == 40);
      CHECK(std::all_of(d.sha1.begin(), d.sha1.end(),
                        [](unsigned char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }));
      CHECK(d.size > 0);
      CHECK_FALSE(d.label.empty());
    }
    required += r.required ? 1 : 0;
    const auto bytes = firmware().provider(reqs)(r.id);
    if (r.required) {
      if (!bytes) {
        SKIP("Missing local Adam firmware for " << r.id);
      }
      const bool size_known = std::any_of(r.known_dumps.begin(), r.known_dumps.end(),
                                          [&](const emu::KnownDump& d) { return bytes->size() == d.size; });
      CHECK(size_known);
    }
  }
  CHECK(required >= 6);                                   // OS7, master, keyboard, DDP, FDC and printer
  CHECK(ids.size() > static_cast<std::size_t>(required)); // optional boot half-ROMs and FDC alternates
  CHECK(f->sync_schema().find("fdc") != nullptr);
  CHECK(f->sync_schema().find("expansion_ram") != nullptr);
  CHECK(f->sync_schema().find("vdp_timing") != nullptr);
  CHECK(f->settings_schema().find("sound_volume") != nullptr);
}

TEST_CASE("Coleco Adam boots SmartWRITER and draws its picture (local)", "[adam]") {
  auto session = boot();
  run(*session, 300);
  const auto view = session->core().video();
  REQUIRE(view.width > 0);
  REQUIRE(view.height > 0);
  std::uint32_t first = 0;
  bool varied = false;
  for (int y = 0; y < view.height && !varied; ++y) {
    const auto row = view.row(y);
    for (int x = 0; x < view.width; ++x) {
      if (y == 0 && x == 0) {
        first = row[static_cast<std::size_t>(x)];
      } else if (row[static_cast<std::size_t>(x)] != first) {
        varied = true;
        break;
      }
    }
  }
  CHECK(varied);
  const auto state = session->save_state();
  run(*session, 10);
  const auto digest = session->digest();
  session->load_state(state);
  run(*session, 10);
  CHECK(session->digest() == digest);
}

TEST_CASE("Coleco Adam SmartWRITER types letters and shifted letters on the keyboard (local)", "[adam]") {
  auto session = boot();
  run(*session, 300);
  const auto base = screen_hash(*session);
  tap(*session, "Key A");
  tap(*session, "Key B");
  run(*session, 120);
  const auto lower = screen_hash(*session);
  INFO("base " << std::hex << base << " lower " << lower);
  REQUIRE(lower != base);

  // From the same starting point, SHIFT+H differs from plain h: the keyboard's 6801 applies the modifier.
  const auto state = session->save_state();
  session->load_state(state);
  tap_shifted(*session, "Key H");
  run(*session, 60);
  const auto shifted = screen_hash(*session);
  CHECK(shifted != base);
  CHECK(shifted != lower);
}

TEST_CASE("Coleco Adam controllers, default bindings and on-screen keyboard (local)", "[adam]") {
  auto session = boot();
  auto* osk = session->core().service<emu::OnScreenKeyboard>();
  REQUIRE(osk != nullptr);
  CHECK(osk->keyboard_style().shape == "adam");
  const auto rows = osk->keyboard_layout();
  REQUIRE(rows.size() == 6); // the real rows: SmartKeys, number row, QWERTY, home, shift row, bottom row
  double space_width = 0, return_width = 0, shift_width = 0;
  for (const auto& row : rows) {
    // horizontal on-screen rows, each with its keys
    REQUIRE(!row.keys.empty());
    double total = 0;
    for (const auto& key : row.keys) {
      total += key.width;
      if (!key.control.empty()) {
        INFO(key.control);
        CHECK(session->controller().find_button(key.control).has_value());
      }
      if (key.control == "Key Space") {
        space_width = key.width;
      } else if (key.control == "Key RETURN") {
        return_width = key.width;
      } else if (key.control == "Key SHIFT") {
        shift_width = key.width;
      }
    }
    CHECK(total > 7.0);
  }
  CHECK(space_width >= 4.0);
  CHECK(return_width >= 1.8);
  CHECK(shift_width >= 1.5);

  for (const char* name :
       {"Key SmartKey I",  "Key SmartKey II", "Key SmartKey III", "Key SmartKey IV", "Key SmartKey V",
        "Key SmartKey VI", "Key WILD CARD",   "Key UNDO",         "Key MOVE/COPY",   "Key STORE/GET",
        "Key PRINT",       "Key INSERT",      "Key DELETE",       "Key CLEAR",       "Key HOME",
        "Key Up",          "Key Down",        "Key Left",         "Key Right",       "P1 Up",
        "P1 B1",           "P1 B2",           "P1 Keypad 0",      "P1 Keypad *",     "P1 Keypad #",
        "P2 Up",           "P2 B2",           "P2 Keypad 9",      "Reset",           "Power",
        "Cartridge Reset"}) {
    INFO(name);
    CHECK(session->controller().find_button(name).has_value());
  }
  const auto bindings = cores::find_core("adam")->default_bindings();
  for (const char* control : {"Key A", "Key RETURN", "Key Space", "Key SHIFT", "Key CONTROL", "Key SmartKey I", "P1 Up",
                              "P1 B1", "P1 Keypad 1", "P2 Up", "Reset"}) {
    INFO(control);
    CHECK(bindings.contains(control));
  }
}

TEST_CASE("Coleco Adam SmartBASIC from a DDP answers PRINT 6*7 = 42 (local)", "[adam]") {
  const auto ddp = media_file(kSmartBasicDdp);
  auto session = boot();
  session->insert_media(3, ddp, kSmartBasicDdp.filename().string());
  press(*session, {"Reset"}, 4);
  run(*session, 6);
  const bool ready =
      wait_for(*session, [&] { return screen_text(*session).find("SmartBASIC") != std::string::npos; }, 6000, 30);
  INFO(screen_text(*session));
  REQUIRE(ready);
  run(*session, 30);
  type_line(*session, "PRINT 6*7");
  run(*session, 60);
  const auto screen = screen_text(*session);
  INFO(screen);
  CHECK(has_line(screen, "42"));
  CHECK(session->written_media().empty());
}

TEST_CASE("Coleco Adam runs a ColecoVision cartridge to its title screen with sound (local)", "[adam]") {
  const auto cart = media_file(kDonkeyKong);
  auto session = boot();
  session->insert_media(0, cart, kDonkeyKong.filename().string());
  press(*session, {"Cartridge Reset"}, 4);
  run(*session, 6);
  run(*session, 300);
  const auto v = session->core().video();
  std::uint32_t first = 0;
  bool varied = false;
  for (int y = 0; y < v.height && !varied; ++y) {
    const auto row = v.row(y);
    for (int x = 0; x < v.width; ++x) {
      if (y == 0 && x == 0) {
        first = row[static_cast<std::size_t>(x)];
      } else if (row[static_cast<std::size_t>(x)] != first) {
        varied = true;
        break;
      }
    }
  }
  CHECK(varied);
  const auto* info = session->core().service<emu::CartridgeInfo>();
  REQUIRE(info != nullptr);
  CHECK(info->cartridge_report().has_value());

  // The controller's keypad picks the game option and starts it; the game then plays its music through the
  // SN76489A.
  run(*session, 200); // the attract screen is up
  press(*session, {"P1 Keypad 1"}, 8);
  run(*session, 150);
  press(*session, {"P1 Keypad 1"}, 8);
  std::int32_t peak = 0;
  for (int i = 0; i < 200; ++i) {
    session->run_frame(session->make_input());
    peak = std::max(peak, audio_peak(*session));
  }
  INFO("audio peak " << peak);
  CHECK(peak > 100);
}

TEST_CASE("Coleco Adam boots a game from a disk (local)", "[adam]") {
  const std::filesystem::path game =
      kAdamMedia / "Games/[DSK]/Super Subroc (1984)(Sega - Coleco)/Super Subroc (1984)(Sega - Coleco).dsk";
  const auto dsk = media_file(game);
  auto session = boot();
  session->insert_media(1, dsk, game.filename().string());
  press(*session, {"Reset"}, 4);
  run(*session, 6);
  const bool ready =
      wait_for(*session, [&] { return screen_text(*session).find("SKILL") != std::string::npos; }, 2000, 30);
  const auto screen = screen_text(*session);
  INFO(screen);
  REQUIRE(ready);
  CHECK(screen.find("PRESS KEYPAD BUTTON") != std::string::npos);
  CHECK(screen.find("SKILL") != std::string::npos);
}

TEST_CASE("Coleco Adam boots SmartBASIC from disk and SAVE writes back to the image (local)", "[adam]") {
  const auto dsk = media_file(kSmartBasicDsk);
  auto session = boot();
  session->insert_media(1, dsk, kSmartBasicDsk.filename().string());
  press(*session, {"Reset"}, 4);
  run(*session, 6);
  const bool ready =
      wait_for(*session, [&] { return screen_text(*session).find("SmartBASIC") != std::string::npos; }, 2000, 30);
  INFO(screen_text(*session));
  REQUIRE(ready);
  run(*session, 30);
  type_line(*session, "10 PRINT 42");
  type_line(*session, "SAVE ZZZ");
  run(*session, 300);
  const auto screen = screen_text(*session);
  INFO(screen);
  CHECK(screen.find("10 PRINT 42") != std::string::npos);

  const auto written = session->written_media();
  REQUIRE(written.size() == 1);
  CHECK(written[0].slot == 1);
  CHECK(written[0].extension == "dsk");
  REQUIRE(written[0].image.size() == dsk.size());
  CHECK(written[0].image != dsk);
  bool saved = false;
  for (std::size_t i = 0; i + 3 <= written[0].image.size() && !saved; ++i) {
    saved = written[0].image[i] == 'Z' && written[0].image[i + 1] == 'Z' && written[0].image[i + 2] == 'Z';
  }
  CHECK(saved);

  // The disk services report the drive and the medium.
  auto* activity = session->core().service<emu::DriveActivity>();
  REQUIRE(activity != nullptr);
  const auto drives = activity->drives();
  REQUIRE(drives.size() == 2);
  CHECK(drives[0].kind == "5.25inch");
  CHECK(drives[0].steps > 0);
  auto* info = session->core().service<emu::DiskInfo>();
  REQUIRE(info != nullptr);
  CHECK(info->disk_drives() == 2);
  const auto report = info->disk_report(0);
  REQUIRE(report.has_value());
  CHECK(report->cylinders == 40);
  CHECK(report->sides == 1);
  auto* light = session->core().service<emu::DriveLight>();
  REQUIRE(light != nullptr);
  CHECK(light->light_label() == "Disk");
}

// The larger boards number a disk's blocks alike, so the 160K disk with nothing after it is a disk of each size.
TEST_CASE("Coleco Adam: each disk board starts a disk of its size and saves on it (local)", "[adam][adamboards]") {
  const std::pair<const char*, std::size_t> board =
      GENERATE(std::pair{"320K", std::size_t{327680}}, std::pair{"720K", std::size_t{737280}},
               std::pair{"720K FastPack", std::size_t{737280}}, std::pair{"1.44M", std::size_t{1474560}});
  CAPTURE(board.first);
  auto dsk = media_file(kSmartBasicDsk);
  dsk.resize(board.second);
  auto session = boot(board.first);
  session->insert_media(1, dsk, "basic.dsk");
  press(*session, {"Reset"}, 4);
  run(*session, 6);
  const bool ready =
      wait_for(*session, [&] { return screen_text(*session).find("SmartBASIC") != std::string::npos; }, 2000, 30);
  INFO(screen_text(*session));
  REQUIRE(ready);
  run(*session, 30);
  type_line(*session, "10 PRINT 42");
  type_line(*session, "SAVE ZZZ");
  run(*session, 300);
  type_line(*session, "NEW");
  type_line(*session, "LOAD ZZZ");
  run(*session, 300);
  type_line(*session, "RUN");
  run(*session, 60);
  const auto screen = screen_text(*session);
  INFO(screen);
  CHECK(has_line(screen, "42"));
  const auto written = session->written_media();
  REQUIRE(written.size() == 1);
  REQUIRE(written[0].image.size() == dsk.size());
  // It is among the first 160K, as the disk's own directory has it.
  constexpr std::string_view kName = "ZZZ";
  const auto found = std::search(written[0].image.begin(), written[0].image.end(), kName.begin(), kName.end());
  CHECK(found - written[0].image.begin() < 163840);
}

TEST_CASE("Coleco Adam: T-DOS starts from a 1.44 MB disk (local)", "[adam][adamboards]") {
  const char* kName = "TDOS CPM 2.2 System (19xx)(-)[720k Disk]";
  const auto disk = media_file(kAdamMedia / "Operating Systems/[DSK]" / kName / (std::string(kName) + ".dsk"));
  auto session = boot("1.44M");
  session->insert_media(1, disk, "tdos.dsk");
  press(*session, {"Reset"}, 4);
  const bool ready =
      wait_for(*session, [&] { return screen_text(*session).find("A0>") != std::string::npos; }, 2000, 30);
  INFO(screen_text(*session));
  CHECK(ready);
}

TEST_CASE("Coleco Adam: disk files that are too long or too short (local)", "[adam][adamboards]") {
  const auto dsk = media_file(kSmartBasicDsk);
  auto session = boot();
  const auto starts = [&](const std::vector<std::uint8_t>& image) {
    session->insert_media(1, image, "odd.dsk");
    press(*session, {"Reset"}, 4);
    run(*session, 6);
    return wait_for(*session, [&] { return screen_text(*session).find("SmartBASIC") != std::string::npos; }, 2000, 30);
  };
  auto longer = dsk;
  longer.resize(dsk.size() + 512, 0xE5);
  CHECK(starts(longer));
  auto shorter = dsk;
  shorter.resize(dsk.size() - 700);
  CHECK(starts(shorter));
  CHECK_THROWS(session->insert_media(1, std::vector<std::uint8_t>(206), "odd.dsk"));
  CHECK_THROWS(session->insert_media(1, std::vector<std::uint8_t>(737280), "odd.dsk")); // a 3.5-inch disk
}

TEST_CASE("Coleco Adam sound: SN76489A logs and 600 frames give 10 seconds at 60 Hz (local)", "[adam]") {
  auto session = boot();
  auto* log = session->core().service<emu::SoundChipLog>();
  REQUIRE(log != nullptr);
  REQUIRE(log->sound_chips().size() == 1);
  CHECK(log->sound_chips()[0].kind == emu::SoundChipLog::Kind::Sn76489);
  CHECK(log->sound_chips()[0].sn_width == 16);
  CHECK(log->sound_chips()[0].sn_feedback == 0x0009);
  CHECK(log->log_hz() == 3579545);
  log->set_chip_logging(true);

  std::uint64_t audio_frames = 0;
  std::int32_t peak = 0;
  bool saw_writes = false;
  for (int i = 0; i < 600; ++i) {
    session->run_frame(session->make_input());
    const auto samples = session->core().audio().samples;
    audio_frames += samples.size() / 2; // stereo, 16-bit
    peak = std::max(peak, audio_peak(*session));
    if (!log->chip_writes().empty()) {
      saw_writes = true;
      CHECK(log->logged_frame_cycles() == 59736);
    }
  }
  const double seconds = static_cast<double>(audio_frames) / 48000.0;
  INFO("audio " << audio_frames << " frames, " << seconds << " s, peak " << peak);
  CHECK(std::abs(seconds - 10.0) < 0.08);
  CHECK(peak > 100);
  CHECK(saw_writes);
  CHECK_FALSE(log->chip_registers(emu::SoundChipLog::Kind::Sn76489).empty());
  CHECK(log->chip_registers(emu::SoundChipLog::Kind::Ay).empty());
  const auto rate = session->core().refresh_rate();
  CHECK(static_cast<double>(rate.num) / static_cast<double>(rate.den) > 59.9);
  CHECK(static_cast<double>(rate.num) / static_cast<double>(rate.den) < 60.0);
}

TEST_CASE("Coleco Adam savestates carry the media and the 6801s, and seeded runs are deterministic (local)", "[adam]") {
  const auto* f = cores::find_core("adam");
  REQUIRE(f != nullptr);
  if (!have_required_firmware(*f)) {
    SKIP("Missing local Adam firmware");
  }
  emu::SettingsValues sync(f->sync_schema());
  const auto report = host::verify_determinism(*f, sync, 90, 7, options_for(*f));
  INFO(report.check << " at frame " << report.frame << ": " << report.detail);
  CHECK(report.passed);

  // With a disk and a cartridge in, save a state while the keyboard and FDC 6801s are live, reload it and
  // replay: every 6801's state has to be in the state for the digest to match.
  auto s = boot();
  if (std::filesystem::exists(kSmartBasicDsk)) {
    s->insert_media(1, read_file(kSmartBasicDsk), kSmartBasicDsk.filename().string());
  }
  if (std::filesystem::exists(kDonkeyKong)) {
    s->insert_media(0, read_file(kDonkeyKong), kDonkeyKong.filename().string());
  }
  run(*s, 120);
  const auto state = s->save_state();
  auto in = s->make_input();
  in.set_pressed(*s->controller().find_button("Key A"), true);
  for (int i = 0; i < 20; ++i) {
    s->run_frame(in);
  }
  run(*s, 10);
  const auto digest = s->digest();
  s->load_state(state);
  for (int i = 0; i < 20; ++i) {
    s->run_frame(in);
  }
  run(*s, 10);
  CHECK(s->digest() == digest);
  const auto state2 = s->save_state();
  s->load_state(state2);
  CHECK(s->save_state() == state2);
}
