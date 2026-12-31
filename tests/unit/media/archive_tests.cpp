// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/compress.h"
#include "devices/storage/tape/formats/cuts_tape/cuts_tape.h"
#include "devices/storage/tape/formats/sorcerer_tape/sorcerer_tape.h"
#include "host/media/image_tool.h"
#include "host/state/codec.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <string_view>

namespace vitrine {
namespace {

using Bytes = std::vector<std::uint8_t>;

// A stored file in an LHA archive, its sum left wrong unless it is empty.
void lha_file(Bytes& out, std::string_view name, const Bytes& data, std::uint16_t sum) {
  Bytes h{'-', 'l', 'h', '0', '-'};
  const auto number = [&](std::uint32_t v, int bytes) {
    for (int i = 0; i < bytes; ++i) {
      h.push_back(static_cast<std::uint8_t>(v >> 8 * i));
    }
  };
  number(static_cast<std::uint32_t>(data.size()), 4);
  number(static_cast<std::uint32_t>(data.size()), 4);
  number(0, 4);
  h.push_back(0x20);
  h.push_back(0);
  h.push_back(static_cast<std::uint8_t>(name.size()));
  h.insert(h.end(), name.begin(), name.end());
  number(sum, 2);
  std::uint8_t check = 0;
  for (const auto b : h) {
    check = static_cast<std::uint8_t>(check + b);
  }
  out.push_back(static_cast<std::uint8_t>(h.size()));
  out.push_back(check);
  out.insert(out.end(), h.begin(), h.end());
  out.insert(out.end(), data.begin(), data.end());
}

std::uint16_t arc(const Bytes& data) {
  std::uint16_t crc = 0;
  for (const auto b : data) {
    crc ^= b;
    for (int i = 0; i < 8; ++i) {
      crc = static_cast<std::uint16_t>((crc & 1) != 0 ? crc >> 1 ^ 0xA001 : crc >> 1);
    }
  }
  return crc;
}

// A WHDLoad slave with its texts.
Bytes slave() {
  Bytes s(32); // the program's own heading
  s[2] = 3;
  s[3] = 0xF3;
  Bytes t(48);
  std::ranges::copy(std::string_view("WHDLOADS"), t.begin() + 4);
  t[13] = 10;
  const auto text = [&](std::size_t at, std::string_view line) {
    t[at] = static_cast<std::uint8_t>(t.size() >> 8);
    t[at + 1] = static_cast<std::uint8_t>(t.size());
    t.insert(t.end(), line.begin(), line.end());
    t.push_back(0);
  };
  text(36, "A Game");
  text(38, "1990 Somebody");
  text(40, "by Someone\nversion 1");
  s.insert(s.end(), t.begin(), t.end());
  return s;
}

std::string fact(const media::Medium& m, std::string_view name) {
  const auto it = std::ranges::find(m.facts, name, &media::Fact::name);
  return it != m.facts.end() ? it->value : "";
}

Bytes zip_of(const std::vector<std::pair<std::string, Bytes>>& files) {
  host::ZipWriter zip;
  for (const auto& [name, data] : files) {
    zip.add(name, std::as_bytes(std::span(data)), true);
  }
  const auto made = zip.finish();
  const auto* from = reinterpret_cast<const std::uint8_t*>(made.data());
  return {from, from + made.size()};
}

void zip_set_encrypted(Bytes& zip) {
  for (std::size_t at = 0; at + 4 <= zip.size();) {
    const bool local = zip[at] == 0x50 && zip[at + 1] == 0x4B && zip[at + 2] == 0x03 && zip[at + 3] == 0x04;
    const bool central = zip[at] == 0x50 && zip[at + 1] == 0x4B && zip[at + 2] == 0x01 && zip[at + 3] == 0x02;
    if (local && at + 8 <= zip.size()) {
      zip[at + 6] |= 0x01;
    } else if (central && at + 10 <= zip.size()) {
      zip[at + 8] |= 0x01;
    }
    ++at;
  }
}

// A file of this computer's while the test runs.
struct Held {
  std::filesystem::path path;
  Held(const std::string& name, const Bytes& data) : path(std::filesystem::temp_directory_path() / name) {
    std::ofstream(path, std::ios::binary)
        .write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
  }
  ~Held() {
    std::error_code none;
    std::filesystem::remove(path, none);
  }
  Held(const Held&) = delete;
  Held& operator=(const Held&) = delete;
};

} // namespace

TEST_CASE("Media: a WHDLoad pack shows its folders, its files and its slave's words", "[media][archive]") {
  Bytes a;
  const Bytes game{1, 2, 3, 4};
  lha_file(a, "Game\\Game.slave", slave(), arc(slave()));
  lha_file(a, "Game\\data\\disk.1", game, arc(game));
  lha_file(a, "Game\\broken", game, static_cast<std::uint16_t>(arc(game) + 1));
  a.push_back(0);
  const auto m = media::open_medium(a, "Game_v1.0.lha");
  REQUIRE(m.format() != nullptr);
  CHECK(m.format()->id == "lha");
  CHECK(m.format()->kind == media::Kind::Archive);
  CHECK(fact(m, "files") == "3");
  CHECK(fact(m, "title") == "A Game");
  CHECK(fact(m, "copyright") == "1990 Somebody");
  CHECK(fact(m, "installer") == "by Someone; version 1");
  REQUIRE(m.volumes.size() == 1);
  const auto& files = *m.volumes[0].files;
  REQUIRE(files.list().size() == 1);
  CHECK(files.list()[0].folder);
  const auto disk = media::find_file(files, "game/DATA/disk.1");
  REQUIRE(disk);
  CHECK(files.read(*disk).bytes == game);
  CHECK(files.read(*disk).whole());
  CHECK_FALSE(files.read(*media::find_file(files, "Game/broken")).whole());
  CHECK_FALSE(m.problem.empty());
}

TEST_CASE("Media: a zip gives its image, or its files when it holds no image", "[media][archive]") {
  const Bytes text{'h', 'e', 'l', 'l', 'o'};
  {
    const Held held("vitrine-test-disk.zip", zip_of({{"readme.txt", text}, {"disk.adf", Bytes(901120)}}));
    const auto m = host::open_image(held.path);
    REQUIRE(m.format() != nullptr);
    CHECK(m.format()->id == "adf");
  }
  {
    const Held held("vitrine-test-files.zip", zip_of({{"docs/readme.txt", text}, {"b.txt", text}}));
    const auto m = host::open_image(held.path);
    REQUIRE(m.format() != nullptr);
    CHECK(m.format()->id == "zip");
    REQUIRE(m.volumes.size() == 1);
    const auto file = media::find_file(*m.volumes[0].files, "docs/readme.txt");
    REQUIRE(file);
    CHECK(file->size == 5);
    CHECK(m.volumes[0].files->read(*file).bytes == text);
  }
  { // a pack of the Amiga's is one thing, whatever images its game has
    const Held held("vitrine-test-pack.zip", zip_of({{"G/G.Slave", slave()}, {"G/Disk.1", Bytes(901120)}}));
    const auto m = host::open_image(held.path);
    REQUIRE(m.format() != nullptr);
    CHECK(m.format()->id == "zip");
    CHECK(fact(m, "title") == "A Game");
  }
}

TEST_CASE("Media: a password-protected zip says it is password protected", "[media][archive]") {
  Bytes zip = zip_of({{"secret.txt", Bytes{'h', 'e', 'l', 'l', 'o'}}});
  zip_set_encrypted(zip);
  const auto m = media::open_medium(zip, "secret.zip");
  CHECK(m.format() != nullptr);
  CHECK(m.problem == "this archive is password protected");
  REQUIRE(m.volumes.size() == 1);
  const auto file = media::find_file(*m.volumes[0].files, "secret.txt");
  REQUIRE(file);
  CHECK(m.volumes[0].files->read(*file).problem == "it is password protected");
  {
    const Held held("vitrine-test-secret.zip", zip);
    const auto opened = host::open_image(held.path);
    CHECK(opened.problem == "this archive is password protected");
  }
}

TEST_CASE("Media: an HDZ is the hard disk in it", "[media][archive]") {
  Bytes disk(1u << 20);
  std::ranges::copy(std::string_view("DOS\1"), disk.begin());
  const auto packed = gzip(disk);
  REQUIRE(packed);
  const auto m = media::open_medium(*packed, "Workbench.hdz");
  REQUIRE(m.format() != nullptr);
  CHECK(m.name == "Workbench.hdf");
  CHECK(m.format()->kind == media::Kind::HardDisk);
}

TEST_CASE("Media: a Sorcerer's tape gives its files", "[media][tape][sorcerer]") {
  Bytes tape(100);
  Bytes h{'T', 'E', 'S', 'T', ' ', 0x55, 0, 44, 1, 0, 2, 0, 2, 0, 0, 0}; // 300 bytes, to &0200, starting there
  tape.push_back(1);
  tape.insert(tape.end(), h.begin(), h.end());
  tape.push_back(devices::sorcerer_tape_check(h));
  tape.insert(tape.end(), 100, 0);
  tape.push_back(1);
  Bytes data;
  for (int i = 0; i < 300; ++i) {
    data.push_back(static_cast<std::uint8_t>(i * 5));
  }
  for (const auto& block : {std::span(data).first(256), std::span(data).subspan(256)}) {
    tape.insert(tape.end(), block.begin(), block.end());
    tape.push_back(devices::sorcerer_tape_check(block));
  }
  for (const auto* name : {"test.tape", "test.tap"}) {
    const auto m = media::open_medium(tape, name);
    REQUIRE(m.format() != nullptr);
    CHECK(m.format()->id == "sorcerertape");
    REQUIRE(m.volumes.size() == 1);
    const auto files = m.volumes[0].files->list();
    REQUIRE(files.size() == 1);
    CHECK(files[0].name == "TEST");
    CHECK(files[0].kind == "code &0200");
    CHECK(m.volumes[0].files->read(files[0]).bytes == data);
  }
}

TEST_CASE("Media: a Sol-20's tape as text gives its files", "[media][tape]") {
  const Bytes data{0x21, 0x00, 0xCC};
  std::string text = "SVT1: a test\nB 1200\nC 40\nH FIRST 43 0003 0100 0102\nD 2100CC";
  text += std::format("{:02X}\nC 40\nH LAST C2 0003 0200 0200\nD 2100\n", devices::cuts_tape_check(data));
  const auto m = media::open_medium(Bytes(text.begin(), text.end()), "test.svt");
  REQUIRE(m.format() != nullptr);
  CHECK(m.format()->id == "svt");
  REQUIRE(m.volumes.size() == 1);
  const auto files = m.volumes[0].files->list();
  REQUIRE(files.size() == 2);
  CHECK(files[0].name == "FIRST");
  CHECK(files[0].kind == "code &0100, entry &0102");
  CHECK(m.volumes[0].files->read(files[0]).bytes == data);
  CHECK(files[1].kind == "code &0200");
  CHECK_FALSE(m.volumes[0].files->read(files[1]).problem.empty());
}

} // namespace vitrine
