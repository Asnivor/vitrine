// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Ported from CPCHawk's CpcCartridgeTests: the .cpr reader, bank paging (ROM select 128-159), raw .bin
// cartridges, the GX4000's empty port, and the commercial cartridges (local, not in the repository) all
// loading and running.

#include "cores/amstradcpc/media.h"
#include "cores/amstradcpc/tests/cpc_test_support.h"

#include <cstdio>
#include <cstring>

using namespace cpc_test;
using cores::cpc::Model;

namespace {

std::vector<std::uint8_t> bank(std::uint8_t fill, std::initializer_list<std::uint8_t> prefix = {}) {
  std::vector<std::uint8_t> b(0x4000, fill);
  std::copy(prefix.begin(), prefix.end(), b.begin());
  return b;
}

std::vector<std::uint8_t> cpr(std::initializer_list<std::pair<int, std::vector<std::uint8_t>>> banks) {
  std::vector<std::uint8_t> body;
  for (const auto& [slot, data] : banks) {
    char id[5];
    std::snprintf(id, sizeof id, "cb%02d", slot);
    body.insert(body.end(), id, id + 4);
    const auto n = static_cast<std::uint32_t>(data.size());
    for (int i = 0; i < 4; ++i) {
      body.push_back(static_cast<std::uint8_t>(n >> (8 * i)));
    }
    body.insert(body.end(), data.begin(), data.end());
  }
  std::vector<std::uint8_t> file = {'R', 'I', 'F', 'F'};
  const auto n = static_cast<std::uint32_t>(body.size() + 4);
  for (int i = 0; i < 4; ++i) {
    file.push_back(static_cast<std::uint8_t>(n >> (8 * i)));
  }
  file.insert(file.end(), {'A', 'M', 'S', '!'});
  file.insert(file.end(), body.begin(), body.end());
  return file;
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

TEST_CASE("CPC cartridge: the .cpr reader places banks by chunk id", "[amstradcpc][cartridge]") {
  const auto c = cores::cpc::read_cartridge(cpr({{5, bank(0x55)}, {0, bank(0x01)}, {3, bank(0x33)}}));
  CHECK(c[0][0] == 0x01);
  CHECK(c[3][0] == 0x33);
  CHECK(c[5][0] == 0x55);
  CHECK(c[1].empty());
  CHECK(c[4].empty());
  const auto short_bank = cores::cpc::read_cartridge(cpr({{0, {0xAA, 0xBB}}}));
  CHECK(short_bank[0][0] == 0xAA);
  CHECK(short_bank[0][1] == 0xBB);
  CHECK(short_bank[0][2] == 0xFF);  // unprogrammed: floats high
  CHECK(short_bank[0][0x3FFF] == 0xFF);
  CHECK_THROWS(cores::cpc::read_cartridge(cpr({{1, bank(0x22)}})));  // no bank 0
  auto bin = bank(0x11);
  const auto b2 = bank(0x22);
  bin.insert(bin.end(), b2.begin(), b2.end());
  CHECK(cores::cpc::is_raw_cartridge(bin));
  CHECK_FALSE(cores::cpc::is_cpr(bin));
  CHECK(cores::cpc::read_cartridge(bin)[1][0] == 0x22);
  CHECK_FALSE(cores::cpc::is_raw_cartridge(std::vector<std::uint8_t>(0x4001)));
  CHECK_FALSE(cores::cpc::is_raw_cartridge(std::vector<std::uint8_t>(100)));
}

TEST_CASE("CPC cartridge: bank 0 is the lower ROM, and ROM select uses the 128 offset", "[amstradcpc][cartridge]") {
  auto s = boot("GX4000");
  s->insert_media(slot_of(*s, "cartridge"),
                  cpr({{0, bank(0x00, {0xF3, 0x01, 0x83, 0xDF, 0xED, 0x49, 0x3A, 0x00, 0xC0, 0x32, 0x00, 0x80, 0x18, 0xFE})},
                       {3, bank(0x5A)}}),
                  "test.cpr");
  run(*s, 1);
  CHECK(ram_of(*s)[0x8000] == 0x5A);  // collected from bank 3 at ROM select 128 + 3
  auto dis = s->core().service<emu::Disassembler>()->disassemble(0);
  CHECK(dis.text.find("DI") != std::string::npos);
}

TEST_CASE("CPC cartridge: a raw .bin loads, and a classic model maps it with a warning", "[amstradcpc][cartridge]") {
  std::vector<std::string> messages;
  const auto* f = cores::find_core("amstradcpc");
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  o.message = [&](std::string_view m) { messages.emplace_back(m); };
  emu::SettingsValues sync(f->sync_schema());
  sync.set("machine", std::string("CPC6128"));
  host::Session s(*f, sync, emu::SettingsValues(f->settings_schema()), o);
  s.insert_media(slot_of(s, "cartridge"), bank(0x00, {0xF3, 0x18, 0xFE}), "test.bin");
  REQUIRE_FALSE(messages.empty());
  CHECK(messages.back().find("GX4000") != std::string::npos);
  CHECK(s.core().service<emu::Disassembler>()->disassemble(0).text.find("DI") != std::string::npos);
}

TEST_CASE("CPC cartridge: a GX4000 with no cartridge runs the empty port", "[amstradcpc][cartridge]") {
  auto m = std::make_unique<cores::cpc::Machine>(config_for(Model::Gx4000));
  m->insert_cartridge({});
  m->hard_reset();
  CHECK(m->peek(0x0000) == 0xFF);
  CHECK(m->peek(0x0038) == 0xFF);
  CHECK(m->peek(0xC000) == 0xFF);
  frames(*m, 1);
  const int pc = m->cpu.reg16(cores::cpc::Cpu::PCl, cores::cpc::Cpu::PCh);
  CHECK((pc == 0x38 || pc == 0x39));  // every fetch is RST &38
}

TEST_CASE("CPC cartridge: the GX4000 has no tape or disc slots", "[amstradcpc][cartridge]") {
  auto s = boot("GX4000");
  for (const auto& slot : s->core().service<emu::MediaBay>()->slots()) {
    CHECK(slot.id != "tape");
    CHECK(slot.id != "drive_a");
  }
}

TEST_CASE("CPC cartridge: the commercial cartridges load and run (local)", "[amstradcpc][cartridge][local]") {
  const auto dir = local_dir() / "amstradcpc" / "cart";
  if (!std::filesystem::exists(dir)) {
    SKIP("no cartridges in " << dir.string() << " (commercial, so not in the repository)");
  }
  std::vector<std::filesystem::path> files;
  for (const auto& e : std::filesystem::directory_iterator(dir)) {
    const auto ext = e.path().extension().string();
    if (ext == ".cpr" || ext == ".bin") {
      files.push_back(e.path());
    }
  }
  std::sort(files.begin(), files.end());
  REQUIRE_FALSE(files.empty());
  int unlocked = 0;
  for (const auto& p : files) {
    INFO(p.filename().string());
    auto c = config_for(Model::Gx4000);
    cores::cpc::Machine m(std::move(c));
    m.insert_cartridge(cores::cpc::read_cartridge(read_file(p)));
    m.hard_reset();
    const auto before = m.cpu.TotalExecutedCycles;
    frames(m, 100, false);
    CHECK(m.cpu.TotalExecutedCycles > before);
    unlocked += m.asic_->ever_unlocked ? 1 : 0;
  }
  // nearly every Plus game unlocks the ASIC as it starts
  CHECK(unlocked * 10 >= static_cast<int>(files.size()) * 8);
}
