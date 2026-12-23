// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Files taken from one kind of disk or tape to another, and what the other can't say of them.

#include "media/create/blank.h"
#include "media/edit/transfer.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>
#include <vector>

using namespace vitrine::media;

namespace {

using Bytes = std::vector<std::uint8_t>;

ImageEdit new_disk(const char* kind) {
  const auto* blank = find_blank(kind);
  REQUIRE(blank != nullptr);
  return ImageEdit(open_medium(make_blank(*blank, {}), "disk." + std::string(blank->extension)));
}

TapeEdit new_tape(const char* kind) {
  const auto* blank = find_blank(kind);
  REQUIRE(blank != nullptr);
  return TapeEdit(open_medium(make_blank(*blank, {}), "tape." + std::string(blank->extension)));
}

const FilingSystem& files_of(const ImageEdit& edit) { return *edit.medium().volumes[0].files; }

CopyReport copy_all(const ImageEdit& from, ImageEdit& to, CopyMode mode = CopyMode::Do) {
  const auto& files = files_of(from);
  return copy_files(gather(files, files.list()), files.name(), to, 0, "", mode);
}

bool loses(const CopyItem& item, std::string_view what) {
  return std::ranges::any_of(item.lost, [&](const std::string& l) { return l.find(what) != std::string::npos; });
}

} // namespace

TEST_CASE("Media copy: a machine-code file keeps where it loads from a BBC's disc to an Apple's and back",
          "[media][copy]") {
  auto bbc = new_disk("bbc");
  (void)bbc.add(0, "", {"CODE", Bytes(600, 7), "load &2000, run &2010", {}});
  auto apple = new_disk("apple2");
  const auto there = copy_all(bbc, apple);
  REQUIRE(there.items.size() == 1);
  CHECK(there.copied == 1);
  CHECK(files_of(apple).list()[0].kind.find("A$2000") != std::string::npos);
  CHECK(loses(there.items[0], "where it starts (&2010)")); // DOS 3.3 starts a file where it loads
  auto again = new_disk("bbc");
  (void)copy_all(apple, again);
  CHECK(files_of(again).list()[0].kind.starts_with("load &2000"));
  auto bytes = files_of(again).read(files_of(again).list()[0]).bytes;
  bytes.resize(600);
  CHECK(bytes == Bytes(600, 7));
}

TEST_CASE("Media copy: a Commodore program takes its address with it", "[media][copy]") {
  auto c64 = new_disk("c64");
  Bytes program(302, 3);
  program[0] = 0x00;
  program[1] = 0xC0;
  (void)c64.add(0, "", {"game.prg", program, {}, {}});
  auto pc = new_disk("pc-720");
  const auto report = copy_all(c64, pc);
  CHECK(report.items[0].lost.empty());
  const auto& files = files_of(pc);
  CHECK(files.list()[0].name.ends_with("prg"));
  CHECK(files.read(files.list()[0]).bytes == program); // the address is in the file, as every C64 tool has it
  auto bbc = new_disk("bbc");
  (void)copy_all(c64, bbc);
  const auto e = files_of(bbc).list()[0];
  CHECK(e.kind.starts_with("load &C000"));
  CHECK(e.size == 300);
}

TEST_CASE("Media copy: folders are made, joined and flattened", "[media][copy]") {
  auto amiga = new_disk("amiga");
  (void)amiga.make_folder(0, "", "Tools");
  (void)amiga.make_folder(0, "Tools", "Deep");
  (void)amiga.add(0, "Tools", {"one", {1}, {}, "1992-03-04 05:06:08"});
  (void)amiga.add(0, "Tools/Deep", {"two", {2, 2}, {}, "1992-03-04 05:06:08"});
  auto pc = new_disk("pc-720");
  (void)pc.make_folder(0, "", "TOOLS");
  const auto report = copy_all(amiga, pc);
  CHECK(report.copied == 2);
  CHECK(report.refused == 0);
  const auto two = find_file(files_of(pc), "Tools/Deep/two");
  REQUIRE(two);
  CHECK(two->date.starts_with("1992-03-04 05:06"));
  CHECK(files_of(pc).list().size() == 1); // into the folder that was there
  CHECK(pc.undo_name() == "Copy 2 files");

  auto c64 = new_disk("c64");
  const auto flat = copy_all(amiga, c64);
  CHECK(flat.copied == 2);
  CHECK(files_of(c64).list().size() == 2);
  CHECK(std::ranges::any_of(flat.items, [](const CopyItem& i) { return i.folder && loses(i, "folder"); }));
  CHECK(std::ranges::any_of(flat.items, [](const CopyItem& i) { return loses(i, "its date"); }));
}

