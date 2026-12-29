// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "host/media/media_files.h"
#include "host/movie/movie.h"
#include "host/session.h"
#include "host/state/codec.h"
#include "host/state/savestate_file.h"
#include "support/temp_path.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

using namespace vitrine;
using Catch::Matchers::ContainsSubstring;

namespace {

host::Session make_session() {
  const auto* f = cores::find_core("testcore");
  REQUIRE(f != nullptr);
  return host::Session(*f, emu::SettingsValues(f->sync_schema()), emu::SettingsValues(f->settings_schema()));
}

std::filesystem::path temp_dir() {
  auto dir = vitrine::test::temp_path("vitrine_media_files_tests");
  std::filesystem::create_directories(dir);
  return dir;
}

void write(const std::filesystem::path& p, std::span<const std::byte> data) {
  std::ofstream out(p, std::ios::binary);
  out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
}

std::vector<std::byte> bytes(std::initializer_list<int> v) {
  std::vector<std::byte> out;
  for (const int b : v) {
    out.push_back(static_cast<std::byte>(b));
  }
  return out;
}

} // namespace

TEST_CASE("A zip's media for a slot come out in name order with archive paths", "[host][media]") {
  const auto dir = temp_dir();
  host::ZipWriter zip;
  zip.add("side b.tap", bytes({2, 2}), true);
  zip.add("docs/readme.txt", bytes({'h', 'i'}), true);
  zip.add("side a.tap", bytes({1, 1}), false);
  const auto archive = dir / "game.zip";
  write(archive, zip.finish());

  auto s = make_session();
  const auto* bay = s.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  CHECK(host::media_slot_for(archive, *bay) == 0u);
  const auto files = host::read_media_files(archive, *bay, 0);
  REQUIRE(files.size() == 2); // the .txt is not for the tape slot
  CHECK(files[0].name == "side a.tap");
  CHECK(files[1].name == "side b.tap");
  CHECK(files[0].path.ends_with("game.zip|side a.tap"));
  CHECK(files[1].data == std::vector<std::uint8_t>{2, 2});
  CHECK(host::read_media_path(files[1].path) == std::vector<std::uint8_t>{2, 2});

  const auto plain = dir / "plain.tap";
  write(plain, bytes({7}));
  CHECK(host::read_media_files(plain, *bay, 0).front().data == std::vector<std::uint8_t>{7});

  host::ZipWriter other;
  other.add("notes.txt", bytes({'x'}), true);
  const auto none = dir / "none.zip";
  write(none, other.finish());
  CHECK_FALSE(host::media_slot_for(none, *bay).has_value());
  CHECK_THROWS_WITH(host::read_media_files(none, *bay, 0), ContainsSubstring("nothing the Tape slot takes"));
}

TEST_CASE("Media in other archives than zips", "[host][media]") {
  const auto archives = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/archives";
  auto s = make_session();
  const auto* bay = s.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const auto starts = [](const std::vector<std::uint8_t>& data, std::string_view text) {
    return data.size() == text.size() * 20 && std::equal(text.begin(), text.end(), data.begin());
  };
  for (const std::string name : {"two.7z", "two.rar", "two.lzh", "nested.zip"}) {
    CAPTURE(name);
    const auto archive = archives / name;
    CHECK(host::media_slot_for(archive, *bay) == 0u);
    const auto files = host::read_media_files(archive, *bay, 0);
    REQUIRE(files.size() == 2);
    CHECK((files[0].name == "side a.tap" && starts(files[0].data, "first side")));
    CHECK((files[1].name == "side b.tap" && starts(files[1].data, "second side")));
    CHECK(host::read_media_path(files[0].path) == files[0].data); // as a movie finds it again
    CHECK(host::read_media_path(files[1].path) == files[1].data);
  }
  for (const std::string name : {"side a.tap.gz", "side a.tap.bz2", "side a.tap.xz"}) {
    CAPTURE(name);
    const auto archive = archives / name;
    CHECK(host::media_slot_for(archive, *bay) == 0u);
    const auto files = host::read_media_files(archive, *bay, 0);
    REQUIRE(files.size() == 1);
    CHECK((files[0].name == "side a.tap" && starts(files[0].data, "first side")));
    CHECK(host::read_media_path(files[0].path) == files[0].data);
  }

  const auto broken = temp_dir() / "broken.7z";
  auto data = host::read_file(archives / "two.7z");
  data.resize(data.size() / 2);
  write(broken, data);
  CHECK_FALSE(host::media_slot_for(broken, *bay).has_value());
  CHECK_THROWS(host::read_media_files(broken, *bay, 0));
}

