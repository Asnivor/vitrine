// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/zx81/zx81_graphics.h"

#include <algorithm>
#include <charconv>
#include <optional>
#include <stdexcept>
#include <string_view>

namespace vitrine::cores::zx81 {
namespace {

constexpr std::size_t kCharacters = 128;
constexpr std::size_t kLines = 8;

std::string_view text_of(std::span<const std::uint8_t> image) {
  return {reinterpret_cast<const char*>(image.data()), image.size()};
}

// One element of the files' XML, which has no more to it than elements, attributes and text.
struct Element {
  std::string_view tag;  // its name and attributes
  std::string_view body; // what is between its tags
  std::size_t end = 0;   // where the next begins
};

std::optional<Element> find_element(std::string_view text, std::string_view name, std::size_t from = 0) {
  while ((from = text.find('<', from)) != std::string_view::npos) {
    ++from;
    const auto rest = text.substr(from);
    if (!rest.starts_with(name) || rest.size() <= name.size() || (rest[name.size()] != '>' && rest[name.size()] != ' ')) {
      continue;
    }
    const auto close = rest.find('>');
    if (close == std::string_view::npos) {
      return std::nullopt;
    }
    const auto body = rest.substr(close + 1);
    for (auto end = body.find("</"); end != std::string_view::npos; end = body.find("</", end + 2)) {
      if (body.substr(end + 2).starts_with(name)) {
        return Element{rest.substr(0, close), body.substr(0, end), from + close + 1 + end};
      }
    }
    return std::nullopt;
  }
  return std::nullopt;
}

std::size_t number(std::string_view text, std::size_t limit) {
  const auto start = text.find_first_not_of(" \t\r\n");
  std::size_t value = limit;
  if (start != std::string_view::npos) {
    std::from_chars(text.data() + start, text.data() + text.size(), value);
  }
  if (value >= limit) {
    throw std::runtime_error("A number in the ZX81 picture file is out of range");
  }
  return value;
}

std::size_t attribute(const Element& element, std::string_view name, std::size_t limit) {
  const auto at = element.tag.find(name);
  if (at == std::string_view::npos || element.tag.size() < at + name.size() + 2) {
    throw std::runtime_error("The ZX81 picture file lacks an attribute");
  }
  return number(element.tag.substr(at + name.size() + 2), limit); // past ="
}

std::uint8_t color_in(std::string_view text) {
  const auto color = find_element(text, "colour");
  const auto bright = find_element(text, "bright");
  if (!color || !bright) {
    throw std::runtime_error("A colour is missing from the ZX81 colour file");
  }
  return static_cast<std::uint8_t>(number(color->body, 8) | (number(bright->body, 2) << 3));
}

std::uint8_t pixels_in(std::string_view text) {
  std::uint8_t bits = 0;
  for (const char c : text) {
    if (c == '0' || c == '1') {
      bits = static_cast<std::uint8_t>((bits << 1) | (c - '0'));
    }
  }
  return bits;
}

} // namespace

void PictureBoards::fit(const Fitted& fitted) {
  fitted_ = fitted;
  any_ = fitted.low_ram != LowRam::None || fitted.character_board || fitted.chroma;
}

void PictureBoards::power_on() {
  ram_.fill(0);
  reset();
}

void PictureBoards::reset() {
  colors_on_ = attribute_file_ = false;
  border_ = 0x0F;
}

void PictureBoards::write_port(std::uint8_t value) {
  border_ = value & 0x0F;
  attribute_file_ = (value & 0x10) != 0;
  colors_on_ = (value & 0x20) != 0;
}

void PictureBoards::put_colors(std::span<const std::uint8_t> table, std::uint8_t border) {
  std::ranges::copy(table.first(std::min(table.size(), kColorTableBytes)), ram_.begin());
  border_ = border & 0x0F;
  attribute_file_ = false;
  colors_on_ = true;
}

void PictureBoards::put_characters(std::span<const std::uint8_t> bitmaps) {
  std::ranges::copy(bitmaps.first(std::min(bitmaps.size(), kCharacterBytes)), ram_.begin() + kCharacterBoard);
}

void PictureBoards::sync_state(emu::StateArchive& ar) {
  ar.section("Picture boards", 1, [&] {
    ar.sync_array("RAM", std::span(ram_));
    ar.sync("Colours on", colors_on_);
    ar.sync("Attribute file", attribute_file_);
    ar.sync("Border", border_);
  });
}

bool is_color_file(std::span<const std::uint8_t> image) {
  return text_of(image).substr(0, 256).find("<colourisation>") != std::string_view::npos;
}

bool is_character_file(std::span<const std::uint8_t> image) {
  return text_of(image).substr(0, 256).find("<definition>") != std::string_view::npos;
}

ColorFile read_color_file(std::span<const std::uint8_t> image) {
  if (!is_color_file(image)) {
    throw std::runtime_error("Not a ZX81 colour file");
  }
  const auto text = text_of(image);
  ColorFile file;
  file.table.fill(0xF0); // black on bright white, for a character that the file leaves out
  if (const auto border = find_element(text, "border")) {
    file.border = color_in(border->body);
  }
  for (auto entry = find_element(text, "entry"); entry; entry = find_element(text, "entry", entry->end)) {
    const auto first = attribute(*entry, "code", kCharacters);
    const auto count = attribute(*entry, "quantity", kCharacters + 1);
    for (auto line = find_element(entry->body, "line"); line; line = find_element(entry->body, "line", line->end)) {
      const auto row = attribute(*line, "index", kLines);
      const auto paper = find_element(line->body, "paper");
      const auto ink = find_element(line->body, "ink");
      if (!paper || !ink) {
        throw std::runtime_error("A colour is missing from the ZX81 colour file");
      }
      const auto value = static_cast<std::uint8_t>(color_in(ink->body) | (color_in(paper->body) << 4));
      for (std::size_t code = first; code < std::min(first + count, kCharacters); ++code) {
        file.table[code * kLines + row] = value;
      }
    }
  }
  return file;
}

std::array<std::uint8_t, PictureBoards::kCharacterBytes> read_character_file(std::span<const std::uint8_t> image,
                                                                             std::span<const std::uint8_t> font) {
  if (!is_character_file(image)) {
    throw std::runtime_error("Not a ZX81 character file");
  }
  const auto text = text_of(image);
  std::array<std::uint8_t, PictureBoards::kCharacterBytes> bitmaps{};
  for (std::size_t i = 0; i < bitmaps.size() && !font.empty(); ++i) {
    bitmaps[i] = font[i % font.size()];
  }
  for (auto entry = find_element(text, "entry"); entry; entry = find_element(text, "entry", entry->end)) {
    // Codes from 128 are the display's own for the inverse characters; the board keeps their pictures inverted.
    const auto code = attribute(*entry, "code", 192);
    if (code >= 64 && code < 128) {
      throw std::runtime_error("The ZX81 character file names a character that can't be shown");
    }
    const std::size_t first = ((code & 0x80) >> 1 | (code & 0x3F)) * kLines;
    for (auto line = find_element(entry->body, "line"); line; line = find_element(entry->body, "line", line->end)) {
      const auto bits = pixels_in(line->body);
      bitmaps[first + attribute(*line, "index", kLines)] =
          static_cast<std::uint8_t>((code & 0x80) != 0 ? bits ^ 0xFF : bits);
    }
  }
  return bitmaps;
}

} // namespace vitrine::cores::zx81
