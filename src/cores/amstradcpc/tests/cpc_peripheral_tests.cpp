// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Ported from CPCHawk's CpcSpeechTests, CpcPrinterDacTests and CpcM4Tests: the SP0256's two handshake
// lines and its sound, the SSA-1's and Dk'tronics' ports, the printer port DAC, and the M4 Board's SD card
// (local: its ROM and Pinball Dreams' M4 image are not in the repository).

#include "cores/amstradcpc/m4_board.h"
#include "cores/amstradcpc/tests/cpc_test_support.h"
#include "devices/storage/floppy/formats/disk_formats.h"

using namespace cpc_test;
using cores::cpc::Model;

namespace {

std::filesystem::path sp0256_rom() { return local_dir() / "firmware" / "amstradcpc" / "sp0256-al2.bin"; }

std::unique_ptr<cores::cpc::Machine> speech_machine(cores::cpc::Speech type) {
  auto c = config_for(Model::Cpc6128);
  c.speech = type;
  c.sp0256_rom = read_file(sp0256_rom());
  auto m = std::make_unique<cores::cpc::Machine>(std::move(c));
  frames(*m, 1, false);
  return m;
}

} // namespace

TEST_CASE("CPC speech: LRQ clears before SBY, and the allophone sounds", "[amstradcpc][speech][local]") {
  if (!std::filesystem::exists(sp0256_rom())) {
    SKIP("no SP0256-AL2 ROM (local only)");
  }
  devices::Sp0256 chip(read_file(sp0256_rom()));
  CHECK(chip.load_request());
  CHECK(chip.standby());
  chip.write(6);
  CHECK_FALSE(chip.load_request());
  CHECK_FALSE(chip.standby());
  chip.write(24);  // ignored: the first has not been taken
  CHECK(chip.sample() == 0);  // held for the latch delay
  CHECK_FALSE(chip.load_request());
  chip.take_allophone();
  CHECK(chip.load_request());
  int peak = std::abs(chip.sample());
  CHECK_FALSE(chip.standby());
  int samples = 1;
  for (; samples < 20000 && !chip.standby(); ++samples) {
    peak = std::max(peak, std::abs(chip.sample()));
  }
  CHECK(chip.standby());
  CHECK(samples > 200);
  CHECK(samples < 5000);
  CHECK(peak > 1000);
}

TEST_CASE("CPC speech: the SSA-1 at &FBEE, the Dk'tronics at &FBFE", "[amstradcpc][speech][local]") {
  if (!std::filesystem::exists(sp0256_rom())) {
    SKIP("no SP0256-AL2 ROM (local only)");
  }
  {
    auto m = speech_machine(cores::cpc::Speech::Ssa1);
    CHECK(m->read_port(0xFBEE) == 0xBF);  // idle: SBY high, LRQ ready
    m->write_port(0xFAEE, 6);
    CHECK(m->read_port(0xFBEE) == 0x7F);  // just written: SBY low, LRQ busy
    frames(*m, 1, false);
    CHECK(m->read_port(0xFBEE) == 0x3F);  // taken: LRQ ready, still talking
    for (int i = 0; i < 100 && m->read_port(0xFBEE) != 0xBF; ++i) {
      frames(*m, 1, false);
    }
    CHECK(m->read_port(0xFBEE) == 0xBF);
    CHECK(m->read_port(0xFBFE) == 0xFF);  // not the Dk'tronics' port
  }
  {
    auto m = speech_machine(cores::cpc::Speech::Dktronics);
    CHECK(m->read_port(0xFBFE) == 0x7F);
    m->write_port(0xFBFE, 6);
    CHECK(m->read_port(0xFBFE) == 0xFF);
    frames(*m, 1, false);
    CHECK(m->read_port(0xFBFE) == 0x7F);
    CHECK(m->read_port(0xFBEE) == 0xFF);
  }
}

