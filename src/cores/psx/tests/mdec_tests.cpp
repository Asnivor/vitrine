// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "cores/psx/mdec.h"

#include <catch2/catch_test_macros.hpp>

namespace {
using vitrine::cores::psx::Mdec;

TEST_CASE("PlayStation MDEC resets and delays a monochrome block", "[psx][mdec]") {
  Mdec decoder;
  decoder.control(0x80000000);
  CHECK(decoder.status() == 0x80040000);
  decoder.control(0x60000000);
  decoder.write(0x20000001);
  CHECK(decoder.status() == 0xb0040000);
  decoder.write(0xfe000000);
  decoder.advance(449);
  CHECK((decoder.status() & 0x80000000) != 0);
  decoder.advance(1);
  CHECK((decoder.status() & 0x88000000) == 0x08000000);
  for (unsigned i = 0; i < 8; ++i) {
    CHECK(decoder.read() == 0x88888888);
  }
  CHECK((decoder.status() & 0x80000000) != 0);
}

TEST_CASE("PlayStation MDEC restores an incomplete transform with a programmed scale", "[psx][mdec]") {
  Mdec decoder;
  decoder.write(0x60000000);
  for (unsigned i = 0; i < 32; ++i) {
    decoder.write(i < 4 ? 0x40004000 : 0);
  }
  decoder.write(0x28000001);
  decoder.write(0xfe000064);
  decoder.advance(100);
  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  decoder.sync_state(writer);
  Mdec restored;
  auto reader = vitrine::emu::StateArchive::reader(saved);
  restored.sync_state(reader);
  reader.finish();
  decoder.advance(350);
  restored.advance(350);
  for (unsigned i = 0; i < 16; ++i) {
    CHECK(decoder.read() == 0x8d8d8d8d);
    CHECK(restored.read() == 0x8d8d8d8d);
  }
}

TEST_CASE("PlayStation MDEC packs RGB and DMA interleaves adjoining blocks", "[psx][mdec]") {
  for (const unsigned depth : {2u, 3u}) {
    Mdec decoder;
    decoder.write(0x22000006 | (depth << 27));
    for (unsigned i = 0; i < 6; ++i) {
      decoder.write(0xfe000000);
    }
    const unsigned stride = depth == 2 ? 6 : 4;
    for (unsigned block = 0; block < 4; ++block) {
      decoder.advance(3000);
      for (unsigned word = 0; word < stride * 8; ++word) {
        const unsigned address = (block * stride * 8 + word) * 4;
        const unsigned row = (block / 2) * 8 + word / stride;
        const unsigned column = (block & 1) * stride + word % stride;
        CHECK(decoder.destination(address) == (row * 2 * stride + column) * 4);
        CHECK(decoder.read() == (depth == 2 ? 0x80808080 : 0xc210c210));
      }
    }
  }
}

} // namespace
