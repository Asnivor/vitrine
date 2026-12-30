// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Steps taken back and made again, trials, and bytes changed: what media/edit/edit.h promises beyond adding files.

#include "media/create/blank.h"
#include "media/edit/edit.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

using vitrine::media::find_blank;
using vitrine::media::find_file;
using vitrine::media::ImageEdit;
using vitrine::media::make_blank;
using vitrine::media::open_medium;

namespace {

ImageEdit new_disk(const char* kind) {
  const auto* blank = find_blank(kind);
  REQUIRE(blank != nullptr);
  return ImageEdit(open_medium(make_blank(*blank, {}), "disk." + std::string(blank->extension)));
}

std::size_t count(const ImageEdit& edit) { return edit.medium().volumes[0].files->list().size(); }

} // namespace

TEST_CASE("Media edit: every change can be taken back and made again", "[media][edit]") {
  for (const auto* kind : {"c64", "amiga", "pc-720", "plus3", "trdos", "plusd", "bbc", "apple2", "prodos", "atari"}) {
    INFO(kind);
    auto edit = new_disk(kind);
    const auto empty = edit.image();
    CHECK_FALSE(edit.changed());
    const auto one = edit.add(0, "", {"one", {1, 2, 3}, {}, {}});
    const auto with_one = edit.image();
    const auto two = edit.add(0, "", {"two", std::vector<std::uint8_t>(3000, 9), {}, {}});
    const auto with_both = edit.image();
    edit.remove(0, one);
    CHECK(count(edit) == 1);
    CHECK(edit.undo_name() == "Delete " + one);
    edit.undo();
    CHECK(edit.image() == with_both);
    edit.undo();
    CHECK(edit.image() == with_one);
    CHECK(edit.redo_name() == "Add two");
    edit.undo();
    CHECK(edit.image() == empty);
    CHECK_FALSE(edit.changed());
    CHECK(edit.undo_name().empty());
    edit.undo(); // nothing left to take back
    edit.redo();
    edit.redo();
    CHECK(edit.image() == with_both);
    // something else instead: what was taken back is gone
    edit.undo();
    (void)edit.rename(0, one, "other");
    CHECK(edit.redo_name().empty());
    CHECK(count(edit) == 1);
    (void)edit.image();
    CHECK(two.size() >= 3);
  }
}

TEST_CASE("Media edit: a PC-98 disk behind its header is changed too", "[media][edit]") {
  constexpr std::size_t kHeader = 4096;
  constexpr std::uint8_t kTracks = 80;
  constexpr std::uint8_t kSectors = 9;
  const auto disk = make_blank(*find_blank("pc-720"), {});
  std::vector<std::uint8_t> image(kHeader);
  const auto put = [&](std::size_t at, std::size_t value) {
    for (std::size_t byte = 0; byte < 4; ++byte) {
      image[at + byte] = static_cast<std::uint8_t>(value >> (8 * byte));
    }
  };
  constexpr std::size_t kValues[] = {0x10, kHeader, 0, 512, kSectors, 2, kTracks}; // 0x10: 720K
  for (std::size_t value = 0; value < std::size(kValues); ++value) {
    put(4 + 4 * value, kValues[value]);
  }
  put(12, disk.size());
  image.insert(image.end(), disk.begin(), disk.end());

  ImageEdit edit(open_medium(image, "disk.fdi"));
  (void)edit.add(0, "", {"ONE.TXT", {1, 2, 3}, {}, {}});
  const auto changed = edit.image();
  REQUIRE(changed.size() == image.size());
  CHECK(std::equal(image.begin(), image.begin() + kHeader, changed.begin()));
  CHECK(open_medium(changed, "disk.fdi").volumes.at(0).files->list().size() == 1);
}

TEST_CASE("Media edit: saving is what unsaved changes are counted from", "[media][edit]") {
  auto edit = new_disk("pc-720");
  (void)edit.add(0, "", {"one", {1}, {}, {}});
  edit.saved();
  CHECK_FALSE(edit.changed());
  edit.undo();
  CHECK(edit.changed());
  edit.redo();
  CHECK_FALSE(edit.changed());
  edit.undo();
  (void)edit.add(0, "", {"two", {1}, {}, {}});
  CHECK(edit.changed()); // as many steps, but not the same ones
}

