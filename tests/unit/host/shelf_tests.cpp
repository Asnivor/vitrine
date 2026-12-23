// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "host/shelf/game_shelf.h"
#include "host/shelf/recognise.h"
#include "host/state/codec.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace vitrine::host {
namespace {

std::vector<std::uint8_t> bytes(std::string_view text, std::size_t size = 0) {
  std::vector<std::uint8_t> out(text.begin(), text.end());
  out.resize(std::max(size, out.size()));
  return out;
}

std::string first(const std::filesystem::path& path, const std::vector<std::uint8_t>& data) {
  const auto r = recognise(path, path.filename().string(), data, data.size());
  return r.known() ? r.machines.front().core + (r.sure ? "" : "?") : "";
}

void write(const std::filesystem::path& path, std::span<const std::byte> data) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream(path, std::ios::binary)
      .write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
}

} // namespace

TEST_CASE("A game's machine is told by its contents, its extension and its folder", "[shelf]") {
  CHECK(first("g/Elite.tzx", bytes("ZXTape!\x1A")) == "zxspectrum");
  CHECK(first("g/Elite.cdt", bytes("ZXTape!\x1A")) == "amstradcpc");
  CHECK(first("g/x.adf", bytes("DOS")) == "amiga");
  CHECK(first("g/x.st", bytes("")) == "atarist");
  CHECK(first("g/x.txt", bytes("")).empty());
  // one extension, several machines
  std::vector<std::uint8_t> tap = bytes("C64-TAPE-RAW", 20);
  CHECK(first("g/x.tap", tap) == "c64");
  tap[13] = 1;
  CHECK(first("g/x.tap", tap) == "vic20");
  CHECK(first("g/x.tap", bytes("\x13")) == "zxspectrum?");
  CHECK(first("Sinclair ZX Spectrum/Games/x.tap", bytes("\x13")) == "zxspectrum");
  CHECK(first("Tangerine Oric/x.tap", bytes("\x16\x16\x16\x24")) == "oric");
  CHECK(first("g/x.sna", std::vector<std::uint8_t>(49179)) == "zxspectrum");
  CHECK(first("g/x.sna", bytes("MV - SNA", 0x10100)) == "amstradcpc");
  // a PC's disk by its boot sector; an MSX's is laid out alike
  auto boot = bytes("\xEB\x34\x90PCDOS3.3", 368640);
  boot[12] = 2;
  boot[21] = 0xFD;
  CHECK(first("g/x.img", boot) == "ibmpc");
  CHECK(first("g/x.dsk", boot) == "ibmpc");
  // and its model by the drive that reads it
  const auto model = [&](std::size_t size) {
    boot.resize(size);
    return recognise("g/x.img", "x.img", boot, size).machines.front().preset;
  };
  CHECK(model(737280) == "at486");
  CHECK(model(1228800) == "at286");
  CHECK(model(1474560) == "at486");
  CHECK(model(368640).empty());
  boot[1] = 0xFE;
  CHECK(first("g/x.dsk", boot) == "amstradcpc?");
  CHECK(first("MSX/x.dsk", boot) == "msx");
  CHECK(first("IBM PC/x.img", bytes("")) == "ibmpc");
  // the nearest folder that names a machine; not a word inside another
  CHECK(first("Amstrad CPC/Commodore C64/x.d64", bytes("")) == "c64");
  CHECK(first("ABCPC/x.dsk", bytes("")) == "amstradcpc?");
  // a folder doesn't overrule what is in the file
  CHECK(first("Commodore Amiga/x.sna", bytes("MV - SNA", 0x10100)) == "amstradcpc");
  // a DSK by its sector numbers
  auto dsk = bytes("EXTENDED CPC DSK File\r\nDisk-Info\r\n", 0x300);
  std::ranges::copy(bytes("Track-Info\r\n"), dsk.begin() + 0x100);
  dsk[0x115] = 2;
  dsk[0x11A] = 0xC2;
  dsk[0x122] = 0xC1;
  CHECK(first("g/x.dsk", dsk) == "amstradcpc");
  dsk[0x11A] = 1;
  dsk[0x122] = 2;
  CHECK(first("g/x.dsk", dsk) == "zxspectrum?");
  CHECK(first("Amstrad CPC/x.dsk", dsk) == "amstradcpc");
}

