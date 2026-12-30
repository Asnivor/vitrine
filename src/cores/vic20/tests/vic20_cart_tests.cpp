// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The VIC-20's banked cartridges (cartridge.h, banked.cpp): each type's registers, RAM, flash and resets on built
// images, through the cartridge's own bus; then VICE's test programs for the Final Expansion 3 (fetest) and the
// UltiMem (banktest) on a booted VIC-20 (local only: the ROMs and VICE's testprogs in tests/data/local).

#include "cores/registry.h"
#include "cores/vic20/cartridge.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::vic20::Cartridge;
using cores::vic20::CartType;

constexpr std::uint8_t kOpen = 0x5A; // the bus as nothing drives it

std::filesystem::path local() { return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local"; }

std::vector<std::uint8_t> read(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// An image whose 8K banks each start with a marker: the bank's number (or'd with `high` in the second half).
std::vector<std::uint8_t> marked(std::size_t size, std::size_t half = 0, std::uint8_t high = 0) {
  std::vector<std::uint8_t> img(size, 0xEA);
  for (std::size_t b = 0; b * 0x2000 < size; ++b) {
    const bool upper = half != 0 && b * 0x2000 >= half;
    img[b * 0x2000] = static_cast<std::uint8_t>((upper ? b - half / 0x2000 : b) | (upper ? high : 0));
  }
  return img;
}

void reset_as_asked(Cartridge& c) {
  if (c.take_reset() != Cartridge::ResetRequest::None) {
    c.reset();
  }
}

} // namespace

TEST_CASE("VIC-20 cartridges: the banked types by size and CRT type", "[vic20][cart]") {
  CHECK(Cartridge::from_image(marked(0x200000), "game.bin").type() == CartType::MegaCart);
  CHECK(Cartridge::from_image(marked(0x200000), "Behr Bonz.bin").type() == CartType::BehrBonz);
  CHECK(Cartridge::from_image(marked(0x400000), "fp.bin").type() == CartType::VicFlashPlugin);
  CHECK(Cartridge::from_image(marked(0x800000), "um.bin").type() == CartType::UltiMem);
  CHECK(Cartridge::from_image(marked(0x80000), "fe3.bin").type() == CartType::FinalExpansion);
  CHECK(Cartridge::from_image(marked(0x80000), "ultimem-512k.bin").type() == CartType::UltiMem);
  // a CRT of type 9 (Write Now): one 8K CHIP packet at $A000
  std::vector<std::uint8_t> crt(0x40, 0);
  std::memcpy(crt.data(), "VIC20 CARTRIDGE ", 16);
  crt[0x13] = 0x40;
  crt[0x17] = 9;
  const std::uint8_t chip[16] = {'C', 'H', 'I', 'P', 0, 0, 0x20, 0x10, 0, 0, 0, 0, 0xA0, 0, 0x20, 0};
  crt.insert(crt.end(), std::begin(chip), std::end(chip));
  auto rom = marked(0x2000);
  rom[0x1800] = 0x77;
  crt.insert(crt.end(), rom.begin(), rom.end());
  auto wn = Cartridge::from_image(crt, "wn.crt");
  CHECK(wn.type() == CartType::WriteNow);
  CHECK(wn.on_bus());
  CHECK(wn.read(0x9800, kOpen, 0) == 0x77); // its next-to-last 1K in I/O 2
  CHECK(wn.read(0xA000, kOpen, 0) == 0);
}

TEST_CASE("VIC-20 cartridges: the Mega-Cart's banks, RAM and battery RAM", "[vic20][cart]") {
  auto c = Cartridge::from_image(marked(0x200000, 0x100000, 0x80), "mega.bin");
  REQUIRE(c.type() == CartType::MegaCart);
  // after the power: the banks $7F (the output-enable flop clear), so the menu's banks
  CHECK(c.read(0x2000, kOpen, 0) == 0x7F);
  CHECK(c.read(0xA000, kOpen, 0) == (0x80 | 0x7F));
  // the registers count after a reset through $9E00 (which toggles the flop)
  c.write(0x9D00, 5, 0); // low bank 5
  c.write(0x9C80, 9, 0); // high bank 9
  c.write(0x9E00, 0, 0);
  CHECK(c.take_reset() == Cartridge::ResetRequest::Cpu);
  c.reset();
  CHECK(c.read(0x4000, kOpen, 0) == 5);
  CHECK(c.read(0xA000, kOpen, 0) == (0x80 | 9));
  // RAM: both banks' bit 7, the high's bit 6 to write
  c.write(0x9D00, 0x80, 0);
  c.write(0x9C80, 0xC0, 0);
  c.write(0x6000, 0x42, 0);
  c.write(0xA010, 0x43, 0);
  CHECK(c.read(0x6000, kOpen, 0) == 0x42);
  CHECK(c.read(0xA010, kOpen, 0) == 0x43);
  // the battery RAM at $0400 and in I/O 2, until $9D80 bit 0 turns it off
  c.write(0x0400, 0x11, 0);
  c.write(0x9810, 0x22, 0);
  CHECK(c.read(0x0400, kOpen, 0) == 0x11);
  CHECK(c.battery_ram()[0x400] == 0x11);
  CHECK(c.battery_ram()[0x1810] == 0x22);
  c.write(0x9D80, 0x01, 0);
  CHECK(c.read(0x0400, kOpen, 0) == kOpen);
  // a button reset: the flop clear again
  c.reset();
  CHECK(c.read(0x2000, kOpen, 0) == 0x7F);
  // the battery RAM back from a file
  std::vector<std::uint8_t> nv(0x2000, 0x33);
  c.load_battery_ram(nv);
  CHECK(c.battery_ram()[5] == 0x33);
}

TEST_CASE("VIC-20 cartridges: the Behr Bonz's bank, written once", "[vic20][cart]") {
  auto c = Cartridge::from_image(marked(0x200000), "behrbonz.bin");
  REQUIRE(c.type() == CartType::BehrBonz);
  CHECK(c.read(0xA000, kOpen, 0) == 0); // bank 0's lower 8K
  CHECK(c.read(0x2000, kOpen, 0) == 1); // ... its upper
  c.write(0x9C00, 3, 0);
  CHECK(c.take_reset() == Cartridge::ResetRequest::Cpu);
  c.reset();
  CHECK(c.read(0x4000, kOpen, 0) == 6);
  CHECK(c.read(0x6000, kOpen, 0) == 7);
  c.write(0x9C00, 9, 0); // (once only)
  CHECK(c.take_reset() == Cartridge::ResetRequest::None);
  CHECK(c.read(0xA000, kOpen, 0) == 6);
  c.power_on();
  CHECK(c.read(0xA000, kOpen, 0) == 0);
}

TEST_CASE("VIC-20 cartridges: the Final Expansion 3's lock, modes and flash", "[vic20][cart]") {
  std::vector<std::uint8_t> img(0x80000, 0xFF);
  img[0x6000] = 0xC1; // flash bank 0's BLK5
  auto c = Cartridge::from_image(img, "fe3.bin");
  REQUIRE(c.type() == CartType::FinalExpansion);
  CHECK(c.read(0xA000, kOpen, 0) == 0xC1);  // the start mode: flash in BLK5
  CHECK(c.read(0x9C02, kOpen, 0) == kOpen); // locked until BLK5 is written
  c.write(0x9C02, 0xA1, 0);
  c.write(0xA000, 0, 0);    // (unlocks)
  c.write(0x9C02, 0xA1, 0); // super RAM, bank 1
  CHECK(c.read(0x9C02, kOpen, 0) == 0xA1);
  // fetest's sequence (VICE's testprogs VIC20/fe3test): RAM banks 1 and 2, then the RAM/ROM mode
  c.write(0xA000, '1', 0);
  c.write(0x9C02, 0xA2, 0);
  c.write(0xA000, '2', 0);
  c.write(0x9C02, 0x60, 0); // RAM/ROM, BLK5 RAM: a write goes to RAM bank 1
  c.write(0xA001, 0x17, 0);
  c.write(0x9C02, 0x70, 0); // RAM/ROM, BLK5 ROM: a write goes to RAM bank 2, a read to flash bank 0
  c.write(0xA000, 0x17, 0);
  CHECK(c.read(0xA000, kOpen, 0) == 0xC1);
  c.write(0x9C02, 0x60, 0);
  CHECK(c.read(0xA000, kOpen, 0) == '1');
  CHECK(c.read(0xA001, kOpen, 0) == 0x17);
  c.write(0x9C02, 0xA2, 0);
  CHECK(c.read(0xA000, kOpen, 0) == 0x17);
  CHECK(c.read(0xA001, kOpen, 0) != 0x17);
  // the flash mode: program a byte into bank 3's BLK5 (unlock at 555 and 2AA of the chip)
  CHECK_FALSE(c.flash_written());
  c.write(0x9C02, 0x20 | 0, 0); // flash mode, bank 0: BLK1 is flash 0x0000-0x1FFF
  c.write(0x2555, 0xAA, 0);
  c.write(0x22AA, 0x55, 0);
  c.write(0x2555, 0xA0, 0);
  c.write(0x9C02, 0x23, 0); // bank 3
  c.write(0xA010, 0x5C, 10);
  (void)c.read(0xA010, kOpen, 100000); // (the program done)
  CHECK(c.read(0xA010, kOpen, 100001) == 0x5C);
  CHECK(c.flash_written());
  CHECK(c.flash_image()[3 * 0x8000 + 0x6010] == 0x5C);
  // a reset: the registers to the start mode, locked
  c.reset();
  CHECK(c.read(0x9C02, kOpen, 0) == kOpen);
}

TEST_CASE("VIC-20 cartridges: the Vic Flash Plugin's registers, RAM and swapped flash lines", "[vic20][cart]") {
  auto c = Cartridge::from_image(marked(0x400000), "vfp.bin");
  REQUIRE(c.type() == CartType::VicFlashPlugin);
  CHECK(c.read(0xA000, kOpen, 0) == 0); // bank 0
  c.write(0x9800, 0x21, 0);             // bank $21
  CHECK(c.read(0xA000, kOpen, 0) == 0x21);
  CHECK(c.read(0x9800, kOpen, 0) == 0x21);
  c.write(0x9801, 0x01, 0);                // A21: bank $121 (and BLK5 writable)
  CHECK(c.read(0xA000, kOpen, 0) == 0x21); // (the marker is the bank's low byte)
  CHECK(c.read(0x9801, kOpen, 0) == 0x01);
  // BLK2 and BLK3 are its RAM always; RAM1-3 with bits 4-3 01
  c.write(0x4000, 0x99, 0);
  CHECK(c.read(0x4000, kOpen, 0) == 0x99);
  CHECK(c.read(0x0400, kOpen, 0) == kOpen);
  c.write(0x9801, 0x08, 0);
  c.write(0x0400, 0x98, 0);
  CHECK(c.read(0x0400, kOpen, 0) == 0x98);
  // the flash's IDs: the unlock at the CPU's 556 and 2A9 (the chip's 555 and 2AA), the device ID at the CPU's 2
  c.write(0x9800, 0, 0);
  c.write(0x9801, 0x00, 0);
  c.write(0xA556, 0xAA, 0);
  c.write(0xA2A9, 0x55, 0);
  c.write(0xA556, 0x90, 0);
  CHECK(c.read(0xA000, kOpen, 0) == 0x01);
  CHECK(c.read(0xA002, kOpen, 0) == 0x41);
  c.write(0xA000, 0xF0, 0);
  CHECK(c.read(0xA000, kOpen, 0) == 0);
  // the registers off (bit 7): they read open and ignore writes until a reset
  c.write(0x9801, 0x80, 0);
  CHECK(c.read(0x9800, kOpen, 0) == kOpen);
  c.reset();
  CHECK(c.read(0x9801, kOpen, 0) == 0x40);
}

TEST_CASE("VIC-20 cartridges: the UltiMem's registers, banks and unlock", "[vic20][cart]") {
  auto c = Cartridge::from_image(marked(0x800000), "ultimem.bin");
  REQUIRE(c.type() == CartType::UltiMem);
  CHECK(c.read(0x9FF3, kOpen, 0) == 0x11); // the 8M board's ID
  CHECK(c.read(0x9FF2, kOpen, 0) == 0x40); // BLK5 flash, the rest off
  CHECK(c.read(0xA000, kOpen, 0) == 0);    // BLK5's bank 0
  CHECK(c.read(0x2000, kOpen, 0) == kOpen);
  // BLK1 RAM at bank 7, BLK5 flash at bank $123
  c.write(0x9FF2, 0x43, 0);
  c.write(0x9FF8, 7, 0);
  c.write(0x9FFE, 0x23, 0);
  c.write(0x9FFF, 0x01, 0);
  c.write(0x2000, 0x66, 0);
  CHECK(c.read(0x2000, kOpen, 0) == 0x66);
  CHECK(c.read(0xA000, kOpen, 0) == 0x23);
  // the registers off; three reads in a row turn them on
  c.write(0x9FF0, 0x80, 0);
  CHECK(c.read(0x9FF2, kOpen, 0) == kOpen);
  (void)c.read(0x9F55, kOpen, 0);
  (void)c.read(0x9FAA, kOpen, 0);
  (void)c.read(0x9F01, kOpen, 0);
  CHECK(c.read(0x9FF2, kOpen, 0) == 0x43);
  // its power cycle keeps the registers; a button reset doesn't
  c.write(0x9FF0, 0x40, 0);
  CHECK(c.take_reset() == Cartridge::ResetRequest::Power);
  c.power_on();
  CHECK(c.read(0x9FF2, kOpen, 0) == 0x43);
  c.reset();
  CHECK(c.read(0x9FF2, kOpen, 0) == 0x40);
}

namespace {

bool have_roms() {
  const auto d = local() / "firmware" / "vic20";
  return std::filesystem::exists(d / "kernal.901486-07.bin") && std::filesystem::exists(d / "basic.901486-01.bin") &&
         std::filesystem::exists(d / "characters.901460-03.bin");
}

std::unique_ptr<host::Session> boot() {
  const auto* f = cores::find_core("vic20");
  static host::FirmwareManager fw(local() / "firmware", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", std::string("VicPal"));
  sync.set("memory", std::string("None"));
  sync.set("drive", std::string("None"));
  emu::SettingsValues settings(f->settings_schema());
  settings.set("signal", std::string("Clean"));
  return std::make_unique<host::Session>(*f, sync, settings, o);
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  emu::RunFlags quiet;
  quiet.render_audio = false;
  quiet.render_video = false;
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle, quiet);
  }
}

std::size_t slot(host::Session& s, const std::string& id) {
  const auto slots = s.core().service<emu::MediaBay>()->slots();
  for (std::size_t i = 0; i < slots.size(); ++i) {
    if (slots[i].id == id) {
      return i;
    }
  }
  FAIL("no slot " << id);
  return 0;
}

std::string screen(host::Session& s) {
  auto* bus = s.core().service<emu::MemoryDomains>()->find("System Bus");
  const auto base = static_cast<std::uint64_t>(bus->peek(0x0288)) << 8;
  std::string out;
  for (int r = 0; r < 23; ++r) {
    for (int x = 0; x < 22; ++x) {
      int c = bus->peek(base + static_cast<std::uint64_t>(r * 22 + x)) & 0x7F;
      out.push_back(static_cast<char>(c < 0x20 ? c + 0x40 : c));
    }
    out.push_back('\n');
  }
  return out;
}

} // namespace

