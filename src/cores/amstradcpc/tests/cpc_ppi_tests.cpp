// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Ported from CPCHawk's CpcPpiTests: the 8255 as the CPC wires it, and the Plus ASIC's imitation of it
// (Kevin Thacker's asicppi and ppi tests, ACCC p. 295).

#include "cores/amstradcpc/tests/cpc_test_support.h"

using namespace cpc_test;
using cores::cpc::Model;
using Code = std::vector<std::uint8_t>;

namespace {

Code with_halt(Code c) {
  c.push_back(0x18);
  c.push_back(0xFE);
  return c;
}

int run_and_peek(const Code& c, Model model, std::uint16_t at = 0x8000) {
  auto m = boot_cart(with_halt(c), model);
  frames(*m, 2);
  return m->peek(at);
}

} // namespace

TEST_CASE("CPC PPI: a mode set clears port C, except on the Plus", "[amstradcpc][ppi]") {
  const Code c = {0xF3, 0x1E, 0x03, 0x01, 0x82, 0xF6, 0xED, 0x59, 0x04, 0xED, 0x49, 0x05, 0xED, 0x78, 0x32, 0x00, 0x80};
  for (const auto& [model, expected] : {std::pair{Model::Cpc6128, 0}, std::pair{Model::Cpc464, 0},
                                        std::pair{Model::Cpc6128Plus, 3}, std::pair{Model::Cpc464Plus, 3},
                                        std::pair{Model::Gx4000, 3}}) {
    INFO(static_cast<int>(model));
    CHECK(run_and_peek(c, model) == expected);
  }
}

TEST_CASE("CPC PPI: port B with no tape reads as the model", "[amstradcpc][ppi]") {
  const Code c = {0xF3, 0x06, 0xF5, 0xED, 0x78, 0xE6, 0xFE, 0x32, 0x00, 0x80};
  for (const auto& [model, expected] : {std::pair{Model::Cpc6128, 0x5E}, std::pair{Model::Cpc464, 0x5E},
                                        std::pair{Model::Cpc6128Plus, 0xDE}, std::pair{Model::Cpc464Plus, 0xDE},
                                        std::pair{Model::Gx4000, 0xFE}}) {
    INFO(static_cast<int>(model));
    CHECK(run_and_peek(c, model) == expected);
  }
}

TEST_CASE("CPC PPI: port B as an output reads its latch only on an 8255", "[amstradcpc][ppi]") {
  const Code c = {0xF3, 0x01, 0x80, 0xF7, 0xED, 0x49, 0x06, 0xF5, 0x3E, 0x5A,
                  0xED, 0x79, 0xED, 0x78, 0xE6, 0xFE, 0x32, 0x00, 0x80};
  CHECK(run_and_peek(c, Model::Cpc6128) == 0x5A);
  CHECK(run_and_peek(c, Model::Cpc6128Plus) == 0xDE);
}

TEST_CASE("CPC PPI: port C as an input reads the pins on a CPC, the latch on a Plus", "[amstradcpc][ppi]") {
  const Code c = {0xF3, 0x01, 0x82, 0xF7, 0xED, 0x49, 0x06, 0xF6, 0x3E, 0xC5, 0xED, 0x79,
                  0x01, 0x89, 0xF7, 0xED, 0x49, 0x06, 0xF6, 0xED, 0x78, 0x32, 0x00, 0x80};
  CHECK(run_and_peek(c, Model::Cpc6128) == 0x2F);
  CHECK(run_and_peek(c, Model::Cpc6128Plus) == 0xC5);
}

TEST_CASE("CPC PPI: the control port on a Plus reads port A's inputs", "[amstradcpc][ppi]") {
  for (const auto& [mode, expected] : {std::pair{0x92, 0xFF}, std::pair{0x82, 0x00}}) {
    const Code c = {0xF3, 0x01, static_cast<std::uint8_t>(mode), 0xF7, 0xED, 0x49, 0xED, 0x78, 0x32, 0x00, 0x80};
    CHECK(run_and_peek(c, Model::Cpc6128Plus) == expected);
  }
}

TEST_CASE("CPC PPI: port B read through a Gate Array address is still port B", "[amstradcpc][ppi]") {
  const Code c = {0xF3, 0x01, 0x00, 0xF5, 0xED, 0x78, 0xE6, 0xFE, 0x32, 0x00, 0x80,
                  0x01, 0x00, 0x75, 0xED, 0x78, 0xE6, 0xFE, 0x32, 0x01, 0x80};
  auto m = boot_cart(with_halt(c), Model::Cpc6128);
  frames(*m, 2);
  CHECK(m->peek(0x8000) == m->peek(0x8001));
}

TEST_CASE("CPC PPI: bit set and reset change exactly the named bit", "[amstradcpc][ppi]") {
  Code set{0xF3, 0x21, 0x00, 0x80};
  Code reset{0xF3, 0x21, 0x00, 0x80};
  for (int bit = 0; bit < 8; ++bit) {
    for (const int b : {0x01, 0x82, 0xF7, 0xED, 0x49, 0x3E, (bit << 1) | 1, 0xED, 0x79, 0x05, 0xED, 0x78, 0x77, 0x23}) {
      set.push_back(static_cast<std::uint8_t>(b));
    }
    for (const int b : {0x01, 0x82, 0xF7, 0xED, 0x49, 0x05, 0x3E, 0xFF, 0xED, 0x79, 0x04, 0x3E, bit << 1, 0xED, 0x79, 0x05,
                        0xED, 0x78, 0x77, 0x23}) {
      reset.push_back(static_cast<std::uint8_t>(b));
    }
  }
  auto ms = boot_cart(with_halt(set), Model::Cpc6128);
  frames(*ms, 2);
  auto mr = boot_cart(with_halt(reset), Model::Cpc6128);
  frames(*mr, 2);
  for (int bit = 0; bit < 8; ++bit) {
    INFO("bit " << bit);
    CHECK(ms->peek(static_cast<std::uint16_t>(0x8000 + bit)) == 1 << bit);
    CHECK(mr->peek(static_cast<std::uint16_t>(0x8000 + bit)) == (0xFF & ~(1 << bit)));
  }
}

TEST_CASE("CPC PPI: bit set and reset drive the PSG's function lines", "[amstradcpc][ppi]") {
  const Code c = {0xF3, 0x01, 0x82, 0xF7, 0xED, 0x49, 0x01, 0x08, 0xF4, 0xED, 0x49, 0x01, 0x0D, 0xF7, 0xED, 0x49,
                  0x0E, 0x0F, 0xED, 0x49, 0x0E, 0x0E, 0xED, 0x49, 0x0E, 0x0C, 0xED, 0x49, 0x01, 0x0B, 0xF4, 0xED,
                  0x49, 0x01, 0x0F, 0xF7, 0xED, 0x49, 0x0E, 0x0E, 0xED, 0x49};
  auto m = boot_cart(with_halt(c), Model::Cpc6128);
  frames(*m, 2);
  CHECK(m->ay.registers()[8] == 11);
}
