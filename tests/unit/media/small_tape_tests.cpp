// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <bit>
#include <cstdint>
#include <initializer_list>
#include <numeric>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine {
namespace {

using Bytes = std::vector<std::uint8_t>;

// Builds a tape a piece at a time.
class Tape {
public:
  Tape& text(std::string_view s, std::size_t width = 0, char fill = ' ') {
    std::string padded(s);
    padded.resize(std::max(width, s.size()), fill);
    bytes_.insert(bytes_.end(), padded.begin(), padded.end());
    return *this;
  }
  Tape& fill(std::size_t count, unsigned value) {
    bytes_.insert(bytes_.end(), count, static_cast<std::uint8_t>(value));
    return *this;
  }
  Tape& bytes(std::initializer_list<unsigned> values) {
    for (const auto v : values) {
      bytes_.push_back(static_cast<std::uint8_t>(v));
    }
    return *this;
  }
  Tape& words(std::initializer_list<unsigned> values) {
    for (const auto v : values) {
      bytes({v & 0xFF, v >> 8 & 0xFF});
    }
    return *this;
  }
  Tape& add(const Bytes& more) {
    bytes_.insert(bytes_.end(), more.begin(), more.end());
    return *this;
  }
  // The sum of what was added since `from`.
  Tape& sum(std::size_t from) { return bytes({total(from) & 0xFF}); }
  [[nodiscard]] unsigned total(std::size_t from) const {
    return std::accumulate(bytes_.begin() + static_cast<std::ptrdiff_t>(from), bytes_.end(), 0u);
  }
  [[nodiscard]] std::size_t size() const { return bytes_.size(); }
  [[nodiscard]] Bytes& data() { return bytes_; }

private:
  Bytes bytes_;
};

Bytes numbers(std::size_t count) {
  Bytes b;
  for (std::size_t i = 0; i < count; ++i) {
    b.push_back(static_cast<std::uint8_t>(i * 37 + 5));
  }
  return b;
}

struct Found {
  std::string name, kind;
  Bytes bytes;
  std::string problem;
};

std::vector<Found> files_of(const Bytes& image, const std::string& name, std::string_view format) {
  const auto medium = media::open_medium(image, name);
  REQUIRE(medium.format() != nullptr);
  CHECK(medium.format()->id == format);
  std::vector<Found> all;
  for (const auto& volume : medium.volumes) {
    if (volume.files != nullptr) {
      for (const auto& entry : volume.files->list()) {
        auto data = volume.files->read(entry);
        all.push_back({entry.name, entry.kind, std::move(data.bytes), data.problem});
      }
    }
  }
  return all;
}

void check_only(const Bytes& image, const std::string& name, std::string_view format, const Found& expected) {
  const auto files = files_of(image, name, format);
  REQUIRE(files.size() == 1);
  CHECK(files[0].name == expected.name);
  CHECK(files[0].kind == expected.kind);
  CHECK(files[0].bytes == expected.bytes);
  CHECK(files[0].problem == expected.problem);
}

} // namespace

TEST_CASE("Media: a Sord M5 tape gives its files", "[media][tape]") {
  const auto body = numbers(300);
  Tape t;
  t.text("SORDM5").fill(10, 0);
  t.text("H").bytes({31});
  auto from = t.size();
  t.bytes({0x20}).text("GAME", 9).words({0x7000, 300, 0x7010}).fill(15, 0).sum(from);
  for (const std::size_t at : {std::size_t{0}, std::size_t{256}}) {
    t.text("D").bytes({0});
    from = t.size();
    Bytes block(body.begin() + static_cast<std::ptrdiff_t>(at), body.begin() + (at == 0 ? 256 : 300));
    block.resize(256);
    t.add(block).sum(from);
  }
  check_only(t.data(), "game.cas", "m5cas", {"GAME", "type 32, &7000, entry &7010", body, ""});
  t.data().back() ^= 1;
  CHECK(files_of(t.data(), "game.cas", "m5cas").at(0).problem == "a check on the tape is wrong");
}

TEST_CASE("Media: a VTech tape gives its program", "[media][tape]") {
  const auto body = numbers(100);
  Tape t;
  t.fill(255, 0x80).fill(5, 0xFE).bytes({0xF1}).text("HELLO").bytes({0});
  const auto from = t.size();
  t.words({0x8000, 0x8000 + 100}).add(body);
  t.words({t.total(from)});
  check_only(t.data(), "hello.cvz", "vtechcas", {"HELLO", "code &8000", body, ""});
}

