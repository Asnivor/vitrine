// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// A tape's blocks moved, changed and taken off, and the rest of it left as it was.

#include "common/compress.h"
#include "media/create/blank.h"
#include "media/edit/tape_edit.h"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

using namespace vitrine::media;

namespace {

using Bytes = std::vector<std::uint8_t>;

TapeEdit new_tape(const char* kind) {
  const auto* blank = find_blank(kind);
  REQUIRE(blank != nullptr);
  return TapeEdit(open_medium(make_blank(*blank, {}), "tape." + std::string(blank->extension)));
}

std::size_t files_on(const TapeEdit& tape) { return tape.medium().volumes.at(0).files->list().size(); }

} // namespace

TEST_CASE("Tape edit: files go on as the machine saves them, and read back", "[media][tape-edit]") {
  for (const auto* kind : {"tap", "tzx"}) {
    INFO(kind);
    auto tape = new_tape(kind);
    const auto start = tape.size();
    CHECK(tape.add_file(tape.size(), {"screen", Bytes(6912, 3), "CODE 16384", {}}) == 2);
    CHECK(tape.add_file(tape.size(), {"prog", Bytes(50, 4), "BASIC LINE 5", {}}) == 2);
    CHECK(tape.size() == start + 4);
    REQUIRE(files_on(tape) == 2);
    const auto again = open_medium(tape.image(), "a." + std::string(kind));
    const auto& files = *again.volumes[0].files;
    const auto list = files.list();
    REQUIRE(list.size() == 2);
    CHECK(list[0].name == "screen");
    CHECK(files.read(list[0]).bytes == Bytes(6912, 3));
    CHECK(files.read(list[0]).whole());
    CHECK(list[1].kind.starts_with("BASIC"));
  }
}

TEST_CASE("Tape edit: a BBC's file is cut into its blocks", "[media][tape-edit]") {
  auto tape = new_tape("uef");
  Bytes bytes(700);
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    bytes[i] = static_cast<std::uint8_t>(i * 7);
  }
  (void)tape.add_file(tape.size(), {"game", bytes, "load &FF1900, run &FF8023", {}});
  const auto image = tape.image();
  const auto again = open_medium(image, "a.uef");
  const auto& files = *again.volumes.at(0).files;
  const auto list = files.list();
  REQUIRE(list.size() == 1);
  CHECK(list[0].name == "GAME");
  CHECK(list[0].kind == "load &FF1900, run &FF8023");
  CHECK(files.read(list[0]).bytes == bytes);
  CHECK(files.read(list[0]).whole());
  // a check spoilt and put right
  std::size_t block = 0;
  while (!describe(tape.piece(block)).checked) {
    ++block;
  }
  auto spoilt = Bytes(tape.piece(block).raw.begin() + 6, tape.piece(block).raw.end());
  spoilt[40] ^= 1;
  tape.set_contents(block, spoilt);
  CHECK_FALSE(describe(tape.piece(block)).good);
  tape.fix_check(block);
  CHECK(describe(tape.piece(block)).good);
}

TEST_CASE("Tape edit: an MSX's and an MZ's tapes take files too", "[media][tape-edit]") {
  // the smallest of each: one file, made by hand
  Bytes cas = {0x1F, 0xA6, 0xDE, 0xBA, 0xCC, 0x13, 0x7D, 0x74};
  cas.insert(cas.end(), 10, 0xD3);
  for (const char c : std::string("FIRST ")) {
    cas.push_back(static_cast<std::uint8_t>(c));
  }
  cas.insert(cas.end(), {0x1F, 0xA6, 0xDE, 0xBA, 0xCC, 0x13, 0x7D, 0x74, 1, 2, 3, 4, 5, 6, 7, 8});
  TapeEdit msx(open_medium(cas, "a.cas"));
  CHECK(msx.size() == 2);
  CHECK(msx.add_file(2, {"code", Bytes(20, 9), "binary &H9000-&H9000, run &H9004", {}}) == 2);
  CHECK(files_on(msx) == 2);
  CHECK(msx.medium().volumes[0].files->list()[1].kind.find("9000") != std::string::npos);
  (void)msx.image();

  Bytes mzf(128 + 10, 0);
  mzf[0] = 1;
  mzf[1] = 'A';
  mzf[2] = 0x0D;
  mzf[0x12] = 10;
  TapeEdit mz(open_medium(mzf, "a.mzf"));
  (void)mz.add_file(1, {"second", Bytes(30, 1), "load &1200, run &1210", {}});
  CHECK(mz.size() == 2);
  CHECK(describe(mz.piece(1)).title == "SECOND");
  (void)mz.image();
}

