// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Amstrad PCW core.

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"
#include "host/state/codec.h"

#include <catch2/catch_test_macros.hpp>
#include <miniz.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <map>
#include <optional>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const std::filesystem::path kGames = kLocal / "pcw/gamebase/Games";

bool have_firmware() {
  const auto* f = cores::find_core("pcw");
  host::FirmwareManager fw(kLocal / "firmware", {});
  for (const auto& r : f->firmware()) {
    if (r.id == "pcw.keyboard" && !fw.resolve(r).found()) {
      return false;
    }
  }
  return true;
}

std::unique_ptr<host::Session> boot(const std::string& model = "PCW8256",
                                    std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  const auto* f = cores::find_core("pcw");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(kLocal / "firmware", {});
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  for (const auto& [k, v] : settings) {
    sync.set_from_string(k, v);
  }
  emu::SettingsValues cosmetic(f->settings_schema());
  cosmetic.set("display", std::string("Clean"));
  return std::make_unique<host::Session>(*f, sync, cosmetic, o);
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// A file from a zip (the first whose name ends with `suffix`), or empty.
std::vector<std::uint8_t> from_zip(const std::filesystem::path& zip, const std::string& suffix = ".dsk") {
  // (suffix: the end of the file's name, lower case)
  const auto bytes = read_file(zip);
  std::vector<std::uint8_t> out;
  mz_zip_archive z{};
  if (bytes.empty() || !mz_zip_reader_init_mem(&z, bytes.data(), bytes.size(), 0)) {
    return out;
  }
  for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&z); ++i) {
    char name[512];
    mz_zip_reader_get_filename(&z, i, name, sizeof name);
    std::string n = name;
    for (auto& c : n) {
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    if (n.size() >= suffix.size() && n.compare(n.size() - suffix.size(), suffix.size(), suffix) == 0) {
      std::size_t size = 0;
      if (void* p = mz_zip_reader_extract_to_heap(&z, i, &size, 0)) {
        out.assign(static_cast<std::uint8_t*>(p), static_cast<std::uint8_t*>(p) + size);
        mz_free(p);
      }
      break;
    }
  }
  mz_zip_reader_end(&z);
  return out;
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

void save_png(host::Session& s, const std::string& name) {
  const auto png = host::encode_png(s.core().video());
  const auto dir = std::filesystem::path(VITRINE_SOURCE_DIR) / "build" / "pcw-shots";
  std::filesystem::create_directories(dir);
  std::ofstream out(dir / (name + ".png"), std::ios::binary);
  out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
}

emu::MemoryDomain* domain(host::Session& s, std::string_view name) {
  for (auto* d : s.core().service<emu::MemoryDomains>()->domains()) {
    if (d->name() == name) {
      return d;
    }
  }
  return nullptr;
}

// A disk from a GameBase zip, with its PROFILE.SUB deleted (so CP/M stops at its prompt instead of starting the game).
std::vector<std::uint8_t> without_profile(std::vector<std::uint8_t> disk) {
  static const std::string kName = "PROFILE SUB";
  for (std::size_t i = 1; i + kName.size() < disk.size(); ++i) {
    if (disk[i - 1] < 16 && std::equal(kName.begin(), kName.end(), disk.begin() + static_cast<std::ptrdiff_t>(i))) {
      disk[i - 1] = 0xE5;
    }
  }
  return disk;
}

// The screen's 8 x 8 cells (90 x 32) as bytes, read off the clean picture: a lit pixel is a set bit.
std::array<std::uint8_t, 8> cell(host::Session& s, int row, int col) {
  const auto v = s.core().video();
  std::array<std::uint8_t, 8> g{};
  for (int y = 0; y < 8; ++y) {
    const auto line = v.row(16 + row * 8 + y);
    std::uint8_t b = 0;
    for (int x = 0; x < 8; ++x) {
      if ((line[static_cast<std::size_t>(16 + col * 8 + x)] & 0x00FF00u) > 0x008000u) {
        b = static_cast<std::uint8_t>(b | (0x80 >> x));
      }
    }
    g[static_cast<std::size_t>(y)] = b;
  }
  return g;
}

// CP/M's character set, found in RAM by the banner's first two characters ("CP", on the screen's second line);
// empty if it isn't there.
std::map<std::array<std::uint8_t, 8>, char> cpm_font(host::Session& s) {
  std::map<std::array<std::uint8_t, 8>, char> font;
  auto* ram = domain(s, "RAM");
  const auto c = cell(s, 1, 0), p = cell(s, 1, 1);
  if (c == std::array<std::uint8_t, 8>{} || p == std::array<std::uint8_t, 8>{}) {
    return font;
  }
  for (std::uint64_t a = 0x43 * 8; a + 0x60 * 8 < ram->size(); ++a) {
    bool match = true;
    for (std::uint64_t i = 0; i < 8 && match; ++i) {
      match = ram->peek(a + i) == c[i] && ram->peek(a + (0x50 - 0x43) * 8 + i) == p[i];
    }
    if (!match) {
      continue;
    }
    const auto base = a - 0x43 * 8;
    for (int ch = 0x7E; ch >= 0x20; --ch) {
      std::array<std::uint8_t, 8> g{};
      for (std::uint64_t i = 0; i < 8; ++i) {
        g[i] = ram->peek(base + static_cast<std::uint64_t>(ch) * 8 + i);
      }
      font[g] = static_cast<char>(ch);
    }
    break;
  }
  return font;
}

// The screen as text (32 lines of 90), each cell looked up in the font ('?' where it isn't a character).
std::string screen_text(host::Session& s, const std::map<std::array<std::uint8_t, 8>, char>& font) {
  std::string out;
  for (int r = 0; r < 32; ++r) {
    for (int c = 0; c < 90; ++c) {
      const auto it = font.find(cell(s, r, c));
      out += it != font.end() ? it->second : '?';
    }
    out += '\n';
  }
  return out;
}

void press(host::Session& s, std::initializer_list<std::string> names, int frames = 4) {
  auto in = s.make_input();
  for (const auto& n : names) {
    const auto b = s.controller().find_button(n);
    REQUIRE(b.has_value());
    in.set_pressed(*b, true);
  }
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in);
  }
  run(s, 4);
}