TEST_CASE("CPC speech: from BASIC, the SSA-1 speaks and reports its status", "[amstradcpc][speech][local]") {
  if (!std::filesystem::exists(sp0256_rom())) {
    SKIP("no SP0256-AL2 ROM (local only)");
  }
  auto s = boot("CPC6128", {{"speech", "Ssa1"}}, {{"ay_volume", "0"}, {"tape_volume", "0"}});
  run(*s, 250);
  int peak = 0;
  type(*s, "out &fbee,6:print inp(&fbee)", false);
  const auto enter = input_of(*s, {"Key RETURN"});
  for (int i = 0; i < 30; ++i) {
    s->run_frame(i < 4 ? enter : s->make_input());
    for (const auto v : s->core().audio().samples) {
      peak = std::max(peak, std::abs(static_cast<int>(v)));
    }
  }
  const auto os = read_file(firmware_dir() / "os6128.rom");
  {
    const auto ram = ram_of(*s);
    INFO(screen_dump(ram, os));
    CHECK(screen_contains(ram, os, "63"));  // talking, ready for the next
  }
  type(*s, "print inp(&fbee)");
  run(*s, 5);
  const auto ram = ram_of(*s);
  INFO(screen_dump(ram, os));
  CHECK(screen_contains(ram, os, "191"));  // standby
  CHECK(peak > 500);
}

TEST_CASE("CPC printer DAC: silent until connected, then it plays what is written", "[amstradcpc][printer]") {
  const std::vector<std::uint8_t> c = {0xF3, 0x01, 0x00, 0xEF, 0x3E, 0x7F, 0xED, 0x79, 0x16, 0x40, 0x15, 0x20,
                                       0xFD, 0x3E, 0xFF, 0xED, 0x79, 0x16, 0x40, 0x15, 0x20, 0xFD, 0x18, 0xE8};
  const auto energy = [&](int volume) {
    auto m = boot_cart(c);
    m->set_ay_volume(0);
    m->set_tape_volume(0);
    m->set_printer_dac_volume(volume);
    std::int64_t e = 0;
    for (int f = 0; f < 4; ++f) {
      m->execute_frame(true);
      for (const auto v : m->end_audio_frame()) {
        e += std::abs(static_cast<int>(v));
      }
    }
    return e;
  };
  CHECK(energy(0) == 0);
  CHECK(energy(80) > 0);
}

// A printer on the Centronics port (the sync setting): PRINT #8 reaches the session's printer sink through the
// firmware's MC PRINT CHAR (the byte with bit 7, the strobe, pulsed high). Without one BUSY stays high and the
// firmware never sends (ESC gives up waiting).
TEST_CASE("CPC printer: PRINT #8 prints to the session's sink", "[amstradcpc][printer]") {
  const auto printed = [](bool fitted) {
    auto s = boot("CPC6128", {{"printer", fitted ? "true" : "false"}});
    CHECK(s->has_printer() == fitted);
    std::string out;
    s->set_printer_sink([&](std::span<const std::uint8_t> bytes) { out.append(bytes.begin(), bytes.end()); });
    run(*s, 150);
    type(*s, "PRINT #8,\"hi\"");
    run(*s, 20);
    if (!fitted) {
      press(*s, {"Key ESC"});
      press(*s, {"Key ESC"});
    }
    return out;
  };
  CHECK(printed(true) == "hi\r\n"); // the typing helper sends lower case; BASIC ends the line with CR LF
  CHECK(printed(false).empty());
}

// Cheetah's Amdrum: a square wave written to &FF80 sounds once it is fitted (any &FFxx: its software leaves the PPI's
// port C in the low byte); the printer port's DAC stays silent.
TEST_CASE("CPC Amdrum: silent until fitted, then it plays what is written at &FFxx", "[amstradcpc][amdrum]") {
  const std::vector<std::uint8_t> c = {0xF3, 0x01, 0x80, 0xFF, 0x3E, 0x00, 0xED, 0x79, 0x16, 0x40, 0x15, 0x20,
                                       0xFD, 0x3E, 0xFF, 0xED, 0x79, 0x16, 0x40, 0x15, 0x20, 0xFD, 0x18, 0xE8};
  const auto energy = [&](int volume) {
    auto m = boot_cart(c);
    m->set_ay_volume(0);
    m->set_tape_volume(0);
    m->set_amdrum_volume(volume);
    std::int64_t e = 0;
    for (int f = 0; f < 4; ++f) {
      m->execute_frame(true);
      for (const auto v : m->end_audio_frame()) {
        e += std::abs(static_cast<int>(v));
      }
    }
    return e;
  };
  CHECK(energy(0) == 0);
  CHECK(energy(80) > 0);
}