TEST_CASE("VIC-20 cartridges: VICE's fetest on a Final Expansion 3 (local)", "[vic20][cart]") {
  const auto prg = local() / "vic20" / "ref" / "vice-testprogs" / "VIC20" / "fe3test" / "fetest.prg";
  if (!have_roms() || !std::filesystem::exists(prg)) {
    SKIP("The VIC-20 ROMs or VICE's testprogs are not in tests/data/local");
  }
  // A flash whose bank 0 BLK5 says A0CBM (fetest reads "CBM" back through the RAM/ROM mode) and starts a routine
  // that, from the cassette buffer, unlocks the registers (a write to BLK5), sets the RAM 1 mode (the expansion's
  // RAM everywhere, as the FE3's menu gives BASIC with F8) and goes on with the KERNAL's own start past the
  // cartridge check ($FD2F): BASIC at $1201, where fetest is built to run.
  std::vector<std::uint8_t> flash(0x80000, 0xFF);
  const std::uint8_t code[] = {
      0x09, 0xA0, 0x09, 0xA0, 0x41, 0x30, 0xC3, 0xC2, 0xCD, // $A000: the vectors, A0CBM
      0xA2, 0x0F,                                           // $A009: LDX #15
      0xBD, 0x17, 0xA0,                                     //        LDA $A017,X
      0x9D, 0x3C, 0x03,                                     //        STA $033C,X
      0xCA, 0x10, 0xF7,                                     //        DEX, BPL
      0x4C, 0x3C, 0x03,                                     //        JMP $033C
      0x8D, 0x00, 0xA0,                                     // $A017: STA $A000 (unlocks)
      0xA9, 0x80, 0x8D, 0x02, 0x9C,                         //        register A: RAM 1
      0xA9, 0x00, 0x8D, 0x03, 0x9C,                         //        register B: every block on
      0x4C, 0x2F, 0xFD,                                     //        JMP $FD2F
  };
  std::copy(std::begin(code), std::end(code), flash.begin() + 0x6000);
  auto s = boot();
  s->insert_media(slot(*s, "cartridge"), flash, "fe3.bin");
  run(*s, 200);
  INFO(screen(*s));
  REQUIRE(screen(*s).find("READY.") != std::string::npos);
  s->insert_media(slot(*s, "tape"), read(prg), "fetest.prg");
  run(*s, 200);
  auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
  INFO(screen(*s));
  CHECK((bus->peek(0x900F) & 0xFF) == 29); // (26: failed)
}

