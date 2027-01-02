// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 1995-2026 Bradford W. Mott, Stephen Anthony and the Stella Team (GPL-2.0-or-later)
// Derived from: Stella @ c0541eba79 src/emucore/{CartDetector,ControllerDetector,DefProps}.{cxx,hxx}
// Modifications: Copyright (C) 2026 Vitrine contributors.

#include "cores/atari2600/recognise.h"

#include "common/md5.h"

#include <algorithm>
#include <initializer_list>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

namespace vitrine::cores::atari2600 {
namespace {

using Image = std::span<const std::uint8_t>;
using Bytes = std::initializer_list<std::uint8_t>;

constexpr std::size_t k1K = 0x400;
constexpr std::size_t k2K = 0x800;
constexpr std::size_t k4K = 0x1000;

bool has(Image image, Bytes bytes, int times = 1) {
  auto from = image.begin();
  for (int found = 0; found < times; ++found) {
    from = std::search(from, image.end(), bytes.begin(), bytes.end());
    if (from == image.end()) {
      return false;
    }
    from += static_cast<std::ptrdiff_t>(bytes.size());
  }
  return true;
}
bool has_any(Image image, std::initializer_list<Bytes> choices, int times = 1) {
  return std::any_of(choices.begin(), choices.end(), [&](const Bytes& bytes) { return has(image, bytes, times); });
}

// ---- the cartridge ----

// Every 4K begins with the RAM's two ports, which a dump shows as the same 128 bytes twice.
bool has_superchip(Image image) {
  for (std::size_t bank = 0; bank + k4K <= image.size(); bank += k4K) {
    const auto port = image.subspan(bank, 0x80);
    if (!std::equal(port.begin(), port.end(), image.begin() + static_cast<std::ptrdiff_t>(bank + 0x80))) {
      return false;
    }
  }
  return true;
}
bool repeats(Image image, std::size_t half) {
  return std::equal(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(half),
                    image.begin() + static_cast<std::ptrdiff_t>(half));
}
// The newer kinds name themselves in the last eight bytes.
bool named(Image image, std::string_view name) {
  const auto tail = image.last(8);
  return std::search(tail.begin(), tail.end(), name.begin(), name.end(), [](std::uint8_t byte, char letter) {
           return byte == static_cast<std::uint8_t>(letter);
         }) != tail.end();
}

// The code that each kind's programs switch with.
bool is_comma_vid(Image image) { return has_any(image, {{0x9D, 0xFF, 0xF3}, {0x99, 0x00, 0xF4}}); }
bool is_e0(Image image) {
  return has_any(image, {{0x8D, 0xE0, 0x1F},
                         {0x8D, 0xE0, 0x5F},
                         {0x8D, 0xE9, 0xFF},
                         {0x0C, 0xE0, 0x1F},
                         {0xAD, 0xE0, 0x1F},
                         {0xAD, 0xE9, 0xFF},
                         {0xAD, 0xED, 0xFF},
                         {0xAD, 0xF3, 0xBF}});
}
bool is_e7(Image image) {
  return has_any(image, {{0xAD, 0xE2, 0xFF},
                         {0xAD, 0xE5, 0xFF},
                         {0xAD, 0xE5, 0x1F},
                         {0xAD, 0xE7, 0x1F},
                         {0x0C, 0xE7, 0x1F},
                         {0x8D, 0xE7, 0xFF},
                         {0x8D, 0xE7, 0x1F}});
}
bool is_small_e7(Image image) { return has_any(image, {{0xAD, 0xE4, 0xFF}, {0xAD, 0xE5, 0xFF}, {0xAD, 0xE6, 0xFF}}); }
bool is_3ex(Image image) { return has(image, {'3', 'E', 'X'}, 2); }
bool is_3e(Image image) { return is_3ex(image) || (has(image, {0x85, 0x3E}) && has(image, {0x85, 0x3F}, 2)); }
bool is_3f(Image image) { return has(image, {0x85, 0x3F}, 2); }
bool is_ua(Image image) {
  return has_any(image, {{0x8D, 0x40, 0x02},
                         {0xAD, 0x40, 0x02},
                         {0xBD, 0x1F, 0x02},
                         {0x2C, 0xC0, 0x02},
                         {0x8D, 0xC0, 0x02},
                         {0xAD, 0xC0, 0x02}}) ||
         has(image, {0x2C, 0xB0, 0x0F}, 2);
}
bool is_0fa0(Image image) {
  return has_any(image, {{0x2C, 0xC0, 0x0F}, {0x8D, 0xC0, 0x0F}, {0xAD, 0xC0, 0x0F}, {0x2C, 0xC0, 0xEF}});
}
bool is_fe(Image image) {
  return has_any(image, {{0x20, 0x00, 0xD0, 0xC6, 0xC5},
                         {0x20, 0xC3, 0xF8, 0xA5, 0x82},
                         {0xD0, 0xFB, 0x20, 0x73, 0xFE},
                         {0xD0, 0xFB, 0x20, 0x68, 0xFE},
                         {0x20, 0x00, 0xF0, 0x84, 0xD6}});
}
bool is_0840(Image image) {
  return has_any(image, {{0xAD, 0x00, 0x08}, {0xAD, 0x40, 0x08}, {0x2C, 0x00, 0x08}}, 2) ||
         has_any(image, {{0x0C, 0x00, 0x08, 0x4C}, {0x0C, 0xFF, 0x0F, 0x4C}}, 2);
}
bool is_fc(Image image) {
  return has_any(image, {{0x8D, 0xF8, 0x1F, 0x4A, 0x4A, 0x8D},
                         {0x8D, 0xF8, 0xFF, 0x8D, 0xFC, 0xFF},
                         {0x8C, 0xF9, 0xFF, 0xAD, 0xFC, 0xFF}});
}
bool is_03e0(Image image) { return has_any(image, {{0x0D, 0xE0, 0x03, 0x0D}, {0xAD, 0xE0, 0x03, 0xAD}}); }
bool is_ef(Image image) {
  return has_any(image, {{0x0C, 0xE0, 0xFF}, {0xAD, 0xE0, 0xFF}, {0x0C, 0xE0, 0x1F}, {0xAD, 0xE0, 0x1F}});
}
bool is_x07(Image image) {
  return has_any(image, {{0xAD, 0x0D, 0x08},
                         {0xAD, 0x1D, 0x08},
                         {0xAD, 0x2D, 0x08},
                         {0x0C, 0x0D, 0x08},
                         {0x0C, 0x1D, 0x08},
                         {0x0C, 0x2D, 0x08}});
}
bool is_4a50(Image image) {
  if (image[image.size() - 6] == 0x50 && image[image.size() - 5] == 0x4A) {
    return true;
  }
  const std::size_t start = std::size_t{image[0xFFFD]} * 0x100 + image[0xFFFC];
  return (image[0xFFFD] & 0x1F) == 0x1F && start + 2 < image.size() && image[start] == 0x0C &&
         (image[start + 2] & 0xFE) == 0x6E;
}

// The Harmony's cartridges run a program on a processor of their own beside the console's.
bool has_processor(Image image) {
  const std::size_t size = image.size();
  if (size < 29 * k1K) {
    return false;
  }
  if (has(image.first(8), {0x7F, 'E', 'L', 'F'}) || has(image, {'D', 'P', 'C', '+'}, 2) ||
      has(image, {'C', 'D', 'F'}, 3) || has(image, {'P', 'L', 'U', 'S', 'C', 'D', 'F', 'J'})) {
    return true;
  }
  return size == 32 * k1K && (has(image, {'L', 'E', 'N', 'I', 'N'}) || has(image, {'B', 'U', 'S'}, 2));
}

Kind kind_of_8k(Image image) {
  const bool f8 = has_any(image, {{0x8D, 0xF9, 0x1F}, {0x8D, 0xF9, 0xFF}}, 2);
  if (has_superchip(image)) {
    return Kind::F8Sc;
  }
  if (repeats(image, k4K)) {
    return Kind::Plain;
  }
  if (is_e0(image)) {
    return Kind::E0;
  }
  if (is_3e(image)) {
    return Kind::TigervisionRam;
  }
  if (is_3f(image)) {
    return Kind::Tigervision;
  }
  if (is_ua(image)) {
    return Kind::Ua;
  }
  if (is_0fa0(image)) {
    return Kind::Fotomania;
  }
  if (is_fe(image) && !f8) {
    return Kind::Fe;
  }
  if (is_0840(image)) {
    return Kind::Econobank;
  }
  if (is_small_e7(image)) {
    return Kind::E7;
  }
  if (has(image, {0xA5, 0x39, 0x4C})) {
    return Kind::Wickstead;
  }
  if (is_fc(image)) {
    return Kind::Fc;
  }
  return is_03e0(image) ? Kind::Brazil : Kind::F8;
}

Kind kind_of_large(Image image) {
  constexpr std::string_view kEnd("\0\0", 2);
  struct Name {
    std::string_view letters;
    Kind plain;
    Kind superchip;
  };
  constexpr Name kNames[] = {{"EF", Kind::Ef, Kind::EfSc}, {"DF", Kind::Df, Kind::DfSc}, {"BF", Kind::Bf, Kind::BfSc}};
  if (is_3e(image)) {
    return Kind::TigervisionRam;
  }
  const std::size_t size = image.size();
  if (size == 64 * k1K || size == 128 * k1K || size == 256 * k1K) {
    const Name& name = kNames[size == 64 * k1K ? 0 : size == 128 * k1K ? 1 : 2];
    const std::string letters(name.letters);
    if (named(image, letters + letters) || named(image, letters + std::string(kEnd))) {
      return name.plain;
    }
    if (named(image, letters + "SC")) {
      return name.superchip;
    }
  }
  if (is_3f(image)) {
    return Kind::Tigervision;
  }
  if ((size == 64 * k1K || size == 128 * k1K) && is_4a50(image)) {
    return Kind::FourA50;
  }
  if (size == 64 * k1K) {
    if (is_ef(image)) {
      return has_superchip(image) ? Kind::EfSc : Kind::Ef;
    }
    return is_x07(image) ? Kind::X07 : Kind::F0;
  }
  if (size == 512 * k1K && has(image, {0x91, 0x82, 0x6C, 0xFC, 0xFF})) {
    return Kind::TvBoy;
  }
  if (size == 128 * k1K || size == 256 * k1K) {
    return Kind::Superbank;
  }
  throw std::runtime_error("This isn't a cartridge for the Atari 2600 that Vitrine knows, by its size.");
}

Kind kind_of(Image image) {
  constexpr std::size_t kLoad = 8448;
  const std::size_t size = image.size();
  if (size == 0) {
    throw std::runtime_error("The cartridge's image is empty.");
  }
  if (has_processor(image)) {
    throw std::runtime_error("This cartridge has an ARM processor of its own, which Vitrine doesn't have.");
  }
  if (has(image, {'T', 'J', '3', 'E'})) {
    return Kind::ThreeEPlus;
  }
  if (size % kLoad == 0 || size == 6 * k1K) {
    return Kind::Supercharger;
  }
  if (size <= k4K) {
    if (is_comma_vid(image) && (size == k2K || size == k4K)) {
      return Kind::CommaVid;
    }
    const bool one_byte = size == k4K && std::all_of(image.begin(), image.begin() + 0x100,
                                                     [&](std::uint8_t byte) { return byte == image[0]; });
    if (one_byte && image[k4K - 6] == 'S' && image[k4K - 5] == 'C') {
      return Kind::PlainRam;
    }
    return size == k4K && !repeats(image, k2K) && is_fc(image) ? Kind::Fc : Kind::Plain;
  }
  if (size == 8 * k1K) {
    return kind_of_8k(image);
  }
  if (size == 8 * k1K + 3) {
    return Kind::Wickstead;
  }
  if (size >= 10 * k1K && size <= 10 * k1K + 0x100) {
    return Kind::Dpc;
  }
  if (size == 12 * k1K) {
    return is_e7(image) ? Kind::E7 : Kind::Fa;
  }
  if (size == 16 * k1K) {
    if (has_superchip(image)) {
      return Kind::F6Sc;
    }
    if (is_e7(image)) {
      return Kind::E7;
    }
    if (is_fc(image)) {
      return Kind::Fc;
    }
    if (is_3e(image)) {
      return Kind::TigervisionRam;
    }
    return has(image, {0xAD, 0xF1, 0xFF, 0x60}) ? Kind::Jane : Kind::F6;
  }
  if (size == 24 * k1K || size == 28 * k1K || size == 29 * k1K) {
    return Kind::Fa2;
  }
  if (size == 32 * k1K) {
    if (has_superchip(image)) {
      return Kind::F4Sc;
    }
    if (is_3e(image)) {
      return Kind::TigervisionRam;
    }
    if (is_3f(image)) {
      return Kind::Tigervision;
    }
    const auto end = image.last(3 * k1K);
    if (std::all_of(end.begin(), end.end(), [](std::uint8_t byte) { return byte == 0; })) {
      return Kind::Fa2;
    }
    return is_fc(image) ? Kind::Fc : Kind::F4;
  }
  return kind_of_large(image);
}

// ---- the controllers ----

// `port`: 0 the left. How a program reads the trigger, the pots and the directions tells what it expects there.
bool reads_trigger(Image image, std::size_t port) {
  if (has_any(image, {{0xB5, 0x0C, 0x10},
                      {0xB5, 0x0C, 0x30},
                      {0xB5, 0x3C, 0x10},
                      {0xB5, 0x3C, 0x30},
                      {0xB9, 0x0C, 0x00, 0x10},
                      {0xB9, 0x0C, 0x00, 0x30},
                      {0xB9, 0x3C, 0x00, 0x10},
                      {0xB9, 0x3C, 0x00, 0x30},
                      {0xB5, 0x0C, 0x29, 0x80},
                      {0xB5, 0x3C, 0x29, 0x80},
                      {0xB5, 0x38, 0x29, 0x80, 0xD0}})) {
    return true; // both, by an index
  }
  if (port == 0) {
    return has_any(image, {{0x24, 0x0C, 0x10},
                           {0x24, 0x0C, 0x30},
                           {0xA5, 0x0C, 0x10},
                           {0xA5, 0x0C, 0x30},
                           {0x24, 0x3C, 0x10},
                           {0x24, 0x3C, 0x30},
                           {0xA5, 0x3C, 0x10},
                           {0xA5, 0x3C, 0x30},
                           {0xB4, 0x0C, 0x30},
                           {0xA5, 0x3C, 0x2A},
                           {0xA6, 0x3C, 0x8E},
                           {0xA6, 0x0C, 0x86},
                           {0xA6, 0x0C, 0x8E},
                           {0xA4, 0x3C, 0x8C},
                           {0xA5, 0x0C, 0x8D},
                           {0xA4, 0x0C, 0x30},
                           {0xA4, 0x3C, 0x30},
                           {0xA5, 0x0C, 0x25},
                           {0xA6, 0x3C, 0x30},
                           {0xA6, 0x0C, 0x30},
                           {0xA5, 0x0C, 0x0A},
                           {0xB5, 0x0C, 0x4A},
                           {0xA5, 0x0C, 0x29, 0x80},
                           {0xA5, 0x3C, 0x29, 0x80},
                           {0xA5, 0x0C, 0x49, 0x80},
                           {0xB9, 0x0C, 0x00, 0x4A},
                           {0xA5, 0x3C, 0x25, 0x3D, 0x10},
                           {0xA5, 0x3C, 0x25, 0x3D, 0x30},
                           {0xA9, 0x80, 0x24, 0x0C, 0xD0},
                           {0xAD, 0x0C, 0x00, 0x29, 0x80},
                           {0xB9, 0x0C, 0x00, 0x29, 0x80}});
  }
  return has_any(image, {{0x24, 0x0D, 0x10},
                         {0x24, 0x0D, 0x30},
                         {0xA5, 0x0D, 0x10},
                         {0xA5, 0x0D, 0x30},
                         {0x24, 0x3D, 0x10},
                         {0x24, 0x3D, 0x30},
                         {0xA5, 0x3D, 0x10},
                         {0xA5, 0x3D, 0x30},
                         {0xA4, 0x3D, 0x30},
                         {0xA5, 0x0D, 0x25},
                         {0xA6, 0x3D, 0x30},
                         {0xA6, 0x0D, 0x30},
                         {0xA5, 0x3D, 0x29, 0x80},
                         {0xA9, 0x80, 0x24, 0x0D, 0xD0},
                         {0xAD, 0x0D, 0x00, 0x29, 0x80}});
}

bool reads_directions(Image image) {
  return has_any(image, {{0xAD, 0x80, 0x02},
                         {0xAE, 0x80, 0x02},
                         {0xAC, 0x80, 0x02},
                         {0x2C, 0x80, 0x02},
                         {0x0D, 0x80, 0x02},
                         {0x2D, 0x80, 0x02},
                         {0x4D, 0x80, 0x02},
                         {0xAD, 0x88, 0x02}});
}

bool reads_keypad(Image image, std::size_t port) {
  const bool indexed = has(image, {0xB5, 0x38, 0x29, 0x80, 0xD0});
  if (port == 0) {
    return (indexed || has_any(image, {{0x24, 0x38, 0x30},
                                       {0xA5, 0x38, 0x10},
                                       {0xA4, 0x38, 0x30},
                                       {0xB5, 0x38, 0x30},
                                       {0x24, 0x08, 0x30},
                                       {0x24, 0x08, 0x10},
                                       {0xA6, 0x08, 0x30}})) &&
           (indexed || has_any(image, {{0x24, 0x39, 0x10},
                                       {0x24, 0x39, 0x30},
                                       {0xA5, 0x39, 0x10},
                                       {0xA4, 0x39, 0x30},
                                       {0xB5, 0x38, 0x30},
                                       {0x24, 0x09, 0x30},
                                       {0x24, 0x09, 0x10},
                                       {0xA6, 0x09, 0x30}}));
  }
  return (indexed || has_any(image, {{0x24, 0x3A, 0x30},
                                     {0xA5, 0x3A, 0x10},
                                     {0xA4, 0x3A, 0x30},
                                     {0x24, 0x0A, 0x30},
                                     {0x24, 0x0A, 0x10},
                                     {0xA6, 0x0A, 0x30}})) &&
         (indexed || has_any(image, {{0x24, 0x3B, 0x30},
                                     {0xA5, 0x3B, 0x10},
                                     {0xA4, 0x3B, 0x30},
                                     {0x24, 0x0B, 0x30},
                                     {0x24, 0x0B, 0x10},
                                     {0xA6, 0x0B, 0x30}}));
}

bool reads_genesis(Image image, std::size_t port) {
  if (port == 0) {
    return has_any(image, {{0x24, 0x09, 0x10},
                           {0x24, 0x09, 0x30},
                           {0xA5, 0x09, 0x10},
                           {0xA5, 0x09, 0x30},
                           {0xA4, 0x09, 0x30},
                           {0xA6, 0x09, 0x30},
                           {0x24, 0x39, 0x10},
                           {0x24, 0x39, 0x30},
                           {0xA5, 0x39, 0x10},
                           {0xA5, 0x39, 0x30},
                           {0xA4, 0x39, 0x30},
                           {0xA5, 0x39, 0x6A},
                           {0xA6, 0x39, 0x8E},
                           {0xA6, 0x09, 0x8E},
                           {0xA4, 0x39, 0x8C},
                           {0xA5, 0x09, 0x8D},
                           {0xA5, 0x09, 0x29},
                           {0x25, 0x39, 0x30},
                           {0x25, 0x09, 0x10}});
  }
  return has_any(image, {{0x24, 0x0B, 0x10},
                         {0x24, 0x0B, 0x30},
                         {0xA5, 0x0B, 0x10},
                         {0xA5, 0x0B, 0x30},
                         {0x24, 0x3B, 0x10},
                         {0x24, 0x3B, 0x30},
                         {0xA5, 0x3B, 0x10},
                         {0xA5, 0x3B, 0x30},
                         {0xA6, 0x3B, 0x8E},
                         {0x25, 0x0B, 0x10}});
}

bool reads_paddles(Image image, std::size_t port) {
  if (has_any(image, {{0xB5, 0x08, 0x30},
                      {0xB5, 0x38, 0x10},
                      {0xB5, 0x38, 0x30},
                      {0xB9, 0x38, 0x00, 0x30},
                      {0xB5, 0x38, 0x29, 0x80, 0xD0},
                      {0x24, 0x38, 0x85, 0x08, 0x10},
                      {0xB5, 0x38, 0x49, 0xFF, 0x0A}})) {
    return true;
  }
  if (port == 0) {
    return has_any(image, {{0xA5, 0x08, 0x10},
                           {0xA5, 0x08, 0x30},
                           {0x24, 0x38, 0x10},
                           {0x24, 0x38, 0x30},
                           {0xA5, 0x38, 0x10},
                           {0xA5, 0x38, 0x30},
                           {0x68, 0x48, 0x10},
                           {0xA5, 0x08, 0x4C},
                           {0xA4, 0x38, 0x30},
                           {0xB9, 0x08, 0x00, 0x30},
                           {0xB9, 0x08, 0x00, 0x10},
                           {0x24, 0x08, 0x30, 0x02},
                           {0xB1, 0xF2, 0x30, 0x02, 0xE6}});
  }
  return has_any(image, {{0x24, 0x0A, 0x10},
                         {0x24, 0x0A, 0x30},
                         {0xA5, 0x0A, 0x10},
                         {0xA5, 0x0A, 0x30},
                         {0xB5, 0x0A, 0x30},
                         {0xB5, 0x08, 0x10},
                         {0x24, 0x3A, 0x10},
                         {0x24, 0x3A, 0x30},
                         {0xA5, 0x3A, 0x10},
                         {0xA5, 0x3A, 0x30},
                         {0xB5, 0x3A, 0x10},
                         {0xB5, 0x3A, 0x30},
                         {0xA4, 0x3A, 0x30},
                         {0xA5, 0x3B, 0x30}});
}

bool keeps_scores(Image image) {
  return has_any(image, {// The start of a talk with the memory, as the libraries for it write it
                         {0xA9, 0x08, 0x8D, 0x80, 0x02, 0xA9, 0x0C, 0x8D, 0x81},
                         {0xA9, 0x18, 0x8D, 0x80, 0x02, 0x4A, 0x8D, 0x81, 0x02},
                         {0xA2, 0x08, 0x8E, 0x80, 0x02, 0xA2, 0x0C, 0x8E, 0x81},
                         {0xA9, 0x08, 0x8D, 0x80, 0x02, 0xEA, 0xA9, 0x0C, 0x8D},
                         // A byte on its way to the AtariVox's voice
                         {0xAD, 0x81, 0x02, 0x29, 0xFE, 0x69, 0x00, 0x8D, 0x81, 0x02}});
}

bool wants_quadtari(Image image, std::size_t port) {
  return has_any(image, {{0x1B, 0x1F, 0x0B, 0x0E, 0x1E, 0x0B, 0x1C, 0x13},
                         {0x1C, 0x20, 0x0C, 0x0F, 0x1F, 0x0C, 0x1D, 0x14},
                         {'Q', 'U', 'A', 'D', 'T', 'A', 'R', 'I'}}) ||
         (port == 0 ? has(image, {'Q', 'U', 'A', 'D', 'L'}) : has(image, {'Q', 'U', 'A', 'D', 'R'}));
}

// The tables by which a program follows a ball or a mouse.
std::optional<Controller> ball_of(Image image) {
  if (has_any(image, {{0x0A, 0x08, 0x08, 0x0A, 0x02, 0x00},
                      {0x00, 0x07, 0x87, 0x07, 0x88, 0x01},
                      {0x00, 0x01, 0x81, 0x01, 0x82, 0x03}})) {
    return Controller::TrakBall;
  }
  if (has_any(image, {{0x05, 0x07, 0x04, 0x06, 0x0D, 0x0F},
                      {0x00, 0x87, 0x07, 0x00, 0x08, 0x81},
                      {0x00, 0x81, 0x01, 0x00, 0x02, 0x83}})) {
    return Controller::AtariMouse;
  }
  if (has_any(image, {{0x0C, 0x08, 0x04, 0x00, 0x0D, 0x09},
                      {0x00, 0x88, 0x07, 0x01, 0x08, 0x00},
                      {0x00, 0x82, 0x01, 0x03, 0x02, 0x00},
                      {0x04, 0x00, 0x00, 0x00, 0x05, 0x01}})) {
    return Controller::AmigaMouse;
  }
  return std::nullopt;
}

Controller controller_of(Image image, std::size_t port) {
  if (port == 1 && keeps_scores(image)) {
    return Controller::SaveKey;
  }
  if (wants_quadtari(image, port)) {
    return Controller::QuadTari;
  }
  if (reads_trigger(image, port)) {
    if (const auto ball = ball_of(image)) {
      return *ball;
    }
    if (reads_keypad(image, port)) {
      return reads_directions(image) ? Controller::Joystick : Controller::Keypad;
    }
    if (reads_genesis(image, port)) {
      return Controller::Genesis;
    }
  }
  return reads_paddles(image, port) ? Controller::Paddles : Controller::Joystick;
}

// ---- the cartridges that it can't be told for, by their MD5 ----

enum class Wants : std::uint8_t { Detect, Joystick, Paddles, Keypad, Driving, Genesis, BoosterGrip, TrakBall, AtariMouse, MindLink };
constexpr auto kDetect = Wants::Detect;
constexpr auto kJoystick = Wants::Joystick;
constexpr auto kPaddles = Wants::Paddles;
constexpr auto kKeypad = Wants::Keypad;
constexpr auto kDriving = Wants::Driving;
constexpr auto kGenesis = Wants::Genesis;
constexpr auto kBoosterGrip = Wants::BoosterGrip;
constexpr auto kTrakBall = Wants::TrakBall;
constexpr auto kAtariMouse = Wants::AtariMouse;
constexpr auto kMindLink = Wants::MindLink;
constexpr std::optional<Kind> kDetectKind = std::nullopt;
constexpr unsigned kSwapPorts = 1;
constexpr unsigned kSwapPaddles = 2;

struct Known {
  std::string_view md5;
  std::optional<Kind> kind;
  std::uint8_t games;
  Wants left;
  Wants right;
  unsigned swaps;
};
// clang-format off
constexpr Known kKnown[] = {
    {"025668e36a788e8af8ac4f1be7e72043", kDetectKind, 1, kDetect, kDetect, kSwapPorts}, // Raiders of the Lost Ark (06-14-1982) (Atari) (Prototype)
    {"0383dc02cb82302da3d155fd108bfe3a", kDetectKind, 1, kJoystick, kDetect, 0}, // Princess Rescue (2013) (Sprybug) (PAL-60)
    {"05b45ba09c05befa75ac70476829eda0", kDetectKind, 1, kDetect, kDetect, kSwapPaddles}, // Star Wars - Jedi Arena (1983) (Parker Bros) (PAL)
    {"06d2f7674cea977607f74c464ce600a2", kDetectKind, 1, kBoosterGrip, kDetect, 0}, // Omega Race (1983) (CBS Electronics) (Prototype)
    {"08188785e2b8300983529946dbeff4d2", kDetectKind, 1, kDriving, kDriving, 0}, // Indy 500 (1977) (Atari) (4K)
    {"08d1b6d75206edb999252caf542a2c7f", kDetectKind, 1, kDetect, kDetect, kSwapPorts}, // Super Home Run (2003) (Larry Petit) (Hack)
    {"0a981c03204ac2b278ba392674682560", kDetectKind, 1, kPaddles, kDetect, 0}, // Blackjack (1977) (Atari)
    {"0aa208060d7c140f20571e3341f5a3f8", kDetectKind, 1, kDetect, kDetect, kSwapPorts}, // Towering Inferno (1982) (U.S. Games)
    {"0b17ed42984000da8b727ca46143f87a", kDetectKind, 1, kKeypad, kDetect, 0}, // Big Bird's Egg Catch (05-17-1983) (Atari) (Prototype)
    {"0bfabf1e98bdb180643f35f2165995d0", kDetectKind, 1, kDetect, kDetect, kSwapPorts}, // Home Run (1978) (Atari)
    {"0c336f83b0e6e3bc86c77f368448e77b", kDetectKind, 1, kJoystick, kJoystick, 0}, // Circus Atari (32 in 1) (BitCorp) (Hack)
    {"0c7bd935d9a7f2522155e48315f44fa0", kDetectKind, 1, kDetect, kDetect, kSwapPorts}, // Infernal Tower (1983) (Carrere Video) (PAL)
    {"0d6b974fe58a1bdd453600401c407856", kDetectKind, 16, kDetect, kDetect, 0}, // 128 in 1 Junior Console (Chip 3 or 4) (1991) (Atari) (PAL)
    {"0e7e73421606873b544e858c59dc283e", Kind::F8, 1, kDetect, kDetect, 0}, // Super Soccer (Digivision)
    {"0e86470791b26292abe1c64545c47985", kDetectKind, 1, kPaddles, kDetect, 0}, // Party Mix - Down on the Line (3 of 3) (1983) (Arcadia) (PAL)
    {"104468e44898b8e9fa4a1500fde8d4cb", kDetectKind, 1, kJoystick, kDetect, 0}, // Princess Rescue (2013) (Sprybug)
    {"10f0ecaf962aef1fc28abed870b01b65", kDetectKind, 1, kMindLink, kMindLink, 0}, // Bionic Breakthrough (06-22-1984) (Atari) (Prototype)
    {"11ad7b3e15c8cb3223d5349795bef4ad", kDetectKind, 1, kDriving, kDriving, 0}, // Indy 500 Menu (Omegamatrix)
    {"1228c01cd3c4b9c477540c5adb306d2a", kDetectKind, 1, kDetect, kDetect, kSwapPorts}, // Basketball (32 in 1) (1988) (Atari) (PAL)
    {"137373599e9b7bf2cf162a102eb5927f", kDetectKind, 1, kPaddles, kDetect, 0}, // Ultra SCSIcide (SCSIcide 2.0)
    {"151fa3218d8d7600114eb5bcd79c85cb", kDetectKind, 1, kKeypad, kDetect, 0}, // Big Bird's Egg Catch (05-02-1983) (Atari) (Prototype)
    {"16229d61d7b0c89b01853660a8da22bb", Kind::FourA50, 1, kDetect, kDetect, 0}, // spin4a50
    {"16ee443c990215f61f7dd1e55a0d2256", kDetectKind, 1, kPaddles, kDetect, 0}, // Bumper Bash (1983) (Spectravideo) (PAL)
    {"170e7589a48739cfb9cc782cbb0fe25a", kDetectKind, 1, kPaddles, kDetect, kSwapPaddles}, // Astroblast (1982) (M Network) [fixed]
    {"1802cc46b879b229272501998c5de04f", kDetectKind, 1, kKeypad, kKeypad, 0}, // Big Bird's Egg Catch (1983) (Atari)
    {"1862fca4f98e66f363308b859b5863af", kDetectKind, 16, kDetect, kDetect, 0}, // 128 in 1 Junior Console (Chip 1 of 4) (1991) (Atari) (PAL)
    {"19a9d3f9fa1b1358fb53009444247aaf", kDetectKind, 1, kPaddles, kDetect, 0}, // Blackjack (Unknown) (PAL) (4K)
    {"1b5a8da0622bffcee4c5b42aed4e0ef0", kDetectKind, 1, kJoystick, kJoystick, 0}, // TV Boy II (1992) (Akor)
    {"1cafa9f3f9a2fce4af6e4b85a2bbd254", kDetectKind, 1, kDetect, kDetect, kSwapPorts}, // Raiders of the Lost Ark (1982) (Atari) (PAL)
    {"1cca2197d95c5a41f2add49a13738055", kDetectKind, 1, kKeypad, kKeypad, 0}, // Brain Games (1978) (Atari)
    {"1f60e48ad98b659a05ce0c1a8e999ad9", kDetectKind, 1, kPaddles, kDetect, 0}, // Mondo Pong V2 (Piero Cavina) (PD)
    {"2162266b906c939b35c84ff9a0f50ad1", kDetectKind, 1, kKeypad, kKeypad, 0}, // Brain Games (1978) (Atari) (PAL) (4K)
    {"218c0fe53dfaaa37f3c823f66eafd3fc", kDetectKind, 1, kDetect, kDetect, kSwapPorts}, // Basketball (1978) (Atari) (PAL)
    {"2353725ec98e0f0073462109e886efd7", kDetectKind, 1, kJoystick, kDetect, 0}, // Scramble (PAL-60)
    {"2365e1534d67f94d8670394ab99150ce", kDetectKind, 1, kAtariMouse, kAtariMouse, 0}, // Missile Command (Atari Mouse) (2002) (Thomas Jentzsch)
    {"23fad5a125bcd4463701c8ad8a0043a9", kDetectKind, 1, kDetect, kDetect, kSwapPorts}, // Stone Age (1983) (CCE)
    {"24b5f4bbdb853eca38ea0cae2dfe73a1", kDetectKind, 1, kDetect, kDetect, kSwapPorts}, // Home Run (Unknown) (PAL) (4K)
    {"257bc3b72a6b5db3fd0d47619125b387", kDetectKind, 1, kBoosterGrip, kBoosterGrip, 0}, // Omega Race (1983) (CBS Electronics)
    {"260c787e8925bf3649c8aeae5b97dcc0", kDetectKind, 1, kDetect, kDetect, kSwapPorts}, // Hell Driver (Thomas Jentzsch)
    {"274d17ccd825ef9c728d68394b4569d2", kDetectKind, 1, kPaddles, kDetect, 0}, // Bachelorette Party (1982) (Playaround)
    {"27a5d2d0c74c8e4b2c05b94c9f098eea", kDetectKind, 1, kDetect, kDetect, kSwapPaddles}, // Video Olympics Menu (2020) (PAL-60) (Hack)
    {"291bcdb05f2b37cdf9452d2bf08e0321", kDetectKind, 32, kDetect, kDetect, 0}, // 32 in 1 Game Cartridge (1988) (Atari) (Prototype) (PAL)
    {"291dd47588b9158beebe4accc3a093a6", kDetectKind, 32, kDetect, kDetect, 0}, // 32 in 1 Console ROM (02-10-1989) (Atari) (Prototype) (PAL)
    {"2bc26619e31710a9884c110d8430c1da", kDetectKind, 1, kPaddles, kDetect, 0}, // Casino (1979) (Atari) (PAL)
    {"2cb42cf62b2f25f59f909b5447821b14", kDetectKind, 1, kKeypad, kKeypad, 0}, // Big Bird's Egg Catch (1983) (Atari) (PAL) [a]
    {"2dbdca3058035d2b40c734dcf06a86d9", kDetectKind, 1, kDetect, kDriving, 0}, // Asteroids DC+ (Thomas Jentzsch) (Hack)
    {"3051b6071cb26377cd428af155e1bfc4", kDetectKind, 1, kPaddles, kDetect, kSwapPaddles}, // Canyon Bomber (1979) (Atari) (4K)
    {"30e012e8d50330c8972f126b8e913bc4", kDetectKind, 1, kDriving, kDriving, 0}, // Indy 500 (Hack) [a2]
    {"31bb9b8ceed46cb3e506777a9e65f3ce", kDetectKind, 4, kDetect, kDetect, 0}, // 4 Game in One Light Green (1983) (BitCorp) (PAL)
    {"328949872e454181223a80389d03c122", kDetectKind, 1, kDetect, kDetect, kSwapPorts}, // Home Run (Unknown) (PAL)
    {"37e828675d556775ae8285c0caf7d11c", kDetectKind, 1, kGenesis, kDetect, 0}, // Gingerbread Man (Fred Quimby) (Genesis)
    {"396f7bc90ab4fa4975f8c74abe4e81f0", kDetectKind, 1, kDetect, kDetect, kSwapPaddles}, // Street Racer (1977) (Atari)
    {"3974e2d1f614fbd3a092533ecae2e84d", kDetectKind, 1, kKeypad, kKeypad, 0}, // MagiCard+ (alex_79) WIP_20150118
    {"3d7aad37c55692814211c8b590a0334c", kDetectKind, 1, kJoystick, kMindLink, 0}, // Telepathy (1983) (Atari) (Prototype)
    {"4427f06085bb4c22ff047027f7acecc2", kDetectKind, 1, kDetect, kDetect, kSwapPaddles}, // Star Wars - Jedi Arena (1983) (Parker Bros) (Prototype)
    {"46e9428848c9ea71a4d8f91ff81ac9cc", kDetectKind, 1, kPaddles, kDetect, kSwapPaddles}, // Astroblast (1988) (Telegames) (PAL)
    {"47911752bf113a2496dbb66c70c9e70c", kDetectKind, 1, kKeypad, kKeypad, 0}, // Oscar's Trash Race (1984) (Atari) (PAL)
    {"4892b85c248131d6a42c66a4163a40d0", kDetectKind, 1, kDetect, kDetect, kSwapPorts | kSwapPaddles}, // Tac-Scan (Canal 3)
    {"4b94fd272785d7ec6c95fb7279d0f522", kDetectKind, 1, kKeypad, kKeypad, 0}, // Oscar's Trash Race (12-03-1982) (Atari) (Prototype)
    {"4d5f6db55f7f44fd0253258e810bde21", kDetectKind, 1, kPaddles, kDetect, kSwapPaddles}, // Betterblast (Fabrizio Zavagli) (Hack)
    {"4df9d7352a56a458abb7961bf10aba4e", kDetectKind, 1, kDetect, kDetect, kSwapPorts}, // Racing Car (Unknown)
    {"4f781f0476493c50dc578336f1132a67", kDetectKind, 1, kDriving, kDriving, 0}, // Indy 500 (Unknown) (PAL) (4K)
    {"5079bfbc7b8f5770f84215ed2e3bdd1b", kDetectKind, 1, kGenesis, kGenesis, 0}, // Genesis Button Tester
    {"523f5cbb992f121e2d100f0f9965e33f", kDetectKind, 1, kPaddles, kDetect, 0}, // SCSIcide (1.30) (CGE 2001 Release) (Joe Grand)
    {"525f2dfc8b21b0186cff2568e0509bfc", kDetectKind, 1, kDetect, kPaddles, 0}, // Decathlon (1983) (Activision) [fixed]
    {"536bf56baa70acb17113884ac41f2820", kDetectKind, 1, kDetect, kDetect, kSwapPaddles}, // Video Olympics Menu (2020) (PAL) (Hack)
    {"541cac55ebcf7891d9d51c415922303f", kDetectKind, 1, kJoystick, kDetect, 0}, // Stay Frosty 2
    {"575c0fb61e66a31d982c95c9dea6865c", kDetectKind, 1, kPaddles, kDetect, 0}, // Blackjack (Unknown) (PAL)
    {"57c5b351d4de021785cf8ed8191a195c", kDetectKind, 1, kDetect, kKeypad, 0}, // Cookie Monster Munch (1983) (Atari)
    {"5a0ff99ba10bd26d542e1d6f59f56850", kDetectKind, 1, kJoystick, kDetect, 0}, // Super Cobra Arcade (PAL-60)
    {"5a9685c4d51a6c1d6a9544946d9e8dc3", kDetectKind, 1, kDetect, kDriving, 0}, // Grandma's Revenge (AtariAge)
    {"5b124850de9eea66781a50b2e9837000", kDetectKind, 1, kPaddles, kDetect, 0}, // Bachelor Party (1982) (PlayAround)
    {"5d132d121aabc5235dd039dfc46aa024", kDetectKind, 1, kDetect, kDetect, kSwapPorts}, // Basketball (Unknown) (PAL) (Hack)
    {"5e43c0391f7412ae64fae6f3742d6ee9", kDetectKind, 1, kBoosterGrip, kDriving, 0}, // Thrust+ Platinum (v1.27)
    {"60e0ea3cbe0913d39803477945e9e5ec", kDetectKind, 1, kPaddles, kPaddles, kSwapPaddles}, // Video Olympics (1977) (Atari)
    {"62921652f6634eb1a0940ed5489c7e18", kDetectKind, 1, kPaddles, kDetect, 0}, // SCSIcide (V1.09) (2001) (Joe Grand)
    {"63166867f75869a3592b7a94ea62d147", kDetectKind, 1, kDriving, kDriving, 0}, // Indy 500 (Hack) [a1]
    {"650df778c6ce22d3fd1a7c33c565bcc3", kDetectKind, 1, kGenesis, kDetect, 0}, // Pole Position (1983) (Atari) (Genesis)
    {"6538e454b0498ad2befe1ef0f87815c0", kDetectKind, 1, kPaddles, kDetect, 0}, // SCSIcide (v1.2) (2001) (Joe Grand)
    {"656dc247db2871766dffd978c71da80c", kDetectKind, 1, kPaddles, kDetect, 0}, // Steeplechase (1981) (Sears)
    {"65a6f1255fe22468a8bf84ff28a4d289", kDetectKind, 1, kJoystick, kJoystick, 0}, // Super TV Boy (1995) (Akor)
    {"663ef22eb399504d5204c543b8a86bcd", kDetectKind, 1, kDetect, kDetect, kSwapPorts}, // Wizard of Wor (1982) (CBS Electronics) (PAL)
    {"6b75f8fa4fd011a6698c58315f83d2ac", kDetectKind, 1, kDriving, kDriving, 0}, // Sprint Master DC (Thomas Jentzsch)
    {"6bde3f6ac31aceef447ce57d4d2c2ec0", kDetectKind, 1, kPaddles, kDetect, 0}, // Mondo Pong V1 (Piero Cavina) (PD)
    {"6ed5012793f5ddf4353a48c11ea9b8d3", kDetectKind, 1, kPaddles, kDetect, 0}, // Party Mix - Down on the Line (3 of 3) (1983) (Arcadia)
    {"6ff4156d10b357f61f09820d03c0f852", kDetectKind, 1, kDetect, kDetect, kSwapPaddles}, // Street Racer (1977) (Atari) (4K)
    {"703f0f7af350b0fa29dfe5fbf45d0d75", kDetectKind, 4, kDetect, kDetect, 0}, // 4 Game in One Dark Green (1983) (BitCorp) (PAL)
    {"715dd9e0240638d441a3add49316c018", kDetectKind, 16, kDetect, kDetect, 0}, // 128 in 1 Junior Console (Chip 2 of 4) (1991) (Atari) (PAL)
    {"71edab64f54783132536bef7c141a63f", kDetectKind, 1, kJoystick, kDetect, 0}, // Turbo (1982) (Coleco) (Prototype)
    {"7465b06b6e25a4a6c6d77d02242af6d6", kDetectKind, 8, kDetect, kDetect, 0}, // 8 in 1 (01-16-1992) (Atari) (Prototype)
    {"75169c08b56e4e6c36681e599c4d8cc5", kDetectKind, 1, kPaddles, kDetect, kSwapPaddles}, // Astroblast (1982) (M Network)
    {"77be57d872e3f5b7ecf8d19d97f73281", kDetectKind, 1, kDetect, kDetect, kSwapPorts}, // Basketball (Unknown) (PAL)
    {"77d0a577636e1c9212aeccde9d0baa4b", kDetectKind, 1, kPaddles, kPaddles, kSwapPaddles}, // Video Olympics (1977) (Atari) (PAL)
    {"784abfdb31d5341e5bd404d8d2a71c3b", kDetectKind, 1, kKeypad, kKeypad, 0}, // MagiCard (TV format conversion) (alex_79) (PAL)
    {"791c88eca9836af8c34bf32b07cb58a7", kDetectKind, 1, kJoystick, kDetect, 0}, // Stay Frosty 2 (PAL-60)
    {"7926083ad423ed685de3b3a04a914315", kDetectKind, 1, kPaddles, kDetect, kSwapPaddles}, // Face Invaders 2 (Barry Laws Jr.) (Hack)
    {"798b8921276eec9e332dfcb47a2dbb17", kDetectKind, 1, kDetect, kKeypad, 0}, // Cookie Monster Munch (1983) (Atari) (PAL) [a]
    {"7991e1797e5e9f311fd957e62d889dff", kDetectKind, 1, kPaddles, kDetect, 0}, // SCSIcide (v1.1) (2001) (Joe Grand)
    {"7a48dd03d839da082dc2287ede070383", kDetectKind, 16, kDetect, kDetect, 0}, // Atari 2600 Multicart (16x8K, F8/E0)
    {"7da9de8d62fcdd3a2c545b2e720c2a61", kDetectKind, 1, kKeypad, kKeypad, 0}, // MagiCard (1981) (CommaVid) (4K)
    {"7ded20e88b17c8149b4de0d55c795d37", kDetectKind, 1, kBoosterGrip, kDriving, 0}, // Thrust+ Platinum (v1.26)
    {"7e8aa18bc9502eb57daaf5e7c1e94da7", kDetectKind, 1, kDetect, kDetect, kSwapPorts}, // Wizard of Wor (1982) (CBS Electronics)
    {"7f525b07bc98080cc8950f7284e52ede", kDetectKind, 16, kDetect, kDetect, 0}, // 128 in 1 Junior Console (Chip 4 of 4) (1991) (Atari) (PAL)
    {"81591a221419024060b890665beb0fb8", kDetectKind, 1, kDriving, kDriving, 0}, // Indy 500 (1977) (Atari) (PAL)
    {"841057f83ce3731e6bbfda1707cbca58", kDetectKind, 1, kJoystick, kDetect, 0}, // Super Cobra Arcade (NTSC)
    {"843435eb360ed72085f7ab9374f9749a", kDetectKind, 1, kPaddles, kDetect, 0}, // SCSIcide (1.31) (Joe Grand)
    {"8556b42aa05f94bc29ff39c39b11bff4", kDetectKind, 1, kPaddles, kDetect, 0}, // Backgammon (1979) (Atari)
    {"85b1bca93e69f13905107cc802a02470", kDetectKind, 1, kPaddles, kDetect, 0}, // Backgammon (1979) (Atari) (PAL)
    {"8619da7f6796cedff59e5aa20712fb4e", kDetectKind, 1, kDetect, kDriving, 0}, // Sadistroids (v1.2) (2003) (Thomas Jentzsch)
    {"8a6c84f481acf42abcb78ba5064ad755", kDetectKind, 1, kDetect, kDetect, kSwapPaddles}, // Street Racer (128 in 1 Junior Console) (PAL) (4K)
    {"8bebac614571135933116045204f0f00", kDetectKind, 1, kTrakBall, kTrakBall, 0}, // Missile Command (Trakball) (2002) (Thomas Jentzsch) (PAL)
    {"8ce9126066f2ddd5173e9f1f9ce1494e", kDetectKind, 1, kTrakBall, kTrakBall, 0}, // Missile Command (Trakball) (2002) (Thomas Jentzsch)
    {"943798452ceba9357e2c56303cadb4f7", kDetectKind, 1, kJoystick, kDriving, 0}, // Thrust+ Platinum (v1.28)
    {"94e3fbc19107a169909e274187247a9d", kDetectKind, 2, kDetect, kDetect, 0}, // 2 in 1 Freeway and Tennis (Unknown)
    {"96eccc2277043508a6c481ea432d7dd9", kDetectKind, 1, kAtariMouse, kAtariMouse, 0}, // Missile Command (Atari Mouse) (2002) (Thomas Jentzsch) (PAL)
    {"9bb136b62521c67ac893213e01dd338f", kDetectKind, 1, kJoystick, kDetect, 0}, // Spike's Peak (1983) (Xonox) (PAL)
    {"9c40bf810f761ffc9c1b69c4647a8b84", kDetectKind, 2, kDetect, kDetect, 0}, // 2 in 1 - Frostbite, River Raid (Unknown)
    {"9efa877a98dd5a075e058214da428abb", kDetectKind, 1, kPaddles, kDetect, 0}, // SCSIcide (1.32) (Hozer Video Games)
    {"9f901509f0474bf9760e6ebd80e629cd", kDetectKind, 1, kDetect, kDetect, kSwapPorts}, // Home Run (1978) (Atari) (4K)
    {"a0297c4788f9e91d43e522f4c561b4ad", kDetectKind, 1, kDetect, kKeypad, 0}, // Cookie Monster Munch (1983) (Atari) (PAL)
    {"a174cece06b3abc0aec3516913cdf9cc", kDetectKind, 1, kPaddles, kDetect, 0}, // Steeplechase (1980) (Sears) (4K)
    {"a29df35557f31dfea2e2ae4609c6ebb7", kDetectKind, 1, kJoystick, kJoystick, 0}, // Circus Atari (1980) (Atari) (Joystick)
    {"a30ece6dc4787e474fbc4090512838dc", kDetectKind, 1, kJoystick, kJoystick, 0}, // Circus (Zellers)
    {"a4e885726af9d97b12bb5a36792eab63", kDetectKind, 1, kJoystick, kDetect, 0}, // Spike's Peak (1983) (Xonox)
    {"a89a3e0547d6887279c34aba4b17a560", Kind::Plain, 1, kDetect, kDetect, 0}, // Rocky & Bullwinkle (1983) (Mattel) (Prototype)
    {"a8c447efbec3a2b5d08b05a09999bd92", kDetectKind, 1, kJoystick, kJoystick, 0}, // MegaCart Menu
    {"a9e3c23599c0d77151602f8e31daf879", kDetectKind, 1, kGenesis, kDetect, 0}, // Kung Fu Master (Genesis)
    {"aa1c41f86ec44c0a44eb64c332ce08af", kDetectKind, 1, kPaddles, kDetect, 0}, // Bumper Bash (1983) (Spectravideo)
    {"aab840db22075aa0f6a6b83a597f8890", kDetectKind, 1, kDetect, kDetect, kSwapPorts}, // Racing Car (1983) (Home Vision) (PAL)
    {"ab4ac994865fb16ebb85738316309457", kDetectKind, 1, kDetect, kDetect, kSwapPorts}, // Basketball (1978) (Atari)
    {"ac7c2260378975614192ca2bc3d20e0b", kDetectKind, 1, kDetect, kPaddles, 0}, // Decathlon (1983) (Activision)
    {"afd2cf258d51ae4965ee21abba3627ab", kDetectKind, 1, kKeypad, kDetect, 0}, // Big Bird's Egg Catch (12-08-1982) (Atari) (Prototype)
    {"b2761efb8a11fc59b00a3b9d78022ad6", kDetectKind, 1, kPaddles, kDetect, 0}, // Blackjack (1977) (Atari) (4K)
    {"b816296311019ab69a21cb9e9e235d12", kDetectKind, 1, kPaddles, kDetect, 0}, // Casino (1979) (Atari)
    {"b9429824ab7ce3c1a83438f32af3f4e1", kDetectKind, 1, kPaddles, kDetect, 0}, // Blackjack (Unknown) (PAL) [a]
    {"b9f6fa399b8cd386c235983ec45e4355", kDetectKind, 1, kDetect, kJoystick, 0}, // Action Force (1983) (Parker Bros) (PAL)
    {"c00b65d1bae0aef6a1b5652c9c2156a1", kDetectKind, 1, kPaddles, kDetect, kSwapPaddles}, // Video Olympics (1977) (Atari) (4K)
    {"c1a83f44137ea914b495fc6ac036c493", kDetectKind, 1, kDetect, kKeypad, 0}, // Star Raiders (1982) (Atari) (PAL)
    {"c1fdd44efda916414be3527a47752c75", kDetectKind, 1, kDetect, kJoystick, 0}, // G.I. Joe - Cobra Strike (1983) (Parker Bros)
    {"c5301f549d0722049bb0add6b10d1e09", kDetectKind, 1, kDriving, kDriving, 0}, // Indy 500 (1977) (Atari)
    {"c541a5f6fc23b40a211196dd78233780", kDetectKind, 1, kDetect, kKeypad, 0}, // Star Raiders (1981) (Atari) (Prototype) (4K)
    {"c560a3ecb7b751021953819efcfe5b41", kDetectKind, 1, kGenesis, kDetect, 0}, // Ghostbusters (Genesis)
    {"c9f6e521a49a2d15dac56b6ddb3fb4c7", kDetectKind, 1, kDetect, kDetect, kSwapPaddles}, // Star Wars - Jedi Arena (1983) (Parker Bros)
    {"ca7aaebd861a9ef47967d31c5a6c4555", kDetectKind, 1, kDetect, kDetect, kSwapPorts}, // Homerun (32 in 1) (1988) (Atari) (PAL)
    {"cb9626517b440f099c0b6b27ca65142c", kDetectKind, 1, kKeypad, kKeypad, 0}, // Brain Games (1978) (Atari) (4K)
    {"cbd981a23c592fb9ab979223bb368cd5", kDetectKind, 1, kDetect, kKeypad, 0}, // Star Raiders (1982) (Atari)
    {"cc7138202cd8f6776212ebfc3a820ecc", kDetectKind, 1, kDetect, kKeypad, 0}, // Oscar's Trash Race (03-30-1983) (Atari) (Prototype)
    {"cdd4a538c420358ab64767d326921bf6", kDetectKind, 4, kDetect, kDetect, 0}, // 4 in 1 (Logitachi)
    {"cddabfd68363a76cd30bee4e8094c646", kDetectKind, 1, kKeypad, kKeypad, 0}, // MagiCard (1981) (CommaVid)
    {"d214c7a734e133a5c18e93229435b57a", Kind::UaSwapped, 1, kDetect, kDetect, 0}, // Mickey (1984) (Digivision)
    {"d45ebf130ed9070ea8ebd56176e48a38", kDetectKind, 1, kDetect, kDetect, kSwapPorts | kSwapPaddles}, // Tac-Scan (1983) (SEGA)
    {"d573089534ca596e64efef474be7b6bc", kDetectKind, 1, kDetect, kJoystick, 0}, // Action Force (1983) (Parker Bros) (PAL) [a]
    {"d62283aed0f4199adb2333de4c263e9c", kDetectKind, 1, kDetect, kDetect, kSwapPaddles}, // Demons to Diamonds (1982) (Atari) (PAL)
    {"da79aad11572c80a96e261e4ac6392d0", kDetectKind, 1, kDetect, kDetect, kSwapPorts}, // Pick 'n' Pile (1990) (Salu) (PAL)
    {"dac762e4d01d445bdef20b7771f6570e", kDetectKind, 1, kDriving, kDriving, 0}, // Indy 500 (1977) (Atari) (4K) [a]
    {"db971b6afc9d243f614ebf380af0ac60", kDetectKind, 1, kDetect, kDetect, kSwapPorts}, // Gamma-Attack (1983) (Gammation)
    {"dbc5ea6b259b1419c26c71ddb051fab2", Kind::UaSwapped, 1, kDetect, kDetect, 0}, // Beam Rider (1984) (JVP)
    {"de7bca4e569ad9d3fd08ff1395e53d2d", kDetectKind, 1, kBoosterGrip, kDetect, 0}, // Thrust (V1.22) (2000) (Thomas Jentzsch)
    {"e12e32dee68201b6765fcd0ed54d6646", kDetectKind, 1, kDetect, kDetect, kSwapPaddles}, // Street Racer (1977) (Atari) (PAL)
    {"e1e09e2f280e8e142121a377d0dc1b46", kDetectKind, 1, kBoosterGrip, kDetect, 0}, // Thrust (V1.21) (2000) (Thomas Jentzsch)
    {"e4fa739c81b003c92bea7da5e84c7feb", kDetectKind, 1, kJoystick, kJoystick, 0}, // TV Boy (1992) (Akor) (NTSC) [bad dump]
    {"e59d022d524d05acc19515598c831e4d", kDetectKind, 1, kKeypad, kKeypad, 0}, // MagiCard+ (alex_79) WIP_20150118 (PAL)
    {"e67b0ed32fd9d28d12ab3775d52e8c3a", kDetectKind, 1, kDetect, kDetect, kSwapPaddles}, // Video Olympics Menu (2020) (Hack)
    {"e9f25c7af4f27c9e1b5b8f6fe6141e8c", kDetectKind, 1, kJoystick, kDetect, 0}, // Scramble (NTSC)
    {"ed637054c93e82e436618bcc687e8777", kDetectKind, 2, kDetect, kDetect, 0}, // 2 in 1 (Motocross, Pole Position)
    {"eee7695ae3eea7818321df0b790b31f3", kDetectKind, 1, kDetect, kDetect, kSwapPorts}, // Sound Paddle V2 (Dennis Caswell & Jim Nitchals) (PD)
    {"efffafc17b7cb01b9ca35324aa767364", kDetectKind, 1, kJoystick, kJoystick, 0}, // Circus Atari (Unknown)
    {"f0541d2f7cda5ec7bab6d62b6128b823", kDetectKind, 1, kMindLink, kMindLink, 0}, // Bionic Breakthrough (1984) (Atari) (Prototype)
    {"f280976d69d6e27a48506bd6bad11dcd", kDetectKind, 1, kKeypad, kKeypad, 0}, // Brain Games (1978) (Atari) (PAL)
    {"f283cc294ece520c2badf9da20cfc025", kDetectKind, 1, kKeypad, kKeypad, 0}, // Big Bird's Egg Catch (1983) (Atari) (PAL)
    {"f3dfae774f3bd005a026e29894db40d3", kDetectKind, 1, kJoystick, kJoystick, 0}, // See Saw (Double-Game Package) (1983) (Otto Versand) (PAL)
    {"f610d2bc17283d8064f7389fdf2ce8d4", kDetectKind, 128, kJoystick, kJoystick, 0}, // Game Over 2600 (Megatronix)
    {"f724d3dd2471ed4cf5f191dbb724b69f", kDetectKind, 1, kDetect, kDetect, kSwapPorts}, // Raiders of the Lost Ark (1982) (Atari)
    {"f7424985bac41067502b4a05b64cb75a", kDetectKind, 1, kGenesis, kDetect, 0}, // Plaque Attack (1983) (Activision) (Genesis)
    {"f78c125b5da483c41e51522947d6c4ce", kDetectKind, 1, kDetect, kDetect, kSwapPorts}, // Sound Paddle V1 (Dennis Caswell & Jim Nitchals) (PD)
    {"f7ec2f2bdbe8fbea048c0d5fa6503b0b", kDetectKind, 1, kJoystick, kJoystick, 0}, // TV Boy (1992) (Akor) (PAL)
    {"f91fb8da3223b79f1c9a07b77ebfa0b2", kDetectKind, 1, kDetect, kDetect, kSwapPaddles}, // Demons to Diamonds (1982) (Atari)
    {"fa1b060fd8e0bca0c2a097dcffce93d3", kDetectKind, 1, kKeypad, kKeypad, 0}, // Oscar's Trash Race (1984) (Atari)
    {"fe3b461d4c8b179fe68bc77760294c25", kDetectKind, 1, kPaddles, kDetect, kSwapPaddles}, // Video Olympics (1977) (Atari) (PAL) (4K)
    {"fe6abc0f63e31e2646c9c600926b5b7f", kDetectKind, 4, kDetect, kDetect, 0}, // 4 in 1 (02-19-1987) (Atari) (Prototype)
    {"feba8686fd0376015258d1152923958a", kDetectKind, 1, kJoystick, kJoystick, 0}, // Super Circus (Unknown) (PAL)
    {"feedcc20bc3ca34851cd5d9e38aa2ca6", kDetectKind, 1, kPaddles, kDetect, kSwapPaddles}, // Canyon Bomber (1979) (Atari)
    {"ff3bd0c684f7144aeaa18758d8281a78", kDetectKind, 1, kPaddles, kDetect, 0}, // Blackjack (1977) (Atari) (PAL)
    {"ff7627207e8aa03730c35c735a82c26c", kDetectKind, 1, kPaddles, kDetect, 0}, // Blackjack (32 in 1) (1988) (Atari) (PAL)
};
// clang-format on

Controller wanted(Wants wants, Image image, std::size_t port) {
  switch (wants) {
  case Wants::Joystick:
    return Controller::Joystick;
  case Wants::Paddles:
    return Controller::Paddles;
  case Wants::Keypad:
    return Controller::Keypad;
  case Wants::Driving:
    return Controller::Driving;
  case Wants::Genesis:
    return Controller::Genesis;
  case Wants::BoosterGrip:
    return Controller::BoosterGrip;
  case Wants::TrakBall:
    return Controller::TrakBall;
  case Wants::AtariMouse:
    return Controller::AtariMouse;
  case Wants::MindLink:
    return Controller::MindLink;
  default:
    return controller_of(image, port);
  }
}

} // namespace

Recognised recognise(std::span<const std::uint8_t> image) {
  const std::string md5 = md5_hex(std::as_bytes(image));
  const auto* const known = std::ranges::find(kKnown, md5, &Known::md5);
  const Known row = known != std::ranges::end(kKnown) ? *known : Known{{}, kDetectKind, 1, kDetect, kDetect, 0};
  Recognised result;
  result.games = row.games;
  result.kind = row.kind ? *row.kind : kind_of(image.first(image.size() / row.games));
  result.controllers = {wanted(row.left, image, 0), wanted(row.right, image, 1)};
  result.swap_ports = (row.swaps & kSwapPorts) != 0;
  result.swap_paddles = (row.swaps & kSwapPaddles) != 0;
  return result;
}

} // namespace vitrine::cores::atari2600
