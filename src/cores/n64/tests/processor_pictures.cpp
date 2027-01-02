// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/n64/machine.h"

#include "common/compress.h"
#include "cores/shared/tests/test_machine.h"
#include "media/preview/picture.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <vector>

namespace vitrine::cores::n64 {
namespace {

// These reference pictures are non-interlaced RGB or RGBA PNGs. Limit
// decoding to the formats and dimensions in the example collection.
struct Picture {
  unsigned width = 0;
  unsigned height = 0;
  std::vector<std::uint32_t> rgb;
};

std::uint32_t number(const std::uint8_t* bytes) {
  return (static_cast<std::uint32_t>(bytes[0]) << 24) | (static_cast<std::uint32_t>(bytes[1]) << 16) |
         (static_cast<std::uint32_t>(bytes[2]) << 8) | bytes[3];
}

int paeth(int left, int up, int corner) {
  const int horizontal = std::abs(up - corner);
  const int vertical = std::abs(left - corner);
  const int diagonal = std::abs(left + up - 2 * corner);
  if (horizontal <= vertical && horizontal <= diagonal) {
    return left;
  }
  return vertical <= diagonal ? up : corner;
}

Picture reference(const std::filesystem::path& path) {
  const auto bytes = testing::read_file(path);
  REQUIRE(bytes.size() >= 33);
  REQUIRE(number(bytes.data()) == 0x89504e47);
  REQUIRE(bytes[24] == 8);
  REQUIRE((bytes[25] == 2 || bytes[25] == 6));
  REQUIRE(bytes[28] == 0);
  const unsigned channels = bytes[25] == 2 ? 3 : 4;
  Picture picture;
  picture.width = number(bytes.data() + 16);
  picture.height = number(bytes.data() + 20);
  REQUIRE(((picture.width == 160 && picture.height == 120) ||
           ((picture.width == 320 || picture.width == 400 || picture.width == 640) &&
            (picture.height == 240 || picture.height == 480))));
  std::vector<std::uint8_t> compressed;
  for (std::size_t offset = 8; offset + 12 <= bytes.size();) {
    const auto size = number(bytes.data() + offset);
    REQUIRE(size <= bytes.size() - offset - 12);
    if (number(bytes.data() + offset + 4) == 0x49444154) { // IDAT
      const auto* data = bytes.data() + offset + 8;
      compressed.insert(compressed.end(), data, data + size);
    }
    offset += 12 + size;
  }
  const auto stride = picture.width * channels + 1;
  std::vector<std::uint8_t> raw(stride * picture.height);
  REQUIRE(zlib_inflate_into(compressed, raw) == raw.size());
  for (unsigned row = 0; row < picture.height; ++row) {
    const auto start = row * stride;
    const auto filter = raw[start];
    REQUIRE(filter <= 4);
    for (unsigned i = 1; i < stride; ++i) {
      const auto at = start + i;
      const int left = i <= channels ? 0 : raw[at - channels];
      const int up = row == 0 ? 0 : raw[at - stride];
      const int corner = row == 0 || i <= channels ? 0 : raw[at - stride - channels];
      const int predictors[]{0, left, up, (left + up) / 2, paeth(left, up, corner)};
      raw[at] = static_cast<std::uint8_t>(raw[at] + predictors[filter]);
    }
    for (unsigned i = 1; i < stride; i += channels) {
      const auto* pixel = raw.data() + start + i;
      picture.rgb.push_back((static_cast<unsigned>(pixel[0]) << 16) | (pixel[1] << 8) | pixel[2]);
    }
  }
  return picture;
}

// Compare the source framebuffer before VI filtering,
// at the precision of the actual framebuffer, including the PASS/FAIL text.
std::size_t differences(const Machine& board, const Picture& expected, media::Picture* capture = nullptr) {
  std::array<std::uint32_t, 8> line{};
  board.peek_line(0x04400000, line);
  const auto format = line[0] & 3;
  const auto origin = line[1] & 0xffffff;
  if (format < 2 || (line[2] & 0xfff) != expected.width) {
    return expected.rgb.size();
  }
  const unsigned bytes = format == 3 ? 4 : 2;
  // Some reference PNGs display a 240-line field at 480 lines. Use the
  // VI source step to distinguish these from true high-resolution frames.
  const bool interlaced = (line[0] & 0x40) != 0;
  board.peek_line(0x04400020, line);
  const auto step = line[5] & 0xfff;
  const bool double_rows = expected.height == 480 && step == 1024;
  // The programs can move the origin one row down for the second
  // field. Compare both offsets when it is safe to read the previous row.
  const auto stride = expected.width * bytes;
  std::size_t best = expected.rgb.size();
  const unsigned fields = interlaced ? 2 : 1;
  for (unsigned field = 0; field < fields && origin >= field * stride; ++field) {
    const auto address = origin - field * stride;
    if ((address & 31) != 0) {
      continue;
    }
    std::size_t different = 0;
    std::vector<std::uint32_t> pixels;
    if (capture) {
      pixels.reserve(expected.rgb.size());
    }
    for (unsigned i = 0; i < expected.rgb.size(); ++i) {
      const auto source = double_rows ? (i / expected.width / 2) * expected.width + i % expected.width : i;
      const auto offset = source * bytes;
      if ((offset & 31) == 0) {
        board.peek_line(address + offset, line);
      }
      const auto word = line[(offset >> 2) & 7];
      auto rgb = word >> 8;
      if (format == 2) {
        const auto pixel = (offset & 2) == 0 ? word >> 16 : word & 0xffff;
        rgb = ((pixel & 0xf800) << 8) | ((pixel & 0x7c0) << 5) | ((pixel & 0x3e) << 2);
      }
      different += rgb != (expected.rgb[i] & (format == 3 ? 0xffffffu : 0xf8f8f8u));
      if (capture) {
        pixels.push_back(0xff000000 | (rgb >> 16) | (rgb & 0xff00) | ((rgb & 255) << 16));
      }
    }
    if (capture && (different < best || capture->rgba.empty())) {
      capture->width = static_cast<int>(expected.width);
      capture->height = static_cast<int>(expected.height);
      capture->rgba = std::move(pixels);
    }
    best = std::min(best, different);
  }
  return best;
}

void check_pictures(std::initializer_list<const char*> groups, std::uint64_t budget = 200000000) {
  const auto root = testing::kLocalData / "consoles/n64/tests/peterlemon";
  for (const auto* group : groups) {
    if (!std::filesystem::is_directory(root / group)) {
      SKIP((root / group).string());
    }
    std::vector<std::filesystem::path> programs;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(root / group)) {
      if (entry.path().extension() == ".N64" || entry.path().extension() == ".n64") {
        programs.push_back(entry.path());
      }
    }
    REQUIRE_FALSE(programs.empty());
    std::sort(programs.begin(), programs.end());
    for (const auto& path : programs) {
      DYNAMIC_SECTION(path.lexically_relative(root).generic_string()) {
        auto png = path;
        png.replace_extension(".png");
        if (!std::filesystem::exists(png)) {
          SKIP(png.string());
        }
        const auto expected = reference(png);
        std::ifstream input(path, std::ios::binary);
        std::vector<std::uint8_t> image(static_cast<std::size_t>(std::filesystem::file_size(path)));
        REQUIRE(input.read(reinterpret_cast<char*>(image.data()), static_cast<std::streamsize>(image.size())).good());
        Cartridge cartridge;
        REQUIRE(cartridge.load(image));
        auto board = std::make_unique<Machine>();
        for (bool compile : {false, true}) {
          CAPTURE(compile);
          board->use_recompiler(compile);
          board->power(cartridge, true);
          std::size_t mismatch = expected.rgb.size();
          // The static Mandelbrot programs render from the bottom up and
          // may spend 192 iterations on every pixel before entering idle.
          const bool mandelbrot = path.parent_path().parent_path().filename() == "Mandelbrot";
          const std::uint64_t interval = mandelbrot ? 50000000 : 5000000;
          const std::uint64_t limit = mandelbrot ? 3200000000ull : budget;
          for (auto time = interval; time <= limit && mismatch != 0; time += interval) {
            board->run(time);
            mismatch = differences(*board, expected);
          }
          // Opt in by creating the scratch directory before a local run.
          const auto folder = std::filesystem::path(VITRINE_SOURCE_DIR) / "build/n64-pictures";
          if (std::filesystem::is_directory(folder)) {
            media::Picture capture;
            differences(*board, expected, &capture);
            if (!capture.rgba.empty()) {
              auto name = path.lexically_relative(root).generic_string();
              std::replace(name.begin(), name.end(), '/', '_');
              const auto bytes = media::png_file(capture);
              std::ofstream file(folder / (name + (compile ? ".jit.png" : ".cpu.png")), std::ios::binary);
              file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
              REQUIRE(file.good());
            }
          }
          CAPTURE(board->cpu().pc(), board->cpu().clocks());
          CHECK(mismatch == 0);
        }
      }
    }
  }
}

TEST_CASE("Nintendo 64 processor example framebuffers (local)", "[n64][local][peterlemon][.slow]") {
  check_pictures({"CPUTest", "CP1"});
}

TEST_CASE("Nintendo 64 RSP example framebuffers (local)", "[n64][local][peterlemon][rsppictures][.slow]") {
  check_pictures({"RSPTest"});
}

TEST_CASE("Nintendo 64 RDP example framebuffers (local)", "[n64][local][peterlemon][rdppictures][.slow]") {
  // RDPTest takes over twenty NTSC fields to initialise the display.
  check_pictures({"RDPTest", "RDP"}, 60000000);
}

} // namespace
} // namespace vitrine::cores::n64
