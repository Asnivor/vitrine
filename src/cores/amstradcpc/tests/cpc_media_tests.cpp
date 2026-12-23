// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Ported from CPCHawk's CpcSnapshotTests, CpcMemoryExpansionTests and CpcKeyboardTests: .sna snapshots
// (plain and v3 compressed), the 6128's memory expansions and the Plus range's RAM, and the keyboard's
// controls against its matrix.

#include "cores/amstradcpc/tests/cpc_test_support.h"

#include <cstring>

using namespace cpc_test;
using cores::cpc::Model;

namespace {

std::vector<std::uint8_t> build_sna(bool compressed) {
  std::vector<std::uint8_t> h(0x100, 0);
  std::memcpy(h.data(), "MV - SNA", 8);
  h[0x10] = compressed ? 3 : 1;
  h[0x11] = 0x44;  // F, A
  h[0x12] = 0x12;
  h[0x13] = 0x34;  // C, B
  h[0x14] = 0x56;
  h[0x15] = 0x78;  // E, D
  h[0x16] = 0x9A;
  h[0x17] = 0x00;  // HL = &5000
  h[0x18] = 0x50;
  h[0x1D] = 0xCD;  // IX
  h[0x1E] = 0xAB;
  h[0x1F] = 0x21;  // IY
  h[0x20] = 0x43;
  h[0x21] = 0x00;  // SP = &C000
  h[0x22] = 0xC0;
  h[0x23] = 0x00;  // PC = &4000
  h[0x24] = 0x40;
  h[0x25] = 1;
  h[0x26] = 0x11;
  h[0x27] = 0x22;
  for (int pen = 0; pen < 17; ++pen) {
    h[static_cast<std::size_t>(0x2F + pen)] = 0x14;  // black
  }
  h[0x2F + 1] = 0x0A;  // pen 1 bright yellow
  h[0x40] = 0x89;
  const std::array<std::uint8_t, 18> crtc = {63, 40, 46, 0x8E, 38, 0, 25, 30, 0, 7, 0, 0, 0x30, 0, 0, 0, 0, 0};
  std::copy(crtc.begin(), crtc.end(), h.begin() + 0x43);
  h[0x59] = 0x82;
  std::vector<std::uint8_t> ram(0x10000, 0);
  const std::array<std::uint8_t, 7> prog = {0x3E, 0x5A, 0x32, 0x00, 0x50, 0x18, 0xFE};  // LD A,&5A : LD (&5000),A : JR $
  std::copy(prog.begin(), prog.end(), ram.begin() + 0x4000);
  if (!compressed) {
    h[0x6B] = 64;
    h.insert(h.end(), ram.begin(), ram.end());
    return h;
  }
  std::vector<std::uint8_t> packed;
  for (std::size_t i = 0; i < ram.size();) {
    std::size_t n = 1;
    while (i + n < ram.size() && n < 255 && ram[i + n] == ram[i]) {
      ++n;
    }
    if (n > 3 || ram[i] == 0xE5) {
      packed.insert(packed.end(), {0xE5, static_cast<std::uint8_t>(n), ram[i]});
      i += n;
    } else {
      packed.push_back(ram[i++]);
    }
  }
  h.insert(h.end(), {'M', 'E', 'M', '0'});
  const auto len = static_cast<std::uint32_t>(packed.size());
  for (int i = 0; i < 4; ++i) {
    h.push_back(static_cast<std::uint8_t>(len >> (8 * i)));
  }
  h.insert(h.end(), packed.begin(), packed.end());
  return h;
}

std::uint64_t reg(host::Session& s, const std::string& name) {
  std::optional<std::uint64_t> value;
  for (const auto& r : s.core().service<emu::Debuggable>()->registers()) {
    if (r.name == name) {
      value = r.value;
    }
  }
  INFO("register " << name);
  REQUIRE(value.has_value());
  return *value;
}

std::size_t slot_of(host::Session& s, const std::string& id) {
  const auto slots = s.core().service<emu::MediaBay>()->slots();
  std::size_t found = slots.size();
  for (std::size_t i = 0; i < slots.size(); ++i) {
    if (slots[i].id == id) {
      found = i;
    }
  }
  INFO("slot " << id);
  REQUIRE(found < slots.size());
  return found;
}

} // namespace

TEST_CASE("CPC snapshot: a .sna restores the CPU and runs from its PC", "[amstradcpc][snapshot]") {
  for (const bool compressed : {false, true}) {
    INFO("compressed " << compressed);
    auto s = boot();
    run(*s, 5);
    s->insert_media(slot_of(*s, "snapshot"), build_sna(compressed), "test.sna");
    CHECK(reg(*s, "PC") == 0x4000);
    CHECK(reg(*s, "SP") == 0xC000);
    CHECK(reg(*s, "AF") == 0x1244);
    CHECK(reg(*s, "BC") == 0x5634);
    CHECK(reg(*s, "IX") == 0xABCD);
    CHECK(reg(*s, "IY") == 0x4321);
    run(*s, 1);
    CHECK(reg(*s, "SP") == 0xC000);
    const auto ram = ram_of(*s);
    CHECK(ram[0x5000] == 0x5A);  // its program ran
    CHECK(ram[0x4000] == 0x3E);
  }
}