TEST_CASE("Media: Colour Genie tapes of both kinds are read", "[media][tape]") {
  const auto body = numbers(300);
  Tape system;
  system.fill(255, 0xAA).bytes({0x66, 0x55}).text("RUNNER");
  for (const unsigned at : {0u, 256u}) {
    const unsigned count = at == 0 ? 256 : 44;
    system.bytes({0x3C, count & 0xFF});
    const auto from = system.size();
    system.words({0x5800 + at})
        .add({body.begin() + static_cast<std::ptrdiff_t>(at), body.begin() + static_cast<std::ptrdiff_t>(at + count)})
        .sum(from);
  }
  system.bytes({0x78}).words({0x5900});
  check_only(system.data(), "runner.cas", "cgeniecas", {"RUNNER", "code &5800, entry &5900", body, ""});

  Tape lines;
  lines.words({0x5810, 10}).text("A").bytes({0}).words({0x5817, 20}).text("BC").bytes({0}).words({0});
  Tape basic;
  basic.bytes({0x66}).text("P").add(lines.data());
  // where no line begins where the one before says, it is something else
  Tape other;
  other.bytes({0x66}).text("or").words({0x7265, 10}).text("A").bytes({0}).words({0x6566, 20}).text("BC").bytes({0}).words({0});
  const auto m = vitrine::media::open_medium(other.data(), "c.jcl");
  CHECK((m.format() == nullptr || m.format()->id != "cgeniecas"));
  check_only(basic.data(), "p.cas", "cgeniecas", {"P", "BASIC", lines.data(), ""});
}

TEST_CASE("Media: a VG 5000 tape gives its files", "[media][tape]") {
  const auto body = numbers(60);
  Tape t;
  t.fill(10, 0xD3).text(" GAME", 7).fill(9, 0).words({0x49FC, 60}).fill(2, 0);
  REQUIRE(t.size() == 32);
  t.fill(10, 0xD6).add(body).fill(10, 0);
  check_only(t.data(), "game.k7", "vg5000k7", {"GAME", "BASIC", body, ""});
}

TEST_CASE("Media: a TVC tape file gives its program", "[media][tape]") {
  const auto body = numbers(200);
  Tape t;
  t.bytes({0x11, 0}).words({3, 88}).fill(122, 0).bytes({0, 1}).words({200}).bytes({0xFF}).fill(11, 0).add(body);
  t.fill(3 * 128 - t.size(), 0);
  check_only(t.data(), "game.cas", "tvccas", {"program", "program, starts by itself", body, ""});
}

TEST_CASE("Media: a P2000T tape's records make its files", "[media][tape]") {
  const auto body = numbers(1500);
  Tape t;
  for (const unsigned left : {2u, 1u}) {
    const auto from = t.size();
    t.fill(0x30, 0).words({0x6547, 1500, 1024}).text("A long n").text("BAS").fill(6, 0).text("ame", 8).bytes({left});
    REQUIRE(t.size() == from + 0x50);
    t.fill(0xB0, 0);
    Bytes block(body.begin() + (left == 2 ? 0 : 1024), left == 2 ? body.begin() + 1024 : body.end());
    block.resize(1024);
    t.add(block);
  }
  check_only(t.data(), "tape.cas", "p2000cas", {"A long name", "BAS &6547", body, ""});
}

TEST_CASE("Media: an Aquarius CAQ gives its program", "[media][tape]") {
  const auto body = numbers(80);
  Tape t;
  t.fill(12, 0xFF).bytes({0}).text("MAZE").fill(2, 0).fill(12, 0xFF).bytes({0}).add(body);
  check_only(t.data(), "maze.caq", "caq", {"MAZE", "BASIC", body, ""});
  Tape own;
  own.fill(16, 0xFF).bytes({0}).text("READ-IT").bytes({0, 0, 0x60}).add(body);
  Tape kept;
  kept.text("READ-IT").bytes({0, 0, 0x60}).add(body);
  check_only(own.data(), "own.caq", "caq", {"READ-IT", "data", kept.data(), ""});
  Tape array;
  array.fill(12, 0xFF).bytes({0}).text("######").add(body);
  check_only(array.data(), "array.caq", "caq", {"array", "data", body, ""});
}

TEST_CASE("Media: a Level I TRS-80 tape gives its programs", "[media][tape]") {
  const auto body = numbers(200);
  Tape t;
  for (const unsigned from : {0x4200u, 0x5000u}) {
    t.fill(128, 0).bytes({0xA5, from >> 8, from & 0xFF, (from + 200) >> 8, (from + 200) & 0xFF}).add(body).bytes({1});
  }
  const auto files = files_of(t.data(), "tape.cas", "trs80cas");
  REQUIRE(files.size() == 2);
  CHECK(files[0].kind == "Level I BASIC");
  CHECK(files[0].bytes == body);
  CHECK(files[1].kind == "Level I, 5000-50C7");
  CHECK(files[1].bytes == body);
}