TEST_CASE("The presets the shelf asks for exist", "[shelf]") {
  const std::vector<std::pair<std::string, std::string>> names{
      {"g/a.tzx", "a.tzx"},
      {"g/a (128K).tzx", "a (128K).tzx"},
      {"g/a (16K).tzx", "a (16K).tzx"},
      {"g/a.trd", "a.trd"},
      {"g/a.dsk", "a.dsk"},
      {"g/a (AGA).adf", "a (AGA).adf"},
      {"g/a.lha", "a.lha"},
      {"g/a.cpr", "a.cpr"},
  };
  for (const auto& [path, name] : names) {
    for (const auto& machine : recognise(path, name, {}, 0).machines) {
      const auto* factory = cores::find_core(machine.core);
      INFO(name << " " << machine.core << " " << machine.preset);
      if (factory == nullptr) {
        continue; // (a machine still to come)
      }
      const auto presets = factory->presets();
      CHECK((machine.preset.empty() ||
             std::ranges::any_of(presets, [&](const auto& p) { return p.id == machine.preset; })));
    }
  }
}

TEST_CASE("A game's name is read from its file's", "[shelf]") {
  auto n = game_name("Elite (1985)(Firebird)(128K)(Side A)[a].tzx");
  CHECK(n.title == "Elite");
  CHECK(n.year == "1985");
  CHECK(n.publisher == "Firebird");
  CHECK(n.part == "Side A");
  CHECK(n.version == "(128K)[a]");
  n = game_name("Zool (19xx)(-)(Disk 1 of 2).adf");
  CHECK(n.title == "Zool");
  CHECK(n.year.empty());
  CHECK(n.publisher.empty());
  CHECK(n.part == "Disk 1 of 2");
  CHECK(game_name("C:/games/manic.miner.z80").title == "manic.miner");
  CHECK(game_name("(bracketed) name.tap").title == "(bracketed) name");
}

TEST_CASE("The shelf finds games in folders, keeps sets together and remembers what was chosen", "[shelf]") {
  const auto root = std::filesystem::temp_directory_path() / "vitrine-shelf-test";
  std::filesystem::remove_all(root);
  const auto games = root / "games";
  write(games / "Amiga" / "Zool (1992)(Gremlin)(Disk 2 of 2).adf", as_bytes("DOS"));
  write(games / "Amiga" / "Zool (1992)(Gremlin)(Disk 1 of 2).adf", as_bytes("DOS"));
  write(games / "Amiga" / "Zool (1992)(Gremlin)(AGA)(Disk 1 of 2).adf", as_bytes("DOS"));
  write(games / "readme.txt", as_bytes("no game"));
  write(games / "broken.zip", as_bytes("PK no zip"));
  ZipWriter zip;
  zip.add_text("readme.txt", "x");
  zip.add_text("ELITE.TZX", "ZXTape!");
  write(games / "Elite (1985)(Firebird).zip", zip.finish());

  const std::vector<std::filesystem::path> folders{games, root / "missing"};
  GameShelf::Progress progress;
  auto found = GameShelf::scan(folders, &progress);
  CHECK(progress.files > 0);
  REQUIRE(found.size() == 3);
  CHECK(found[0].title == "Elite");
  CHECK(found[0].machines.front().core == "zxspectrum");
  CHECK(found[0].files.front().extension() == ".zip");
  const auto& set = found[1].files.size() == 2 ? found[1] : found[2];
  REQUIRE(set.files.size() == 2);
  CHECK(set.files[0].filename().string().find("Disk 1") != std::string::npos);

  const auto file = root / "shelf.json";
  {
    GameShelf shelf(file);
    CHECK(shelf.games().empty());
    shelf.set_games(std::move(found));
    shelf.remember(shelf.games()[0], {"zxspectrum", R"({"machine":"ZXSpectrum128"})"});
  }
  GameShelf shelf(file);
  REQUIRE(shelf.games().size() == 3);
  CHECK(shelf.games()[0].publisher == "Firebird");
  CHECK(shelf.choice(shelf.games()[0])->sync_settings == R"({"machine":"ZXSpectrum128"})");
  CHECK_FALSE(shelf.choice(shelf.games()[1]).has_value());
  CHECK(shelf.find("").size() == 3);
  CHECK(shelf.find("zool gremlin").size() == 2);
  CHECK(shelf.find("firebird 1985") == std::vector<std::size_t>{0});
  shelf.forget(shelf.games()[0]);
  CHECK_FALSE(GameShelf(file).choice(shelf.games()[0]).has_value());
  std::filesystem::remove_all(root);
}

} // namespace vitrine::host