void type(host::Session& s, const std::string& text) {
  for (const char c : text) {
    if (c == '\n') {
      press(s, {"Key Return"});
    } else if (c == ' ') {
      press(s, {"Key Space"});
    } else if (c == '.') {
      press(s, {"Key Period"});
    } else {
      press(s, {std::string("Key ") + static_cast<char>(std::toupper(static_cast<unsigned char>(c)))});
    }
  }
}

std::unique_ptr<host::Session> boot_disk(const std::string& model, const std::vector<std::uint8_t>& disk,
                                         std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  auto s = boot(model, settings);
  s->core().service<emu::MediaBay>()->insert(0, disk, "disk.dsk");
  return s;
}

// The pixels lit inside the picture's edges.
int lit_pixels(host::Session& s) {
  const auto v = s.core().video();
  int lit = 0;
  for (int y = 16; y < v.height - 16; ++y) {
    const auto line = v.row(y);
    for (int x = 16; x < v.width - 16; ++x) {
      lit += (line[static_cast<std::size_t>(x)] & 0x00FF00u) > 0x008000u ? 1 : 0;
    }
  }
  return lit;
}

bool contains(const std::string& text, const std::string& what) { return text.find(what) != std::string::npos; }

} // namespace

TEST_CASE("PCW: the firmware is declared with its SHA-1s", "[pcw]") {
  const auto* f = cores::find_core("pcw");
  REQUIRE(f != nullptr);
  CHECK(f->info().maker == "Amstrad");
  int n = 0;
  for (const auto& r : f->firmware()) {
    for (const auto& d : r.known_dumps) {
      CHECK(d.sha1.size() == 40);
      ++n;
    }
  }
  CHECK(n == 3);
}

TEST_CASE("PCW: without its controllers' ROMs the machine says what is missing", "[pcw]") {
  const auto* f = cores::find_core("pcw");
  emu::SettingsValues sync(f->sync_schema());
  host::SessionOptions o;
  o.firmware = [](std::string_view) -> std::optional<std::vector<std::uint8_t>> { return std::nullopt; };
  CHECK_THROWS(std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), o));
}