TEST_CASE("VIC-20 cartridges: VICE's UltiMem banktest (local)", "[vic20][cart]") {
  const auto prg = local() / "vic20" / "ref" / "vice-testprogs" / "VIC20" / "ultimem" / "banktest.prg";
  if (!have_roms() || !std::filesystem::exists(prg)) {
    SKIP("The VIC-20 ROMs or VICE's testprogs are not in tests/data/local");
  }
  auto s = boot();
  s->insert_media(slot(*s, "cartridge"), std::vector<std::uint8_t>(0x800000, 0xFF), "ultimem.bin");
  run(*s, 200);
  REQUIRE(screen(*s).find("READY.") != std::string::npos);
  s->insert_media(slot(*s, "tape"), read(prg), "banktest.prg");
  std::string text;
  for (int i = 0; i < 60 && text.find("OK") == std::string::npos; ++i) {
    run(*s, 100);
    text = screen(*s);
  }
  INFO(text);
  CHECK(text.find("TESTING...") != std::string::npos);
  CHECK(text.find("OK") != std::string::npos);
  CHECK(text.find("MISMATCH") == std::string::npos);
}

TEST_CASE("VIC-20 cartridges: the UltiMem's own menu comes up (local)", "[vic20][cart]") {
  for (const char* image : {"ultimem512k-s.img", "ultimem8m-s.img"}) {
    const auto path = local() / "vic20" / "ultimem" / image;
    if (!have_roms() || !std::filesystem::exists(path)) {
      SKIP("The VIC-20 ROMs or the UltiMem's sample images are not in tests/data/local");
    }
    DYNAMIC_SECTION(image) {
      auto s = boot();
      s->insert_media(slot(*s, "cartridge"), read(path), "ultimem.bin");
      run(*s, 400);
      INFO(screen(*s));
      CHECK(screen(*s).find("READY.") == std::string::npos);
    }
  }
}
