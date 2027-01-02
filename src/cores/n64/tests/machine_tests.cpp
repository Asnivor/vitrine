// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/n64/machine.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <utility>
#include <vector>

namespace vitrine::cores::n64 {
namespace {

constexpr std::uint32_t kSp = 0x04040000;
constexpr std::uint32_t kMi = 0x04300000;
constexpr std::uint32_t kPi = 0x04600000;
constexpr std::uint32_t kSi = 0x04800000;

// Original IPL3. Sign-extend a 32-bit address, construct a 64-bit result
// from the CIC seed and write it uncached before looping in DMEM.
std::array<std::uint8_t, 4096> program() {
  std::array<std::uint8_t, 4096> image{0x80, 0x37, 0x12, 0x40};
  image[0x3e] = 'E';
  constexpr std::uint32_t kCode[]{
      0x3c08a000, // lui t0, $a000
      0x0016483c, // dsll32 t1, s6, 0
      0x0136482d, // daddu t1, t1, s6
      0xfd090100, // sd t1, $100(t0)
      0x1000ffff, // b .
      0x00000000, // nop
  };
  std::size_t offset = 64;
  for (auto op : kCode) {
    for (int shift = 24; shift >= 0; shift -= 8) {
      image[offset++] = static_cast<std::uint8_t>(op >> shift);
    }
  }
  for (std::size_t i = 256; i < image.size(); ++i) {
    image[i] = static_cast<std::uint8_t>(i + 1);
  }
  return image;
}

std::vector<std::byte> save(Machine& machine) {
  std::vector<std::byte> result;
  auto writer = emu::StateArchive::writer(result);
  machine.sync_state(writer);
  return result;
}

TEST_CASE("Nintendo 64 models select TV type and fitted RDRAM independently of ROM byte order", "[n64][models]") {
  const auto* factory = find_core("n64");
  REQUIRE(factory);
  static constexpr struct {
    const char* model;
    char country;
    Region region;
    const char* firmware;
  } models[] = {
      {"us", 'E', Region::Ntsc, "n64.pif.ntsc"}, {"jp", 'J', Region::Ntsc, "n64.pif.ntsc"},
      {"eu", 'Z', Region::Pal, "n64.pif.pal"}, {"au", 'U', Region::Pal, "n64.pif.pal"},
      {"br", 'B', Region::Mpal, ""},
  };
  for (const auto& model : models) {
    CAPTURE(model.model);
    auto image = program();
    image[0x3e] = model.country;
    image[0x4c] = 0xad; // sw s4,0x100(t0) records IPL2's TV type
    image[0x4d] = 0x14;
    for (unsigned mask : {0u, 1u, 3u}) {
      std::vector<std::uint8_t> bytes(image.size());
      for (std::size_t i = 0; i < image.size(); ++i) {
        bytes[i ^ mask] = image[i];
      }
      Cartridge cartridge;
      REQUIRE(cartridge.load(bytes));
      CHECK(cartridge.region() == model.region);
      for (bool expansion : {false, true}) {
        CAPTURE(mask, expansion);
        emu::SettingsValues sync(factory->sync_schema()), settings(factory->settings_schema());
        sync.set("model", std::string(model.model));
        sync.set("expansion_pak", expansion);
        std::string requested;
        host::SessionOptions options;
        options.firmware = [&](std::string_view id) {
          requested = id;
          return std::nullopt;
        };
        host::Session session(*factory, sync, settings, options);
        session.insert_media(0, bytes, "model.bin");
        session.run_frame(session.make_input());
        CHECK(requested == model.firmware);
        auto* domains = session.core().service<emu::MemoryDomains>();
        REQUIRE(domains);
        auto* ram = domains->main_memory();
        auto* hidden = domains->find("Hidden bits");
        REQUIRE(ram);
        REQUIRE(hidden);
        CHECK(ram->size() == (expansion ? 0x800000 : 0x400000));
        CHECK(hidden->size() == ram->size() / 8);
        CHECK(ram->peek(0x103) == static_cast<unsigned>(model.region));
      }
    }
  }
}

TEST_CASE("Nintendo 64 test cartridge reports processor results", "[n64]") {
  Cartridge cartridge;
  REQUIRE(cartridge.load(testing::read_file(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms/n64/n64.z64")));
  auto machine = std::make_unique<Machine>();
  std::vector<std::byte> reference;
  for (bool compile : {false, true}) {
    machine->use_recompiler(compile);
    machine->power(cartridge, true);
    machine->run(10000);
    CAPTURE(compile, machine->cpu().pc());
    CHECK(machine->read(0x1000, 8) == 0x3f0000003full);
    CHECK(machine->read(0x1008, 4) == 4);
    CHECK(machine->read(0x100c, 4) == 3);
    CHECK(machine->read(0x1010, 4) == 0x12345678);
    CHECK(machine->read(0x1014, 4) == 0x12345678);
    CHECK(machine->read(0x1018, 4) == 0x20);
    CHECK(machine->read(0x101c, 4) == 0x4e363421);
    if (!compile) {
      reference = save(*machine);
    } else {
      CHECK(save(*machine) == reference);
    }
  }
}

TEST_CASE("Nintendo 64 cartridge replays across CPU settings without firmware", "[n64]") {
  const auto* factory = find_core("n64");
  REQUIRE(factory);
  emu::SettingsValues sync(factory->sync_schema());
  emu::SettingsValues settings(factory->settings_schema());
  CHECK(settings.get_bool("recompiler"));
  CHECK(sync.get_bool("expansion_pak"));
  host::Session session(*factory, sync, settings);
  session.insert_media(0, testing::read_file(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms/n64/n64.z64"),
                       "n64.z64");
  auto* domains = session.core().service<emu::MemoryDomains>();
  REQUIRE(domains);
  auto* ram = domains->main_memory();
  REQUIRE(ram);
  CHECK(ram->size() == 0x800000);
  CHECK(ram->endian() == emu::Endian::Big);
  const auto start = session.save_state();
  const auto input = session.make_input();
  const auto run = [&] {
    // Fetching the fill loop from uncached DMEM takes more than one field.
    session.run_frame(input);
    session.run_frame(input);
    session.run_frame(input); // allow the VI to finish scanning the picture
    CHECK(ram->peek(0x101c) == 'N');
    CHECK(ram->peek(0x1020) == 0x7f);
    CHECK(ram->peek(0x1021) == 0xff);
    CHECK(ram->peek(0x1022) == 0x80);
    CHECK(ram->peek(0x1023) == 0);
    CHECK(ram->peek(0x1027) == 0x20);
    const auto view = session.core().video();
    REQUIRE(view.width == 640);
    REQUIRE(view.height == 240);
    CHECK(view.pixels[88 * view.pitch + 96] == 0xfff80000);
    CHECK(view.pixels[88 * view.pitch + 256] == 0xff00f8f8);
    CHECK(view.pixels[88 * view.pitch + 416] == 0xfff80000);
    constexpr std::array<std::uint32_t, 8> kBars{
        0xfff8f8f8, 0xfff8f800, 0xff00f8f8, 0xff00f800, 0xfff800f8, 0xfff80000, 0xff0000f8, 0xff000000};
    for (int row : {0, 239}) {
      for (int x = 0; x < view.width; x += 2) {
        CHECK(view.pixels[row * view.pitch + x] == kBars[static_cast<std::size_t>(x / 80)]);
      }
      CHECK(view.pixels[row * view.pitch + 79] == 0xfff8f87c);
    }
  };
  run();
  const auto expected = session.save_state();
  session.load_state(start);
  settings.set("recompiler", false);
  session.put_settings(settings);
  run();
  CHECK(session.save_state() == expected);
  // Load an actively playing FIFO with a different CPU mode. The synth's
  // history and fractional AI clock must produce the same next field.
  session.run_frame(input);
  const auto audio = session.core().audio();
  // 48,000 samples a second, and 59.83 fields
  CHECK(std::abs(session.core().refresh_rate().to_double() - 59.826) < 0.01);
  REQUIRE(audio.frames() >= 801);
  REQUIRE(audio.frames() <= 803);
  const std::vector<std::int16_t> samples(audio.samples.begin(), audio.samples.end());
  CHECK(*std::max_element(samples.begin(), samples.end()) > 4096);
  CHECK(*std::min_element(samples.begin(), samples.end()) < -4096);
  session.load_state(expected);
  settings.set("recompiler", true);
  session.put_settings(settings);
  session.run_frame(input);
  CHECK(std::ranges::equal(samples, session.core().audio().samples));
}

TEST_CASE("Nintendo 64 VI blanks horizontal output, filters coverage and retains the other field", "[n64][vi]") {
  auto video = std::make_unique<Video>();
  video->power(false);
  std::array<std::uint8_t, 48> ram{};
  std::array<std::uint8_t, 6> hidden{};
  ram.fill(255);
  hidden.fill(255);
  std::array<std::uint32_t, 16> vi{};
  vi[0] = 0x302;
  vi[1] = 16;
  vi[2] = 8;
  vi[6] = 525;
  vi[10] = 0x00230203;
  vi[12] = vi[13] = 1024;
  const auto scan = [&](unsigned field) {
    vi[4] = 34 + field;
    video->line(vi, ram, hidden);
    vi[4] = 512 + field;
    video->line(vi, ram, hidden);
  };
  scan(0);
  CHECK(video->view().pixels[2] == 0xff000000);
  vi[9] = 0x006c0074;
  scan(0);
  CHECK(video->view().pixels[2] == 0xfff8f8f8);
  CHECK(video->view().pixels[8] == 0xff000000);
  vi[0] = 2;
  ram[20] = ram[21] = 0;
  hidden[2] &= 0xcf;
  scan(0);
  CHECK(video->view().pixels[2] == 0xffd9d9d9);
  vi[0] = 0x342;
  scan(0);
  CHECK(video->view().height == 480);
  ram[20] = 0xf8;
  scan(1);
  CHECK(video->view().pixels[2] == 0xff000000);
  CHECK(video->view().pixels[642] == 0xfff80000);
  vi[0] |= 8;
  scan(1);
  CHECK(video->view().pixels[642] == 0xfffa0000);
}

TEST_CASE("Nintendo 64 AI queue interrupts on start and carries across an 8 KiB boundary", "[n64][ai]") {
  Cartridge cartridge;
  REQUIRE(cartridge.load(program()));
  auto machine = std::make_unique<Machine>();
  machine->power(cartridge, true);
  devices::StereoSynth synth;
  synth.set_rates(93750000, 48000);
  machine->begin_audio(synth, 0);
  constexpr std::uint32_t kAi = 0x04500000;
  for (unsigned offset = 0; offset < 256; offset += 4) {
    machine->write(0x6000 + offset, 4, 0x2000e000);
  }
  machine->write(kAi + 16, 4, 1520);
  machine->write(kAi + 20, 4, 15);
  machine->write(kAi + 8, 4, 1);
  machine->write(kAi, 4, 0x1fff);
  machine->write(kAi + 4, 4, 15);
  CHECK(machine->peek(kAi) == 8);
  CHECK((machine->peek(kMi + 8) & 4) == 4);
  machine->write(kAi + 12, 4, 0);
  machine->write(kAi, 4, 0x4000);
  machine->write(kAi + 4, 4, 256);
  machine->write(kAi + 4, 4, 32); // queue full
  CHECK((machine->peek(kMi + 8) & 4) == 0);
  CHECK((machine->peek(kAi + 12) & 0xc2000001) == 0xc2000001);
  machine->run(4000);
  CHECK(machine->peek(kAi + 4) == 4);
  machine->run(7000);
  CHECK(machine->peek(kAi + 4) == 256);
  CHECK((machine->peek(kMi + 8) & 4) == 4);
  machine->write(kAi + 12, 4, 0);
  machine->run(250000);
  CHECK((machine->peek(kMi + 8) & 4) == 0);
  CHECK((machine->peek(kAi + 12) & 0xc2000001) == 0x02000000);
  const auto samples = synth.end_frame(250000);
  REQUIRE(samples.size() >= 128);
  CHECK(samples[100] > 4096);
  CHECK(samples[101] < -4096);
}

TEST_CASE("Nintendo 64 starts unknown IPL3 in all copier orders", "[n64]") {
  const auto image = program();
  Cartridge cartridge;
  REQUIRE_FALSE(cartridge.load({}));
  REQUIRE_FALSE(cartridge.load(std::span(image).first(4095)));
  auto machine = std::make_unique<Machine>();
  std::vector<std::byte> reference;
  for (std::size_t mask : {0u, 1u, 3u}) {
    auto copy = image;
    for (std::size_t i = 0; i < image.size(); ++i) {
      copy[i] = image[i ^ mask];
    }
    REQUIRE(cartridge.load(copy));
    REQUIRE(std::ranges::equal(cartridge.bytes(), image));
    for (bool compile : {false, true}) {
      CAPTURE(mask, compile);
      machine->use_recompiler(compile);
      machine->power(cartridge, false);
      machine->run(1000);
      CHECK(machine->read(0x100, 8) == 0x3f0000003full);
      machine->write(0x400000, 4, 123);
      CHECK(machine->read(0x400000, 4) == 0);
      if (reference.empty()) {
        reference = save(*machine);
      } else {
        CHECK(save(*machine) == reference);
      }
    }
  }
}

TEST_CASE("Nintendo 64 MI repeat wraps inside the row and clears on the first write", "[n64]") {
  Cartridge cartridge;
  REQUIRE(cartridge.load(program()));
  auto machine = std::make_unique<Machine>();
  machine->power(cartridge, false);
  machine->write(kMi, 4, 0x10a); // 11 bytes from the aligned doubleword
  machine->write(0x7fa, 2, 0x12345678);
  CHECK(machine->read(0x7f8, 8) == 0x0000567812345678ull);
  CHECK(machine->read(0, 4) == 0x12345600);
  CHECK(machine->read(0x800, 4) == 0);
  CHECK(machine->read(kMi, 4) == 10);
  machine->write(0x800, 4, 0xffffffff);
  CHECK(machine->read(0x804, 4) == 0);
}

TEST_CASE("Nintendo 64 PI direct reads select halfwords and expose the posted write", "[n64]") {
  Cartridge cartridge;
  REQUIRE(cartridge.load(program()));
  auto machine = std::make_unique<Machine>();
  machine->power(cartridge, false);
  constexpr std::uint32_t kRom = 0x10000100;
  CHECK(machine->read(kRom + 2, 2) == 0x0506);
  CHECK(machine->read(kRom + 3, 1) == 6);
  CHECK(machine->read(kPi + 4, 4) == kRom + 6);
  CHECK(machine->read(kPi + 8, 4) == 0x7f);
  CHECK(machine->read(kPi + 12, 4) == 0x7f);
  CHECK((machine->cpu().system(17) & 0xffffffff) == 0xffffffff);
  machine->write(kRom + 1, 1, 0x56ba);
  CHECK((machine->read(kPi + 16, 4) & 2) != 0);
  machine->write(kRom, 4, 0xffffffff);
  CHECK(machine->read(kRom + 4, 4) == 0x56ba0000);
  CHECK(machine->read(kRom, 4) == 0x01020304);
  CHECK((machine->read(kPi + 16, 4) & 2) == 0);
  machine->write(kRom, 8, 0x123456789abcdef0ull);
  const auto pending = save(*machine);
  machine->run(machine->cpu().clocks() + 500);
  CHECK(machine->read(kRom, 4) == 0x01020304);
  auto reader = emu::StateArchive::reader(pending);
  machine->sync_state(reader);
  CHECK(machine->read(kRom, 4) == 0x12345678);
}

TEST_CASE("Nintendo 64 PI echoes the address when the disk bus is empty", "[n64][pi]") {
  Cartridge cartridge;
  REQUIRE(cartridge.load(program()));
  auto machine = std::make_unique<Machine>();
  machine->power(cartridge, false);
  CHECK(machine->read(0x05000508, 4) == 0x05080508);
  CHECK(machine->read(0x06001236, 2) == 0x1236);
  machine->write(0x05000508, 4, 0x12345678);
  CHECK(machine->read(0x05000508, 4) == 0x12345678);
  CHECK(machine->read(0x05000508, 4) == 0x05080508);
  machine->write(kPi + 44, 4, 6); // 256-byte pages in domain 2
  machine->write(kPi, 4, 0x400);
  machine->write(kPi + 4, 4, 0x05000510);
  machine->write(kPi + 12, 4, 255);
  machine->run(machine->cpu().clocks() + 5000);
  CHECK(machine->read(0x400, 4) == 0x05100510);
  CHECK(machine->read(0x480, 4) == 0x05100510);
  CHECK(machine->read(0x4f0, 4) == 0x06000600);
}

TEST_CASE("Nintendo 64 PI masks the first block and restores a pending DMA", "[n64]") {
  Cartridge cartridge;
  REQUIRE(cartridge.load(program()));
  auto machine = std::make_unique<Machine>();
  for (bool compile : {false, true}) {
    CAPTURE(compile);
    machine->use_recompiler(compile);
    machine->power(cartridge, true);
    machine->write(kMi + 12, 4, 0x200); // enable PI interrupt
    machine->write(kPi, 4, 0x400006);
    machine->write(kPi + 4, 4, 0x10000100);
    machine->write(kPi + 12, 4, 128); // 122 + 7 bytes
    REQUIRE((machine->read(kPi + 16, 4) & 1) != 0);
    machine->run(2250); // first block complete, second halfword burst pending
    CHECK(machine->read(0x400006, 2) == 0x0102);
    CHECK(machine->read(0x40007a, 2) == 0); // six-byte hole
    REQUIRE((machine->read(kPi + 16, 4) & 1) != 0);
    const auto middle = save(*machine);
    machine->run(6000);
    CHECK(machine->read(0x400080, 8) == 0x7b7c7d7e7f808182ull);
    CHECK((machine->cpu().system(13) & 0x400) != 0);
    machine->write(kPi + 16, 4, 2);
    CHECK((machine->cpu().system(13) & 0x400) == 0);
    const auto end = save(*machine);
    auto reader = emu::StateArchive::reader(middle);
    machine->sync_state(reader);
    machine->run(6000);
    machine->read(0x400080, 8);
    machine->write(kPi + 16, 4, 2);
    CHECK(save(*machine) == end);
  }
}

TEST_CASE("Nintendo 64 RSP single steps through a delay slot and interrupts on BREAK", "[n64][rsp]") {
  Cartridge cartridge;
  REQUIRE(cartridge.load(program()));
  auto machine = std::make_unique<Machine>();
  for (bool compile : {false, true}) {
    machine->use_recompiler(compile);
    machine->power(cartridge, false);
    constexpr std::uint32_t kImem = 0x04001000;
    machine->write(kImem, 4, 0x10000002);      // b 12
    machine->write(kImem + 4, 4, 0x24010037);  // addiu r1, r0, 55
    machine->write(kImem + 8, 4, 0x24010063);
    machine->write(kImem + 12, 4, 0xac010300); // sw r1, 0x300(r0)
    machine->write(kImem + 16, 4, 13);
    machine->write(kSp + 16, 4, 0x141); // clear HALT, single step, interrupt on break
    machine->run(200);
    CHECK(machine->peek(kSp + 16) == 0x61);
    CHECK(machine->peek(0x04080000) == 4);
    const auto middle = save(*machine);
    const auto resume = [&] {
      machine->write(kSp + 16, 4, 0x21);
      machine->run(500);
      CHECK(machine->peek(0x04000300) == 55);
      CHECK(machine->peek(0x04080000) == 20);
      CHECK(machine->peek(kSp + 16) == 0x43);
      CHECK((machine->peek(kMi + 8) & 1) == 1);
    };
    resume();
    const auto end = save(*machine);
    machine->write(kImem + 4, 4, 0);
    auto reader = emu::StateArchive::reader(middle);
    machine->sync_state(reader);
    resume();
    CHECK(save(*machine) == end);
  }
}

TEST_CASE("Nintendo 64 SP semaphore peeks, bank wrap and SI round trip", "[n64]") {
  Cartridge cartridge;
  REQUIRE(cartridge.load(program()));
  auto machine = std::make_unique<Machine>();
  machine->power(cartridge, false);
  std::array<std::uint32_t, 8> line{};
  REQUIRE(machine->peek_line(kSp, line));
  CHECK(machine->read(kSp + 28, 4) == 0);
  CHECK(machine->read(kSp + 28, 4) == 1);
  machine->write(kSp + 28, 4, 0);
  CHECK(machine->read(kSp + 28, 4) == 0);
  machine->write(0x408, 4, 0x12345678);
  machine->write(kSp, 4, 0x1ff8);
  machine->write(kSp + 4, 4, 0x400);
  machine->write(kSp + 8, 4, 15);
  machine->run(1000);
  CHECK(machine->read(0x04001000, 4) == 0x12345678);
  machine->write(kSi, 4, 0x400);
  machine->write(kSi + 16, 4, 0x1fc007c0);
  machine->run(8000);
  REQUIRE(machine->read(kSi + 24, 4) == 0x1000);
  machine->write(kSi + 24, 4, 0);
  machine->write(kSi, 4, 0x500);
  machine->write(kSi + 4, 4, 0x1fc007c0);
  machine->run(16000);
  CHECK(machine->read(0x508, 4) == 0x12345678);
}

TEST_CASE("Nintendo 64 cartridge clock respects write protection and leap day", "[n64][rtc]") {
  auto image = program();
  image[0x3b] = 'N';
  image[0x3c] = 'A';
  image[0x3d] = 'F';
  Cartridge cartridge;
  REQUIRE(cartridge.load(image));
  auto machine = std::make_unique<Machine>();
  machine->power(cartridge, false);
  REQUIRE(machine->flash().size() == 131072);
  REQUIRE(machine->rtc().size() == 24);
  auto exchange = [&](std::uint32_t request, std::uint64_t data = 0) {
    const auto start = machine->cpu().clocks();
    machine->write(0x400, 4, 0);
    machine->write(0x404, 4, request);
    machine->write(0x408, 8, data);
    machine->write(0x410, 4, 0xfffe0000);
    machine->write(0x43c, 4, 1);
    machine->write(kSi, 4, 0x400);
    machine->write(kSi + 16, 4, 0x1fc007c0);
    machine->run(start + 8000);
    machine->write(kSi, 4, 0x500);
    machine->write(kSi + 4, 4, 0x1fc007c0);
    machine->run(start + 16000);
  };
  exchange(0x01030600);
  CHECK(machine->read(0x508, 2) == 0x1000);
  constexpr auto midnight = 0x5959a32801020001ULL;
  exchange(0x0a010802, midnight);
  exchange(0x02090702);
  CHECK(machine->read(0x508, 8) == 0x0000800106010001ULL);
  exchange(0x0a010800, 0x0004000000000000ULL);
  CHECK(machine->read(0x510, 1) == 0x80);
  exchange(0x0a010802, midnight);
  machine->run(94000000);
  exchange(0x02090706);
  CHECK(machine->read(0x508, 8) == midnight);
  CHECK(machine->read(0x510, 1) == 0x80);
  exchange(0x0a010800, 0x0300000000000000ULL);
  machine->run(188000000);
  exchange(0x02090702);
  CHECK(machine->read(0x508, 8) == 0x0000802902020001ULL);
  CHECK(machine->read(0x510, 1) == 0);
}

TEST_CASE("Nintendo 64 replays the cartridge clock and keeps it with FlashRAM", "[n64][rtc]") {
  const auto* factory = find_core("n64");
  REQUIRE(factory);
  auto image = program();
  image[0x3b] = 'N';
  image[0x3c] = 'A';
  image[0x3d] = 'F';
  emu::SettingsValues sync(factory->sync_schema()), settings(factory->settings_schema());
  sync.set("model", std::string("jp"));
  std::vector<std::uint8_t> saved;
  for (bool compile : {true, false}) {
    CAPTURE(compile);
    settings.set("recompiler", compile);
    host::Session session(*factory, sync, settings);
    session.insert_media(0, {image.begin(), image.end()}, "clock.z64");
    auto* domains = session.core().service<emu::MemoryDomains>();
    auto* battery = session.core().service<emu::SaveRam>();
    REQUIRE(domains);
    REQUIRE(battery);
    auto* clock = domains->find("Cartridge RTC");
    auto* flash = domains->find("FlashRAM");
    REQUIRE(clock);
    REQUIRE(flash);
    const auto input = session.make_input();
    for (unsigned field = 0; field < 59; ++field) {
      session.run_frame(input);
    }
    CHECK(clock->peek(16) == 0);
    const auto state = session.save_state();
    flash->poke(111, 0x42);
    session.run_frame(input);
    CHECK(clock->peek(16) == 1);
    const auto bytes = battery->save_ram();
    session.load_state(state);
    CHECK(clock->peek(16) == 0);
    CHECK(flash->peek(111) == 0xff);
    flash->poke(111, 0x42);
    session.run_frame(input);
    CHECK((battery->save_ram() == bytes));
    if (compile) {
      saved = bytes;
    } else {
      CHECK((bytes == saved));
    }
  }
  host::Session restored(*factory, sync, settings);
  restored.insert_media(0, {image.begin(), image.end()}, "clock.z64");
  auto* battery = restored.core().service<emu::SaveRam>();
  REQUIRE(battery);
  battery->load_save_ram(saved);
  CHECK((battery->save_ram() == saved));
  auto* domains = restored.core().service<emu::MemoryDomains>();
  REQUIRE(domains);
  auto* clock = domains->find("Cartridge RTC");
  auto* flash = domains->find("FlashRAM");
  REQUIRE(clock);
  REQUIRE(flash);
  CHECK(clock->peek(16) == 1);
  CHECK(flash->peek(111) == 0x42);
}

TEST_CASE("Nintendo 64 MX29L1100 delays the first status halfword across PI transfers", "[n64][flashram]") {
  auto image = program();
  image[0x3b] = 'N';
  image[0x3c] = 'P';
  image[0x3d] = 'F';
  Cartridge cartridge;
  REQUIRE(cartridge.load(image));
  auto machine = std::make_unique<Machine>();
  machine->power(cartridge, false);
  constexpr unsigned base = 0x08000000;
  auto transfer = [&](unsigned offset, unsigned length, bool to_ram) {
    machine->write(kPi, 4, 0x400);
    machine->write(kPi + 4, 4, base + offset);
    machine->write(kPi + (to_ram ? 12 : 8), 4, length - 1);
    machine->run(machine->cpu().clocks() + 5000);
    machine->write(kPi + 16, 4, 2);
  };
  auto command = [&](unsigned value) {
    machine->write(0x400, 4, value);
    transfer(0x10000, 4, false);
  };
  machine->write(kPi + 44, 4, 15);
  machine->write(0x400, 4, 0xe1000000);
  transfer(0x10000, 2, false);
  CHECK(machine->read(base, 4) == 0xffffffff);
  command(0xe1000000);
  CHECK(machine->read(base, 4) == 0x11118001);
  command(0xd2000000);
  const auto state = save(*machine);
  std::array<std::uint32_t, 2> line{};
  REQUIRE(machine->peek_line(base, line));
  CHECK(line[0] == 0x1111008c);
  CHECK(line[1] == 0x008c008c);
  CHECK(machine->read(base, 4) == 0x1111008c);
  CHECK(machine->read(base, 4) == 0x008c008c);

  auto reader = emu::StateArchive::reader(state);
  machine->sync_state(reader);
  transfer(0, 8, true);
  CHECK(machine->read(0x400, 8) == 0x1111008c008c008cULL);
  CHECK(machine->read(base, 4) == 0x008c008c);
  command(0xf0000000);
  machine->flash()[8] = 0xab;
  machine->flash()[9] = 0xcd;
  command(0xd2000000);
  REQUIRE(machine->read_line(base + 4, line));
  CHECK(line[0] == 0xabcd008c);
  CHECK(line[1] == 0x008c008c);
  CHECK(machine->read(base, 4) == 0x008c008c);
  command(0xe1000000);
  command(0xd2000000);
  command(0xd2000000);
  CHECK(machine->read(base, 4) == 0x008c008c);
}

TEST_CASE("Nintendo 64 MX29L1100 FlashRAM indexes bursts by word", "[n64][flashram]") {
  auto image = program();
  image[0x3b] = 'N';
  image[0x3c] = 'P';
  image[0x3d] = 'F';
  Cartridge cartridge;
  REQUIRE(cartridge.load(image));
  auto machine = std::make_unique<Machine>();
  machine->power(cartridge, true);
  REQUIRE(machine->flash().size() == 131072);
  constexpr unsigned base = 0x08000000;
  auto advance = [&](unsigned cycles) { machine->run(machine->cpu().clocks() + cycles); };
  auto command = [&](unsigned value) {
    machine->write(base + 0x10000, 4, value);
    advance(1000);
  };
  auto read = [&](unsigned offset, unsigned count) {
    machine->write(kPi, 4, 0x400);
    machine->write(kPi + 4, 4, base + offset);
    machine->write(kPi + 12, 4, count - 1);
    advance(5000);
    machine->write(kPi + 16, 4, 2);
  };
  machine->write(kPi + 44, 4, 15);
  command(0xe1000000);
  read(0, 8);
  CHECK(machine->read(0x400, 8) == 0x1111800100c2001eULL);
  read(0x11234, 8);
  CHECK(machine->read(0x400, 8) == 0x1111800100c2001eULL);
  CHECK(machine->read(base, 4) == 0x11118001);
  command(0xd2000000);
  read(0x11234, 8);
  CHECK(machine->read(0x400, 8) == 0x1234123412341234ULL);
  CHECK(machine->read(base + 8, 4) == 0x00080008);
  command(0xe1000000);
  CHECK(machine->read(base, 4) == 0x11118001);
  command(0xb4000000);
  machine->write(base, 4, 0x0f0f0f0f);
  advance(1000);
  machine->write(base, 4, 0x12345678);
  advance(1000);
  command(0xa5000100);
  advance(30000);
  CHECK(machine->read(base, 4) == 0x1234000d);
  CHECK(machine->read(base, 4) == 0x000d000d);
  CHECK(machine->flash()[0x8000] == 0xff);
  advance(300000);
  CHECK(machine->read(base, 4) == 0x008c008c);
  command(0xf0000000);
  CHECK(machine->read(base + 0x4000, 4) == 0x12345678);
  machine->flash()[0x8080] = 0x94;
  machine->flash()[0x8100] = 0x52;
  read(0x4000, 256);
  CHECK(machine->read(0x400, 4) == 0x12345678);
  CHECK(machine->read(0x480, 1) == 0x94);
  machine->write(kPi + 44, 4, 5);
  read(0x4000, 256);
  CHECK(machine->read(0x480, 1) == 0x52);
  machine->write(kPi + 44, 4, 15);
  read(0x7ffc, 16);
  CHECK(machine->read(0x408, 4) == 0x12345678);
  command(0x4b000100);
  command(0x78000000);
  advance(8000000);
  CHECK(machine->flash()[0x8000] == 0xff);
}

TEST_CASE("Nintendo 64 FlashRAM programs a page and erases selected sectors", "[n64][flashram]") {
  auto image = program();
  image[0x3b] = 'N';
  image[0x3c] = 'E';
  image[0x3d] = 'D';
  image[0x3f] = 0x50;
  Cartridge cartridge;
  REQUIRE(cartridge.load(image));
  auto machine = std::make_unique<Machine>();
  machine->power(cartridge, false);
  REQUIRE(machine->flash().size() == 131072);
  constexpr unsigned base = 0x08000000;
  auto advance = [&](unsigned clocks) { machine->run(machine->cpu().clocks() + clocks); };
  auto command = [&](unsigned value) {
    machine->write(base + 0x10000, 4, value);
    advance(2000);
  };
  auto dma = [&](bool to_ram) {
    machine->write(kPi, 4, 0x400);
    machine->write(kPi + 4, 4, base);
    machine->write(kPi + (to_ram ? 12 : 8), 4, 7);
    advance(5000);
    machine->write(kPi + 16, 4, 2);
  };
  machine->write(kPi + 44, 4, 15); // one burst for both words of the ID
  command(0xe1000000);
  CHECK(machine->read(base + 4, 4) == 0x11118001);
  dma(true);
  CHECK(machine->read(0x400, 8) == 0x11118001003200f1ULL);
  std::array<std::uint32_t, 1> peek{};
  REQUIRE(machine->peek_line(base + 0x11234, peek));
  CHECK(peek[0] == 0x12341234);
  CHECK(machine->read(base, 4) == 0x11118001);
  CHECK(machine->read(base + 0x11234, 4) == 0x12341234);
  CHECK(machine->read(base + 4, 4) == 0x00040004);
  dma(true);
  CHECK(machine->read(0x400, 8) == 0);
  command(0xe1000000);
  CHECK(machine->read(base, 4) == 0x11118001);
  command(0xd2000000);
  REQUIRE(machine->read_line(base + 0x11234, peek));
  CHECK(machine->read(base + 8, 4) == 0x00080008);
  command(0xb4000000);
  machine->write(0x400, 8, 0x0123456789abcdefULL);
  dma(false);
  command(0xa50003ff);
  CHECK(machine->read(base, 4) == 0x00010001);
  CHECK(machine->flash()[0x1ff80] == 0xff);
  const auto state = save(*machine);
  for (bool replay : {false, true}) {
    if (replay) {
      auto reader = emu::StateArchive::reader(state);
      machine->sync_state(reader);
    }
    advance(30000);
    CHECK(machine->read(base, 4) == 0x00840084);
    machine->write(base, 4, 0);
    advance(2000);
    CHECK(machine->read(base, 4) == 0x00800080);
    command(0xf0000000);
    CHECK(machine->read(base + 0x1ff80, 8) == 0x0123456789abcdefULL);
    CHECK(machine->read(base + 0x1ff88, 4) == 0xffffffff);
  }
  machine->flash()[0x1bfff] = 1;
  command(0x4b000380);
  command(0x78000000);
  CHECK(machine->read(base, 4) == 0x00020002);
  advance(26250000);
  CHECK(machine->read(base, 4) == 0x00880088);
  CHECK(machine->flash()[0x1ff80] == 0xff);
  CHECK(machine->flash()[0x1bfff] == 1);
  command(0x3c000000);
  command(0x78000000);
  advance(28125000);
  CHECK(machine->flash()[0x1bfff] == 0xff);
}

TEST_CASE("Nintendo 64 SRAM banks share PI writes and DMA", "[n64][sram]") {
  const auto type = GENERATE(3, 4, 6);
  const unsigned banks = type == 3 ? 1 : type == 4 ? 3 : 4;
  auto image = program();
  image[0x3b] = 'N';
  image[0x3c] = 'E';
  image[0x3d] = 'D';
  image[0x3f] = static_cast<std::uint8_t>(type << 4);
  Cartridge cartridge;
  REQUIRE(cartridge.load(image));
  auto machine = std::make_unique<Machine>();
  machine->power(cartridge, false);
  REQUIRE(machine->sram().size() == banks * 32768);
  constexpr unsigned base = 0x08000000;
  const auto last = base + (banks - 1) * 0x40000;
  machine->write(last, 4, 0x12345678);
  CHECK(machine->sram()[(banks - 1) * 32768] == 0);
  machine->run(2000);
  CHECK(machine->read(last + 0x8000, 4) == 0x12345678);
  if (banks > 1) {
    machine->write(last + 0x40000, 4, 0xffffffff);
    machine->run(4000);
    CHECK(machine->read(base, 4) == 0);
  }
  auto dma = [&](bool to_ram, unsigned address) {
    machine->write(kPi, 4, address);
    machine->write(kPi + 4, 4, last);
    machine->write(kPi + (to_ram ? 12 : 8), 4, 7);
    machine->run(machine->cpu().clocks() + 5000);
    CHECK((machine->read(kPi + 16, 4) & 1) == 0);
    machine->write(kPi + 16, 4, 2);
  };
  machine->write(0x400, 8, 0xfedcba9876543210ULL);
  dma(false, 0x400);
  const auto state = save(*machine);
  machine->sram().subspan((banks - 1) * 32768)[0] = 0;
  auto reader = emu::StateArchive::reader(state);
  machine->sync_state(reader);
  dma(true, 0x500);
  CHECK(machine->read(0x500, 8) == 0xfedcba9876543210ULL);
}

TEST_CASE("Nintendo 64 EEPROM block writes stay busy and replay from the latch", "[n64][eeprom]") {
  const auto size = GENERATE(512u, 2048u);
  auto image = program();
  image[0x3b] = 'N';
  image[0x3c] = 'E';
  image[0x3d] = 'D';
  image[0x3f] = size == 512 ? 0x10 : 0x20;
  Cartridge cartridge;
  REQUIRE(cartridge.load(image));
  auto machine = std::make_unique<Machine>();
  machine->power(cartridge, false);
  REQUIRE(machine->eeprom().size() == size);
  const auto exchange = [&](std::uint32_t request) {
    const auto start = machine->cpu().clocks();
    machine->write(0x400, 4, 0); // skip the four pad channels
    machine->write(0x404, 4, request);
    machine->write(0x408, 4, 0x01234567);
    machine->write(0x40c, 4, 0x89abcdef);
    machine->write(0x410, 4, 0xfffe0000);
    machine->write(0x43c, 4, 1);
    machine->write(kSi, 4, 0x400);
    machine->write(kSi + 16, 4, 0x1fc007c0);
    machine->run(start + 8000);
    machine->write(kSi, 4, 0x500);
    machine->write(kSi + 4, 4, 0x1fc007c0);
    machine->run(start + 16000);
  };
  exchange(0x0a0105ff);
  CHECK(machine->read(0x510, 1) == 0);
  exchange(0x0a010500);
  CHECK(machine->read(0x510, 1) == 0x80);
  exchange(0x01030000);
  CHECK(machine->read(0x508, 2) == (size == 512 ? 0x8080 : 0xc080));
  CHECK(machine->eeprom().back() == 0);
  const auto state = save(*machine);
  for (int replay = 0; replay < 2; ++replay) {
    if (replay) {
      auto reader = emu::StateArchive::reader(state);
      machine->sync_state(reader);
      CHECK(machine->eeprom().back() == 0);
    }
    machine->run(650000);
    CHECK(machine->eeprom().front() == 0);
    CHECK(machine->eeprom().back() == 0xef);
    exchange(0x020804ff);
    CHECK(machine->read(0x508, 8) == 0x0123456789abcdefULL);
    exchange(0x0208043f);
    CHECK(machine->read(0x508, 8) == (size == 512 ? 0x0123456789abcdefULL : 0));
  }
}

TEST_CASE("Nintendo 64 battery follows the normalised cartridge across sessions", "[n64][eeprom]") {
  const auto* factory = find_core("n64");
  REQUIRE(factory);
  emu::SettingsValues sync(factory->sync_schema()), settings(factory->settings_schema());
  auto image = program();
  image[0x3b] = 'N';
  image[0x3c] = 'S';
  image[0x3d] = 'M';
  std::vector<std::uint8_t> saved;
  for (bool swapped : {false, true}) {
    if (swapped) {
      for (unsigned i = 0; i < image.size(); i += 2) {
        std::swap(image[i], image[i + 1]);
      }
    }
    host::Session session(*factory, sync, settings);
    session.insert_media(0, {image.begin(), image.end()}, swapped ? "test.v64" : "test.z64");
    auto* battery = session.core().service<emu::SaveRam>();
    auto* domains = session.core().service<emu::MemoryDomains>();
    REQUIRE(battery);
    REQUIRE(domains);
    auto* memory = domains->find("EEPROM");
    REQUIRE(memory);
    REQUIRE(memory->size() == 512);
    if (swapped) {
      battery->load_save_ram(saved);
      CHECK(memory->peek(511) == 0x42);
    } else {
      memory->poke(511, 0x42);
      saved = battery->save_ram();
      CHECK_FALSE(saved.empty());
    }
  }
}

TEST_CASE("Nintendo 64 controller accessories check addresses and transfer blocks", "[n64][joybus][pak]") {
  Cartridge cartridge;
  REQUIRE(cartridge.load(program()));
  auto machine = std::make_unique<Machine>();
  machine->power(cartridge, false);
  machine->set_pad(0, true, 0, 0, 0);
  auto transfer = [&](unsigned address, int data = -1) {
    const auto start = machine->cpu().clocks();
    const auto header = data < 0 ? 0x03210200 : 0x23010300;
    machine->write(0x400, 4, header | (address >> 8));
    machine->write(0x404, 1, address & 255);
    for (unsigned i = 0; i < 32; ++i) {
      machine->write(0x405 + i, 1, static_cast<std::uint8_t>(data));
    }
    machine->write(0x424, 4, ((data & 255u) << 24) | 0xfe00);
    machine->write(0x43c, 4, 1);
    machine->write(kSi, 4, 0x400);
    machine->write(kSi + 16, 4, 0x1fc007c0);
    machine->run(start + 8000);
    machine->write(kSi, 4, 0x500);
    machine->write(kSi + 4, 4, 0x1fc007c0);
    machine->run(start + 16000);
    return machine->read(0x525, 1);
  };
  const auto accessory = GENERATE(Machine::Pak::Bio, Machine::Pak::Transfer, Machine::Pak::Memory);
  if (accessory == Machine::Pak::Bio) {
    machine->set_pak(0, accessory);
    machine->set_heart_rate(120);
    transfer(0x8001);
    CHECK(machine->read(0x505, 1) == 0x81);
    transfer(0xc01b);
    CHECK(machine->read(0x505, 1) == 0);
    machine->run(19000000);
    transfer(0xc01b, 0xff);
    transfer(0xc01b);
    CHECK(machine->read(0x524, 1) == 3);
    machine->run(47000000);
    transfer(0xc01b);
    CHECK(machine->read(0x505, 1) == 0);
    return;
  }
  if (accessory == Machine::Pak::Transfer) {
    machine->set_pak(0, Machine::Pak::Transfer);
    transfer(0x8001, 0x84);
    transfer(0xb010);
    CHECK(machine->read(0x505, 1) == 0xc0);
    std::vector<std::uint8_t> image(65536);
    image[0x147] = 3; // MBC1 with battery
    image[0x148] = 1;
    image[0x149] = 2;
    image[0x4000] = 0x12;
    image[0x8000] = 0x34;
    machine->change_game_boy(0, image);
    transfer(0x8001, 0x84);
    transfer(0xb010, 1);
    transfer(0xb010);
    CHECK(machine->read(0x505, 1) == 0x8d);
    CHECK(machine->read(0x524, 1) == 0x89);
    transfer(0xa00c, 1);
    transfer(0xc01b);
    CHECK(machine->read(0x505, 1) == 0x12);
    transfer(0xa00c, 0);
    transfer(0xe016, 2); // MBC1 ROM bank
    transfer(0xc01b, 0x0a); // RAM enable
    transfer(0xa00c, 1);
    transfer(0xc01b);
    CHECK(machine->read(0x505, 1) == 0x34);
    transfer(0xa00c, 2);
    transfer(0xe016, 0x67);
    const auto pending = save(*machine);
    transfer(0xe016, 0x89);
    transfer(0x8001, 0xfe);
    auto reader = emu::StateArchive::reader(pending);
    machine->sync_state(reader);
    transfer(0xe016);
    CHECK(machine->read(0x505, 1) == 0x67);
    CHECK(machine->read(0x524, 1) == 0x67);
    return;
  }
  CHECK(transfer(0x101c, 0xab) == 0x18);
  machine->set_pak(0, Machine::Pak::Memory);
  CHECK(machine->pak_memory(0)[0x101] == 0x71);
  CHECK(machine->pak_memory(0)[0x201] == 0x71);
  CHECK(transfer(0x101c, 0xab) == 0xe7);
  CHECK(transfer(0x101d, 0) == 0xff);
  CHECK(transfer(0x101c) == 0xe7);
  CHECK(machine->read(0x505, 1) == 0xab);
  CHECK(machine->read(0x524, 1) == 0xab);
  auto external = Machine::blank_pak(0);
  machine->insert_pak(0, external);
  CHECK(transfer(0x101c) == 0);
  transfer(0x101c, 0x54);
  CHECK(external[0x1000] == 0x54);
  CHECK(external[0x101f] == 0x54);
  machine->insert_pak(0, {});
  CHECK(transfer(0x101c) == 0xe7);
  machine->set_pak(0, Machine::Pak::Rumble);
  transfer(0x8001, 0x80);
  transfer(0x8001);
  CHECK(machine->read(0x505, 1) == 0x80);
  transfer(0xc01b, 1);
  CHECK(machine->motors()[0] == 1);
  const auto state = save(*machine);
  transfer(0xc01b, 0);
  CHECK(machine->motors()[0] == 0);
  auto reader = emu::StateArchive::reader(state);
  machine->sync_state(reader);
  CHECK(machine->motors()[0] == 1);
}

TEST_CASE("Nintendo 64 Transfer Pak battery follows a Game Boy cartridge", "[n64][pak]") {
  const auto* factory = find_core("n64");
  REQUIRE(factory);
  emu::SettingsValues sync(factory->sync_schema()), settings(factory->settings_schema());
  std::vector<std::uint8_t> saved;
  for (bool second : {false, true}) {
    host::Session session(*factory, sync, settings);
    const auto image = program();
    session.insert_media(0, {image.begin(), image.end()}, "test.z64");
    std::vector<std::uint8_t> game(32768);
    game[0x147] = 3;
    game[0x149] = 2;
    session.insert_media(second ? 4 : 1, std::move(game), "test.gb");
    auto* battery = session.core().service<emu::SaveRam>();
    auto* domains = session.core().service<emu::MemoryDomains>();
    REQUIRE(battery);
    REQUIRE(domains);
    auto* ram = domains->find(second ? "P4 Game Boy RAM" : "P1 Game Boy RAM");
    REQUIRE(ram);
    REQUIRE(ram->size() == 8192);
    if (second) {
      battery->load_save_ram(saved);
      CHECK(ram->peek(42) == 0x72);
    } else {
      ram->poke(42, 0x72);
      saved = battery->save_ram();
    }
  }
}

TEST_CASE("Nintendo 64 identical Transfer Pak cartridges retain independent saves", "[n64][pak]") {
  const auto* factory = find_core("n64");
  REQUIRE(factory);
  emu::SettingsValues sync(factory->sync_schema()), settings(factory->settings_schema());
  host::Session session(*factory, sync, settings);
  const auto image = program();
  session.insert_media(0, {image.begin(), image.end()}, "test.z64");
  std::vector<std::uint8_t> game(32768);
  game[0x147] = 3;
  game[0x149] = 2;
  session.insert_media(4, game, "first.gb");
  session.insert_media(1, game, "second.gb");
  auto* battery = session.core().service<emu::SaveRam>();
  auto* domains = session.core().service<emu::MemoryDomains>();
  REQUIRE(battery);
  REQUIRE(domains);
  auto* first = domains->find("P4 Game Boy RAM");
  auto* second = domains->find("P1 Game Boy RAM");
  REQUIRE(first);
  REQUIRE(second);
  first->poke(12, 0x23);
  second->poke(12, 0x56);
  const auto data = battery->save_ram();
  const auto state = session.save_state();
  session.select_media(4, std::nullopt);
  CHECK(second->peek(12) == 0x56);
  session.select_media(1, std::nullopt);
  session.select_media(1, 0);
  session.select_media(4, 0);
  CHECK(second->peek(12) == 0x23);
  CHECK(first->peek(12) == 0x56);
  session.load_state(state);
  battery->load_save_ram(data);
  CHECK(first->peek(12) == 0x23);
  CHECK(second->peek(12) == 0x56);
}

TEST_CASE("Nintendo 64 Controller Pak files keep separate writes through swaps and replay", "[n64][pak]") {
  const auto* factory = find_core("n64");
  REQUIRE(factory);
  emu::SettingsValues sync(factory->sync_schema()), settings(factory->settings_schema());
  sync.set("pak1", std::string("memory"));
  host::Session session(*factory, sync, settings);
  const auto image = program();
  session.insert_media(0, {image.begin(), image.end()}, "test.z64");
  auto* domains = session.core().service<emu::MemoryDomains>();
  REQUIRE(domains);
  auto* first = domains->find("P1 Controller Pak");
  auto* fourth = domains->find("P4 Controller Pak");
  REQUIRE(first);
  REQUIRE(fourth);
  first->poke(0x1000, 42);
  const auto battery = session.save_ram();
  session.insert_media(5, std::vector<std::uint8_t>(32768, 1), "first.mpk");
  session.insert_media(8, std::vector<std::uint8_t>(32768, 4), "fourth.mpk");
  CHECK(session.written_media().empty());
  CHECK(first->peek(0x1000) == 1);
  CHECK(fourth->peek(0x1000) == 4);
  first->poke(0x1000, 12);
  fourth->poke(0x1000, 34);
  const auto state = session.save_state();
  session.select_media(5, std::nullopt);
  CHECK(first->peek(0x1000) == 42);
  fourth->poke(0x1000, 56);
  session.load_state(state);
  CHECK(first->peek(0x1000) == 12);
  CHECK(fourth->peek(0x1000) == 34);
  CHECK((session.save_ram() == battery));
  const auto changes = session.written_media();
  REQUIRE(changes.size() == 2);
  REQUIRE(changes[0].image.size() == 32768);
  REQUIRE(changes[1].image.size() == 32768);
  CHECK(changes[0].name == "first.mpk");
  CHECK(changes[0].extension == "mpk");
  CHECK(changes[0].image[0x1000] == 12);
  CHECK(changes[1].name == "fourth.mpk");
  CHECK(changes[1].image[0x1000] == 34);
  CHECK_THROWS(session.insert_media(6, std::vector<std::uint8_t>(32767), "short.mpk"));
}

TEST_CASE("Nintendo 64 Controller Paks persist independently across cartridges", "[n64][pak]") {
  const auto* factory = find_core("n64");
  REQUIRE(factory);
  emu::SettingsValues sync(factory->sync_schema()), settings(factory->settings_schema());
  sync.set("pad2", true);
  sync.set("pak1", std::string("memory"));
  sync.set("pak2", std::string("memory"));
  std::vector<std::uint8_t> bytes;
  for (bool second : {false, true}) {
    host::Session session(*factory, sync, settings);
    auto image = program();
    image[0x20] = second ? 'B' : 'A';
    session.insert_media(0, {image.begin(), image.end()}, "test.z64");
    auto* battery = session.core().service<emu::SaveRam>();
    auto* domains = session.core().service<emu::MemoryDomains>();
    REQUIRE(battery);
    REQUIRE(domains);
    auto* first = domains->find("P1 Controller Pak");
    auto* other = domains->find("P2 Controller Pak");
    REQUIRE(first);
    REQUIRE(other);
    REQUIRE(first->size() == 32768);
    REQUIRE(other->size() == 32768);
    if (second) {
      battery->load_save_ram(bytes);
      CHECK(first->peek(0x1234) == 0x42);
      CHECK(other->peek(0x1234) == 0x6b);
    } else {
      first->poke(0x1234, 0x42);
      other->poke(0x1234, 0x6b);
      bytes = battery->save_ram();
    }
  }
}

TEST_CASE("Nintendo 64 VRU returns a recorded vocabulary choice on port four", "[n64][joybus][vru]") {
  auto image = program();
  image[0x3b] = 'N';
  image[0x3c] = 'P';
  image[0x3d] = 'G';
  image[0x3e] = 'E';
  Cartridge cartridge;
  REQUIRE(cartridge.load(image));
  auto machine = std::make_unique<Machine>();
  machine->power(cartridge, false);
  auto exchange = [&](unsigned command, unsigned sent, unsigned received, unsigned value = 0) {
    for (unsigned i = 0; i < 64; i += 4) {
      machine->write(0x400 + i, 4, 0);
    }
    machine->write(0x403, 1, sent);
    machine->write(0x404, 1, received);
    machine->write(0x405, 1, command);
    machine->write(0x408, 1, value);
    machine->write(0x405 + sent + received, 1, 0xfe);
    machine->write(0x43c, 4, 1);
    machine->write(kSi, 4, 0x400);
    machine->write(kSi + 16, 4, 0x1fc007c0);
    machine->run(machine->cpu().clocks() + 8000);
    machine->write(kSi, 4, 0x500);
    machine->write(kSi + 4, 4, 0x1fc007c0);
    machine->run(machine->cpu().clocks() + 8000);
    CHECK(machine->read(0x504, 1) == received);
    return machine->read(0x505 + sent, 1);
  };
  CHECK(exchange(0xff, 1, 3) == 0);
  CHECK(machine->read(0x507, 1) == 1);
  CHECK(exchange(10, 23, 1, 3) == 0x74);
  CHECK(exchange(11, 3, 3) == 1);
  CHECK(machine->read(0x50a, 1) == 0x97);
  CHECK(exchange(12, 7, 1, 5) == 0x4e);
  exchange(0, 1, 3);
  exchange(0, 1, 3);
  CHECK(exchange(11, 3, 3) == 5);
  machine->select_word(1);
  const auto pending = save(*machine);
  for (bool replay : {false, true}) {
    if (replay) {
      auto reader = emu::StateArchive::reader(pending);
      machine->sync_state(reader);
    }
    machine->run(188000000);
    exchange(0, 1, 3);
    CHECK(exchange(11, 3, 3) == 0);
    exchange(9, 3, 37);
    CHECK(machine->read(0x50e, 2) == 0x0100);
    CHECK(machine->read(0x516, 2) == 0);
    CHECK(machine->read(0x51a, 2) == 0xff7f);
    CHECK(machine->read(0x52c, 1) == 0xd9);
  }
}

TEST_CASE("Nintendo 64 mouse counters clear on poll and retain held buttons", "[n64][joybus][mouse]") {
  Cartridge cartridge;
  REQUIRE(cartridge.load(program()));
  auto machine = std::make_unique<Machine>();
  machine->power(cartridge, false);
  machine->set_pak(0, Machine::Pak::Memory);
  machine->set_mouse(0, true, false, 90, 80);
  machine->set_mouse(0, false, true, 50, 60);
  auto configure = [&](unsigned command) {
    machine->write(0x400, 4, command);
    machine->write(0x404, 4, 0x000000ff);
    machine->write(0x408, 4, 0xfe000000);
    machine->write(0x43c, 4, 1);
    machine->write(kSi, 4, 0x400);
    machine->write(kSi + 16, 4, 0x1fc007c0);
    machine->run(machine->cpu().clocks() + 8000);
  };
  auto poll = [&] {
    machine->write(kSi, 4, 0x500);
    machine->write(kSi + 4, 4, 0x1fc007c0);
    machine->run(machine->cpu().clocks() + 8000);
    return machine->read(0x504, 4);
  };
  configure(0xff010300);
  CHECK(poll() == 0x020002ff);
  configure(0xff010401);
  const auto pending = save(*machine);
  CHECK(poll() == 0x40007f80);
  CHECK(poll() == 0x40000000);
  machine->set_mouse(0, true, true, -12, -4);
  CHECK(poll() == 0xc000f404);
  auto reader = emu::StateArchive::reader(pending);
  machine->sync_state(reader);
  CHECK(poll() == 0x40007f80);
}

TEST_CASE("Nintendo 64 Joybus samples four controllers on each SI read", "[n64][joybus]") {
  Cartridge cartridge;
  REQUIRE(cartridge.load(program()));
  auto machine = std::make_unique<Machine>();
  machine->power(cartridge, false);
  for (unsigned port = 0; port < 4; ++port) {
    machine->write(0x400 + port * 8, 4, 0xff010401);
    machine->write(0x404 + port * 8, 4, 0x12345678);
  }
  machine->write(0x420, 4, 0xfe000000);
  machine->write(0x43c, 4, 1);
  machine->write(kSi, 4, 0x400);
  machine->write(kSi + 16, 4, 0x1fc007c0);
  machine->run(8000);
  machine->set_pad(0, true, 0xa008, -80, 80);
  machine->set_pad(1, true, 0x4f11, 127, 0);
  machine->set_pad(2, true, 0x1030, 25, 30);
  machine->write(kSi, 4, 0x500);
  machine->write(kSi + 4, 4, 0x1fc007c0);
  machine->run(16000);
  CHECK(machine->read(0x504, 4) == 0xa008bc44);
  CHECK(machine->read(0x50c, 4) == 0x40115000);
  CHECK(machine->read(0x514, 4) == 0x00b00000);
  CHECK(machine->read(0x518, 4) == 0xff018401);
  CHECK(machine->read(0x51c, 4) == 0x12345678);
  machine->set_pad(3, true, 0x0202, 0, -80);
  machine->write(kSi, 4, 0x600);
  machine->write(kSi + 4, 4, 0x1fc007c0);
  machine->run(24000);
  CHECK(machine->read(0x618, 4) == 0xff010401);
  CHECK(machine->read(0x61c, 4) == 0x020200b0);
}

TEST_CASE("Nintendo 64 Joybus distinguishes an empty controller slot from a missing Pak", "[n64][joybus]") {
  Cartridge cartridge;
  REQUIRE(cartridge.load(program()));
  auto machine = std::make_unique<Machine>();
  machine->power(cartridge, false);
  machine->set_pad(0, true, 0, 0, 0);
  machine->set_pad(1, true, 0, 0, 0);
  machine->set_pad(2, true, 0, 0, 0);
  machine->write(0x400, 4, 0xff010300);
  machine->write(0x404, 4, 0x000000ff);
  machine->write(0x408, 4, 0x0103ff00);
  machine->write(0x40c, 4, 0x0000ffff);
  machine->write(0x410, 4, 0x03210200);
  machine->write(0x414, 4, 0x00ffffff);
  machine->write(0x434, 4, 0x0000fe00);
  machine->write(0x43c, 4, 1);
  machine->write(kSi, 4, 0x400);
  machine->write(kSi + 16, 4, 0x1fc007c0);
  machine->run(8000);
  machine->write(kSi, 4, 0x500);
  machine->write(kSi + 4, 4, 0x1fc007c0);
  machine->run(16000);
  CHECK(machine->read(0x504, 4) == 0x050002ff);
  CHECK(machine->read(0x508, 4) == 0x0103ff05);
  CHECK(machine->read(0x50c, 4) == 0x0002ffff);
  CHECK(machine->read(0x514, 4) == 0);
  CHECK(machine->read(0x534, 4) == 0x00fffe00);
}

TEST_CASE("Nintendo 64 PIF distinguishes padding, empty ports and a skipped request", "[n64]") {
  Cartridge cartridge;
  REQUIRE(cartridge.load(program()));
  auto machine = std::make_unique<Machine>();
  machine->power(cartridge, false);
  machine->write(0x400, 4, 0xff010300); // padding then identify port one
  machine->write(0x404, 4, 0x12345600); // receive bytes, skip port two
  machine->write(0x408, 4, 0x81030000); // skip bit on port three
  machine->write(0x40c, 4, 0x0000fe00);
  machine->write(0x43c, 4, 1);
  machine->write(kSi, 4, 0x400);
  machine->write(kSi + 16, 4, 0x1fc007c0);
  machine->run(8000);
  machine->write(kSi, 4, 0x500);
  machine->write(kSi + 4, 4, 0x1fc007c0);
  machine->run(16000);
  CHECK(machine->read(0x500, 4) == 0xff018300);
  CHECK(machine->read(0x504, 4) == 0x12345600);
  CHECK(machine->read(0x508, 4) == 0x81030000);
  CHECK(machine->read(0x53c, 4) == 0);
}

TEST_CASE("Nintendo 64 SP and DP mask addresses and latch the pending list", "[n64]") {
  Cartridge cartridge;
  REQUIRE(cartridge.load(program()));
  auto machine = std::make_unique<Machine>();
  machine->power(cartridge, true);
  machine->write(0x04080000, 4, 0xffffffff);
  CHECK(machine->read(0x04080000, 4) == 0xffc);
  constexpr std::uint32_t kDp = 0x04100000;
  machine->write(kDp + 12, 4, 8); // freeze
  machine->write(kDp, 4, 0xff00123f);
  machine->write(kDp, 4, 0);
  CHECK(machine->read(kDp, 4) == 0x1238);
  CHECK(machine->read(kDp + 8, 4) == 0);
  CHECK(machine->read(kDp + 12, 4) == 0x482);
  machine->write(kDp + 4, 4, 0xff00123f);
  CHECK(machine->read(kDp + 4, 4) == 0x1238);
  CHECK(machine->read(kDp + 8, 4) == 0x1238);
  machine->write(kDp + 12, 4, 4);
  CHECK(machine->read(kDp + 12, 4) == 0x80);
}

TEST_CASE("Nintendo 64 XBUS fill and full sync resume after a frozen list", "[n64][rdp]") {
  Cartridge cartridge;
  REQUIRE(cartridge.load(program()));
  auto machine = std::make_unique<Machine>();
  machine->power(cartridge, false);
  constexpr std::uint32_t kDp = 0x04100000;
  constexpr std::array<std::uint64_t, 6> kCommands{
      0xff18000700002000, 0xed00000000020010, 0xef30000000000000,
      0xf7000000ff0000ff, 0xf601c00c00000000, 0xe900000000000000};
  unsigned address = 0x04000400;
  for (auto command : kCommands) {
    machine->write(address, 4, command >> 32);
    machine->write(address + 4, 4, static_cast<std::uint32_t>(command));
    address += 8;
  }
  machine->write(kDp + 12, 4, 10);
  machine->write(kDp, 4, 0x400);
  machine->write(kDp + 4, 4, 0x430);
  machine->run(400);
  CHECK(machine->peek(kDp + 8) == 0x400);
  CHECK(machine->peek(0x2000) == 0);
  machine->write(kDp + 12, 4, 4);
  machine->run(800);
  CHECK(machine->peek(kDp + 8) == 0x430);
  CHECK(machine->peek(0x2000) == 0xff0000ff);
  CHECK(machine->peek(0x207c) == 0xff0000ff);
  CHECK(machine->peek(0x2080) == 0);
  CHECK((machine->peek(kMi + 8) & 32) == 32);
  machine->write(kMi, 4, 0x800);
  CHECK((machine->peek(kMi + 8) & 32) == 0);
}

TEST_CASE("Nintendo 64 SP queues a transfer behind a strided read", "[n64]") {
  Cartridge cartridge;
  REQUIRE(cartridge.load(program()));
  auto machine = std::make_unique<Machine>();
  machine->power(cartridge, true);
  machine->write(0x600, 8, 0x0123456789abcdefull);
  machine->write(0x610, 8, 0xfedcba9876543210ull);
  machine->write(kSp, 4, 0x1100);
  machine->write(kSp + 4, 4, 0x600);
  machine->write(kSp + 8, 4, 0x00801007); // two rows of eight bytes, skip eight
  machine->write(kSp, 4, 0x1100);
  machine->write(kSp + 4, 4, 0x700);
  machine->write(kSp + 12, 4, 15);
  std::array<std::uint32_t, 8> line{};
  REQUIRE(machine->peek_line(kSp, line));
  CHECK(line[1] == 0x600);
  CHECK((line[4] & 12) == 12);
  machine->run(1000);
  CHECK(machine->read(0x700, 8) == 0x0123456789abcdefull);
  CHECK(machine->read(0x708, 8) == 0xfedcba9876543210ull);
  CHECK(machine->read(kSp + 4, 4) == 0x710);
  CHECK(machine->read(kSp + 8, 4) == 0xff8);
  CHECK((machine->read(kSp + 16, 4) & 12) == 0);
}

TEST_CASE("Nintendo 64 uncached doubleword stores stop after one word in SP memory", "[n64]") {
  Cartridge cartridge;
  REQUIRE(cartridge.load(program()));
  auto machine = std::make_unique<Machine>();
  machine->power(cartridge, true);
  for (const auto address : {0x600u, 0x04000000u, 0x04001000u}) {
    CAPTURE(address);
    machine->write(address + 4, 4, 0x2468ace0);
    machine->write(address, 8, 0x0123456789abcdefULL);
    CHECK(machine->read(address, 4) == 0x01234567);
    CHECK(machine->read(address + 4, 4) == (address == 0x600 ? 0x89abcdefu : 0x2468ace0u));
  }
}

TEST_CASE("Nintendo 64 VI counts half-lines and acknowledges the MI source", "[n64]") {
  constexpr std::uint32_t kVi = 0x04400000;
  Cartridge cartridge;
  REQUIRE(cartridge.load(program()));
  auto machine = std::make_unique<Machine>();
  machine->power(cartridge, false);
  machine->write(kVi + 4, 4, 0xa0100000);
  machine->write(kVi + 8, 4, 0xfffff140);
  machine->write(kVi + 48, 4, 0xf123f200);
  CHECK(machine->read(kVi + 4, 4) == 0x100000);
  CHECK(machine->read(kVi + 8, 4) == 320);
  CHECK(machine->read(kVi + 48, 4) == 0x01230200);
  machine->write(kVi + 12, 4, 3); // progressive ignores bit zero
  machine->write(kVi + 24, 4, 525);
  machine->write(kVi + 28, 4, 3093);
  machine->run(5900);
  CHECK(machine->read(kVi + 16, 4) == 0);
  machine->run(6100);
  CHECK(machine->read(kVi + 16, 4) == 2);
  CHECK(machine->read(kMi + 8, 4) == 8);
  machine->write(kVi + 16, 4, 0);
  CHECK(machine->read(kMi + 8, 4) == 0);
}

// The debugger runs single instructions and the host whole fields. The RCP works behind the CPU, and must not notice.
// Nor does it matter whether the drawing has a thread of its own.
void check_slices(const Cartridge& cartridge, std::uint64_t clocks) {
  const auto after = [&](bool compile, bool sliced, unsigned threads) {
    auto machine = std::make_unique<Machine>();
    machine->use_recompiler(compile);
    machine->draw_aside(threads != 0, threads);
    machine->power(cartridge, false);
    machine->run(clocks / 3); // the power may go off and on while it draws
    machine->power(cartridge, true);
    std::uint64_t slice = 1;
    for (std::uint64_t at = sliced ? 0 : clocks; at < clocks; at += slice) {
      machine->run(at);
      slice = (slice * 75 + 74) % 3001 + 1;
    }
    machine->run(clocks);
    // The same with what ends a frame, by fields.
    std::uint64_t since = clocks;
    for (int field = 0; field < 4; ++field) {
      std::uint64_t end = 0;
      while (end == 0) {
        slice = (slice * 75 + 74) % 3001 + 1;
        end = machine->run_field(since, sliced ? machine->cpu().clocks() + slice : UINT64_MAX);
      }
      since = end;
    }
    auto state = save(*machine);
    state.push_back(static_cast<std::byte>(since & 0xff));
    return state;
  };
  const auto whole = after(true, false, 0);
  CHECK((after(true, true, 0) == whole));
  CHECK((after(false, true, 2) == whole));
  for (const unsigned threads : {1u, 3u, 4u, 4u}) { // they never run twice alike
    CHECK((after(true, false, threads) == whole));
  }
}

// The whole core with and without the drawing's own threads, over states loaded in between: every frame's picture and
// sound, and the state at the end.
void check_aside(const std::filesystem::path& game, int frames) {
  const auto play = [&](bool aside) {
    cores::testing::TestMachine machine("n64", "us", {});
    auto settings = machine.session().settings();
    settings.set("drawing_aside", aside);
    machine.session().put_settings(settings);
    machine.insert_file("cartridge", game);
    std::uint64_t sum = 1469598103934665603u;
    const auto add = [&](std::uint64_t value) { sum = (sum ^ value) * 1099511628211u; };
    std::vector<std::byte> middle;
    for (int frame = 0; frame < frames * 3 / 2; ++frame) {
      if (frame == frames / 2) {
        middle = machine.session().save_state();
      } else if (frame == frames) {
        machine.session().load_state(middle);
      }
      machine.run(1);
      std::ranges::for_each(machine.picture(), add);
      for (const auto sample : machine.session().core().audio().samples) {
        add(static_cast<std::uint16_t>(sample));
      }
    }
    std::vector<std::byte> state;
    auto writer = emu::StateArchive::writer(state);
    machine.session().core().sync_state(writer);
    return std::pair{sum, state};
  };
  const auto there = play(true), here = play(false);
  CHECK(there.first == here.first);
  CHECK((there.second == here.second));
}

TEST_CASE("Nintendo 64 draws the same on other processors", "[n64][slices][aside]") {
  check_aside(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms/n64/n64.z64", 90);
}

TEST_CASE("Nintendo 64 draws a game the same on other processors (local)", "[n64][local][slices][aside]") {
  const auto path = testing::kLocalData / "consoles/n64/games/Super Mario 64 (1996)(Nintendo)(US).bin";
  if (!std::filesystem::exists(path)) {
    SKIP(path.string());
  }
  check_aside(path, 400);
}

TEST_CASE("Nintendo 64 runs the same in slices of any length", "[n64][slices]") {
  Cartridge cartridge;
  REQUIRE(cartridge.load(testing::read_file(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms/n64/n64.z64")));
  check_slices(cartridge, 6000000);
}

TEST_CASE("Nintendo 64 runs a game the same in slices of any length (local)", "[n64][local][slices]") {
  const auto path = testing::kLocalData / "consoles/n64/games/Super Mario 64 (1996)(Nintendo)(US).bin";
  if (!std::filesystem::exists(path)) {
    SKIP(path.string());
  }
  Cartridge cartridge;
  REQUIRE(cartridge.load(testing::read_file(path)));
  check_slices(cartridge, 300000000);
}

TEST_CASE("Nintendo 64 6105 cartridge starts its RSP program without firmware", "[n64][local][bootrsp]") {
  const auto path = testing::kLocalData / "consoles/n64/games/Donkey Kong 64 (1999)(Nintendo)(US).bin";
  if (!std::filesystem::exists(path)) {
    SKIP(path.string());
  }
  Cartridge cartridge;
  REQUIRE(cartridge.load(testing::read_file(path)));
  const bool compile = GENERATE(false, true);
  auto machine = std::make_unique<Machine>();
  machine->use_recompiler(compile);
  machine->power(cartridge, true);
  machine->run(36000000);
  CAPTURE(compile, machine->cpu().pc(), machine->peek(0x04080000));
  CHECK(machine->peek(kSp) == 0x11e0);
  CHECK(machine->peek(kSp + 4) == 0x312088);
  CHECK((machine->peek(kSp + 16) & 3) == 3);
  CHECK(machine->peek(0x2fe1c0) == machine->peek(0x10000750));
}

struct RetailSave {
  const char* file;
  const char* domain;
  unsigned size;
  unsigned erased;
  unsigned limit = 900;
  bool snap = false;
};

void check_retail_save(const RetailSave& game) {
  const auto* factory = find_core("n64");
  REQUIRE(factory);
  const auto file = game.file;
  const auto path = testing::kLocalData / "consoles/n64/games" / file;
  if (!std::filesystem::exists(path)) {
    SKIP(file);
  }
  const auto image = testing::read_file(path);
  emu::SettingsValues sync(factory->sync_schema()), settings(factory->settings_schema());
  std::vector<std::uint8_t> expected;
  for (bool compile : {true, false}) {
    settings.set("recompiler", compile);
    CAPTURE(file, compile);
    std::vector<std::uint8_t> saved;
    {
      host::Session session(*factory, sync, settings);
      session.insert_media(0, image, file);
      auto* battery = session.core().service<emu::SaveRam>();
      REQUIRE(battery);
      const auto initial = battery->save_ram();
      auto input = session.make_input();
      const auto start = session.controller().find_button("P1 Start");
      const auto a = session.controller().find_button("P1 A");
      const auto b = session.controller().find_button("P1 B");
      const auto y = session.controller().find_axis("P1 Y Axis");
      REQUIRE(start);
      REQUIRE(a);
      REQUIRE(b);
      REQUIRE(y);
      // Snap saves on request. Advance the introduction, decline the
      // repeat, wrap up to Save in the lab menu and confirm with A.
      const unsigned settle = game.size == 131072 ? 60 : 8;
      unsigned stable = 0;
      unsigned frame = 0;
      while (frame < game.limit && stable < settle) {
        ++frame;
        if (!game.snap || frame < 780) {
          input.set_pressed(*start, frame % 100 < 8);
          input.set_pressed(*a, frame % 100 >= 40 && frame % 100 < 48);
        } else {
          input.set_pressed(*start, false);
          input.set_pressed(*a, frame <= 1600 ? frame % 12 < 5 : frame > 1960 && frame % 32 < 7);
          input.set_pressed(*b, frame > 1600 && frame < 1800 && frame % 16 < 6);
          const bool up = frame <= 1600 ? frame >= 1150 && frame % 60 < 10 : frame >= 1840 && frame < 1850;
          input.set_axis(*y, up ? 80 : 0);
        }
        session.run_frame(input);
        if (game.snap && frame < 2100) {
          continue;
        }
        auto bytes = battery->save_ram();
        stable = bytes != initial && bytes == saved ? stable + 1 : 0;
        saved = std::move(bytes);
      }
      CAPTURE(frame, saved.size());
      REQUIRE(stable == settle);
      if (compile) {
        expected = saved;
      } else {
        CHECK(std::ranges::equal(saved, expected));
      }
    }
    host::Session restored(*factory, sync, settings);
    restored.insert_media(0, image, file);
    auto* battery = restored.core().service<emu::SaveRam>();
    REQUIRE(battery);
    battery->load_save_ram(saved);
    CHECK(std::ranges::equal(battery->save_ram(), saved));
    auto* domains = restored.core().service<emu::MemoryDomains>();
    REQUIRE(domains);
    auto* memory = domains->find(game.domain);
    REQUIRE(memory);
    REQUIRE(memory->size() == game.size);
    bool written = false;
    for (unsigned i = 0; i < memory->size(); ++i) {
      written |= memory->peek(i) != game.erased;
    }
    CHECK(written);
  }
}

TEST_CASE("Nintendo 64 retail save initialisation survives a fresh session", "[n64][local][retailsave][.slow]") {
  static constexpr RetailSave games[] = {
      {"Super Mario 64 (1996)(Nintendo)(US).bin", "EEPROM", 512, 0},
      {"Legend of Zelda, The - Ocarina of Time Rev 2 (1998)(Nintendo)(US).bin", "SRAM", 32768, 0},
      {"Donkey Kong 64 (1999)(Nintendo)(US).bin", "EEPROM", 2048, 0},
      {"Pokemon Snap (1999)(HAL Laboratory - Nintendo)(US).bin", "FlashRAM", 131072, 255, 2500, true},
  };
  check_retail_save(games[GENERATE(0, 1, 2, 3)]);
}

TEST_CASE("Nintendo 64 Paper Mario creates a file on Matsushita FlashRAM", "[n64][local][retailsave][.slow]") {
  check_retail_save({"Paper Mario (2001)(Nintendo)(US).bin", "FlashRAM", 131072, 255, 1700});
}

TEST_CASE("Nintendo 64 CIC identifies cartridge IPL3 independently of the title (local)", "[n64][local]") {
  const auto games = testing::kLocalData / "consoles/n64/games";
  struct Example {
    const char* file;
    int cic;
  };
  constexpr Example kGames[]{
      {"Star Fox 64 Rev 1 (1997)(Nintendo)(US).bin", 6101},
      {"Super Mario 64 (1996)(Nintendo)(US).bin", 6102},
      {"Banjo-Kazooie (1998)(Nintendo - Rare)(EU)(M3).bin", 7103},
      {"Donkey Kong 64 (1999)(Nintendo)(US).bin", 6105},
      {"F-Zero X (1998)(Nintendo)(JP).bin", 6106},
      {"Lylat Wars (1997)(Nintendo)(EU)(M3).bin", 7102},
  };
  for (const auto& example : kGames) {
    CAPTURE(example.file);
    std::ifstream file(games / example.file, std::ios::binary);
    if (!file) {
      SKIP(example.file);
    }
    std::array<std::uint8_t, 4096> header{};
    REQUIRE(file.read(reinterpret_cast<char*>(header.data()), header.size()).good());
    Cartridge cartridge;
    REQUIRE(cartridge.load(header));
    CHECK(cartridge.cic() == example.cic);
    if (example.cic == 7102) {
      header[0x3e] = 0;
      REQUIRE(cartridge.load(header));
      CHECK(cartridge.region() == Region::Pal);
    }
  }
}

TEST_CASE("Nintendo 64 retail IPL3 finds RDRAM and reaches the game (local)", "[n64][local][ipl3]") {
  const auto games = testing::kLocalData / "consoles/n64/games";
  const auto name = GENERATE("Star Fox 64 Rev 1 (1997)(Nintendo)(US).bin", "Super Mario 64 (1996)(Nintendo)(US).bin",
                             "Banjo-Kazooie (1998)(Nintendo - Rare)(EU)(M3).bin",
                             "Donkey Kong 64 (1999)(Nintendo)(US).bin", "F-Zero X (1998)(Nintendo)(JP).bin",
                             "Lylat Wars (1997)(Nintendo)(EU)(M3).bin");
  const auto path = games / name;
  if (!std::filesystem::exists(path)) {
    SKIP(path.string());
  }
  std::ifstream file(path, std::ios::binary);
  std::vector<std::uint8_t> bytes(static_cast<std::size_t>(std::filesystem::file_size(path)));
  file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  REQUIRE(file.good());
  Cartridge cartridge;
  REQUIRE(cartridge.load(bytes));
  auto machine = std::make_unique<Machine>();
  for (bool expansion : {false, true}) {
    std::uint64_t elapsed = 0;
    for (bool compile : {false, true}) {
      machine->use_recompiler(compile);
      machine->power(cartridge, expansion);
      // IPL3 executes from SP memory, then jumps into the first MiB
      // loaded by PI. Stop before the game can reuse the boot parameters.
      const auto& cpu = machine->cpu();
      for (std::uint64_t time = 4096; time <= 150000000; time += 4096) {
        machine->run(time);
        if (cpu.pc() >= 0xffffffff80000400ull && cpu.pc() < 0xffffffff80800000ull) {
          break;
        }
      }
      CAPTURE(name, expansion, compile, cpu.pc(), cpu.clocks());
      CHECK(cpu.pc() >= 0xffffffff80000400ull);
      CHECK(cpu.pc() < 0xffffffff80800000ull);
      if (!compile) {
        elapsed = cpu.clocks();
      } else {
        CHECK(cpu.clocks() == elapsed);
      }
      // N64brew RDRAM: IPL3 for 6105 moved the size word.
      const auto size_address = cartridge.cic() == 6105 || cartridge.cic() == 7105 ? 0x3f0u : 0x318u;
      CHECK(machine->read(size_address, 4) == (expansion ? 0x800000 : 0x400000));
    }
  }
}

TEST_CASE("Nintendo 64 PIF firmware enters cartridge IPL3 (local)", "[n64][local]") {
  const auto directory = testing::kLocalData / "firmware/n64/unpacked";
  const bool pal = GENERATE(false, true);
  const auto path = directory / (pal ? "pif.pal.rom" : "pif.ntsc.rom");
  if (!std::filesystem::exists(path)) {
    SKIP(path.string());
  }
  const auto firmware = testing::read_file(path);
  REQUIRE(firmware.size() == 0x7c0);
  Cartridge cartridge;
  auto image = program();
  image[0x3e] = pal ? 'P' : 'E';
  REQUIRE(cartridge.load(image));
  auto machine = std::make_unique<Machine>();
  for (bool compile : {false, true}) {
    machine->use_recompiler(compile);
    machine->power(cartridge, true, firmware);
    REQUIRE(machine->cpu().pc() == 0xffffffffbfc00000ull);
    // IPL2 runs its checksum from uncached IMEM before transferring control.
    machine->run(30000000);
    CAPTURE(pal, compile, machine->cpu().pc());
    CHECK(machine->cpu().system(12) == 0x34000000);
    CHECK(machine->cpu().system(14) == UINT64_MAX);
    CHECK(machine->cpu().system(30) == UINT64_MAX);
    CHECK(machine->cpu().gpr(11) == 0xffffffffa4000040ull);
    CHECK(machine->cpu().gpr(20) == (pal ? 0 : 1));
    CHECK(machine->read(0x100, 8) == 0x3f0000003full);
  }
}

TEST_CASE("Nintendo 64 systemtest reaches its allocator (local)", "[n64][local][systemtest]") {
  const auto path = testing::kLocalData / "consoles/n64/tests/systemtest/n64-systemtest-all.z64";
  if (!std::filesystem::exists(path)) {
    SKIP(path.string());
  }
  Cartridge cartridge;
  REQUIRE(cartridge.load(testing::read_file(path)));
  auto machine = std::make_unique<Machine>();
  machine->enable_viewer(true);
  for (bool compile : {false, true}) {
    machine->use_recompiler(compile);
    machine->power(cartridge, true);
    for (std::uint64_t time = 1000000; time <= 100000000 && machine->messages().empty(); time += 1000000) {
      machine->run(time);
    }
    CAPTURE(compile, machine->cpu().pc(), machine->messages());
    CHECK(machine->messages().find("Heap range:") != std::string_view::npos);
  }
}

TEST_CASE("Nintendo 64 systemtest processor and bus groups (local)", "[n64][local][systemcpu][.slow]") {
  const auto path = testing::kLocalData / "consoles/n64/tests/systemtest/n64-systemtest-all.z64";
  if (!std::filesystem::exists(path)) {
    SKIP(path.string());
  }
  Cartridge cartridge;
  REQUIRE(cartridge.load(testing::read_file(path)));
  auto machine = std::make_unique<Machine>();
  machine->enable_viewer(true);
  std::string reference;
  for (bool compile : {false, true}) {
    machine->use_recompiler(compile);
    machine->power(cartridge, true);
    constexpr std::string_view kNextGroup = "Running RDP START & END REG (masking)";
    for (std::uint64_t time = 1000000; time <= 500000000; time += 1000000) {
      machine->run(time);
      if (machine->messages().find(kNextGroup) != std::string_view::npos) {
        break;
      }
    }
    const auto end = machine->messages().find(kNextGroup);
    const auto output = machine->messages().substr(0, end);
    CAPTURE(compile, machine->cpu().clocks(), machine->cpu().pc());
    REQUIRE(end != std::string_view::npos);
    CHECK(output.find("Heap range:") != std::string_view::npos);
    CHECK(output.find("Running pifram: LH") != std::string_view::npos);
    for (auto line = output.find("Test '"); line != std::string_view::npos; line = output.find("Test '", line + 1)) {
      FAIL_CHECK(output.substr(line, output.find('\n', line) - line));
    }
    CHECK(output.find("failed") == std::string_view::npos);
    if (!compile) {
      reference = output;
    } else {
      CHECK(output == reference);
    }
  }
}

TEST_CASE("Nintendo 64 systemtest RDP and RSP through teardown (local)", "[n64][local][systemrsp][.slow]") {
  const auto path = testing::kLocalData / "consoles/n64/tests/systemtest/n64-systemtest-all.z64";
  if (!std::filesystem::exists(path)) {
    SKIP(path.string());
  }
  Cartridge cartridge;
  REQUIRE(cartridge.load(testing::read_file(path)));
  auto machine = std::make_unique<Machine>();
  machine->enable_viewer(true);
  std::string reference;
  for (bool compile : {false, true}) {
    machine->use_recompiler(compile);
    machine->power(cartridge, true);
    constexpr std::string_view kStart = "Running RDP START & END REG (masking)";
    constexpr std::string_view kEnd = "Finished in ";
    for (std::uint64_t time = 10000000; time <= 4000000000ULL; time += 10000000) {
      machine->run(time);
      if (machine->messages().find(kEnd) != std::string_view::npos) {
        // Let the viewer finish the statistics if a packet crossed the deadline.
        machine->run(time + 1000000);
        break;
      }
    }
    const auto messages = machine->messages();
    const auto start = messages.find(kStart);
    const auto end = messages.find(kEnd);
    CAPTURE(compile, machine->cpu().pc(), machine->cpu().clocks());
    REQUIRE(start != std::string_view::npos);
    const auto output = messages.substr(start);
    INFO(output.substr(output.size() > 384 ? output.size() - 384 : 0));
    CHECK(output.find("Running spmem: SW") != std::string_view::npos);
    CHECK(output.find("Running TearDownTest") != std::string_view::npos);
    CHECK(end != std::string_view::npos);
    if (end != std::string_view::npos) {
      CHECK(messages.find("Base: Failed 0 of ", end) != std::string_view::npos);
      CHECK(messages.find("success rate)", end) != std::string_view::npos);
    }
    for (auto line = output.find("Test '"); line != std::string_view::npos; line = output.find("Test '", line + 1)) {
      FAIL_CHECK(output.substr(line, output.find('\n', line) - line));
    }
    if (compile) {
      CHECK(output == reference);
    } else {
      reference = output;
    }
  }
}

} // namespace
} // namespace vitrine::cores::n64