TEST_CASE("CPC snapshot: the Gate Array's inks are restored", "[amstradcpc][snapshot]") {
  auto m = make_machine(Model::Cpc6128);
  m->hard_reset();
  m->apply_snapshot(devices::read_cpc_snapshot(build_sna(false)));
  frames(*m, 1);
  CHECK(m->ga.pen_argb(16) == m->ga.pen_argb(0));
  CHECK(m->ga.pen_argb(1) != m->ga.pen_argb(0));
}

namespace {

std::array<int, 8> write_then_read(int ram_banks) {
  std::vector<std::uint8_t> c{0xF3};
  for (int b = 0; b < 8; ++b) {
    c.insert(c.end(), {0x01, static_cast<std::uint8_t>(0xC4 + b * 8), 0x7F, 0xED, 0x49, 0x3E, static_cast<std::uint8_t>(b + 1),
                       0x32, 0x00, 0x40});
  }
  for (int b = 0; b < 8; ++b) {
    c.insert(c.end(), {0x01, static_cast<std::uint8_t>(0xC4 + b * 8), 0x7F, 0xED, 0x49, 0x3A, 0x00, 0x40, 0x32,
                       static_cast<std::uint8_t>(b), 0x80});
  }
  c.insert(c.end(), {0x01, 0xC0, 0x7F, 0xED, 0x49, 0x18, 0xFE});
  auto m = boot_cart(c, Model::Cpc6128, -1, ram_banks);
  frames(*m, 1, false);
  std::array<int, 8> got{};
  for (int b = 0; b < 8; ++b) {
    got[static_cast<std::size_t>(b)] = m->peek(static_cast<std::uint16_t>(0x8000 + b));
  }
  return got;
}

int configuration_four_target(Model model) {
  const std::vector<std::uint8_t> c = {0xF3, 0x01, 0xC0, 0x7F, 0xED, 0x49, 0x3E, 0x11, 0x32, 0x00, 0x40, 0x01,
                                       0xC4, 0x7F, 0xED, 0x49, 0x3E, 0x22, 0x32, 0x00, 0x40, 0x01, 0xC0, 0x7F,
                                       0xED, 0x49, 0x3A, 0x00, 0x40, 0x32, 0x00, 0x80, 0x18, 0xFE};
  auto m = boot_cart(c, model);
  frames(*m, 1, false);
  return m->peek(0x8000);
}

} // namespace

TEST_CASE("CPC memory: the 6128's expansions and the Plus range's RAM", "[amstradcpc][memory]") {
  CHECK(write_then_read(8) == std::array<int, 8>{1, 2, 3, 4, 5, 6, 7, 8});
  CHECK(write_then_read(4) == std::array<int, 8>{5, 6, 7, 8, 5, 6, 7, 8});
  CHECK(write_then_read(1) == std::array<int, 8>{8, 8, 8, 8, 8, 8, 8, 8});
  CHECK(configuration_four_target(Model::Cpc6128Plus) == 0x11);  // the second 64K
  CHECK(configuration_four_target(Model::Gx4000) == 0x22);       // only 64K
}

TEST_CASE("CPC keyboard: every key control is in the matrix, the function keys by their legends", "[amstradcpc][keyboard]") {
  auto s = boot();
  for (const auto& b : s->controller().buttons()) {
    if (b.name.starts_with("Key ")) {
      INFO(b.name);
      CHECK(b.category == "Keyboard");
    }
  }
  for (int i = 0; i < 10; ++i) {
    CHECK(s->controller().find_button("Key F" + std::to_string(i)).has_value());
  }
  CHECK(s->controller().find_button("Key FDOT").has_value());
  CHECK(s->controller().find_button("Key ENTER").has_value());
  // the on-screen keyboard's keys are all controls
  for (const auto& row : s->core().service<emu::OnScreenKeyboard>()->keyboard_layout()) {
    for (const auto& k : row.keys) {
      if (!k.control.empty()) {
        INFO(k.control);
        CHECK(s->controller().find_button(k.control).has_value());
      }
    }
  }
}

TEST_CASE("CPC keyboard: each key reaches its matrix position", "[amstradcpc][keyboard]") {
  // BASIC's INKEY(n) is the matrix position: line * 8 + bit
  auto s = boot();
  run(*s, 250);
  type(*s, "10 for i=0 to 79:if inkey(i)=0 then print i;");
  type(*s, "20 next:goto 10");
  type(*s, "run");
  const auto in = input_of(*s, {"Key Q"});  // line 8, bit 3: 67
  for (int i = 0; i < 20; ++i) {
    s->run_frame(in);
  }
  const auto os = read_file(firmware_dir() / "os6128.rom");
  const auto ram = ram_of(*s);
  INFO(screen_dump(ram, os));
  CHECK(screen_contains(ram, os, "67"));
}