TEST_CASE("Media: an APF tape gives its screen and memory", "[media][tape]") {
  const auto body = numbers(0x1E00 - 1);
  Tape t;
  t.add(body).sum(0);
  for (const bool apt : {false, true}) {
    Tape file;
    if (apt) {
      file.fill(100, 0xFF).bytes({0xFE}).add(t.data()).fill(30, 0);
    }
    const auto files = files_of(apt ? file.data() : t.data(), apt ? "zap.apt" : "zap.cas", "apfcas");
    REQUIRE(files.size() == 2);
    CHECK(files[0].bytes == Bytes(body.begin(), body.begin() + 0x200));
    CHECK(files[1].name == "memory-A400");
    CHECK(files[1].bytes == Bytes(body.begin() + 0x200, body.end()));
    CHECK(files[1].problem.empty());
  }
  t.data().back() ^= 1;
  CHECK(files_of(t.data(), "zap.cas", "apfcas").at(1).problem == "a check on the tape is wrong");
}

TEST_CASE("Media: a Bally BASIC program is listed", "[media][tape]") {
  Tape t;
  t.text("10 i\r20 t\"HELLO\"\r30 n20\r");
  const std::string listing = "10 CLEAR \n20 PRINT \"HELLO\"\n30 GOTO 20\n";
  check_only(t.data(), "hello.prg", "ballyprg", {"listing.txt", "BASIC as text", {listing.begin(), listing.end()}, ""});
}

TEST_CASE("Media: a Hector tape gives what it loads", "[media][tape]") {
  const auto body = numbers(300);
  Tape t;
  t.bytes({5}).words({0x4000, 0x100}).bytes({0xFE, 1, 0});
  t.bytes({5}).words({0x5000, 300}).bytes({0xFF, 0});
  t.add({body.begin(), body.begin() + 256}).bytes({44}).add({body.begin() + 256, body.end()});
  t.bytes({5}).words({0x5000, 0}).bytes({0xFD});
  check_only(t.data(), "game.k7", "hectork7", {"memory-5000", "code &5000", body, ""});
  CHECK(files_of(Bytes(1644, 'A'), "screens.for", "hectorforth").size() == 2);
}

TEST_CASE("Media: a Microbee tape gives its files", "[media][tape]") {
  const auto body = numbers(300);
  Tape t;
  t.text("TAP_DGOS_MBEE").fill(64, 0).bytes({1}).text("GAME", 6).text("M").words({300, 0x0400, 0x0410}).fill(4, 0);
  t.add({body.begin(), body.begin() + 256}).bytes({0}).add({body.begin() + 256, body.end()}).bytes({0});
  check_only(t.data(), "game.tap", "microbeetap", {"GAME", "code &0400, entry &0410", body, ""});
}

TEST_CASE("Media: a Jupiter Ace tape isn't taken for a Spectrum's", "[media][tape]") {
  const auto body = numbers(50);
  const auto parity = [](Tape& t, std::size_t from) {
    unsigned x = 0;
    for (std::size_t i = from; i < t.size(); ++i) {
      x ^= t.data()[i];
    }
    t.bytes({x});
  };
  Tape t;
  t.words({26}).bytes({0}).text("frogger", 10).words({50, 0x3C51}).fill(10, 0x20);
  parity(t, 2);
  t.words({51});
  const auto from = t.size();
  t.add(body);
  parity(t, from);
  check_only(t.data(), "frogger.tap", "acetap", {"frogger", "dictionary", body, ""});
}

TEST_CASE("Media: a Lynx tape gives its files", "[media][tape]") {
  const auto body = numbers(90);
  Tape t;
  t.text("\"ONE\"").fill(16, 0).bytes({0xA5}).text("B").words({90}).add(body).fill(3, 0);
  t.text("\"TWO\"").fill(16, 0).bytes({0xA5}).text("M").words({90, 0x6000}).add({body.begin() + 2, body.end()});
  t.fill(9, 1);
  const auto files = files_of(t.data(), "two.tap", "lynxtap");
  REQUIRE(files.size() == 2);
  CHECK(files[0].name == "ONE");
  CHECK(files[0].kind == "BASIC");
  CHECK(files[0].bytes == body);
  CHECK(files[1].name == "TWO");
}

