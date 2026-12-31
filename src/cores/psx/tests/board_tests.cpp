// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "cores/psx/board.h"

#include "common/zip_reader.h"
#include "cores/shared/tests/test_machine.h"

#include <algorithm>
#include <memory>

namespace {
using vitrine::cores::psx::Board;

TEST_CASE("PlayStation reset vector, queued writes and RAM mirrors", "[psx]") {
  constexpr std::array<std::byte, 20> kProgram{
      std::byte{0x34}, std::byte{0x12}, std::byte{1}, std::byte{0x24}, // addiu r1, r0, 1234h
      std::byte{0}, std::byte{0}, std::byte{1}, std::byte{0xac},       // sw r1, 0(r0)
      std::byte{0x20}, std::byte{0x80}, std::byte{2}, std::byte{0x3c}, // lui r2, 8020h
      std::byte{0}, std::byte{0}, std::byte{3}, std::byte{0x8c},       // lw r3, 0(r0)
      std::byte{0}, std::byte{0}, std::byte{0x44}, std::byte{0x8c}};   // lw r4, 0(r2)
  auto board = std::make_unique<Board>(kProgram);
  for (unsigned i = 0; i < 6; ++i) {
    board->step();
  }
  CHECK(board->cpu().reg(3) == 0x1234);
  CHECK(board->cpu().reg(4) == 0x1234);
  CHECK(board->cpu().pc() == 0xbfc00018);
}

TEST_CASE("PlayStation CPU bursts preserve GP0 writes behind a fill", "[psx][psxburst]") {
  for (unsigned gp0 : {0x1f801810u, 0xbf801810u}) {
    auto board = std::make_unique<Board>(std::span<const std::byte>{});
    std::uint64_t clock = 0;
    const auto send = [&](unsigned word) { board->write(gp0, word, 0xffffffff, clock); };
    send(0x02000000);
    send(0);
    send(0x00e00140);
    for (int i = 0; i < 16; ++i) {
      send(0);
    }
    send(0xa0000000);
    send(0);
    send(0x10002);
    send(0x12345678);
    board->read(0xbf801814, 4, clock);
    CHECK(board->gpu().vram()[0] == 0x5678);
    CHECK(board->gpu().vram()[1] == 0x1234);
  }
}

TEST_CASE("PlayStation debugger sees live display and interrupt registers", "[psx][psxdebug]") {
  auto board = std::make_unique<Board>(std::span<const std::byte>{});
  std::uint64_t clock = 0;
  board->write(0xbf801074, 0x81, 0xffffffff, clock);
  CHECK(board->peek(0x1f801074) == 0x81);
  board->write(0xbf801814, 0x05000402, 0xffffffff, clock);
  CHECK(board->gpu().display_start() == 0x402);
  board->write(0xbf801814, 0x03000000, 0xffffffff, clock);
  CHECK(board->peek(0xbf801817) == board->gpu().status());
  CHECK((board->peek(0x1f801814) & 0x800000) == 0);
}

TEST_CASE("PlayStation KSEG1 stores drain queued writes and bypass the queue", "[psx]") {
  auto board = std::make_unique<Board>(std::span<const std::byte>{});
  std::uint64_t clock = 0;
  board->write(0x80000000, 42, 0xffffffff, clock);
  CHECK(board->peek(0) == 0);
  ++clock;
  board->write(0xa0000004, 17, 0xffffffff, clock);
  CHECK(clock == 15);
  CHECK(board->peek(0) == 42);
  CHECK(board->peek(4) == 17);
}

TEST_CASE("PlayStation instruction bus errors and narrow register stores", "[psx]") {
  auto board = std::make_unique<Board>(std::span<const std::byte>{});
  for (unsigned pc : {0x1f800000u, 0x1f801070u, 0x1f801820u}) {
    board->cpu().set_pc(pc);
    board->step();
    CHECK(board->cpu().control(vitrine::devices::R3000::kEpc) == pc);
    CHECK((board->cpu().control(vitrine::devices::R3000::kCause) & 124) == 24);
  }
  std::uint64_t clock = board->cpu().clock();
  board->write(0x1f801080, 0x12345678, 0xff, clock);
  CHECK(board->read(0x1f801080, 4, clock) == 0x345678);
}

TEST_CASE("PlayStation zero-count CD burst spans fields without losing sound", "[psx][psxcd]") {
  auto board = std::make_unique<Board>(std::span<const std::byte>{});
  std::uint64_t clock = 0;
  board->write(0xbf8010f0, 0x8000, ~0u, clock);
  board->write(0xbf8010b4, 0x10000, ~0u, clock);
  board->write(0xbf8010b8, 0x11000000, ~0u, clock);
  board->cpu().stall(static_cast<unsigned>(clock));
  std::uint64_t pairs = 0;
  for (unsigned field = 0; field < 3; ++field) {
    const auto cycles = board->run_field();
    CHECK(cycles > 560000);
    CHECK(cycles < 570000);
    pairs += board->audio().size() / 2;
    const auto expected = board->cpu().clock() * 48000 / Board::kClock;
    CHECK(pairs + 1 >= expected);
    CHECK(pairs <= expected);
    CHECK((board->cpu().pc() == 0xbfc00000) == (field < 2));
  }
}

TEST_CASE("PlayStation serial receiver times an empty controller port and latches IRQ7", "[psx]") {
  using vitrine::cores::psx::Interrupts;
  using vitrine::cores::psx::Serial;
  Interrupts interrupts;
  Serial port;
  port.write(Serial::kBaud, 0x00880000, 0xffff0000, interrupts);
  port.write(Serial::kMode, 0x0803000d, 0xffffffff, interrupts);
  port.write(Serial::kData, 1, 255, interrupts);
  port.advance(1087, interrupts);
  CHECK((port.read(Serial::kStatus, 4) & 7) == 1);
  port.advance(1, interrupts);
  CHECK((port.read(Serial::kStatus, 4) & 0x207) == 0x207);
  CHECK(interrupts.status() == 0x80);
  CHECK((port.read(Serial::kData, 1) & 255) == 255);
  CHECK((port.read(Serial::kStatus, 4) & 2) == 0);
  port.write(Serial::kMode, 0x00100000, 0xffff0000, interrupts);
  CHECK((port.read(Serial::kStatus, 4) & 0x200) == 0);
  CHECK(interrupts.status() == 0x80);
}

TEST_CASE("PlayStation scanout retains completed lines and weaves fields", "[psx]") {
  auto board = std::make_unique<Board>(std::span<const std::byte>{});
  auto& gpu = board->gpu();
  gpu.gp1(0x03000000);
  gpu.gp1(0x06000000 | (3048u << 12) | 488);
  gpu.gp1(0x07000000 | (256u << 10) | 16);
  gpu.gp1(0x08000024);
  gpu.vram()[0] = 31;
  gpu.vram()[1024] = 31 << 5;
  while (board->line() < 18) {
    board->step();
  }
  gpu.vram()[0] = 0;
  board->run_field();
  REQUIRE(board->height() == 480);
  CHECK(board->picture()[0] == 0xffff0000);
  CHECK(board->picture()[board->width()] == 0xff000000);
  board->run_field();
  CHECK(board->picture()[0] == 0xffff0000);
  CHECK(board->picture()[board->width()] == 0xff00ff00);
}

TEST_CASE("PlayStation picture without the strips at its sides", "[psx][psxborders]") {
  auto board = std::make_unique<Board>(std::span<const std::byte>{});
  std::uint64_t clock = 0;
  const auto control = [&](unsigned word) { board->write(0xbf801814, word, 0xffffffff, clock); };
  const auto run_field = [&] { board->run_field(); };
  control(0x08000001);                     // 320 by 240
  control(0x06000000 | 3168u << 12 | 608); // 2560 clocks
  control(0x07000000 | 256u << 10 | 16);   // 240 lines
  run_field();
  REQUIRE(board->width() == 350);
  using Area = vitrine::emu::VideoView::Area;
  CHECK(board->drawn() == Area{15, 0, 320, 240});
  CHECK(board->in_sight() == Area{15, 10, 320, 219});
  control(0x06000000 | 3288u << 12 | 488); // as wide as it goes: nothing is left out
  run_field();
  CHECK(board->drawn() == Area{0, 0, 350, 240});
  CHECK(board->in_sight() == Area{0, 0, 350, 240});
}

TEST_CASE("PlayStation original firmware leaves diagnostic results in RAM", "[psx]") {
  const auto rom = vitrine::cores::testing::read_file(std::filesystem::path(VITRINE_SOURCE_DIR) /
                                                     "tests/roms/psx/psx.bin");
  REQUIRE(rom.size() == Board::kRomBytes);
  auto board = std::make_unique<Board>(std::as_bytes(std::span(rom)));
  for (unsigned frame = 0; frame < 6; ++frame) {
    board->run_field();
  }
  CHECK(board->peek(0) == 0xc0000020); // BD and BT, SYSCALL in a taken branch's delay slot
  CHECK(board->peek(4) == 42);         // Isolated tag write
  CHECK(board->peek(8) == 7);          // Operand before load retirement
  CHECK(board->peek(12) == 42);
  CHECK(board->peek(16) == 144);
  CHECK(board->peek(20) == 1764);
  CHECK(board->peek(24) == 32767);
  CHECK(board->peek(28) == 0x400000); // IR3 saturated
  CHECK(board->peek(32) == 108);      // NCLIP
  CHECK((board->peek(36) & 0x800) != 0);
  CHECK((board->peek(40) & 0x40) != 0);
  CHECK(board->peek(44) == 0xffffff); // End of GPU chain
  CHECK(board->peek(48) == 0x50535821);
  CHECK(board->peek(52) == 8);
  CHECK(board->peek(56) == 0x40);
  CHECK(board->peek(60) == 3);
  for (unsigned i = 0; i < 16; ++i) {
    CHECK(board->peek(0x80 + 4 * i) == 0x8d8d8d8d);
  }
  std::array<int, 2> peaks{};
  const auto sound = board->audio();
  for (unsigned i = 0; i < sound.size(); ++i) {
    const int sample = sound[i];
    peaks[i & 1] = std::max(peaks[i & 1], sample < 0 ? -sample : sample);
  }
  CAPTURE(peaks);
  CHECK(peaks[0] > 3000);
  CHECK(peaks[0] < 12000);
  CHECK(peaks[1] > 500);
  CHECK(peaks[1] < 2000);
  CHECK(board->peek(0x40) == 0xffffff);
  CHECK(board->peek(0x4c) == 0x48);
}

TEST_CASE("PlayStation US BIOS initialises the display (local)", "[psx][local][psxbios]") {
  using namespace vitrine::cores::testing;
  const auto archive = read_file(kLocalData / "firmware/psx/psu.zip");
  if (archive.empty()) {
    SKIP("Missing psu.zip");
  }
  const vitrine::ZipReader zip(std::as_bytes(std::span(archive)));
  const auto rom = zip.read("ps-30a.bin");
  if (!rom) {
    SKIP("Missing ps-30a.bin");
  }
  REQUIRE(rom->size() == Board::kRomBytes);
  auto board = std::make_unique<Board>(*rom);
  unsigned first_picture = 600;
  unsigned pairs = 0, active = 0, clipped = 0, peak = 0;
  for (unsigned frame = 0; frame < 600; ++frame) {
    board->run_field();
    const auto audio = board->audio();
    pairs += static_cast<unsigned>(audio.size() / 2);
    for (int sample : audio) {
      const auto magnitude = static_cast<unsigned>(sample < 0 ? -sample : sample);
      peak = std::max(peak, magnitude);
      active += magnitude > 16;
      clipped += magnitude >= 32767;
    }
    if (first_picture != 600) {
      continue;
    }
    const auto& gpu = board->gpu();
    if ((gpu.status() & 0x800000) != 0) {
      continue;
    }
    const auto width = ((gpu.horizontal() >> 12) - (gpu.horizontal() & 4095)) / gpu.dot_divisor();
    const auto height = (gpu.vertical() >> 10) - (gpu.vertical() & 1023);
    unsigned lit = 0;
    for (unsigned y = 0; y < std::min(height, 240u); ++y) {
      for (unsigned x = 0; x < std::min(width, 640u); ++x) {
        lit += gpu.pixel(x, y) != 0xff000000;
      }
    }
    if (lit > 1024) {
      first_picture = frame;
    }
  }
  CAPTURE(first_picture, pairs, active, clipped, peak);
  CHECK(pairs > 475000);
  CHECK(pairs < 485000);
  CHECK(active > 10000);
  CHECK(clipped == 0);
  if (first_picture != 600) {
    return;
  }
  const auto& cpu = board->cpu();
  FAIL("No picture, PC " << std::hex << cpu.pc() << ", RA " << cpu.reg(31) << ", POST " << board->post()
                         << ", CAUSE " << cpu.control(cpu.kCause) << ", EPC " << cpu.control(cpu.kEpc)
                         << ", GPUSTAT " << board->gpu().status());
}

TEST_CASE("PlayStation model firmware resolves from local sets", "[psx][psxmodels][local]") {
  for (const auto& model : vitrine::cores::psx::kModels) {
    CAPTURE(model.id, model.firmware);
    vitrine::cores::testing::TestMachine machine("psx", model.id);
    machine.run(1);
  }
}

TEST_CASE("PlayStation US BIOS replay (local)", "[psx][local]") {
  using namespace vitrine::cores::testing;
  TestMachine machine("psx", "scph5501");
  check_replay(machine, 12, [](int) { return std::vector<std::string>{}; });
}

} // namespace
