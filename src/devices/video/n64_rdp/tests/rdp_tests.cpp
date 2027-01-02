// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/n64_rdp/drawing.h"
#include "devices/video/n64_rdp/software.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>

namespace vitrine::devices::n64_rdp {

TEST_CASE("RDP accepts a split shaded textured depth triangle only when complete", "[n64][rdp]") {
  struct Recorder {
    unsigned calls = 0;
    unsigned syncs = 0;
    void submit(const Command&) { ++calls; }
    void finish() { ++syncs; }
  } renderer;
  Processor dp;
  dp.write(0, 0);
  dp.write(1, 0);
  CHECK(dp.read(3) == 0xa8);
  dp.write(1, 8);
  dp.accept(0xcf00000000000000, renderer);
  CHECK_FALSE(dp.active());
  CHECK(renderer.calls == 0);
  dp.write(1, 23 * 8);
  for (int i = 1; i < 21; ++i) {
    dp.accept(0, renderer);
  }
  CHECK(renderer.calls == 0);
  dp.accept(0, renderer);
  CHECK(renderer.calls == 1);
  CHECK(dp.accept(0xe900000000000000, renderer));
  CHECK(renderer.calls == 2);
  CHECK(renderer.syncs == 1);
  CHECK(dp.read(3) == 0x80);
  CHECK_FALSE(dp.active());
}

TEST_CASE("RDP fill follows halfword parity, scissor and hidden bits", "[n64][rdp]") {
  std::array<std::uint8_t, 64> ram{};
  std::array<std::uint8_t, 8> hidden{};
  Software renderer;
  renderer.bind(ram, hidden);
  renderer.submit({{0xff10000700000000}}); // RGBA16, eight pixels per row
  renderer.submit({{0xed0040040001400c}}); // scissor (1,1) to (5,3)
  renderer.submit({{0xef30000000000000}});
  renderer.submit({{0xf7000000ffff1234}});
  renderer.submit({{0xf601000800000000}}); // through (4,2) inclusive
  for (unsigned y = 0; y < 4; ++y) {
    for (unsigned x = 0; x < 8; ++x) {
      const auto p = y * 8 + x;
      const bool drawn = x >= 1 && x <= 4 && y >= 1 && y <= 2;
      const auto colour = (ram[p * 2] << 8) | ram[p * 2 + 1];
      CHECK(colour == (drawn ? (x & 1) ? 0x1234 : 0xffff : 0));
      CHECK(((hidden[p / 4] >> (p % 4 * 2)) & 3) == (drawn && !(x & 1) ? 3 : 0));
    }
  }
}

TEST_CASE("RDP depth encoding preserves every code and rounds down", "[n64][rdp]") {
  for (unsigned code = 0; code <= 0x3fff; ++code) {
    const auto z = expand_z(code);
    REQUIRE(compress_z(z) == code);
    if (code) {
      REQUIRE(compress_z(z - 1) == code - 1);
    }
  }
  CHECK(pack_depth(0x3ffff, 0x8000) == 0x3ffff);
  CHECK(pack_depth(0, 0) == 0);
}

TEST_CASE("RDP byte targets alternate colour lanes and read intensity", "[n64][rdp]") {
  std::array<std::uint8_t, 16> ram{};
  std::array<std::uint8_t, 2> hidden{};
  Software renderer;
  renderer.bind(ram, hidden);
  renderer.submit({{0xff88000300000000}});
  renderer.submit({{0xed00000000010010}});
  renderer.submit({{0xef0000f080000000}});
  renderer.submit({{0xf90000001235abff}});
  renderer.submit({{0xf601000400000000}});
  CHECK(ram[0] == 0x12);
  CHECK(ram[1] == 0x35);
  CHECK(ram[2] == 0x12);
  CHECK(ram[3] == 0x35);
  CHECK(ram[4] == 0);
  CHECK(hidden[0] == 0x0f);
  renderer.submit({{0xef1000f020000000}});
  renderer.submit({{0xf9000000abcdefff}});
  renderer.submit({{0xf601000400000000}});
  CHECK(ram[0] == 0xab);
  CHECK(ram[1] == 0xcd);
  renderer.submit({{0xef0000f040000040}});
  renderer.submit({{0xf601000400000000}});
  CHECK(ram[0] == 0xab);
  CHECK(ram[1] == 0xcd);
}

TEST_CASE("RDP one-cycle rectangles test primitive depth before writing colour", "[n64][rdp]") {
  std::array<std::uint8_t, 64> ram{};
  std::array<std::uint8_t, 8> hidden{};
  Software renderer;
  renderer.bind(ram, hidden);
  ram.fill(255);
  hidden.fill(255);
  renderer.submit({{0xff10000300000000}});
  renderer.submit({{0xfe00000000000020}});
  renderer.submit({{0xed00000000010010}});
  renderer.submit({{0xef00000080000034}});
  renderer.submit({{0xf9000000ff0000ff}});
  renderer.submit({{0xee00000001000000}});
  renderer.submit({{0xf600800800000000}});
  CHECK(ram[0] == 0xf8);
  CHECK(ram[1] == 1);
  CHECK(ram[4] == 255);
  CHECK(ram[16] == 255);
  renderer.submit({{0xf900000000ff00ff}});
  renderer.submit({{0xee00000002000000}});
  renderer.submit({{0xf600800800000000}});
  CHECK(ram[0] == 0xf8);
  renderer.submit({{0xee00000000800000}});
  renderer.submit({{0xf600800800000000}});
  CHECK(ram[0] == 7);
  CHECK(ram[1] == 0xc1);
}

TEST_CASE("RDP diagonal triangles split all eight coverage samples without overlap", "[n64][rdp]") {
  const Command a{{0x0880001000100000, 0, 0, 0x00040000ffff0000}};
  const Command b{{0x0800001000100000, 0, 0x0004000000000000, 0x00040000ffff0000}};
  constexpr std::uint64_t kScissor = 0xed00000000010010;
  const auto first = Primitive::triangle(a), second = Primitive::triangle(b);
  for (int y = 0; y < 4; ++y) {
    const auto left = first.span(y, kScissor);
    const auto right = second.span(y, kScissor);
    CHECK(left.coverage(3 - y) == 0x17);
    for (int x = 0; x < 4; ++x) {
      CHECK((left.coverage(x) & right.coverage(x)) == 0);
      CHECK((left.coverage(x) | right.coverage(x)) == 255);
    }
  }
  CHECK(first.span(4, kScissor).coverage(0) == 0);
  CHECK(first.span(0, 0xed00200000010010).coverage(0) == 0xaa);
}

TEST_CASE("RDP full coverage agrees with all eight samples on clipped spans", "[n64][rdp]") {
  Primitive shape;
  shape.flip = true;
  shape.top = 1;
  shape.bottom = shape.middle = 15;
  for (int edge = 0; edge < 8; ++edge) {
    shape.major = {edge * 4096, 2048};
    shape.upper = {(64 - edge) * 4096, -2048};
    for (int y = 0; y < 4; ++y) {
      const auto span = shape.span(y, 0xed0020000001e010);
      for (int x = 0; x < 8; ++x) {
        unsigned expected = 0;
        for (unsigned bit = 0; bit < 8; ++bit) {
          const int position = x * 8 + static_cast<int>((bit & 1) * 4 + (bit & 2));
          if (position >= span.lo[bit / 2] && position < span.hi[bit / 2]) {
            expected |= 1u << bit;
          }
        }
        CHECK(span.coverage(x) == expected);
      }
    }
  }
}

TEST_CASE("RDP second texel selection includes swapped alpha multipliers", "[n64][rdp]") {
  Combiner combiner(0, 0, 0);
  CHECK_FALSE(combiner.uses_second_texel());
  combiner.rgb[0].c = 9;
  CHECK(combiner.uses_second_texel());
  combiner.rgb[0].c = 8;
  CHECK_FALSE(combiner.uses_second_texel());
  combiner.rgb[1].c = 8;
  CHECK(combiner.uses_second_texel());
  combiner.rgb[1].c = 9;
  CHECK_FALSE(combiner.uses_second_texel());
  combiner.alpha[1].d = 1;
  CHECK(combiner.uses_second_texel());
}

TEST_CASE("RDP shade coefficients interpolate along a span and store edge coverage", "[n64][rdp]") {
  std::array<std::uint8_t, 64> ram{};
  std::array<std::uint8_t, 8> hidden{};
  Software renderer;
  renderer.bind(ram, hidden);
  renderer.submit({{0xff18000300000000}});
  renderer.submit({{0xed00000000010010}});
  renderer.submit({{0xef00000000000008}});
  renderer.submit({{0xfc00000000000104}}); // D = shade, alpha D = shade
  Command triangle{{0x0c80001000100000, 0, 0, 0x00040000ffff0000}};
  triangle.words[4] = 0x00100020003000ff;
  triangle.words[5] = 0x0008000000000000;
  renderer.submit(triangle);
  CHECK(ram[0] == 16);
  CHECK(ram[1] == 32);
  CHECK(ram[2] == 48);
  CHECK(ram[3] == 224);
  CHECK(ram[4] == 24);
  CHECK(ram[15] == 96);
  CHECK(ram[63] == 0);
}

TEST_CASE("RDP textured rectangles preserve TMEM odd-row swaps and both combine cycles", "[n64][rdp]") {
  std::array<std::uint8_t, 128> ram{};
  std::array<std::uint8_t, 16> hidden{};
  constexpr std::array<std::uint8_t, 16> kTexels{0xf8, 1, 0x07, 0xc1, 0,    0x3f, 0xff, 0xff,
                                                 0,    1, 0xf8, 0x3f, 0xff, 0xc1, 0x07, 0xff};
  std::copy(kTexels.begin(), kTexels.end(), ram.begin() + 64);
  Software renderer;
  renderer.bind(ram, hidden);
  renderer.submit({{0xff10000300000000}});
  renderer.submit({{0xed00000000010008}});
  renderer.submit({{0xfd10000300000040}});
  renderer.submit({{0xf510020000000000}});
  renderer.submit({{0xf40000000000c004}});
  CHECK(renderer.tmem()[8] == kTexels[12]);
  CHECK(renderer.tmem()[12] == kTexels[8]);
  for (unsigned cycle = 0; cycle < 3; ++cycle) {
    CAPTURE(cycle);
    std::fill_n(ram.begin(), 16, 0);
    renderer.submit({{0xef000c0000000000ULL | (std::uint64_t{cycle} << 52)}});
    renderer.submit({{cycle == 1 ? 0xfc00000000008200ULL : 0xfc00000000000041ULL}});
    if (cycle == 2) {
      renderer.submit({{0xe400c00400000000, 0x0000000010000400}});
    } else {
      renderer.submit({{0xe401000800000000, 0x0000000004000400}});
    }
    CHECK(std::ranges::equal(kTexels, std::span(ram).first(16)));
  }
}

TEST_CASE("RDP dither thresholds and alpha coverage use different precision", "[n64][rdp]") {
  Colour value{6, 7, 255, 255};
  const Dither magic(0, 1, 0, 0);
  magic.round(value);
  CHECK(value[0] == 6);
  CHECK(value[1] == 8);
  CHECK(value[2] == 255);
  CHECK(magic.alpha == 6);
  CHECK(Dither(5, 1, 0, 0).alpha == 3);
  CHECK(Dither(15, 1, 0, 0).alpha == 0);
  unsigned coverage = 7;
  CHECK(magic.modulate(254, coverage, 0) == 255);
  CHECK(magic.modulate(100, coverage, 0x3000) == 88);
  CHECK(coverage == 2);
  CHECK(magic.modulate(255, coverage, 0x3000) == 64);
  CHECK(coverage == 2);
}

TEST_CASE("RDP final blender pass bypasses opaque interpolation", "[n64][rdp]") {
  const Colour red{255, 0, 0, 255}, blue{0, 0, 255, 224};
  Blender blender{{}, {}, 0x00404000};
  CHECK(blender.apply(red, blue, 0, false, true, true) == red);
  const Colour half{255, 0, 0, 128};
  const Colour mixed{127, 0, 127, 128};
  CHECK(blender.apply(half, blue, 0, false, true, true) == mixed);
  CHECK(blender.apply(half, blue, 0, true, false, true) == mixed);
  blender.modes |= 128;
  CHECK(blender.apply(half, blue, 0, false, false, false) == blue);
}

TEST_CASE("RDP texture gradients select adjacent mipmaps and feed both combiners", "[n64][rdp]") {
  constexpr auto kLod = 1ULL << 48;
  CHECK(texture_step(-32) == 31);
  CHECK(texture_step(32) == 32);
  CHECK(texture_lod(31, 2, 0, kLod).second == 0);
  CHECK(texture_lod(32, 2, 0, kLod).second == 1);
  const auto middle = texture_lod(96, 3, 0, kLod);
  CHECK(middle.first == 1);
  CHECK(middle.second == 2);
  CHECK(middle.fraction == 128);
  const auto far = texture_lod(128, 2, 0, kLod);
  CHECK(far.first == 2);
  CHECK(far.second == 2);
  CHECK(far.fraction == 255);
  CHECK(texture_lod(8, 3, 12, kLod | (1ULL << 49)).fraction == -160);
  CHECK(texture_lod(64, 3, 0, kLod | (1ULL << 50)).second == 3);
  const auto rectangle = texture_lod(16, 0, 0, 0);
  CHECK(rectangle.fraction == 255);
  Combiner combiner(0, 0, 0);
  combiner.rgb[1] = {1, 7, 13, 7};
  combiner.alpha[1] = {1, 7, 0, 7};
  combiner.prepare();
  const Colour input{240, 64, 32, 255}, half{120, 32, 16, 128};
  CHECK(combiner.combine(false, {}, input, {}, middle.fraction) == half);
  CHECK(combiner.combine(false, {}, input, {}, rectangle.fraction)[3] == 254);
}

TEST_CASE("RDP palette loads space entries by tile size and split 32-bit banks", "[n64][rdp]") {
  constexpr std::array<std::uint8_t, 8> kRam{1, 2, 3, 4, 5, 6, 7, 8};
  for (unsigned size = 0; size < 4; ++size) {
    CAPTURE(size);
    TextureMemory textures;
    textures.command(0xf500000000000000ULL | (std::uint64_t{size} << 51), 0, kRam);
    textures.command(0xf00000000000c000, 0xfd10000300000000, kRam);
    const auto bytes = textures.bytes();
    const unsigned stride = size == 3 ? 32 : 8 << size;
    for (unsigned i = 0; i < 4; ++i) {
      for (unsigned bank = 0; bank < 4; ++bank) {
        const auto offset = i * stride + (size == 3 && bank >= 2 ? 2048 - 4 : 0) + bank * 2;
        CHECK(bytes[offset] == kRam[i * 2]);
        CHECK(bytes[offset + 1] == kRam[i * 2 + 1]);
      }
      if (size) {
        CHECK(bytes[i * stride + 8] == 0);
      }
    }
  }
}

TEST_CASE("RDP palette loads align destination words and wrap within TMEM", "[n64][rdp]") {
  TextureMemory textures;
  std::array<std::uint8_t, 16> ram{};
  for (unsigned i = 0; i < ram.size(); ++i) {
    ram[i] = static_cast<std::uint8_t>(i + 1);
  }
  const auto bytes = textures.bytes();
  textures.command(0xf50001ff00000000, 0, ram);
  textures.command(0xf000000000004000, 0xfd10000100000001, ram);
  CHECK(bytes[4088] == 2);
  CHECK(bytes[4095] == 9);
  CHECK(bytes[0] == 4);
  CHECK(bytes[7] == 11);
  textures.command(0xf500000000000000, 0, ram);
  textures.command(0xf00000000000c000, 0xfd18000300000000, ram);
  CHECK(bytes[0] == 9);
  CHECK(bytes[7] == 10);
  textures.command(0xf000000000020000, 0xfd08000800000000, ram);
  CHECK(bytes[0] == 1);
  CHECK(bytes[16] == 9);
  textures.command(0xf400000000000000, 0xfd08000800000000, ram);
  CHECK(bytes[7] == 8);
}

TEST_CASE("RDP palette fetches use the high byte and select all four banks", "[n64][rdp]") {
  TextureMemory textures;
  const auto bytes = textures.bytes();
  bytes[0] = 3;
  bytes[1] = 7;
  for (unsigned bank = 0; bank < 4; ++bank) {
    bytes[2048 + 24 + bank * 2] = static_cast<std::uint8_t>(bank * 32);
    bytes[2048 + 25 + bank * 2] = 255;
  }
  constexpr auto kPalette = (3ULL << 46) | (1ULL << 42);
  for (unsigned size = 1; size < 4; ++size) {
    CAPTURE(size);
    const Tile tile(std::uint64_t{size} << 51, 0x0000c00c);
    CHECK(textures.sample(tile, 0, 0, kPalette, 1)[0] == 0);
    CHECK(textures.sample(tile, 16, 0, kPalette, 1)[0] == 16);
    CHECK(textures.sample(tile, 0, 16, kPalette, 1)[0] == 32);
    CHECK(textures.sample(tile, 16, 16, kPalette | (1ULL << 44), 1)[0] == 48);
  }
}

TEST_CASE("RDP copy selects raw palette words and tests alpha only on 16-bit targets", "[n64][rdp]") {
  Software renderer;
  std::array<std::uint8_t, 16> ram{};
  std::array<std::uint8_t, 2> hidden{};
  renderer.bind(ram, hidden);
  auto bytes = renderer.tmem();
  for (unsigned i = 0; i < 4; ++i) {
    bytes[i] = 1;
    bytes[2056 + i * 2] = static_cast<std::uint8_t>(16 + i);
    bytes[2057 + i * 2] = static_cast<std::uint8_t>(i);
  }
  renderer.submit({{0xed00000000020004}});
  renderer.submit({{0xef20800000000001}});
  renderer.submit({{0xf548020000000000}});
  renderer.submit({{0xff10000300000000}});
  renderer.submit({{0xe400c00000000000, 0x0000000010000400}});
  CHECK(ram[0] == 0);
  CHECK(ram[2] == 17);
  CHECK(ram[4] == 0);
  CHECK(ram[6] == 19);
  CHECK(hidden[0] == 0xcc);
  renderer.submit({{0xff08000700000008}});
  renderer.submit({{0xe401c00000000000, 0x0000000010000400}});
  CHECK(std::ranges::equal(std::span(ram).last(8), bytes.subspan(2056, 8)));
}

TEST_CASE("RDP right-major copy triangles step once per group from the clipped right edge", "[n64][rdp]") {
  Software renderer;
  std::array<std::uint8_t, 16> ram{};
  std::array<std::uint8_t, 2> hidden{};
  renderer.bind(ram, hidden);
  for (unsigned i = 0; i < 8; ++i) {
    renderer.tmem()[2 * i] = static_cast<std::uint8_t>(i + 1);
  }
  renderer.submit({{0xed0000000001c004}}); // seven visible pixels
  renderer.submit({{0xef20000000000000}});
  renderer.submit({{0xf510040000000000}});
  renderer.submit({{0xff10000700000000}});
  Command triangle{{0x0a00000400040000, 0, 0x0008000000000000, 0}};
  triangle.words[4] = 0x0080000000000000; // start at texel four
  triangle.words[5] = 0x0080000000000000; // advance four texels per group
  renderer.submit(triangle);
  constexpr std::array<unsigned, 8> kExpected{3, 2, 1, 8, 7, 6, 5, 0};
  for (unsigned i = 0; i < 8; ++i) {
    CHECK(ram[2 * i] == kExpected[i]);
  }
}

TEST_CASE("RDP YUV16 separates UYVY pairs and filters chroma at half width", "[n64][rdp]") {
  TextureMemory textures;
  constexpr std::array<std::uint8_t, 16> kPixels{96,  80, 144, 120, 160, 160, 112, 200,
                                                 128, 16, 128, 32,  112, 48,  136, 64};
  textures.command(0xf530020000000000, 0, kPixels);
  textures.command(0xf40000000000c004, 0xfd10000300000000, kPixels);
  CHECK(textures.bytes()[0] == 96);
  CHECK(textures.bytes()[1] == 144);
  CHECK(textures.bytes()[2048] == 80);
  CHECK(textures.bytes()[2049] == 120);
  CHECK(textures.bytes()[12] == 128);
  CHECK(textures.bytes()[2060] == 16);
  const auto tile = textures.tile(0);
  constexpr auto kQuad = 1ULL << 45;
  constexpr auto kFilter = kQuad | (1ULL << 43);
  const Colour left{-32, 16, 80, 80}, right{-32, 16, 120, 120};
  const Colour centre{0, 0, 120, 120}, diagonal{-16, 8, 120, 120};
  CHECK(textures.sample(tile, 0, 0, 0, 0) == left);
  CHECK(textures.sample(tile, 32, 0, 0, 0) == right);
  CHECK(textures.sample(tile, 32, 0, kFilter, 0) == centre);
  CHECK(textures.sample(tile, 32, 16, kQuad, 0) == diagonal);
  constexpr auto kDynamic = (1ULL << 42) | (1ULL << 41);
  const Colour weights{64, 480, 80, 0}; // second factor is -32 in nine bits
  const Colour bias{80, 80, 80, 80};
  CHECK(textures.sample(tile, 0, 0, kDynamic, 1, weights) == bias);
  CHECK(textures.sample(tile, 0, 0, kDynamic | kQuad, 1, weights)[0] == 92);
  CHECK(textures.sample(tile, 32, 16, kDynamic | kQuad, 1, weights)[0] == 78);
  const auto mid = textures.sample(tile, 32, 16, kDynamic | kQuad | (1ULL << 44), 1, weights);
  CHECK(mid[0] == 74);
  CHECK(mid[2] == 101);
}

TEST_CASE("RDP SetConvert uses signed coefficients and feeds the second texture cycle", "[n64][rdp]") {
  constexpr auto kConvert =
      0xec00000000000000ULL | (128ULL << 45) | (384ULL << 36) | (128ULL << 18) | (12ULL << 9) | 128;
  Combiner combiner(0, 0, 0, kConvert);
  const Colour input{-32, 16, 80, 80}, expected{96, 112, 48, 80};
  CHECK(combiner.conversion.apply(input) == expected);
  combiner.rgb[1] = {1, 7, 15, 7};
  combiner.prepare();
  CHECK(combiner.combine(false, {}, expected, {}, 0)[0] == 42);

  Software renderer;
  std::array<std::uint8_t, 16> ram{96, 80, 144, 120, 160, 160, 112, 200};
  std::array<std::uint8_t, 2> hidden{};
  renderer.bind(ram, hidden);
  renderer.submit({{0xff18000100000008}});
  renderer.submit({{0xed00000000008004}});
  renderer.submit({{0xfd10000300000000}});
  renderer.submit({{0xf530020000000000}});
  renderer.submit({{0xf40000000000c000}});
  renderer.submit({{kConvert}});
  renderer.submit({{0xfc00000000000041}});
  for (auto modes : {0xef0000f000000000ULL, 0xef100af000000000ULL}) {
    CAPTURE(modes);
    std::fill_n(ram.begin() + 8, 8, 0);
    renderer.submit({{modes}});
    renderer.submit({{0xe400800400000000, 0x0000000004000400}});
    CHECK(ram[8] == 96);
    CHECK(ram[9] == 112);
    CHECK(ram[10] == 48);
    CHECK(ram[12] == 136);
  }
}

TEST_CASE("RDP RGBA32 banks, triangular filtering and reciprocal division", "[n64][rdp]") {
  TextureMemory textures;
  const std::array<std::uint8_t, 8> pixels{0, 0, 0, 255, 128, 64, 32, 255};
  textures.command(0xf518020000000000, 0, pixels);
  textures.command(0xf400000000004000, 0xfd18000100000000, pixels);
  CHECK(textures.bytes()[2] == 128);
  CHECK(textures.bytes()[2050] == 32);
  const Colour expected{64, 32, 16, 255};
  CHECK(textures.sample(textures.tile(0), 16, 0, (1ULL << 45) | (1ULL << 42), 1) == expected);
  const Colour weights{64, 0, 10, 0}, converted{42, 26, 18, 10};
  const auto dynamic = (1ULL << 45) | (1ULL << 42) | (1ULL << 41);
  CHECK(textures.sample(textures.tile(0), 0, 0, dynamic, 1, weights) == converted);
  CHECK(perspective(16, 16384) == 32);
  CHECK(perspective(-16, 16384) == -32);
  CHECK(perspective(123, 0) == 32767);
}

// Made-up commands on little memory, so that pictures, depths and textures lie over one another, and a processor that
// reads and writes among them. On threads of their own the renderers must come out as one does on the spot.
TEST_CASE("RDP draws the same on threads of its own", "[n64][rdp][aside]") {
  constexpr std::uint32_t kSize = 0x40000;
  struct Side {
    std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(kSize), hidden = std::vector<std::uint8_t>(kSize / 8);
    std::uint64_t seen = 0; // by looks at the memory
    Drawing drawing;
    std::uint64_t look(std::uint32_t from, std::uint32_t size) {
      Command what;
      what.words[0] = from;
      what.words[1] = size;
      return drawing.look(
          from, size,
          [](void* context, const Command& data) {
            auto& side = *static_cast<Side*>(context);
            for (auto at = data.words[0]; at < data.words[0] + data.words[1]; ++at) {
              side.seen = (side.seen ^ side.ram[at] ^ side.hidden[at / 8]) * 1099511628211u;
            }
          },
          this, what);
    }
    std::vector<std::byte> state() {
      std::vector<std::byte> bytes;
      auto writer = emu::StateArchive::writer(bytes);
      drawing.sync_state(writer);
      return bytes;
    }
  };
  for (std::uint32_t seed = 1; seed <= 16; ++seed) {
    INFO("seed " << seed);
    std::mt19937_64 random(seed);
    const auto number = [&](std::uint64_t below) { return random() % below; };
    std::array<Side, 2> sides;
    for (auto& side : sides) {
      std::mt19937 fill(seed);
      for (auto& byte : side.ram) {
        byte = static_cast<std::uint8_t>(fill());
      }
      side.drawing.bind(side.ram, side.hidden);
    }
    sides[1].drawing.draw_aside(true, 1 + seed % 4);
    bool same = true;
    for (int step = 0; step < 4000; ++step) {
      Command command;
      const auto set = [&](unsigned opcode, std::uint64_t rest) {
        command.words[0] = std::uint64_t{opcode} << 56 | rest;
      };
      // Mostly as games have them: a few buffers with lines of usual lengths.
      const auto wide = [&] { return number(4) != 0 ? std::array{319u, 255u, 159u}[number(3)] : number(330); };
      const auto buffer = [&] {
        return number(4) != 0 ? number(5) * 0x9600 : number(kSize + 0x2000) & ~std::uint64_t{number(4) == 0 ? 1u : 7u};
      };
      const auto corner = [&] { return number(360) << 12 | number(260); };
      switch (number(14)) {
      case 0: // where the picture goes, its size and width
        set(0x3f, number(4) << 51 | wide() << 32 | buffer());
        break;
      case 1:
        set(0x3e, buffer());
        break;
      case 2:
        set(0x3d, number(4) << 51 | number(330) << 32 | number(kSize));
        break;
      case 3:
        set(0x2d, number(200) << 44 | number(200) << 32 | number(4) << 24 |
                      (200 + number(number(2) == 0 ? 1000 : 400)) << 12 | (100 + number(800)));
        break;
      case 4: // modes: any, but seldom all of the noise
        set(0x2f, random() & 0xffffffffffffff);
        break;
      case 5:
        set(0x35, random() & 0xffffffffffffff);
        break;
      case 6:
        set(0x3c, random() & 0xffffffffffffff);
        break;
      case 7: { // texture loads, with the far corner behind the near one
        const auto left = number(200), top = number(60);
        set(std::array{0x30u, 0x33u, 0x34u}[number(3)],
            left << 44 | top << 32 | number(8) << 24 | (left + number(300)) << 12 | (top + number(40)));
        break;
      }
      case 8:
      case 9: {
        const auto near = corner();
        set(0x36, (near + (number(100) << 12 | number(60))) << 32 | near);
        break;
      }
      case 10: {
        const auto near = corner();
        set(0x24 + static_cast<unsigned>(number(2)),
            (near + (number(100) << 12 | number(60))) << 32 | number(8) << 24 | near);
        command.words[1] = random();
        break;
      }
      default: { // triangles
        const auto top = number(300), middle = top + number(80), bottom = middle + number(80);
        set(8 + static_cast<unsigned>(number(8)),
            number(2) << 55 | number(64) << 48 | bottom << 32 | middle << 16 | top);
        for (unsigned word = 1; word < 4; ++word) {
          command.words[word] = (number(300) << 16 | number(65536)) << 32 | (random() & 0xffff);
        }
        for (unsigned word = 4; word < 22; ++word) {
          command.words[word] = random();
        }
      }
      }
      for (auto& side : sides) {
        side.drawing.submit(command);
      }
      if (number(8) == 0) { // as the television circuit does
        const auto from = static_cast<std::uint32_t>(number(kSize - 0x2000)),
                   size = static_cast<std::uint32_t>(number(0x2000));
        const auto first = sides[0].look(from, size), second = sides[1].look(from, size);
        if (number(8) == 0) {
          sides[0].drawing.settle_look(first);
          sides[1].drawing.settle_look(second);
          same = same && sides[0].seen == sides[1].seen;
        }
      }
      for (auto looks = number(4); looks != 0; --looks) {
        const auto address = static_cast<std::uint32_t>(number(kSize));
        if (number(2) == 0) {
          for (auto& side : sides) {
            side.drawing.before_read(address);
          }
          same = same && sides[0].ram[address] == sides[1].ram[address] &&
                 sides[0].hidden[address / 8] == sides[1].hidden[address / 8];
        } else {
          const auto value = static_cast<std::uint8_t>(random());
          for (auto& side : sides) {
            side.drawing.before_write(address);
            side.ram[address] = value;
          }
        }
      }
      if (step % 1000 == 999) {
        REQUIRE((sides[0].state() == sides[1].state()));
        REQUIRE((sides[0].ram == sides[1].ram));
        REQUIRE((sides[0].hidden == sides[1].hidden));
        REQUIRE(sides[0].seen == sides[1].seen);
      }
    }
    REQUIRE(same);
  }
}

// A picture becomes a texture, and is drawn over at once: no thread may be late for the one or early for the other.
TEST_CASE("RDP threads wait for each other between a picture and its use as a texture", "[n64][rdp][aside]") {
  constexpr std::uint32_t kSize = 0x40000;
  std::array<std::vector<std::uint8_t>, 2> ram{std::vector<std::uint8_t>(kSize), std::vector<std::uint8_t>(kSize)};
  std::array<std::vector<std::uint8_t>, 2> hidden{std::vector<std::uint8_t>(kSize / 8),
                                                  std::vector<std::uint8_t>(kSize / 8)};
  std::array<Drawing, 2> sides;
  for (std::size_t side = 0; side < 2; ++side) {
    sides[side].bind(ram[side], hidden[side]);
  }
  sides[1].draw_aside(true, Drawing::kMostThreads);
  const auto give = [&](std::uint64_t word, std::uint64_t second = 0) {
    Command command;
    command.words[0] = word;
    command.words[1] = second;
    for (auto& side : sides) {
      side.submit(command);
    }
  };
  const auto at = [](std::uint64_t x, std::uint64_t y) { return x * 4 << 12 | y * 4; };
  give(0xed00000000000000 | at(32, 64));              // scissor
  give(0xf510100000000000);                           // tile 0: RGBA16, eight doublewords to a line
  give(0xfd1000000000001f | std::uint64_t{31} << 32); // textures from address 0, as the picture lies there
  for (std::uint64_t turn = 1; turn <= 1000; ++turn) {
    // Work for one thread alone, in turns before the load and before the picture, so that it comes late.
    const auto busy = [&](std::uint64_t line) {
      give(0xff10000000000000 | std::uint64_t{31} << 32 | 0x30000);
      give(0xef00000000000000); // one cycle
      for (int again = 0; again < 30; ++again) {
        give(0xf600000000000000 | at(31, line) << 32 | at(0, line));
      }
    };
    busy(turn % 4);
    give(0xfd10000000000000 | std::uint64_t{31} << 32);
    give(0xf400000000000000 | at(31, 63)); // load it all
    give(0xff10000000000000 | std::uint64_t{31} << 32);
    give(0xef30000000000000); // fill
    give(0xf700000000000000 | (turn * 0x01030507 & 0xffffffff));
    give(0xf600000000000000 | at(31, 63) << 32);
    give(0xff10000000000000 | std::uint64_t{31} << 32 | (0x2000 + turn % 32 * 0x1000));
    give(0xef20000000000000);                                        // copy
    give(0xe400000000000000 | at(31, 62) << 32, 0x0000002010000400); // a line higher, so from another thread's
    if (turn % 32 == 0) {
      for (auto& side : sides) {
        side.settle();
      }
      REQUIRE((ram[0] == ram[1]));
    }
  }
  for (auto& side : sides) {
    side.settle();
  }
  CHECK((ram[0] == ram[1]));
  CHECK(std::ranges::count(ram[0], std::uint8_t{0}) < kSize / 2); // something was drawn
}

// The commands come faster than they can be carried out, and the threads wait for each other at every one.
TEST_CASE("RDP threads go on when their orders fill up", "[n64][rdp][aside]") {
  constexpr std::uint32_t kSize = 0x10000;
  std::vector<std::uint8_t> ram(kSize), hidden(kSize / 8);
  Drawing drawing;
  drawing.bind(ram, hidden);
  drawing.draw_aside(true, 3);
  const auto give = [&](std::uint64_t word) {
    Command command;
    command.words[0] = word;
    drawing.submit(command);
  };
  give(0xed00000000000000 | std::uint64_t{32 * 4} << 12 | 8 * 4); // scissor
  give(0xef30000000000000);                                       // fill
  give(0xff10000000000000 | std::uint64_t{29} << 32);             // lines of 30 dots can't be shared out
  for (int turn = 0; turn < 150000; ++turn) {
    give(0xf600000000000000 | std::uint64_t{28 * 4 << 12 | 7 * 4} << 32);
  }
  give(0xf7000000abcdabcd);
  give(0xf600000000000000 | std::uint64_t{28 * 4 << 12 | 7 * 4} << 32);
  drawing.settle();
  CHECK(ram[0] == 0xab);
}

} // namespace vitrine::devices::n64_rdp