TEST_CASE("A movie finds media inside a zip beside it", "[host][media]") {
  const auto dir = temp_dir() / "movie";
  std::filesystem::create_directories(dir);
  host::ZipWriter zip;
  zip.add("one.tap", bytes({1, 2, 3}), true);
  const auto archive = dir / "set.zip";
  write(archive, zip.finish());

  auto rec = make_session();
  const auto* bay = rec.core().service<emu::MediaBay>();
  auto files = host::read_media_files(archive, *bay, 0);
  rec.insert_media(0, std::move(files[0].data), files[0].name, files[0].path);
  rec.start_recording("tester");
  const auto movie = host::Movie::from_bytes(rec.movie()->movie().to_bytes());
  REQUIRE(movie.media.size() == 1);
  CHECK(movie.media[0].path.ends_with("set.zip|one.tap"));

  // The archive moved: found beside the movie by its name and entry.
  auto moved = movie;
  moved.media[0].path = "Z:/gone/set.zip|one.tap";
  auto pb = make_session();
  CHECK_NOTHROW(pb.start_playback(moved, host::file_media_resolver(dir)));
}

namespace {

// A bay with one slot that merges any two or more files by joining them in the order given.
class JoiningBay final : public emu::MediaBay {
public:
  [[nodiscard]] std::span<const emu::MediaSlot> slots() const override { return slots_; }
  std::size_t add(std::size_t, std::vector<std::uint8_t>, std::string) override { return 0; }
  void select(std::size_t, std::optional<std::size_t>) override {}
  void remove(std::size_t, std::size_t) override {}
  [[nodiscard]] std::vector<std::string> queue(std::size_t) const override { return {}; }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t) const override { return std::nullopt; }
  [[nodiscard]] std::optional<std::vector<std::uint8_t>>
  merge_files(std::size_t, std::span<const emu::NamedFile> files) const override {
    if (files.size() < 2) {
      return std::nullopt;
    }
    std::vector<std::uint8_t> out;
    for (const auto& f : files) {
      out.insert(out.end(), f.data.begin(), f.data.end());
    }
    return out;
  }

private:
  std::vector<emu::MediaSlot> slots_{{"disk", "Disk", {"hxcstream", "tap", "ta1"}}};
};

} // namespace

TEST_CASE("A file's fellows in its folder make one medium, and its path finds them again", "[host][media]") {
  const auto dir = temp_dir() / "siblings";
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir / "side a");
  write(dir / "side a" / "track01.0.hxcstream", bytes({2}));
  write(dir / "side a" / "track00.0.hxcstream", bytes({1}));
  write(dir / "side a" / "notes.txt", bytes({9}));
  write(dir / "game.tap", bytes({5}));
  write(dir / "game.ta1", bytes({6}));
  write(dir / "other.tap", bytes({7}));
  const JoiningBay bay;

  // a flux set: the folder's files of the type, in name order; named by the folder
  const auto flux = host::read_media_files(dir / "side a" / "track01.0.hxcstream", bay, 0);
  REQUIRE(flux.size() == 1);
  CHECK(flux[0].data == std::vector<std::uint8_t>{1, 2});
  CHECK(flux[0].name == "side a");
  CHECK(flux[0].path.ends_with("|+"));
  CHECK(host::merge_siblings(dir / "side a" / "track00.0.hxcstream", bay, 0) == std::vector<std::uint8_t>{1, 2});

  // a multipart game: the files of its name, whatever their type
  const auto parts = host::read_media_files(dir / "game.tap", bay, 0);
  REQUIRE(parts.size() == 1);
  CHECK(parts[0].data == std::vector<std::uint8_t>{6, 5}); // (the bay orders them; this one joins by name)
  CHECK(parts[0].name == "game.tap");

  // a cue sheet: the files it names, and no other of its name
  const std::string sheet = "FILE \"disc (Track 1).bin\" BINARY\r\n  TRACK 01 MODE1/2352\r\nFILE TWO.BIN BINARY\r\n";
  write(dir / "disc.cue", std::as_bytes(std::span(sheet)));
  write(dir / "disc (Track 1).bin", bytes({3}));
  write(dir / "TWO.BIN", bytes({4}));
  write(dir / "disc.txt", bytes({9}));
  const auto disc = host::read_media_files(dir / "disc.cue", bay, 0);
  REQUIRE(disc.size() == 1);
  std::vector<std::uint8_t> wanted{4, 3}; // in the order of their names
  wanted.insert(wanted.end(), sheet.begin(), sheet.end());
  CHECK(disc[0].data == wanted);

  // a file alone stays alone
  const auto alone = host::read_media_files(dir / "other.tap", bay, 0);
  REQUIRE(alone.size() == 1);
  CHECK(alone[0].data == std::vector<std::uint8_t>{7});
  CHECK_FALSE(alone[0].path.ends_with("|+"));
}

