// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The VIC-20's cartridge files, after VICE's rules for them (src/vic20/cart/vic20-generic.c: a load address when
// the size is 2 more than a multiple of 2K; raw images at $A000; small ROMs mirrored through their block) and its
// CRT layout (src/crt.c: the "VIC20 CARTRIDGE " header and CHIP packets), and which sizes of raw image its
// -cartmega, -cartbb, -cartfp, -cartultimem and -cartfe options take. Vitrine's own code; the banked cartridges'
// behaviour is in banked.cpp.

#include "cores/vic20/cartridge.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <initializer_list>
#include <optional>
#include <stdexcept>

namespace vitrine::cores::vic20 {

namespace {

constexpr char kCrtMagic[] = "VIC20 CARTRIDGE ";

bool is_crt(std::span<const std::uint8_t> d) { return d.size() >= 0x40 && std::memcmp(d.data(), kCrtMagic, 16) == 0; }

std::uint32_t be32(std::span<const std::uint8_t> d, std::size_t at) {
  return static_cast<std::uint32_t>(d[at]) << 24 | static_cast<std::uint32_t>(d[at + 1]) << 16 |
         static_cast<std::uint32_t>(d[at + 2]) << 8 | d[at + 3];
}
std::uint16_t be16(std::span<const std::uint8_t> d, std::size_t at) {
  return static_cast<std::uint16_t>(d[at] << 8 | d[at + 1]);
}

std::string lower(std::string_view s) {
  std::string out(s);
  std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

// Where a raw image's name says it goes: "-a000", "[6000]", "(2000)", "_4000", or VICE-style extensions
// (".a0", ".20", ".40", ".60"); nullopt if it doesn't say.
std::optional<std::uint16_t> address_from_name(std::string_view name) {
  const std::string n = lower(name);
  for (const char* ext : {".a0", ".b0", ".20", ".40", ".60", ".70"}) {
    if (n.ends_with(ext)) {
      return static_cast<std::uint16_t>(std::stoi(std::string(ext + 1), nullptr, 16) << 8);
    }
  }
  for (const char* addr : {"a000", "b000", "2000", "3000", "4000", "5000", "6000", "7000"}) {
    for (std::size_t at = n.find(addr); at != std::string::npos; at = n.find(addr, at + 1)) {
      const char before = at > 0 ? n[at - 1] : ' ';
      const char after = at + 4 < n.size() ? n[at + 4] : '.';
      const bool delimited = (before == '-' || before == '[' || before == '(' || before == '_' || before == ' ' ||
                              before == '$') &&
                             (after == '.' || after == ']' || after == ')' || after == '-' || after == '_' || after == ' ');
      if (delimited) {
        return static_cast<std::uint16_t>(std::stoi(addr, nullptr, 16));
      }
    }
  }
  return std::nullopt;
}

bool valid_address(std::uint16_t a, std::size_t size) {
  if ((a & 0x07FF) != 0 || size == 0 || size > 0x8000) {
    return false;
  }
  const std::uint32_t end = a + static_cast<std::uint32_t>(size);
  return (a >= 0x2000 && end <= 0x8000) || (a >= 0xA000 && end <= 0xC000);
}

} // namespace

// A raw image of a banked cartridge, by its size (and, where two share one, its name).
static std::optional<CartType> banked_by_size(std::size_t size, std::string_view name) {
  const std::string n = lower(name);
  const bool says = [&](std::initializer_list<const char*> words) {
    return std::any_of(words.begin(), words.end(), [&](const char* w) { return n.find(w) != std::string::npos; });
  }({"ultimem", "ultimen"});
  switch (size) {
    case 0x200000:
      if (n.find("behr") != std::string::npos || n.find("bonz") != std::string::npos) {
        return CartType::BehrBonz;
      }
      return CartType::MegaCart;
    case 0x400000: return CartType::VicFlashPlugin;
    case 0x800000: return CartType::UltiMem;
    case 0x80000: return says ? CartType::UltiMem : CartType::FinalExpansion;
    default: return std::nullopt;
  }
}

bool Cartridge::is_part(std::span<const std::uint8_t> image, std::string_view name) {
  if (is_crt(image)) {
    return true;
  }
  if (banked_by_size(image.size(), name)) {
    return false;  // (a whole cartridge, not a part)
  }
  const std::size_t size = image.size();
  if (size >= 0x802 && (size & 0x7FF) == 2) {
    return valid_address(static_cast<std::uint16_t>(image[0] | image[1] << 8), size - 2);
  }
  if (size >= 0x800 && (size & 0x7FF) == 0) {
    const auto a = address_from_name(name).value_or(size > 0x2000 ? 0x2000 : 0xA000);
    return valid_address(a, size);
  }
  return false;
}

void Cartridge::add(std::uint16_t address, std::span<const std::uint8_t> data) {
  if (!valid_address(address, data.size())) {
    throw std::runtime_error("a cartridge part at $" + std::to_string(address) + " the VIC-20's port doesn't decode");
  }
  for (std::size_t off = 0; off < data.size(); off += 0x800) {
    const std::uint32_t a = address + static_cast<std::uint32_t>(off);
    auto& b = blocks_[a >> 13];
    if (b.empty()) {
      b.assign(0x2000, 0xFF);
    }
    const std::size_t n = std::min<std::size_t>(0x800, data.size() - off);
    std::copy_n(data.begin() + static_cast<std::ptrdiff_t>(off), n, b.begin() + static_cast<std::ptrdiff_t>(a & 0x1FFF));
    filled_[a >> 13] = static_cast<std::uint8_t>(filled_[a >> 13] | 1 << ((a >> 11) & 3));
  }
  rom_bytes_ += data.size();
}

// The mirrors: a part that fills half a block (4K) or a quarter (2K) shows through the rest of it, where no other
// part is.
void Cartridge::finish() {
  for (std::size_t i = 0; i < blocks_.size(); ++i) {
    auto& b = blocks_[i];
    const std::uint8_t f = filled_[i];
    if (b.empty() || f == 0x0F) {
      continue;
    }
    for (int q = 0; q < 4; ++q) {
      if ((f & (1 << q)) != 0) {
        continue;
      }
      // the nearest filled quarter with the same position in a 4K half, else any filled quarter
      int from = q ^ 2;
      if ((f & (1 << from)) == 0) {
        from = -1;
        for (int k = 0; k < 4; ++k) {
          if ((f & (1 << k)) != 0) {
            from = k;
            break;
          }
        }
      }
      std::copy_n(b.begin() + from * 0x800, 0x800, b.begin() + q * 0x800);
    }
  }
}

Cartridge Cartridge::from_image(std::span<const std::uint8_t> image, std::string_view name, std::uint32_t cpu_hz) {
  Cartridge c;
  c.name_ = std::string(name);
  if (const auto slash = c.name_.find_last_of("/\\"); slash != std::string::npos) {
    c.name_ = c.name_.substr(slash + 1);
  }
  if (is_crt(image)) {
    const std::size_t header = be32(image, 0x10);
    const auto type = be16(image, 0x16);
    if (type > static_cast<std::uint16_t>(CartType::WriteNow)) {
      throw std::runtime_error(std::string(name) + ": this VIC20 CRT's type (" + std::to_string(type) +
                               ") isn't one Vitrine knows yet");
    }
    std::string crt_name(reinterpret_cast<const char*>(image.data() + 0x20), 32);
    crt_name.erase(std::find(crt_name.begin(), crt_name.end(), '\0'), crt_name.end());
    if (!crt_name.empty()) {
      c.name_ = crt_name;
    }
    if (type != 0) {
      // the whole ROM, its CHIP packets in order (bank by bank, as VICE writes them)
      c.type_ = static_cast<CartType>(type);
      std::vector<std::uint8_t> rom;
      for (std::size_t at = std::max<std::size_t>(header, 0x40); at + 16 <= image.size();) {
        if (std::memcmp(image.data() + at, "CHIP", 4) != 0) {
          break;
        }
        const std::size_t packet = be32(image, at + 4);
        const std::size_t size = be16(image, at + 14);
        if (packet < 16 || at + 16 + size > image.size()) {
          throw std::runtime_error(std::string(name) + ": a CHIP packet runs past the file's end");
        }
        rom.insert(rom.end(), image.begin() + static_cast<std::ptrdiff_t>(at + 16),
                   image.begin() + static_cast<std::ptrdiff_t>(at + 16 + size));
        at += packet;
      }
      if (c.type_ == CartType::FinalExpansion && rom.size() < 0x80000) {
        rom.resize(0x80000, 0xFF);  // (VICE's FE3 CRTs are 64 packets; fewer leave the rest erased)
      }
      c.make_banked(rom, cpu_hz);
      return c;
    }
    for (std::size_t at = std::max<std::size_t>(header, 0x40); at + 16 <= image.size();) {
      if (std::memcmp(image.data() + at, "CHIP", 4) != 0) {
        break;
      }
      const std::size_t packet = be32(image, at + 4);
      const std::uint16_t start = be16(image, at + 12);
      const std::size_t size = be16(image, at + 14);
      if (packet < 16 || at + 16 + size > image.size()) {
        throw std::runtime_error(std::string(name) + ": a CHIP packet runs past the file's end");
      }
      c.add(start, image.subspan(at + 16, size));
      at += packet;
    }
    if (c.rom_bytes_ == 0) {
      throw std::runtime_error(std::string(name) + ": the CRT holds no ROM");
    }
  } else if (const auto banked = banked_by_size(image.size(), name)) {
    c.type_ = *banked;
    c.make_banked(image, cpu_hz);
    return c;
  } else if (image.size() >= 0x802 && (image.size() & 0x7FF) == 2) {
    const auto address = static_cast<std::uint16_t>(image[0] | image[1] << 8);
    if (!valid_address(address, image.size() - 2)) {
      throw std::runtime_error(std::string(name) + ": not a VIC-20 cartridge (its load address isn't in a block the "
                                                   "port decodes)");
    }
    c.add(address, image.subspan(2));
  } else if (image.size() >= 0x800 && (image.size() & 0x7FF) == 0) {
    const auto address = address_from_name(name).value_or(image.size() > 0x2000 ? 0x2000 : 0xA000);
    if (!valid_address(address, image.size())) {
      throw std::runtime_error(std::string(name) + ": not a VIC-20 cartridge (too big for where it would go)");
    }
    c.add(address, image);
  } else {
    throw std::runtime_error(std::string(name) + " is not a VIC-20 cartridge image (a ROM with or without its load "
                                                 "address, or a VIC20 CRT)");
  }
  c.finish();
  return c;
}

std::vector<std::uint8_t> Cartridge::merge_parts(std::span<const emu::NamedFile> files) {
  std::vector<std::pair<std::uint16_t, std::vector<std::uint8_t>>> parts;
  std::uint8_t used = 0;
  for (const auto& f : files) {
    if (!is_part(f.data, f.name) || is_crt(f.data)) {
      continue;
    }
    std::uint16_t address = 0;
    std::span<const std::uint8_t> body = f.data;
    if ((f.data.size() & 0x7FF) == 2) {
      address = static_cast<std::uint16_t>(f.data[0] | f.data[1] << 8);
      body = f.data.subspan(2);
    } else {
      address = address_from_name(f.name).value_or(f.data.size() > 0x2000 ? 0x2000 : 0xA000);
    }
    std::uint8_t mask = 0;
    for (std::uint32_t a = address; a < address + body.size(); a += 0x2000) {
      mask = static_cast<std::uint8_t>(mask | 1 << (a >> 13));
    }
    if ((used & mask) != 0) {
      return {};  // two parts for one block: not one cartridge
    }
    used = static_cast<std::uint8_t>(used | mask);
    parts.emplace_back(address, std::vector<std::uint8_t>(body.begin(), body.end()));
  }
  if (parts.size() < 2) {
    return {};
  }
  std::vector<std::uint8_t> crt(0x40, 0);
  std::memcpy(crt.data(), kCrtMagic, 16);
  crt[0x13] = 0x40;
  crt[0x14] = 0x01;
  const std::string title = files.empty() ? std::string() : std::string(files.front().name);
  std::memcpy(crt.data() + 0x20, title.data(), std::min<std::size_t>(31, title.size()));
  for (const auto& [address, body] : parts) {
    const auto packet = static_cast<std::uint32_t>(16 + body.size());
    const std::uint8_t chip[16] = {'C', 'H', 'I', 'P', static_cast<std::uint8_t>(packet >> 24),
                                   static_cast<std::uint8_t>(packet >> 16), static_cast<std::uint8_t>(packet >> 8),
                                   static_cast<std::uint8_t>(packet), 0, 0, 0, 0,
                                   static_cast<std::uint8_t>(address >> 8), static_cast<std::uint8_t>(address),
                                   static_cast<std::uint8_t>(body.size() >> 8), static_cast<std::uint8_t>(body.size())};
    crt.insert(crt.end(), std::begin(chip), std::end(chip));
    crt.insert(crt.end(), body.begin(), body.end());
  }
  return crt;
}

std::string Cartridge::map_text() const {
  static constexpr const char* kBlocks[8] = {"", "$2000-$3FFF", "$4000-$5FFF", "$6000-$7FFF", "", "$A000-$BFFF", "", ""};
  std::string out;
  for (std::size_t i = 0; i < blocks_.size(); ++i) {
    if (!blocks_[i].empty() && kBlocks[i][0] != '\0') {
      out += out.empty() ? "" : ", ";
      out += kBlocks[i];
    }
  }
  return out;
}

} // namespace vitrine::cores::vic20
