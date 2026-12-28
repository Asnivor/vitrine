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

} // namespace vitrine::devices