TEST_CASE("PCW: every model boots CP/M Plus from a disk (local)", "[pcw]") {
  if (!have_firmware()) {
    SKIP("no PCW firmware in tests/data/local/firmware");
  }
  const auto disk = without_profile(from_zip(kGames / "Draughts.zip"));
  if (disk.empty()) {
    SKIP("no Draughts.zip in tests/data/local/pcw (local)");
  }
  // (the 9512's and 9512+'s boot program wants a 9512 boot sector, its checksum 1 where the 8256's is &FF: below)
  for (const char* model : {"PCW8256", "PCW8512", "PCW9256"}) {
    INFO(model);
    auto s = boot_disk(model, disk);
    run(*s, 900);
    const auto font = cpm_font(*s);
    REQUIRE(!font.empty());
    const auto text = screen_text(*s, font);
    INFO(text);
    CHECK(contains(text, "CP/M Plus"));
    CHECK(contains(text, "A>"));
  }
}

TEST_CASE("PCW: the 9512's boot program boots a 9512 disc (local)", "[pcw]") {
  if (!have_firmware()) {
    SKIP("no PCW firmware in tests/data/local/firmware");
  }
  const auto disk = from_zip(kGames / "SymbOS/symbos-pcw.zip", "pcw9512cpm master.dsk");
  if (disk.empty()) {
    SKIP("no SymbOS/symbos-pcw.zip in tests/data/local/pcw (local)");
  }
  for (const char* model : {"PCW9512", "PCW9512Plus"}) {
    INFO(model);
    auto s = boot_disk(model, disk);
    run(*s, 300);
    // its loader runs from the boot sector at &F000 and draws its progress bar (lit and dark lines) as it loads
    const auto v = s->core().video();
    int lit_rows = 0, dark_rows = 0;
    for (int y = 16; y < 16 + 48; ++y) {
      const auto line = v.row(y);
      int lit = 0;
      for (int x = 16; x < v.width - 16; ++x) {
        lit += (line[static_cast<std::size_t>(x)] & 0x00FF00u) > 0x008000u ? 1 : 0;
      }
      lit_rows += lit > 700 ? 1 : 0;
      dark_rows += lit < 20 ? 1 : 0;
    }
    CHECK(lit_rows > 4);
    CHECK(dark_rows > 4);
  }
}

TEST_CASE("PCW: the 9512 and 9512+ boot CP/M Plus and answer dir (local)", "[pcw]") {
  if (!have_firmware()) {
    SKIP("no PCW firmware in tests/data/local/firmware");
  }
  // The 720K 9512 CP/M master from the SymbOS set, its PROFILE.SUB deleted so CP/M stops at its prompt instead of
  // running the disc's startup (setdef, daisy, pip). The 180K 9512 discs there are single-sided dumps of
  // double-sided discs: their loader reads side 1, which the dumps lack.
  const auto disk = without_profile(from_zip(kGames / "SymbOS/symbos-pcw.zip", "pcw9512cpm master.dsk"));
  if (disk.empty()) {
    SKIP("no SymbOS/symbos-pcw.zip in tests/data/local/pcw (local)");
  }
  for (const char* model : {"PCW9512", "PCW9512Plus"}) {
    INFO(model);
    auto s = boot_disk(model, disk);
    run(*s, 1200);
    const auto font = cpm_font(*s);
    REQUIRE(!font.empty());
    const auto text = screen_text(*s, font);
    INFO(text);
    CHECK(contains(text, "CP/M Plus"));
    CHECK(contains(text, "A>"));
    type(*s, "dir\n");
    run(*s, 250);
    const auto listing = screen_text(*s, font);
    INFO(listing);
    CHECK(contains(listing, "A>dir"));
    CHECK(contains(listing, "RAMTEST"));
  }
}

TEST_CASE("PCW: CP/M answers a command typed on the keyboard (local)", "[pcw]") {
  if (!have_firmware()) {
    SKIP("no PCW firmware in tests/data/local/firmware");
  }
  const auto disk = without_profile(from_zip(kGames / "Draughts.zip"));
  if (disk.empty()) {
    SKIP("no Draughts.zip in tests/data/local/pcw (local)");
  }
  for (const char* model : {"PCW8256", "PCW8512", "PCW9256"}) {
    INFO(model);
    auto s = boot_disk(model, disk);
    run(*s, 900);
    const auto font = cpm_font(*s);
    REQUIRE(!font.empty());
    type(*s, "dir\n");
    run(*s, 250);
    const auto text = screen_text(*s, font);
    INFO(text);
    CHECK(contains(text, "A>dir"));
    CHECK(contains(text, "DRAUGHTS"));
  }
}

