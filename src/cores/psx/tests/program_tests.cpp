// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "cores/psx/board.h"
#include "cores/psx/ports.h"

#include "common/zip_reader.h"
#include "cores/shared/disc_slot.h"
#include "cores/shared/tests/test_machine.h"
#include "host/shelf/game_shelf.h"

#include <SDL3/SDL_surface.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <memory>

namespace {
using namespace vitrine::cores::testing;
using vitrine::cores::psx::Board;
using vitrine::cores::psx::Program;

TEST_CASE("PlayStation CHD licence regions (local)", "[psx][psxregions][local]") {
  const auto folder = kLocalData / "consoles/psx";
  if (!std::filesystem::is_directory(folder)) {
    SKIP("Missing local PlayStation discs");
  }
  unsigned checked = 0;
  for (const auto& entry : std::filesystem::directory_iterator(folder)) {
    const auto name = entry.path().filename().string();
    if (entry.path().extension() != ".chd") {
      continue;
    }
    const unsigned expected = name.find("(USA)") != name.npos ? 'A' :
                              name.find("(Europe)") != name.npos ? 'E' :
                              name.find("(Japan") != name.npos ? 'I' : 0;
    if (expected) {
      CAPTURE(name);
      const auto disc = vitrine::cores::DiscSlot::read_disc(entry.path());
      REQUIRE(disc != nullptr);
      CHECK(vitrine::cores::psx::Cdrom::disc_region(*disc) == expected);
      const auto found = vitrine::host::recognise_file(entry.path(), true);
      REQUIRE(found.has_value());
      REQUIRE(found->known());
      CHECK(found->machines.front().core == "psx");
      CHECK(found->machines.front().preset == (expected == 'I' ? "scph5500" : expected == 'E' ? "scph5502" : "scph5501"));
      ++checked;
    }
  }
  if (!checked) {
    SKIP("No region-labelled PlayStation CHDs");
  }
}

// The state of a game, field by field, with the recompiler and without.
TEST_CASE("PlayStation: the recompiler does what the interpreter does", "[psx][recompiler][local]") {
  const auto disc = kLocalData / "consoles/psx/Tekken 3 (USA).chd";
  if (!std::filesystem::exists(disc)) {
    SKIP("Missing local PlayStation discs");
  }
  TestMachine quick("psx", "");
  TestMachine right("psx", "");
  vitrine::emu::SettingsValues settings(right.session().factory().settings_schema());
  settings.set("recompiler", false);
  right.session().core().put_settings(settings);
  for (TestMachine* machine : {&quick, &right}) {
    machine->insert_file("cdrom", disc);
  }
  constexpr int kFrames = 900, kStep = 30;
  for (int frame = 0; frame < kFrames; frame += kStep) {
    INFO("frame " << frame);
    quick.run(kStep);
    right.run(kStep);
    REQUIRE((quick.session().save_state() == right.session().save_state()));
  }
}

TEST_CASE("PlayStation CPE entry, byte chunks and register widths", "[psx]") {
  const std::vector<std::uint8_t> file{
      'C', 'P', 'E', 1, 8, 0, 3, 0x90, 0, 0, 0, 1, 0x80, // Unit 0, PC=80010000
      1, 1, 0, 1, 0x80, 3, 0, 0, 0, 1, 2, 3,             // Unaligned three-byte section
      4, 4, 0, 0x34, 0x12, 0};                            // r1=1234, EOF
  auto board = std::make_unique<Board>(std::span<const std::byte>{});
  Program(file).install(*board);
  CHECK(board->cpu().pc() == 0x80010000);
  CHECK(board->cpu().reg(1) == 0x1234);
  CHECK(board->peek(0x10000) == 0x03020100);
  for (std::size_t i = 0; i < file.size(); ++i) {
    CHECK_THROWS_AS(Program(std::span(file).first(i)), std::runtime_error);
  }
}

TEST_CASE("PlayStation EXE sets GP and stack and clears only the requested area", "[psx]") {
  std::vector<std::uint8_t> file(2052);
  constexpr std::string_view kSignature = "PS-X EXE";
  std::copy(kSignature.begin(), kSignature.end(), file.begin());
  const auto put = [&](unsigned offset, unsigned value) {
    for (unsigned i = 0; i < 4; ++i) {
      file[offset + i] = static_cast<std::uint8_t>(value >> (i * 8));
    }
  };
  put(0x10, 0x80010000);
  put(0x14, 0x80012000);
  put(0x18, 0x80010000);
  put(0x1c, 4);
  put(0x28, 0x80010005);
  put(0x2c, 2);
  put(0x30, 0x801ff000);
  put(0x34, 16);
  put(0x800, 0x2401002a);
  auto board = std::make_unique<Board>(std::span<const std::byte>{});
  board->dma_store(0x10004, 0xffffffff);
  Program(file).install(*board);
  board->step();
  CHECK(board->cpu().reg(1) == 42);
  CHECK(board->cpu().reg(28) == 0x80012000);
  CHECK(board->cpu().reg(29) == 0x801ff010);
  CHECK(board->cpu().reg(30) == 0x801ff010);
  CHECK(board->peek(0x10004) == 0xff0000ff);
  put(0x18, 0x801fffff);
  CHECK_THROWS_AS(Program{file}, std::runtime_error);
  put(0x1c, 0xffffffff);
  CHECK_THROWS_AS(Program{file}, std::runtime_error);
}

// Only observe the BIOS entry point. The emulated instructions still run,
// including the BIOS formatter, kernel and exception handlers.
std::string run_program(Board& board, const Program& program, unsigned seconds = 3,
                        const vitrine::cores::psx::Cdrom::Disc* swap = nullptr, std::string_view stop_at = {}) {
  board.program(&program, false);
  std::string output;
  const unsigned putchar_pc = board.peek(0x200 + 0x3c * 4) & 0x1fffffff;
  const auto until = board.cpu().clock() + seconds * Board::kClock;
  while (board.cpu().clock() < until) {
    const auto& cpu = board.cpu();
    if ((cpu.pc() & 0x1fffffff) == putchar_pc) {
      const auto character = static_cast<char>(cpu.reg(4));
      if (character != '\r') {
        output += character;
      }
      if (swap && character == '\n') {
        if (output.ends_with("*** Open the shell now ***\n")) {
          board.drive().insert(nullptr, false, false);
        } else if (output.ends_with("*** Close the shell now ***\n")) {
          board.drive().insert(swap, false, false);
        } else if (output.ends_with("> Disc detected\n")) {
          break;
        }
      }
      const bool done = stop_at.empty() ? output.ends_with("Done.\n") || output.ends_with("Done\n")
                                        : output.ends_with(stop_at);
      if (done || output.size() >= 262144) {
        break;
      }
    }
    board.step();
  }
  return output;
}

std::unique_ptr<Board> us_board() {
  const auto archive = read_file(kLocalData / "firmware/psx/psu.zip");
  if (archive.empty()) {
    SKIP("Missing psu.zip");
  }
  const vitrine::ZipReader zip(std::as_bytes(std::span(archive)));
  const auto rom = zip.read("ps-30a.bin");
  REQUIRE(rom.has_value());
  return std::make_unique<Board>(*rom);
}

TEST_CASE("PlayStation Ape Escape keeps field and audio clocks together (local)", "[.psxape][local]") {
  const auto path = kLocalData / "consoles/psx/Ape Escape (USA).chd";
  if (!std::filesystem::exists(path)) {
    SKIP("Missing Ape Escape (USA)");
  }
  const auto disc = vitrine::cores::DiscSlot::read_disc(path);
  const auto board = us_board();
  board->drive().insert(disc.get(), false, true);
  std::uint64_t pairs = 0;
  for (unsigned field = 0; field < 3600; ++field) {
    const auto cycles = board->run_field();
    pairs += board->audio().size() / 2;
    CAPTURE(field);
    REQUIRE(cycles < 700000);
  }
  const auto expected = board->cpu().clock() * 48000 / Board::kClock;
  CHECK(pairs + 1 >= expected);
  CHECK(pairs <= expected + 1);
}

std::unique_ptr<Board> boot_shell() {
  auto shell = us_board();
  while (shell->cpu().pc() != Program::kShell && shell->cpu().clock() < Board::kClock * 4) {
    shell->step();
  }
  REQUIRE(shell->cpu().pc() == Program::kShell);
  return shell;
}

TEST_CASE("PlayStation interactive diagnostic programs (local)", "[psx][psxinteractive][local]") {
  const auto shell = boot_shell();
  for (std::string_view name : {"input/pad", "spu/ram-sandbox", "spu/test", "spu/stereo", "spu/toolbox",
                                "cdrom/terminal", "timer-dump"}) {
    CAPTURE(name);
    const auto folder = kLocalData / "consoles/psx-tests" / name;
    const auto file = read_file(folder / (folder.filename().string() + ".exe"));
    if (file.empty()) {
      SKIP("Missing " << name);
    }
    const Program program(file);
    auto board = std::make_unique<Board>(*shell);
    auto ports = std::make_unique<vitrine::cores::psx::Ports>();
    ports->pads[0].kind = vitrine::cores::psx::Pad::Kind::Digital;
    ports->pads[0].buttons = 0x4020; // Right and Cross
    board->attach(*ports);
    if (name == "spu/stereo" || name == "spu/toolbox") {
      board->program(&program, false);
      int left = 0, right = 0;
      bool different = false;
      for (int field = 0; field < 180; ++field) {
        board->run_field();
        if (field < 60) {
          continue;
        }
        const auto samples = board->audio();
        for (std::size_t i = 1; i < samples.size(); i += 2) {
          left = std::max(left, std::abs(samples[i - 1]));
          right = std::max(right, std::abs(samples[i]));
          different |= samples[i - 1] != samples[i];
        }
      }
      if (name == "spu/stereo") {
        CHECK(left > 0);
        CHECK(right > 0);
        CHECK(different);
      } else {
        REQUIRE(board->width() == 700);
        CHECK(std::count_if(board->picture(), board->picture() + board->width() * board->height(),
                            [](unsigned pixel) { return (pixel & 0xffffff) != 0; }) > 1000);
      }
      continue;
    }
    std::string_view marker = "PAD_X\n";
    if (name == "spu/ram-sandbox") {
      marker = "L2 - DTC --\n";
    } else if (name == "spu/test") {
      marker = "Done, crashing now...\n";
    } else if (name == "cdrom/terminal") {
      marker = "Use UART";
    } else if (name == "timer-dump") {
      marker = "TCLK0";
    }
    const auto output = run_program(*board, program, name == "spu/test" ? 10 : 2, nullptr, marker);
    INFO(output.substr(0, 400));
    CHECK(output.ends_with(marker));
    if (name == "input/pad") {
      CHECK(output.find("PAD_RIGHT") != output.npos);
    } else if (name == "spu/test") {
      CHECK(output.find("32 bit access") != output.npos);
      CHECK(output.find("written, but read") == output.npos);
    }
  }
}

TEST_CASE("PlayStation Peter Lemon program pictures (local)", "[.psxpictures][local]") {
  const auto root = kLocalData / "consoles/psx-tests/peterlemon";
  if (!std::filesystem::is_directory(root)) {
    SKIP("Missing local Peter Lemon tests");
  }
  // The 15-bit captures use a nonlinear display ramp. The shaded polygon
  // contains all 32 levels, in contrast to the four 24-bit image tests.
  using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
  const auto chart = root / "GPU/16BPP/RenderPolygon/RenderPolygon16BPP.png";
  Surface source(SDL_LoadPNG(chart.string().c_str()), SDL_DestroySurface);
  REQUIRE(source != nullptr);
  Surface ramp(SDL_ConvertSurface(source.get(), SDL_PIXELFORMAT_RGB24), SDL_DestroySurface);
  REQUIRE(ramp != nullptr);
  std::array<bool, 256> present{};
  for (int y = 0; y < ramp->h; ++y) {
    const auto* row = static_cast<const std::uint8_t*>(ramp->pixels) + y * ramp->pitch;
    for (int x = 0; x < ramp->w * 3; ++x) {
      present[row[x]] = true;
    }
  }
  REQUIRE(std::count(present.begin(), present.end(), true) == 32);
  std::array<unsigned, 32> levels{};
  unsigned index = 0;
  for (unsigned i = 0; i < present.size(); ++i) {
    if (present[i]) {
      levels[index++] = i;
    }
  }
  const auto shell = boot_shell();
  unsigned checked = 0;
  for (const auto& entry : std::filesystem::recursive_directory_iterator(root)) {
    const auto& path = entry.path();
    if (path.extension() != ".exe") {
      continue;
    }
    const auto name = path.stem().string();
    CAPTURE(name);
    auto png = path;
    png.replace_extension(".png");
    // VBLANK.png is a BMP despite the extension.
    Surface image(name == "VBLANK" ? SDL_LoadBMP(png.string().c_str()) : SDL_LoadPNG(png.string().c_str()),
                  SDL_DestroySurface);
    REQUIRE(image != nullptr);
    Surface reference(SDL_ConvertSurface(image.get(), SDL_PIXELFORMAT_ARGB8888), SDL_DestroySurface);
    REQUIRE(reference != nullptr);
    const Program program(read_file(path));
    auto board = std::make_unique<Board>(*shell);
    board->program(&program, false);
    const auto& gpu = board->gpu();
    const unsigned width = static_cast<unsigned>(reference->w);
    const unsigned height = static_cast<unsigned>(reference->h);
    REQUIRE(width <= 640);
    REQUIRE(height <= 480);
    const unsigned pitch = static_cast<unsigned>(reference->pitch / 4);
    const auto* pixels = static_cast<const std::uint32_t*>(reference->pixels);
    unsigned best = width * height;
    int peak = 0;
    for (unsigned field = 1; field <= 120; ++field) {
      board->run_field();
      for (int sample : board->audio()) {
        peak = std::max(peak, std::abs(sample));
      }
      if (field % 10 != 0) {
        continue;
      }
      unsigned differences = 0;
      for (unsigned y = 0; y < height; ++y) {
        for (unsigned x = 0; x < width; ++x) {
          const unsigned offset = y * pitch + x;
          unsigned colour = gpu.pixel(x, y);
          if ((gpu.mode() & 16) == 0) {
            colour = (levels[(colour >> 19) & 31] << 16) | (levels[(colour >> 11) & 31] << 8) |
                     levels[(colour >> 3) & 31];
          }
          differences += ((colour ^ pixels[offset]) & 0xffffff) != 0;
        }
      }
      best = std::min(best, differences);
      if (best == 0 && field >= 30) {
        break;
      }
    }
    ++checked;
    CAPTURE(best, peak, gpu.mode(), board->cpu().pc());
    CHECK(best == 0);
  }
  REQUIRE(checked == 72);
}

TEST_CASE("PlayStation executable logs through the US BIOS (local)", "[psx][local][psxprogram]") {
  const auto shell = boot_shell();
  for (const auto* name : {"cpu/cop", "gte/test-all", "dma/otc-test", "gpu/gp0-e1", "gpu/mask-bit",
                           "dma/dpcr", "spu/memory-transfer", "mdec/4bit", "mdec/8bit"}) {
    const auto folder = kLocalData / "consoles/psx-tests" / name;
    const auto file = read_file(folder / (folder.filename().string() + ".exe"));
    const auto log = read_file(folder / "psx.log");
    if (file.empty() || log.empty()) {
      SKIP("Missing " << name);
    }
    auto board = std::make_unique<Board>(*shell);
    auto output = run_program(*board, Program(file));
    std::string expected(log.begin(), log.end());
    std::erase(expected, '\r');
    // The cpu/cop capture prefixes each line with the monitor prompt.
    if (expected.starts_with("% ")) {
      for (auto at = expected.find("% "); at != std::string::npos; at = expected.find("% ", at)) {
        expected.erase(at, 2);
      }
    }
    INFO(name << " PC " << std::hex << board->cpu().pc() << " RA " << board->cpu().reg(31)
              << " putchar " << board->peek(0x2f0));
    // The binaries include ResetGraph diagnostics before the test banner.
    // Some also report extra results compared to the supplied captures.
    const auto banner = output.find(name);
    REQUIRE(banner != std::string::npos);
    output.erase(0, banner);
    if (expected.starts_with("gte/test-all")) {
      expected.insert(expected.find("Done."), "Total tests: 1150\n");
    } else if (expected.starts_with("mdec/")) {
      // The current common/mdec.cpp fixes BS at 32 words even for 8-
      // and 16-word outputs. BC underflows and the helper logs a timeout
      // after the first transfer. Check that diagnostic and every output byte.
      const bool four = expected.starts_with("mdec/4bit");
      const auto first = expected.find("mdec_readDecodedDma");
      const auto end = expected.find(" ok", first);
      REQUIRE(end != std::string::npos);
      expected.replace(first, end - first,
                       std::string("mdec_readDecodedDma(addr=") + (four ? "0x801ffd98, bytes=0x20" : "0x801ffd78, bytes=0x40") +
                       ", [blockSize=0x20])... mdec_readDecodedDma timeout, CH_BASE_ADDR: " +
                       (four ? "0x001ffe18" : "0x001ffdf8") +
                       ", CH_BLOCK_ADDR: 0xffff0020, CH_CONTROL_ADDR: 0x01000200\n");
    } else if (expected.starts_with("spu/memory-transfer")) {
      expected.insert(expected.find("pass - testControlBits"),
                      "pass - testDMAWriteToRamSyncMode0\npass - testDMAReadToRamSyncMode0\n");
    } else if (expected.starts_with("dma/otc-test")) {
      expected.insert(expected.find("pass - testOtcWontStart"), "pass - testOtcBigTransfer\n");
      expected.insert(expected.find("pass - testOtcStandardWithMasterDisabled"),
                      "pass - testOtcControlBitsAfterTransferWithChopping\n");
    }
    output.erase(output.find_last_not_of('\n') + 1);
    expected.erase(expected.find_last_not_of('\n') + 1);
    CHECK(output == expected);
  }
}

TEST_CASE("PlayStation GPU revision and display programs (local)", "[psx][local][psxdisplay]") {
  const auto shell = boot_shell();
  for (std::string_view name : {"version-detect", "animated-triangle", "benchmark"}) {
    CAPTURE(name);
    const auto folder = kLocalData / "consoles/psx-tests/gpu" / name;
    const auto file = read_file(folder / (std::string(name) + ".exe"));
    if (file.empty()) {
      SKIP("Missing " << name);
    }
    auto board = std::make_unique<Board>(*shell);
    const Program program(file);
    if (name == "version-detect") {
      const auto output = run_program(*board, program, 1);
      INFO(output);
      CHECK(output.find("GPU version 2") != std::string::npos);
      continue;
    }
    board->program(&program, false);
    for (int i = 0; i < 45; ++i) {
      board->run_field();
    }
    REQUIRE(board->width() == 350);
    REQUIRE(board->height() == 240);
    const auto* pixels = board->picture();
    if (name == "benchmark") {
      const auto png = folder / "screenshot.png";
      if (!std::filesystem::exists(png)) {
        SKIP("Missing benchmark screenshot");
      }
      using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
      Surface image(SDL_LoadPNG(png.string().c_str()), SDL_DestroySurface);
      REQUIRE(image != nullptr);
      REQUIRE(image->w == 320);
      REQUIRE(image->h == 240);
      Surface reference(SDL_ConvertSurface(image.get(), SDL_PIXELFORMAT_ARGB8888), SDL_DestroySurface);
      REQUIRE(reference != nullptr);
      unsigned differences = 0;
      for (unsigned y = 0; y < 240; ++y) {
        // Two lines of live measurements and an extra frame counter in this build.
        if (y >= 64 && y < 88) {
          continue;
        }
        const auto* row = static_cast<const std::uint32_t*>(reference->pixels) +
                          y * static_cast<unsigned>(reference->pitch / 4);
        for (unsigned x = 0; x < 320; ++x) {
          differences += ((pixels[y * 350 + x + 14] ^ row[x]) & 0xf8f8f8) != 0;
        }
      }
      CHECK(differences == 0);
    } else {
      const auto centre = pixels[120 * 350 + 174];
      CHECK(centre != 0xff000000);
      CHECK(centre != 0xffffffff);
      const std::vector<std::uint32_t> previous(pixels, pixels + 350 * 240);
      for (int i = 0; i < 10; ++i) {
        board->run_field();
      }
      unsigned changed = 0;
      for (unsigned i = 0; i < previous.size(); ++i) {
        changed += previous[i] != pixels[i];
      }
      CHECK(changed > 10000);
    }
  }
}

TEST_CASE("PlayStation CD programs and drive logs (local)", "[.psxdrive][local]") {
  const auto path = kLocalData / "consoles/psx/Ridge Racer (USA).chd";
  if (!std::filesystem::exists(path)) {
    SKIP("Missing Ridge Racer (USA)");
  }
  const auto disc = vitrine::cores::DiscSlot::read_disc(path);
  const auto shell = boot_shell();
  for (std::string_view name : {"disc-swap", "getloc", "timing"}) {
    CAPTURE(name);
    const auto folder = kLocalData / "consoles/psx-tests/cdrom" / name;
    const auto file = read_file(folder / (std::string(name) + ".exe"));
    const auto log = read_file(folder / "psx.log");
    if (file.empty() || log.empty()) {
      SKIP("Missing " << name);
    }
    auto board = std::make_unique<Board>(*shell);
    board->drive().insert(disc.get(), false, true);
    auto output = run_program(*board, Program(file), name == "timing" ? 25 : 6,
                              name == "disc-swap" ? disc.get() : nullptr);
    std::string expected(log.begin(), log.end());
    std::erase(expected, '\r');
    const auto start = output.find("cdrom/");
    if (start != std::string::npos) {
      output.erase(0, start);
    }
    output.erase(output.find_last_not_of('\n') + 1);
    expected.erase(expected.find_last_not_of('\n') + 1);
    INFO(output);
    CHECK((output == expected));
  }
}

TEST_CASE("PlayStation MDEC manual register trace (local)", "[psx][mdectrace][local]") {
  const auto folder = kLocalData / "consoles/psx-tests/mdec/step-by-step-log";
  const auto file = read_file(folder / "step-by-step-log.exe");
  const auto log = read_file(folder / "psx.log");
  if (file.empty() || log.empty()) {
    SKIP("Missing MDEC trace");
  }
  auto board = boot_shell();
  auto output = run_program(*board, Program(file), 30);
  std::string expected(log.begin(), log.end());
  std::erase(expected, '\r');
  for (auto* text : {&output, &expected}) {
    const auto start = text->find("----- MDECin");
    REQUIRE(start != std::string::npos);
    text->erase(0, start);
    text->erase(text->find_last_not_of('\n') + 1);
  }
  const auto difference = std::mismatch(output.begin(), output.end(), expected.begin(), expected.end());
  const auto at = static_cast<std::size_t>(difference.first - output.begin());
  INFO("PC " << std::hex << board->cpu().pc() << std::dec << " bytes " << output.size() << "/" << expected.size()
             << " first difference " << at << " got " << output.substr(at, 120) << " expected " << expected.substr(at, 120));
  CHECK((output == expected));
  const auto data = expected.rfind("   0: ");
  REQUIRE(data != std::string::npos);
  CHECK(output.ends_with(expected.substr(data)));
}

TEST_CASE("PlayStation timing and bus captures (local)", "[.psxtiming][local]") {
  const auto shell = boot_shell();
  for (std::string_view name : {"cpu/access-time", "cpu/code-in-io", "cpu/io-access-bitwidth", "dma/chain-looping",
                                "dma/chopping", "dma/dpcr", "timers", "gpu/bandwidth"}) {
    CAPTURE(name);
    const auto folder = kLocalData / "consoles/psx-tests" / name;
    const auto file = read_file(folder / (folder.filename().string() + ".exe"));
    const auto log = read_file(folder / "psx.log");
    if (file.empty() || log.empty()) {
      SKIP("Missing " << name);
    }
    auto board = std::make_unique<Board>(*shell);
    auto output = run_program(*board, Program(file), name == "timers" || name == "gpu/bandwidth" ? 20 : 5);
    std::string expected(log.begin(), log.end());
    std::erase(expected, '\r');
    const auto banner = output.find(expected.substr(0, expected.find('\n')));
    if (banner != std::string::npos) {
      output.erase(0, banner);
    }
    if (name == "timers" && output.find("Detected NTSC") != std::string::npos) {
      // The builds print different SDK addresses before the measurements.
      output.erase(0, output.find("Detected NTSC"));
      expected.erase(0, expected.find("Detected NTSC"));
    }
    expected.erase(expected.find_last_not_of('\n') + 1);
    output.erase(output.find_last_not_of('\n') + 1);
    const auto difference = std::mismatch(output.begin(), output.end(), expected.begin(), expected.end());
    const auto at = static_cast<std::size_t>(difference.first - output.begin());
    const unsigned context = name == "dma/chain-looping" ? 420 : 120;
    INFO("PC " << std::hex << board->cpu().pc() << std::dec << " bytes " << output.size() << "/" << expected.size()
               << " first difference " << at << " got " << output.substr(at, context)
               << " expected " << expected.substr(at, context));
    CHECK((output == expected));
  }
}

// The hardware captures include the off-screen pages. Compare all fifteen
// colour bits, ignoring how a PNG writer expands five bits to eight.
void compare_vram(bool mdec) {
  const auto shell = boot_shell();
  constexpr const char* kGpu[] = {"clipping", "clut-cache", "lines", "quad", "rectangles", "texture-flip",
                                  "texture-overflow", "transparency", "triangle", "uv-interpolation",
                                  "vram-to-vram-overlap"};
  constexpr const char* kMdec[] = {"4bit", "8bit", "frame-15bit", "frame-15bit-dma", "frame-24bit",
                                   "frame-24bit-dma", "movie-15bit", "movie-24bit"};
  for (const auto* name : mdec ? std::span<const char* const>(kMdec) : std::span<const char* const>(kGpu)) {
    CAPTURE(name);
    const bool frame_test = std::string_view(name).starts_with("frame");
    const bool movie = std::string_view(name).starts_with("movie");
    const bool manual = frame_test && !std::string_view(name).ends_with("-dma");
    const unsigned stripe = std::string_view(name) == "frame-24bit" ? 24 : 16;
    const auto folder = kLocalData / "consoles/psx-tests" / (mdec ? "mdec" : "gpu") /
                        (movie ? "movie" : frame_test ? "frame" : name);
    const auto file = read_file(folder / (std::string(name) + ".exe"));
    const auto png = folder / (frame_test || movie ? "vram" + std::string(name + 5, 6) + ".png" : "vram.png");
    if (file.empty() || !std::filesystem::exists(png)) {
      SKIP("Missing " << name);
    }
    using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
    Surface image(SDL_LoadPNG(png.string().c_str()), SDL_DestroySurface);
    REQUIRE(image != nullptr);
    REQUIRE(image->w == 1024);
    REQUIRE(image->h == 512);
    Surface converted(SDL_ConvertSurface(image.get(), SDL_PIXELFORMAT_ABGR1555), SDL_DestroySurface);
    REQUIRE(converted != nullptr);
    const Program program(file);
    auto board = std::make_unique<Board>(*shell);
    board->program(&program, false);
    unsigned best = 1024 * 512 + 1;
    unsigned undefined_colours = 0;
    unsigned first = 0, actual = 0, expected = 0;
    // The programs redraw after VSync. Sample just before the blanking
    // interrupt instead of midway through the following frame's clear.
    const unsigned limit = movie ? 1500 : std::string_view(name) == "texture-flip" ? 300 : frame_test ? 120 : 45;
    const bool black_border = std::string_view(name) == "transparency";
    const bool lines = std::string_view(name) == "lines";
    for (unsigned frame = 0; frame < limit && best != 0; ++frame) {
      const auto stop = board->cpu().clock() + Board::kClock / 40;
      do {
        board->step();
      } while (board->line() == 239 && board->cpu().clock() < stop);
      while (board->line() != 239 && board->cpu().clock() < stop) {
        board->step();
      }
      const auto pixels = board->gpu().vram();
      unsigned differences = 0, mismatch = 0, undefined = 0;
      for (unsigned y = 0; y < 512; ++y) {
        const auto* row = static_cast<const std::uint16_t*>(converted->pixels) + y * static_cast<unsigned>(converted->pitch / 2);
        for (unsigned x = 0; x < 1024; ++x) {
          const auto index = y * 1024 + x;
          // gpu/transparency calls clearScreen (black) before its 320x240
          // pattern. The older capture has white padding. Check both fills.
          if (black_border && (x >= 320 || y >= 240) &&
              (pixels[index] & 0x7fff) == 0 && (row[x] & 0x7fff) == 0x7fff) {
            continue;
          }
          unsigned target = row[x];
          if (manual && y < 240 && x < 20 * stripe) {
            // The CPU helper waits for another word after its last read,
            // so it never uploads the last stripe. In 24-bit mode it
            // copies the two adjacent 8x8 blocks in native FIFO order.
            if (x >= 19 * stripe) {
              target = 0;
            } else if (stripe == 24) {
              const unsigned part = (y & 7) * 24 + x % 24;
              const unsigned sx = x - x % 24 + (part / 96) * 12 + part % 12;
              const unsigned sy = (y & ~7u) + (part / 12) % 8;
              target = static_cast<const std::uint16_t*>(converted->pixels)[
                  sy * static_cast<unsigned>(converted->pitch / 2) + sx];
            }
          }
          if (((pixels[index] ^ target) & 0x7fff) != 0) {
            // gpu/lines sets RGB2 twice, leaving RGB3 uninitialised for
            // the closing segment of each four-point Gouraud polyline.
            if (lines && y >= 140 && y < 172 && (x == y + 10 || x == y + 70)) {
              ++undefined;
              continue;
            }
            if (differences == 0) {
              mismatch = index;
            }
            ++differences;
          }
        }
      }
      if (differences < best) {
        undefined_colours = undefined;
        best = differences;
        first = mismatch;
        actual = pixels[first] & 0x7fff;
        const auto stride = static_cast<unsigned>(converted->pitch / 2);
        expected = static_cast<const std::uint16_t*>(converted->pixels)[first / 1024 * stride + first % 1024] & 0x7fff;
      }
    }
    INFO("First difference at " << first % 1024 << "," << first / 1024 << " got " << std::hex << actual
                                << " expected " << expected << " PC " << board->cpu().pc());
    CHECK(best == 0);
    if (lines) {
      CHECK((undefined_colours == 0 || undefined_colours == 64));
    }
  }
}

TEST_CASE("PlayStation GPU programs against console VRAM (local)", "[psx][psxvram][local]") {
  compare_vram(false);
}

TEST_CASE("PlayStation MDEC programs against console VRAM (local)", "[psx][mdecvram][local]") {
  compare_vram(true);
}

} // namespace