TEST_CASE("A D88 file of several disks gives each of them, and they are found again", "[host][media]") {
  // Two images of 700 bytes, unformatted, one after the other.
  std::vector<std::byte> file;
  for (int disk = 1; disk <= 2; ++disk) {
    std::vector<std::byte> image(700);
    image[0] = static_cast<std::byte>('0' + disk);
    image[0x1C] = std::byte{700 & 0xFF};
    image[0x1D] = std::byte{700 >> 8};
    file.insert(file.end(), image.begin(), image.end());
  }
  const auto dir = temp_dir();
  write(dir / "saga.d77", file);
  host::ZipWriter zip;
  zip.add("disks/saga.d77", file, true);
  write(dir / "saga.zip", zip.finish());

  struct Bay : emu::MediaBay { // only the slot, for a machine whose ROMs may not be here
    std::vector<emu::MediaSlot> one{{"drive_0", "Drive 0", {"d77"}}};
    std::span<const emu::MediaSlot> slots() const override { return one; }
    std::size_t add(std::size_t, std::vector<std::uint8_t>, std::string) override { return 0; }
    void select(std::size_t, std::optional<std::size_t>) override {}
    void remove(std::size_t, std::size_t) override {}
    std::vector<std::string> queue(std::size_t) const override { return {}; }
    std::optional<std::size_t> current(std::size_t) const override { return std::nullopt; }
  } bay;
  for (const char* name : {"saga.d77", "saga.zip"}) {
    CAPTURE(name);
    const auto disks = host::read_media_files(dir / name, bay, 0);
    REQUIRE(disks.size() == 2);
    CHECK(disks[0].name == "saga (disk 1).d77");
    CHECK(disks[1].name == "saga (disk 2).d77");
    CHECK(disks[1].data[0] == '2');
    const auto again = host::read_media_path(disks[1].path); // as a movie does
    REQUIRE(again.has_value());
    CHECK(*again == disks[1].data);
  }
}

TEST_CASE("Media files: names in any script open, and don't stop their neighbours", "[media][mediafiles]") {
  const auto dir = temp_dir() / std::filesystem::path(u8"\u0418\u0433\u0440\u044B \u30B2\u30FC\u30E0");
  std::filesystem::create_directories(dir);
  const auto cyrillic = dir / std::filesystem::path(u8"\u0422\u0435\u0442\u0440\u0438\u0441.bin");
  const auto plain = dir / "plain.bin";
  write(cyrillic, bytes({1, 2, 3}));
  write(plain, bytes({4, 5}));
  // narrow strings are UTF-8, and go there and back
  CHECK_NOTHROW(cyrillic.string());
  CHECK(cyrillic.filename().string() == "\xD0\xA2\xD0\xB5\xD1\x82\xD1\x80\xD0\xB8\xD1\x81.bin");
  CHECK(std::filesystem::exists(std::filesystem::path(cyrillic.string())));
  auto session = make_session();
  auto* bay = session.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  for (const auto& file : {plain, cyrillic}) {
    const auto read = host::read_media_files(file, *bay, 0);
    REQUIRE(read.size() == 1);
    CHECK(read[0].data.size() == (file == plain ? 2U : 3U));
  }
}

// A Spectrum Next's system is on its SD card: with nothing in, it is only a 48K Spectrum, and the user is told.
TEST_CASE("A machine whose system is on a medium says so while nothing is in", "[media]") {
  const auto* next = cores::find_core("specnext");
  REQUIRE(next != nullptr);
  bool asked = false;
  host::SessionOptions options;
  options.firmware = [&](std::string_view id) -> std::optional<std::vector<std::uint8_t>> {
    asked = true;
    return id == "specnext.rom48" ? std::optional(std::vector<std::uint8_t>(0x4000)) : std::nullopt;
  };
  host::Session session(*next, emu::SettingsValues(next->sync_schema()), emu::SettingsValues(next->settings_schema()),
                        std::move(options));
  REQUIRE(asked);
  auto* bay = session.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  CHECK_THAT(host::missing_media(*bay), ContainsSubstring("NextZXOS"));

  auto other = make_session(); // and one that needs nothing says nothing
  if (auto* none = other.core().service<emu::MediaBay>()) {
    CHECK(host::missing_media(*none).empty());
  }
}