TEST_CASE("Tape edit: blocks are moved, deleted, renamed and taken back", "[media][tape-edit]") {
  auto tape = new_tape("tzx");
  (void)tape.add_file(tape.size(), {"one", Bytes(10, 1), "CODE 100", {}});
  (void)tape.add_file(tape.size(), {"two", Bytes(20, 2), "CODE 200", {}});
  const auto first = tape.size() - 4;
  const auto before = tape.image();
  CHECK(tape.move({first + 2, first + 3}, first) == first);
  CHECK(describe(tape.piece(first)).title == "two");
  CHECK(tape.medium().volumes[0].files->list()[0].name == "two");
  CHECK(tape.move({first}, tape.size()) == tape.size() - 1); // to the end
  tape.undo();
  tape.set_title(first, "longer than ten");
  CHECK(describe(tape.piece(first)).title == "longer tha");
  CHECK(describe(tape.piece(first)).good);
  tape.set_pause(first, 2500);
  CHECK(describe(tape.piece(first)).pause_ms == 2500);
  CHECK_THROWS(tape.set_pause(first, 70000));
  tape.remove({first, first + 1, first + 1});
  CHECK(files_on(tape) == 1);
  CHECK_THROWS(tape.remove({99}));
  while (!tape.undo_name().empty()) {
    tape.undo();
  }
  CHECK_FALSE(tape.changed());
  tape.redo();
  tape.redo();
  CHECK(tape.image() == before);
}

TEST_CASE("Tape edit: blocks this program doesn't know stay as they are", "[media][tape-edit]") {
  Bytes tzx = {'Z', 'X', 'T', 'a', 'p', 'e', '!', 0x1A, 1, 20};
  const Bytes odd = {0x6A, 3, 0, 0, 0, 9, 8, 7}; // unknown: its length comes first
  const Bytes data = {0x10, 0xE8, 3, 4, 0, 0xFF, 1, 2, 0xFC};
  const Bytes text = {0x30, 2, 'H', 'i'};
  for (const auto& b : {text, odd, data}) {
    tzx.insert(tzx.end(), b.begin(), b.end());
  }
  TapeEdit tape(open_medium(tzx, "a.tzx"));
  REQUIRE(tape.size() == 3);
  CHECK(tape.image() == tzx);
  CHECK(tape.piece(1).raw == odd);
  CHECK(describe(tape.piece(0)).about == "Hi");
  (void)tape.move({2}, 0);
  const auto image = tape.image();
  CHECK(image.size() == tzx.size());
  CHECK(Bytes(image.end() - 8, image.end()) == odd);
  // cut short: not to be changed
  tzx.pop_back();
  CHECK_THROWS(TapeEdit(open_medium(tzx, "a.tzx")));
}

TEST_CASE("Tape edit: blocks go from one Spectrum format to another", "[media][tape-edit]") {
  auto tap = new_tape("tap");
  (void)tap.add_file(0, {"one", Bytes(10, 1), "CODE 100", {}});
  std::vector<std::string> lost;
  const auto tzx = convert_piece(tap.piece(0), "tzx", lost);
  CHECK(tzx.raw[0] == 0x10);
  CHECK(convert_piece(tzx, "tap", lost).raw == tap.piece(0).raw);
  CHECK(lost.empty());
  const auto pzx = convert_piece(tap.piece(0), "pzx", lost);
  CHECK(std::string(pzx.raw.begin(), pzx.raw.begin() + 4) == "PULS");
  Bytes turbo = {0x11};
  turbo.resize(19);
  turbo[16] = 4;
  turbo.insert(turbo.end(), {0xFF, 1, 2, 0xFC});
  CHECK(convert_piece({"tzx", turbo}, "tap", lost).raw == Bytes{4, 0, 0xFF, 1, 2, 0xFC});
  CHECK(lost.size() == 1);
  CHECK_THROWS(convert_piece({"tzx", {0x30, 1, 'x'}}, "tap", lost));
  CHECK_THROWS(convert_piece({"uef", {0, 1, 1, 0, 0, 0, 5}}, "tap", lost));
}

TEST_CASE("Tape edit: a gzipped tape is one again when it is saved", "[media][tape-edit]") {
  auto plain = new_tape("uef");
  (void)plain.add_file(plain.size(), {"a", {1, 2}, "load &1900, run &1900", {}});
  auto bytes = plain.image();
  if (!vitrine::is_gzip(bytes)) {
    bytes = *vitrine::gzip(bytes);
  }
  TapeEdit tape(open_medium(bytes, "a.uef"));
  tape.remove({tape.size() - 1});
  CHECK(vitrine::is_gzip(tape.image()));
}