TEST_CASE("Media: a Nascom tape's blocks are put together", "[media][tape]") {
  const auto body = numbers(300);
  Tape t;
  for (const unsigned number : {1u, 0u}) {
    const unsigned at = number == 1 ? 0 : 256, count = number == 1 ? 256 : 44;
    t.fill(4, 0xFF);
    auto from = t.size();
    t.words({0x1000 + at}).bytes({count & 0xFF, number}).sum(from);
    from = t.size();
    t.add({body.begin() + static_cast<std::ptrdiff_t>(at), body.begin() + static_cast<std::ptrdiff_t>(at + count)});
    t.sum(from).fill(10, 0);
  }
  check_only(t.data(), "game.cas", "nascomcas", {"memory-1000", "code &1000", body, ""});
}

TEST_CASE("Media: a Sharp X1 tape is decoded from its samples", "[media][tape]") {
  const auto body = numbers(40);
  std::vector<bool> bits;
  const auto many = [&](std::size_t count, bool value) { bits.insert(bits.end(), count, value); };
  const auto record = [&](Bytes data) {
    unsigned ones = 0;
    for (const auto b : data) {
      ones += static_cast<unsigned>(std::popcount(b));
    }
    data.push_back(static_cast<std::uint8_t>(ones >> 8));
    data.push_back(static_cast<std::uint8_t>(ones));
    for (const auto b : data) {
      bits.push_back(true);
      for (int i = 7; i >= 0; --i) {
        bits.push_back((b >> i & 1) != 0);
      }
    }
  };
  Tape heading;
  heading.bytes({1}).text("GAME", 13).text("BIN").bytes({0}).words({40, 0x8000, 0x8004}).fill(8, 0);
  REQUIRE(heading.size() == 32);
  many(400, true);
  many(40, false);
  many(41, true);
  record(heading.data());
  many(400, true);
  many(20, false);
  many(21, true);
  record(body);
  many(20, false);

  // samples at 8 kHz: a 1 is two high and two low, a 0 one of each
  Tape t;
  t.words({8000, 0});
  unsigned value = 0, count = 0;
  const auto sample = [&](bool high) {
    value = value << 1 | (high ? 1u : 0u);
    if (++count == 8) {
      t.bytes({value & 0xFF});
      count = 0;
    }
  };
  for (const bool one : bits) {
    for (const bool high : {true, false}) {
      sample(high);
      if (one) {
        sample(high);
      }
    }
  }
  while (count != 0) {
    sample(false);
  }
  check_only(t.data(), "game.tap", "x1tap", {"GAME.BIN", "code &8000, entry &8004", body, ""});
}

TEST_CASE("Media: an SC-3000 BIT file's bits are read", "[media][tape]") {
  const auto body = numbers(30);
  std::string text;
  const auto record = [&](const Bytes& data) {
    text += std::string(200, '1');
    for (const auto b : data) {
      text += '0';
      for (int i = 0; i < 8; ++i) {
        text += (b >> i & 1) != 0 ? '1' : '0';
      }
      text += "11";
    }
  };
  Tape heading;
  heading.bytes({0x16}).text("MUSIC", 16).bytes({0, 30, 0, 0});
  record(heading.data());
  text += std::string(50, ' ');
  Tape data;
  data.bytes({0x17}).add(body).bytes({0, 0});
  record(data.data());
  check_only(Bytes(text.begin(), text.end()), "music.bit", "sc3000bit", {"MUSIC", "BASIC", body, ""});
}

TEST_CASE("Media: an EXL 100 tape is told from the others' .k7", "[media][tape]") {
  Tape t;
  t.fill(400, 0x55).add(numbers(100));
  check_only(t.data(), "game.k7", "exl100k7", {"tape.bin", "the bits as they were sent", t.data(), ""});
}

TEST_CASE("Media: a KCM's records and a P6T's program are read", "[media][tape]") {
  const auto body = numbers(128);
  Tape heading;
  heading.text("GAME", 8).text("COM").fill(5, 0).bytes({2}).words({0x0300, 0x0380}).fill(107, 0);
  REQUIRE(heading.size() == 128);
  Tape kcm;
  kcm.bytes({1}).add(heading.data()).bytes({heading.total(0) & 0xFF});
  kcm.bytes({2}).add(body).sum(131);
  check_only(kcm.data(), "game.kcm", "kcm", {"GAME.COM", "code &0300", body, ""});

  Tape p6;
  p6.fill(10, 0xD3).text("GAME").fill(2, 0).words({0x8410, 10}).text("A").bytes({0}).words({0}).fill(12, 0);
  const auto plain = files_of(p6.data(), "game.p6", "p6");
  const auto end = static_cast<unsigned>(p6.size());
  p6.text("P6").fill(30, 7).words({end, 0});
  const auto with_directory = files_of(p6.data(), "game.p6t", "p6");
  REQUIRE(plain.size() == 1);
  REQUIRE(with_directory.size() == 1);
  CHECK(with_directory[0].bytes == plain[0].bytes);
}

} // namespace vitrine