TEST_CASE("Media copy: a trial says the same and changes nothing; a file that is there already is refused",
          "[media][copy]") {
  auto from = new_disk("pc-720");
  (void)from.add(0, "", {"one.txt", {1}, {}, {}});
  (void)from.add(0, "", {"two.txt", {2}, {}, {}});
  auto to = new_disk("st");
  (void)to.add(0, "", {"one.txt", {9, 9}, {}, {}});
  const auto before = to.image();
  const auto trial = copy_all(from, to, CopyMode::Trial);
  CHECK(to.image() == before);
  CHECK(trial.copied == 1);
  CHECK(trial.refused == 1);
  const auto real = copy_all(from, to);
  REQUIRE(real.items.size() == trial.items.size());
  for (std::size_t n = 0; n < real.items.size(); ++n) {
    CHECK(real.items[n].becomes == trial.items[n].becomes);
    CHECK(real.items[n].problem == trial.items[n].problem);
  }
  CHECK(files_of(to).read(*find_file(files_of(to), "one.txt")).bytes == Bytes{9, 9});
  to.undo();
  CHECK(to.image() == before);
}

TEST_CASE("Media copy: a disk that fills up keeps what went before", "[media][copy]") {
  auto from = new_disk("pc-1440");
  for (int i = 0; i < 5; ++i) {
    (void)from.add(0, "", {"f" + std::to_string(i), Bytes(60000, static_cast<std::uint8_t>(i)), {}, {}});
  }
  auto to = new_disk("c64"); // 170K
  const auto report = copy_all(from, to);
  CHECK(report.copied == 2);
  CHECK(report.refused == 3);
  (void)to.image();
}

TEST_CASE("Media copy: a Spectrum's files go between its disks and its tapes with their addresses", "[media][copy]") {
  auto plusd = new_disk("plusd");
  (void)plusd.add(0, "", {"screen", Bytes(6912, 5), "CODE 16384", {}});
  (void)plusd.add(0, "", {"loader", Bytes(100, 6), "BASIC LINE 10", {}});
  auto tape = new_tape("tap");
  const auto& files = files_of(plusd);
  const auto report = copy_files(gather(files, files.list()), files.name(), tape, 0, CopyMode::Do);
  CHECK(report.copied == 2);
  REQUIRE(tape.size() == 4);
  CHECK(describe(tape.piece(0)).about == "CODE 16384,6912");
  CHECK(describe(tape.piece(2)).about.starts_with("BASIC LINE 10"));
  CHECK(tape.undo_name() == "Copy 2 files");

  auto trdos = new_disk("trdos");
  const auto& on_tape = *tape.medium().volumes[0].files;
  const auto back = copy_files(gather(on_tape, on_tape.list()), on_tape.name(), trdos, 0, "", CopyMode::Do);
  CHECK(back.copied == 2);
  CHECK(
      std::ranges::any_of(files_of(trdos).list(), [](const FileEntry& e) { return e.kind.starts_with("CODE 16384"); }));
}

TEST_CASE("Media copy: every kind of disk takes every other's files or says why not", "[media][copy]") {
  const std::vector<const char*> kinds = {"c64", "1581",  "amiga", "st",  "msx",    "pc-360", "plus3",
                                          "cpc", "trdos", "plusd", "bbc", "apple2", "prodos", "atari"};
  for (const auto* a : kinds) {
    auto from = new_disk(a);
    (void)from.add(0, "", {"readme.txt", Bytes(300, 'A'), {}, {}});
    (void)from.add(0, "", {"game.bin", Bytes(1000, 1), {}, {}});
    for (const auto* b : kinds) {
      INFO(a << " to " << b);
      auto to = new_disk(b);
      const auto report = copy_all(from, to);
      CHECK(report.copied == 2);
      (void)to.image(); // reads it all back
    }
  }
}
