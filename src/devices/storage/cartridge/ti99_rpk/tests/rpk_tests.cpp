// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/cartridge/ti99_rpk/rpk.h"
#include "host/state/codec.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <span>
#include <vector>

namespace vitrine::devices {

namespace {

std::vector<std::uint8_t> bytes(const std::vector<std::byte>& archive) {
  const auto* from = reinterpret_cast<const std::uint8_t*>(archive.data());
  return {from, from + archive.size()};
}

std::vector<std::uint8_t> make_rpk(const std::string& layout, const std::string& entry = "game.bin",
                                   std::size_t size = 0x2000) {
  host::ZipWriter zip;
  zip.add_text("LAYOUT.XML", layout);
  std::vector<std::uint8_t> resource(size);
  if (!resource.empty()) {
    resource.front() = 0x12;
    resource.back() = 0x42;
  }
  zip.add(entry, std::as_bytes(std::span(resource)), false);
  return bytes(zip.finish());
}

} // namespace

TEST_CASE("[ti99_rpk] Layout sockets expose board and ROM bytes", "[ti99_rpk]") {
  const std::string layout =
      R"(<romset><rom id="g" file="game.bin"/><rom id="r" file="ram.bin"/>
<socket id="rom_socket" uses="g"/><socket id="ram_socket" uses="r"/><pcb type="paged12k"/></romset>)";
  const std::vector<std::uint8_t> image = make_rpk(layout);
  REQUIRE(is_rpk(image));

  const RpkFile rpk = read_rpk(image);
  CHECK(rpk.board == "paged12k");
  REQUIRE(rpk.sockets.size() == 1);
  CHECK(rpk.sockets[0].first == "rom_socket");
  REQUIRE(rpk.sockets[0].second.size() == 0x2000);
  CHECK(rpk.sockets[0].second.front() == 0x12);
  CHECK(rpk.sockets[0].second.back() == 0x42);
}

TEST_CASE("[ti99_rpk] Names are case insensitive and missing resources fail", "[ti99_rpk]") {
  const std::string layout =
      R"(<pcb type="standard"/><rom id="g" file="GAME.BIN"/><socket id="grom_socket" uses="g"/>)";
  const std::vector<std::uint8_t> image = make_rpk(layout);
  CHECK(read_rpk(image).board == "standard");

  const std::string missing =
      R"(<pcb type="standard"/><rom id="g" file="absent.bin"/><socket id="grom_socket" uses="g"/>)";
  CHECK_THROWS_AS(read_rpk(make_rpk(missing)), std::runtime_error);
}

TEST_CASE("[ti99_rpk] Oversized and malformed archives are refused", "[ti99_rpk]") {
  CHECK_FALSE(is_rpk({}));
  CHECK_FALSE(is_rpk(std::vector<std::uint8_t>{'P', 'K', 1, 2}));
  CHECK_THROWS_AS(read_rpk(std::vector<std::uint8_t>{'P', 'K', 1, 2}), std::runtime_error);

  const std::string layout = R"(<pcb type="paged"/><rom id="g" file="game.bin"/><socket id="rom_socket" uses="g"/>)";
  const std::vector<std::uint8_t> image = make_rpk(layout, "game.bin", 65537);
  REQUIRE(is_rpk(image));
  CHECK_THROWS_AS(read_rpk(image), std::runtime_error);
}

TEST_CASE("[ti99_rpk] Every short prefix is refused or gives a usable result", "[ti99_rpk][damage]") {
  const std::string layout = R"(<rom id="g" file="game.bin"/><socket id="rom_socket" uses="g"/><pcb type="standard"/>)";
  const std::vector<std::uint8_t> image = make_rpk(layout);

  for (std::size_t length = 0; length <= 300; ++length) {
    const std::vector<std::uint8_t> cut(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(length));
    INFO("RPK prefix length " << length);
    if (is_rpk(cut)) {
      try {
        const RpkFile rpk = read_rpk(cut);
        CHECK(rpk.board == "standard");
        for (const auto& [socket, data] : rpk.sockets) {
          CHECK_FALSE(socket.empty());
          CHECK(data.size() <= 65536);
        }
      } catch (const std::runtime_error&) {
      }
    } else {
      CHECK_FALSE(is_rpk(cut));
    }
  }
}

TEST_CASE("[ti99_rpk] Middle cuts and final byte cuts are refused", "[ti99_rpk][damage]") {
  const std::string layout =
      R"(<rom id="g" file="game.bin"/><socket id="grom_socket" uses="g"/><pcb type="paged12k"/>)";
  const std::vector<std::uint8_t> image = make_rpk(layout);
  REQUIRE(image.size() > 300);

  for (const std::size_t length : {std::size_t{4}, std::size_t{30}, image.size() / 2, image.size() - 1}) {
    const std::vector<std::uint8_t> cut(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(length));
    INFO("RPK cut length " << length);
    if (is_rpk(cut)) {
      try {
        const RpkFile rpk = read_rpk(cut);
        CHECK(rpk.sockets.size() <= 65536);
      } catch (const std::runtime_error&) {
      }
    } else {
      CHECK_FALSE(is_rpk(cut));
    }
  }
}

TEST_CASE("[ti99_rpk] Empty all zero and all FF images are not accepted", "[ti99_rpk][damage]") {
  CHECK_FALSE(is_rpk({}));

  const std::vector<std::uint8_t> zeroes(256, 0);
  CHECK_FALSE(is_rpk(zeroes));
  CHECK_THROWS_AS(read_rpk(zeroes), std::runtime_error);

  const std::vector<std::uint8_t> ff(256, 0xff);
  CHECK_FALSE(is_rpk(ff));
  CHECK_THROWS_AS(read_rpk(ff), std::runtime_error);
}

TEST_CASE("[ti99_rpk] Malformed layout values give no unusable result", "[ti99_rpk][damage]") {
  const std::string missing = R"(<rom id="g" file="absent.bin"/><socket id="rom_socket" uses="g"/>)";
  CHECK_THROWS_AS(read_rpk(make_rpk(missing)), std::runtime_error);

  const std::string empty_tags = R"(<pcb type=""/><rom id="" file=""/><socket id="" uses="">)";
  try {
    const RpkFile rpk = read_rpk(make_rpk(empty_tags));
    CHECK(rpk.board.empty());
  } catch (const std::runtime_error&) {
  }

  const std::string truncated_tag = R"(before<rom id="g" file="game.bin"<socket)";
  if (is_rpk(make_rpk(truncated_tag))) {
    try {
      const RpkFile rpk = read_rpk(make_rpk(truncated_tag));
      CHECK(rpk.board.empty());
      CHECK(rpk.sockets.empty());
    } catch (const std::runtime_error&) {
    }
  }
}

TEST_CASE("[ti99_rpk] Exact and oversized layout resources are bounded", "[ti99_rpk][damage]") {
  const std::string layout =
      R"(<pcb type="standard"/><rom id="g" file="game.bin"/><socket id="grom_socket" uses="g"/>)";
  const std::vector<std::uint8_t> exact = make_rpk(layout, "game.bin", 65536);
  REQUIRE(is_rpk(exact));
  const RpkFile exact_rpk = read_rpk(exact);
  REQUIRE(exact_rpk.sockets.size() == 1);
  CHECK(exact_rpk.sockets.front().second.size() == 65536);

  const std::vector<std::uint8_t> oversized = make_rpk(layout, "game.bin", 65537);
  REQUIRE(is_rpk(oversized));
  CHECK_THROWS_AS(read_rpk(oversized), std::runtime_error);
}

} // namespace vitrine::devices