namespace {

struct M4Store {
  std::vector<std::shared_ptr<devices::FluxDisk>> disks;
  std::vector<std::vector<std::uint8_t>> images;
};
struct M4Rig {
  std::unique_ptr<cores::cpc::Machine> m;
  std::shared_ptr<M4Store> store;
};

std::optional<M4Rig> m4_rig() {
  const auto rom = local_dir() / "firmware" / "amstradcpc" / "m4rom.bin";
  const auto dsk = local_dir() / "amstradcpc" / "disk" / "PinballDreamsM4.dsk";
  if (!std::filesystem::exists(rom) || !std::filesystem::exists(dsk)) {
    return std::nullopt;
  }
  M4Rig r;
  r.store = std::make_shared<M4Store>();
  auto c = config_for(Model::Cpc6128);
  c.m4_rom = read_file(rom);
  r.store->images.push_back(read_file(dsk));
  r.store->disks.push_back(std::make_shared<devices::FluxDisk>(devices::load_disk_image(r.store->images[0])));
  r.m = std::make_unique<cores::cpc::Machine>(std::move(c));
  auto store = r.store;
  r.m->attach_m4([] { return std::vector<std::string>{"Pinball"}; },
                 [store](int i) { return store->disks[static_cast<std::size_t>(i)]; },
                 [store](int i) { return store->images[static_cast<std::size_t>(i)]; });
  r.m->insert_disk(0, r.store->disks[0]);
  r.m->hard_reset();
  return r;
}

} // namespace

TEST_CASE("CPC M4: the card's sector commands read and write the disc image (local)", "[amstradcpc][m4][local]") {
  auto rig = m4_rig();
  if (!rig) {
    SKIP("no M4 ROM or Pinball Dreams M4 image (local only)");
  }
  auto& m = *rig->m;
  REQUIRE(m.m4() != nullptr);
  frames(m, 300, false);
  // C_WRITESECTOR as the game's hi-score routine sends it: size 0, the command, track, sector ID, drive,
  // 512 bytes, then the kick
  std::vector<std::uint8_t> data(512);
  for (std::size_t i = 0; i < data.size(); ++i) {
    data[i] = static_cast<std::uint8_t>(i * 7);
  }
  std::vector<std::uint8_t> packet = {0, 0x0C, 0x43, 60, 0x93, 0};
  packet.insert(packet.end(), data.begin(), data.end());
  for (const auto b : packet) {
    m.write_port(0xFE00, b);
  }
  m.write_port(0xFC00, 0);
  const int slot = m.m4()->slot();
  m.write_port(0xDF00, static_cast<std::uint8_t>(slot));  // page the M4's ROM in to read its answer
  m.write_port(0x7F00, 0x80);                              // upper ROM on
  CHECK(m.peek(0xE803) == 0);                              // the write succeeded
  for (const auto b : {5, 0x0B, 0x43, 60, 0x93, 0}) {
    m.write_port(0xFE00, static_cast<std::uint8_t>(b));
  }
  m.write_port(0xFC00, 0);
  for (std::size_t i = 0; i < 512; ++i) {
    INFO(i);
    REQUIRE(m.peek(static_cast<std::uint16_t>(0xE804 + i)) == data[i]);
  }
  CHECK(rig->store->disks[0]->has_writes());  // the image itself took the write, as a drive's would
  CHECK(m.m4()->active(m.frame_count));
}

TEST_CASE("CPC M4: it boots and CAT lists the disc it starts in (local)", "[amstradcpc][m4][local]") {
  auto rig = m4_rig();
  if (!rig) {
    SKIP("no M4 ROM or Pinball Dreams M4 image (local only)");
  }
  auto& m = *rig->m;
  frames(m, 300, false);
  const auto os = read_file(firmware_dir() / "os6128.rom");
  INFO(screen_dump(m.ram_, os));
  CHECK(screen_contains(m.ram_, os, "M4 Board"));
}
