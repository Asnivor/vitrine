// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/preview/machine_text.h"

#include <algorithm>
#include <array>
#include <format>
#include <optional>

namespace vitrine::media {
namespace {

// Code page 437 and Mac Roman from 80h on.
constexpr std::u16string_view kPc =
    u"ÇüéâäàåçêëèïîìÄÅÉæÆôöòûùÿÖÜ¢£¥₧ƒáíóúñÑªº¿⌐¬½¼¡«»░▒▓│┤╡╢╖╕╣║╗╝╜╛┐└┴┬├─┼╞╟╚╔╩╦╠═╬╧╨╤╥╙╘╒╓╫╪┘┌█▄▌▐▀"
    u"αßΓπΣσµτΦΘΩδ∞φε∩≡±≥≤⌠⌡÷≈°∙·√ⁿ²■\u00A0";
constexpr std::u16string_view kMac =
    u"ÄÅÇÉÑÖÜáàâäãåçéèêëíìîïñóòôöõúùûü†°¢£§•¶ß®©™´¨≠ÆØ∞±≤≥¥µ∂∑∏π∫ªºΩæø¿¡¬√ƒ≈∆«»…\u00A0ÀÃÕŒœ–—“”‘’÷◊ÿŸ⁄€‹›ﬁﬂ"
    u"‡·‚„‰ÂÊÁËÈÍÎÏÌÓÔ\uF8FFÒÚÛÙıˆ˜¯˘˙˚¸˝˛ˇ";
static_assert(kPc.size() == 128 && kMac.size() == 128);
constexpr std::string_view kZx81 =
    " ##########\"~$:?()><=+-*/;,.0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"; // '~': the pound

std::string utf8(char16_t c) {
  std::string out;
  if (c < 0x80) {
    out += static_cast<char>(c);
  } else if (c < 0x800) {
    out += static_cast<char>(0xC0 | c >> 6);
    out += static_cast<char>(0x80 | (c & 0x3F));
  } else {
    out += static_cast<char>(0xE0 | c >> 12);
    out += static_cast<char>(0x80 | (c >> 6 & 0x3F));
    out += static_cast<char>(0x80 | (c & 0x3F));
  }
  return out;
}

// What the byte stands for; nothing if it can't be shown.
std::optional<char16_t> letter(std::uint8_t b, Characters set) {
  const auto plain = [](int c) {
    return c >= 0x20 && c < 0x7F ? std::optional(static_cast<char16_t>(c)) : std::nullopt;
  };
  switch (set) {
  case Characters::Latin:
    return b >= 0xA0 ? std::optional(static_cast<char16_t>(b)) : plain(b);
  case Characters::Pc:
    return b >= 0x80 ? std::optional(kPc[b - 0x80u]) : plain(b);
  case Characters::Mac:
    return b >= 0x80 && b != 0xF0 ? std::optional(kMac[b - 0x80u]) : plain(b); // F0h is Apple's own mark
  case Characters::Petscii:
    if (b >= 0xC1 && b <= 0xDA) { // capitals in the set with small letters
      return static_cast<char16_t>(b - 0x80);
    }
    if (b >= 0x41 && b <= 0x5A) {
      return static_cast<char16_t>(b + 0x20);
    }
    if (b >= 0x61 && b <= 0x7A) {
      return static_cast<char16_t>(b - 0x20);
    }
    return b == 0x5C   ? std::optional(u'£')
           : b == 0x5E ? std::optional(u'↑')
           : b == 0x5F ? std::optional(u'←')
           : b == 0xA0 ? std::optional(u' ')
           : b >= 0x60 ? std::nullopt
                       : plain(b);
  case Characters::Atascii: // the high bit is inverse
    return (b & 0x7F) == 0x60 || (b & 0x7F) >= 0x7B ? std::nullopt : plain(b & 0x7F);
  case Characters::Apple: // the high bit is the usual way of it
    return plain(b & 0x7F);
  case Characters::Spectrum:
    return b == 0x60 ? std::optional(u'£') : b == 0x7F ? std::optional(u'©') : plain(b);
  case Characters::Bbc:
    return b == 0x60 ? std::optional(u'£') : plain(b);
  case Characters::Zx81: {
    const char c = b < 0x80 && b < kZx81.size() ? kZx81[b] : '#';
    return c == '#' ? std::nullopt : c == '~' ? std::optional(u'£') : std::optional(static_cast<char16_t>(c));
  }
  case Characters::Ascii:
    break;
  }
  return plain(b);
}

bool ends_line(std::uint8_t b, Characters set) {
  if (set == Characters::Atascii) {
    return b == 0x9B;
  }
  if (set == Characters::Apple) {
    return (b & 0x7F) == 0x0D;
  }
  if (set == Characters::Zx81) {
    return b == 0x76;
  }
  return b == '\r' || b == '\n';
}

bool is_tab(std::uint8_t b, Characters set) {
  return set == Characters::Atascii ? b == 0x7F : set != Characters::Zx81 && set != Characters::Petscii && b == '\t';
}

} // namespace

bool FileAbout::for_machine(std::string_view machine) const {
  for (std::size_t at = 0; at < machines.size();) {
    const auto end = std::min(machines.find(' ', at), machines.size());
    if (std::string_view(machines).substr(at, end - at) == machine) {
      return true;
    }
    at = end + 1;
  }
  return false;
}

Characters characters_of(const FileAbout& a) {
  const auto system = [&](std::string_view part) { return a.system.find(part) != std::string::npos; };
  if (system("Commodore") || a.for_machine("c64") || a.for_machine("c128") || a.for_machine("pet")) {
    return Characters::Petscii;
  }
  if (system("Atari DOS") || system("SpartaDOS") || a.for_machine("atari800")) {
    return Characters::Atascii;
  }
  if (system("Apple DOS") || system("ProDOS")) {
    return Characters::Apple;
  }
  if (system("Amiga") || system("PFS") || a.for_machine("amiga") || a.for_machine("archimedes")) {
    return Characters::Latin;
  }
  if (system("Macintosh") || a.for_machine("mac")) {
    return Characters::Mac;
  }
  if (system("Acorn") || system("ADFS") || a.for_machine("bbcmicro")) {
    return Characters::Bbc;
  }
  if (system("TR-DOS") || system("+D") || system("SAM") || system("Opus") || system("MDOS") || system("ZX ") ||
      a.for_machine("zxspectrum") || a.for_machine("samcoupe")) {
    return Characters::Spectrum;
  }
  if (a.for_machine("zx81")) {
    return Characters::Zx81;
  }
  return system("FAT") ? Characters::Pc : Characters::Ascii;
}

const char* name_of(Characters set) {
  switch (set) {
  case Characters::Latin:
    return "Latin-1";
  case Characters::Pc:
    return "the PC's (437)";
  case Characters::Mac:
    return "the Macintosh's";
  case Characters::Petscii:
    return "PETSCII";
  case Characters::Atascii:
    return "ATASCII";
  case Characters::Apple:
    return "the Apple II's";
  case Characters::Spectrum:
    return "the Spectrum's";
  case Characters::Bbc:
    return "the BBC's";
  case Characters::Zx81:
    return "the ZX81's";
  case Characters::Ascii:
    break;
  }
  return "ASCII";
}

std::string character(std::uint8_t byte, Characters set) {
  const auto c = letter(byte, set);
  return c ? utf8(*c) : std::format("{{{:02X}}}", byte);
}

bool is_text(std::span<const std::uint8_t> data, Characters set) {
  while (!data.empty() && (data.back() == 0 || data.back() == 0x1A)) { // padding, and CP/M's mark of the end
    data = data.first(data.size() - 1);
  }
  const auto sample = data.first(std::min<std::size_t>(data.size(), 4096));
  const auto shown = std::ranges::count_if(
      sample, [&](std::uint8_t b) { return ends_line(b, set) || is_tab(b, set) || letter(b, set).has_value(); });
  // sets that have a letter for every byte would take anything: control codes give a program away
  const auto controls = std::ranges::count_if(sample, [&](std::uint8_t b) {
    return set != Characters::Zx81 && (b & 0x7F) < 0x20 && !ends_line(b, set) && !is_tab(b, set) &&
           (b < 0x80 || set == Characters::Apple);
  });
  return !sample.empty() && shown * 20 >= std::ssize(sample) * 19 && controls * 50 <= std::ssize(sample);
}

std::vector<std::string> text_lines(std::span<const std::uint8_t> data, Characters set, std::size_t most,
                                    std::size_t width) {
  while (!data.empty() && (data.back() == 0 || data.back() == 0x1A)) {
    data = data.first(data.size() - 1);
  }
  std::vector<std::string> out;
  std::string line;
  std::size_t across = 0;
  const auto end_line = [&] {
    out.push_back(std::move(line));
    line.clear();
    across = 0;
  };
  for (std::size_t i = 0; i < data.size() && out.size() < most; ++i) {
    const auto b = data[i];
    if (ends_line(b, set)) {
      end_line();
      i += b == '\r' && i + 1 < data.size() && data[i + 1] == '\n' ? 1u : 0u;
      continue;
    }
    if (is_tab(b, set)) {
      const auto by = 8 - across % 8;
      line.append(by, ' ');
      across += by;
    } else if (const auto c = letter(b, set)) {
      line += utf8(*c);
      ++across;
    }
    if (across >= width) {
      end_line();
    }
  }
  if (!line.empty() && out.size() < most) {
    end_line();
  }
  return out;
}

} // namespace vitrine::media