TEST_CASE("PCW: a run is deterministic and a savestate halfway replays it (local)", "[pcw]") {
  if (!have_firmware()) {
    SKIP("no PCW firmware in tests/data/local/firmware");
  }
  const auto disk = from_zip(kGames / "Bounder.zip");
  if (disk.empty()) {
    SKIP("no Bounder.zip in tests/data/local/pcw (local)");
  }
  auto a = boot_disk("PCW8512", disk);
  run(*a, 300);
  const auto state = a->save_state();
  run(*a, 300);
  const auto expected = a->digest();

  auto b = boot_disk("PCW8512", disk);
  run(*b, 600);
  CHECK(b->digest() == expected);

  auto c = boot_disk("PCW8512", disk);
  c->load_state(state);
  run(*c, 300);
  CHECK(c->digest() == expected);
}

TEST_CASE("PCW: the keyboard's controller shows a key in &3FFx (local)", "[pcw]") {
  if (!have_firmware()) {
    SKIP("no PCW firmware in tests/data/local/firmware");
  }
  auto s = boot();
  run(*s, 10);
  auto* kb = domain(*s, "Keyboard");
  REQUIRE(kb != nullptr);
  CHECK(kb->peek(4) == 0);
  auto in = s->make_input();
  in.set_pressed(*s->controller().find_button("Key O"), true); // line 4, bit 2
  in.set_pressed(*s->controller().find_button("Key Alt"), true); // line 10, bit 7: &3FFA
  in.set_pressed(*s->controller().find_button("Key Del Left"), true); // line 9, bit 7: &3FF9
  in.set_pressed(*s->controller().find_button("Key f5/f6"), true); // line 9, bit 0: &3FFA (swapped)
  for (int i = 0; i < 3; ++i) {
    s->run_frame(in);
  }
  CHECK(kb->peek(4) == 0x04);
  CHECK(kb->peek(9) == 0x80);
  CHECK(kb->peek(10) == 0x81);
  run(*s, 3);
  CHECK(kb->peek(4) == 0);
}

TEST_CASE("PCW: a game runs from a disc put in after CP/M's (local)", "[pcw]") {
  if (!have_firmware()) {
    SKIP("no PCW firmware in tests/data/local/firmware");
  }
  const auto system = without_profile(from_zip(kGames / "Draughts.zip"));
  const auto games = from_zip(kGames / "Blagger.zip"); // no system disc: it can't start the machine
  if (system.empty() || games.empty()) {
    SKIP("no Draughts.zip and Blagger.zip in tests/data/local/pcw (local)");
  }
  for (const char* game : {"blagger", "guardian"}) {
    INFO(game);
    auto s = boot_disk("PCW8256", system);
    run(*s, 900);
    const auto font = cpm_font(*s);
    REQUIRE(!font.empty());
    auto* bay = s->core().service<emu::MediaBay>();
    bay->eject(0);
    run(*s, 50);
    bay->insert(0, games, "games.dsk");
    run(*s, 50);
    type(*s, "dir\n");
    run(*s, 250);
    const auto text = screen_text(*s, font);
    INFO(text);
    CHECK(contains(text, "BLAGGER"));
    CHECK_FALSE(contains(text, "DRAUGHTS"));
    type(*s, std::string(game) + "\n");
    run(*s, 1500);
    save_png(*s, std::string("swapped-") + game);
    // the game's own picture is there, and CP/M's text isn't
    CHECK_FALSE(contains(screen_text(*s, font), "A>"));
    CHECK(lit_pixels(*s) > 20000);
  }
}

TEST_CASE("PCW: games boot from their disks (local)", "[pcw]") {
  if (!have_firmware()) {
    SKIP("no PCW firmware in tests/data/local/firmware");
  }
  struct Game {
    const char* zip;
    int frames;
    int lit; // pixels lit at least: the game's picture (CP/M's few lines of text light far fewer)
  };
  // (Knight Lore's PCW port shows its menu, "1 MONO, 2 COLOR")
  for (const auto& g : {Game{"Bounder.zip", 2500, 20000}, Game{"Inhumanos.zip", 700, 20000},
                        Game{"knightlore.zip", 1500, 600}}) {
    INFO(g.zip);
    const auto disk = from_zip(kGames / g.zip);
    if (disk.empty()) {
      continue;
    }
    auto s = boot_disk("PCW8256", disk);
    run(*s, g.frames);
    save_png(*s, std::string("game-") + g.zip);
    CHECK(lit_pixels(*s) > g.lit);
  }
}