TEST_CASE("Media edit: a step is all of its changes or none", "[media][edit]") {
  auto edit = new_disk("st");
  const auto empty = edit.image();
  edit.step("Both", [&] {
    (void)edit.make_folder(0, "", "tools");
    (void)edit.add(0, "tools", {"one", {1, 2}, {}, {}});
    CHECK_THROWS(edit.add(0, "tools", {"one", {1, 2}, {}, {}})); // caught: the step goes on without it
    (void)edit.add(0, "tools", {"two", {3}, {}, {}});
  });
  CHECK(edit.undo_name() == "Both");
  CHECK(find_file(*edit.medium().volumes[0].files, "tools/two"));
  const auto both = edit.image();
  CHECK_THROWS(edit.step("Fails", [&] {
    edit.remove(0, "tools/one");
    edit.remove(0, "nothing");
  }));
  CHECK(edit.image() == both);
  CHECK(edit.undo_name() == "Both");
  edit.trial([&] { edit.remove(0, "tools/one"); });
  CHECK(edit.image() == both);
  CHECK(edit.undo_name() == "Both");
  edit.undo();
  CHECK(edit.image() == empty);
}

TEST_CASE("Media edit: a file's bytes are changed, and its name and type stay", "[media][edit]") {
  for (const auto* kind : {"c64", "amiga", "pc-720", "bbc", "apple2", "prodos", "trdos", "plusd"}) {
    INFO(kind);
    auto edit = new_disk(kind);
    const auto name = edit.add(0, "", {"game", std::vector<std::uint8_t>(700, 1), {}, {}});
    const auto type = find_file(*edit.medium().volumes[0].files, name)->kind;
    const std::vector<std::uint8_t> longer(2000, 2);
    edit.replace(0, name, longer);
    const auto& files = *edit.medium().volumes[0].files;
    const auto now = find_file(files, name);
    REQUIRE(now);
    auto bytes = files.read(*now).bytes;
    REQUIRE(bytes.size() >= longer.size());
    bytes.resize(longer.size());
    CHECK(bytes == longer);
    CHECK(now->kind.substr(0, 3) == type.substr(0, 3));
    CHECK(edit.undo_name() == "Change " + name);
    (void)edit.image();
  }
}

TEST_CASE("Media edit: bytes of the disk itself are changed where they are", "[media][edit]") {
  auto edit = new_disk("pc-720");
  const std::vector<std::uint8_t> bytes = {1, 2, 3, 4, 5};
  edit.write(1000, bytes);
  auto image = edit.image();
  CHECK(std::vector<std::uint8_t>(image.begin() + 1000, image.begin() + 1005) == bytes);
  CHECK_THROWS(edit.write(720 * 1024 - 2, bytes));
  CHECK(edit.image() == image);
  edit.undo();
  CHECK_FALSE(edit.changed());
}

TEST_CASE("A FAT disk is read by its own count of sectors, whatever its tracks hold", "[media]") {
  constexpr std::size_t kSector = 512;
  std::vector<std::uint8_t> data(20000);
  for (std::size_t i = 0; i < data.size(); ++i) {
    data[i] = static_cast<std::uint8_t>(i * 7 + i / 256);
  }
  ImageEdit plain(open_medium(make_blank(*find_blank("st"), {}), "disk.st"));
  plain.add(0, "", {"GAME.PRG", data, {}, {}});
  const auto nine = plain.image();
  REQUIRE(nine.size() == 80 * 2 * 9 * kSector);
  // the same tracks on a disk formatted with ten sectors
  std::vector<std::uint8_t> ten(80 * 2 * 10 * kSector, 0xE5);
  for (std::size_t track = 0; track < 160; ++track) {
    std::copy_n(nine.begin() + static_cast<std::ptrdiff_t>(track * 9 * kSector), 9 * kSector,
                ten.begin() + static_cast<std::ptrdiff_t>(track * 10 * kSector));
  }
  const auto holds = [](const vitrine::media::Medium& m, std::string_view name,
                        const std::vector<std::uint8_t>& bytes) {
    REQUIRE(m.volumes.size() == 1);
    REQUIRE(m.volumes[0].files != nullptr);
    for (const auto& file : m.volumes[0].files->list()) {
      if (file.name == name) {
        return m.volumes[0].files->read(file).bytes == bytes;
      }
    }
    return false;
  };
  CHECK(holds(open_medium(ten, "disk.st"), "GAME.PRG", data));
  // and changed there
  ImageEdit edit(open_medium(ten, "disk.st"));
  auto second = data;
  std::ranges::reverse(second);
  edit.add(0, "", {"MORE.PRG", second, {}, {}});
  const auto changed = open_medium(edit.image(), "disk.st");
  CHECK(holds(changed, "GAME.PRG", data));
  CHECK(holds(changed, "MORE.PRG", second));
  CHECK(edit.image()[9 * kSector] == 0xE5); // the sector that TOS leaves alone
}