TEST_CASE("PCW: dev boot (local)", "[.pcwdev]") {
  if (!have_firmware()) {
    SKIP("no PCW firmware in tests/data/local/firmware");
  }
  const char* model = std::getenv("PCW_DEV_MODEL");
  const char* drive_b = std::getenv("PCW_DEV_DRIVE_B");
  auto s = drive_b != nullptr ? boot(model != nullptr ? model : "PCW8256", {{"drive_b", drive_b}})
                              : boot(model != nullptr ? model : "PCW8256");
  const char* env = std::getenv("PCW_DEV_DISK");
  const std::string name = env != nullptr ? env : "Bounder.zip";
  const auto path = std::filesystem::path(name).is_absolute() ? std::filesystem::path(name) : kGames / name;
  auto disk = path.extension() == ".zip" ? from_zip(path) : read_file(path);
  REQUIRE(!disk.empty());
  s->core().service<emu::MediaBay>()->insert(0, disk, path.filename().string());
  const char* frames = std::getenv("PCW_DEV_FRAMES");
  const int step = frames != nullptr ? std::atoi(frames) : 150;
  for (int i = 0; i < 12; ++i) {
    run(*s, step);
    save_png(*s, "boot" + std::to_string(i));
  }
  // where the CPU spends its time now, and the RAM
  std::map<std::uint64_t, int> hist;
  auto* hooks = s->core().service<emu::ExecHooks>();
  hooks->set_exec_hook([&](std::uint64_t pc) { ++hist[pc]; });
  run(*s, 2);
  hooks->set_exec_hook(nullptr);
  std::vector<std::pair<int, std::uint64_t>> top;
  for (const auto& [pc, n] : hist) {
    top.emplace_back(n, pc);
  }
  std::sort(top.rbegin(), top.rend());
  auto* dis = s->core().service<emu::Disassembler>();
  for (std::size_t i = 0; i < top.size() && i < 24; ++i) {
    std::printf("%6d %04llX %s\n", top[i].first, static_cast<unsigned long long>(top[i].second),
                dis->disassemble(top[i].second).text.c_str());
  }
  for (const auto& r : s->core().service<emu::Debuggable>()->registers()) {
    std::printf("%s=%llX ", r.name.c_str(), static_cast<unsigned long long>(r.value));
  }
  std::printf("\n");
  auto* ram = s->core().service<emu::MemoryDomains>()->domains()[0];
  std::ofstream out(std::filesystem::path(VITRINE_SOURCE_DIR) / "build" / "pcw-shots" / "ram.bin", std::ios::binary);
  for (std::uint64_t a = 0; a < ram->size(); ++a) {
    const char c = static_cast<char>(ram->peek(a));
    out.write(&c, 1);
  }
}

// Games that have music for the dk'tronics board play it when the board is there; the beeper is off, so all that is
// heard is the board's.
TEST_CASE("PCW: games play their music on the dk'tronics board (local)", "[pcw]") {
  if (!have_firmware()) {
    SKIP("no PCW firmware in tests/data/local/firmware");
  }
  const auto disk = from_zip(kGames / "Spirits.zip");
  if (disk.empty()) {
    SKIP("no Spirits.zip in tests/data/local/pcw/gamebase/Games");
  }
  const auto loudness = [&](const char* board) {
    auto s = boot_disk("PCW8256", disk, {{"joystick", board}});
    auto values = s->settings();
    values.set("beep_volume", std::int64_t{0});
    s->put_settings(values);
    run(*s, 600);
    const auto idle = s->make_input();
    std::int64_t sum = 0;
    for (int i = 0; i < 50; ++i) {
      s->run_frame(idle);
      for (const auto x : s->core().audio().samples) {
        sum += x < 0 ? -x : x;
      }
    }
    return sum;
  };
  CHECK(loudness("DKTronics") > 10'000'000);
  CHECK(loudness("Kempston") == 0);
}
