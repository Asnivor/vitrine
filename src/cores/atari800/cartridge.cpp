// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: atari800 src/cartridge.c (the banking schemes and the CAR type numbers), GPL-2.0-or-later,
//   Copyright (C) 2001-2010 Piotr Fusik, Copyright (C) 2001-2023 Atari800 development team

#include "cores/atari800/cartridge.h"

#include <stdexcept>

namespace vitrine::cores::atari800 {

namespace {

struct TypeInfo {
  int type;
  int kb;
  const char* name;
};

constexpr TypeInfo kTypes[] = {
    {Cartridge::Std8, 8, "Standard 8K"},
    {Cartridge::Std16, 16, "Standard 16K"},
    {Cartridge::Oss034M, 16, "OSS two chip (034M)"},
    {Cartridge::Db32, 32, "DB 32K"},
    {Cartridge::Williams64, 64, "Williams 64K"},
    {Cartridge::Express64, 64, "Express 64K"},
    {Cartridge::Diamond64, 64, "Diamond 64K"},
    {Cartridge::Sdx64, 64, "SpartaDOS X 64K"},
    {Cartridge::Xegs32, 32, "XEGS 32K"},
    {Cartridge::Xegs64, 64, "XEGS 64K (banks 0-7)"},
    {Cartridge::Xegs128, 128, "XEGS 128K"},
    {Cartridge::OssM091, 16, "OSS one chip (M091)"},
    {Cartridge::AtraxDec128, 128, "Atrax 128K (decoded)"},
    {Cartridge::BountyBob40, 40, "Bounty Bob Strikes Back 40K"},
    {Cartridge::Right8, 8, "Right slot 8K"},
    {Cartridge::Williams32, 32, "Williams 32K"},
    {Cartridge::Xegs256, 256, "XEGS 256K"},
    {Cartridge::Xegs512, 512, "XEGS 512K"},
    {Cartridge::Xegs1024, 1024, "XEGS 1M"},
    {Cartridge::Mega16, 16, "MegaCart 16K"},
    {Cartridge::Mega32, 32, "MegaCart 32K"},
    {Cartridge::Mega64, 64, "MegaCart 64K"},
    {Cartridge::Mega128, 128, "MegaCart 128K"},
    {Cartridge::Mega256, 256, "MegaCart 256K"},
    {Cartridge::Mega512, 512, "MegaCart 512K"},
    {Cartridge::Mega1024, 1024, "MegaCart 1M"},
    {Cartridge::SwXegs32, 32, "Switchable XEGS 32K"},
    {Cartridge::SwXegs64, 64, "Switchable XEGS 64K"},
    {Cartridge::SwXegs128, 128, "Switchable XEGS 128K"},
    {Cartridge::SwXegs256, 256, "Switchable XEGS 256K"},
    {Cartridge::SwXegs512, 512, "Switchable XEGS 512K"},
    {Cartridge::SwXegs1024, 1024, "Switchable XEGS 1M"},
    {Cartridge::Phoenix8, 8, "Phoenix 8K"},
    {Cartridge::Blizzard16, 16, "Blizzard 16K"},
    {Cartridge::Atarimax128, 128, "Atarimax 128K flash"},
    {Cartridge::AtarimaxOld1024, 1024, "Atarimax 1M flash (old)"},
    {Cartridge::Sdx128, 128, "SpartaDOS X 128K"},
    {Cartridge::Oss8, 8, "OSS 8K"},
    {Cartridge::Oss043M, 16, "OSS two chip (043M)"},
    {Cartridge::Blizzard4, 4, "Blizzard 4K"},
    {Cartridge::AtraxSdx64, 64, "Atrax SDX 64K"},
    {Cartridge::AtraxSdx128, 128, "Atrax SDX 128K"},
    {Cartridge::Turbosoft64, 64, "Turbosoft 64K"},
    {Cartridge::Turbosoft128, 128, "Turbosoft 128K"},
    {Cartridge::Ultracart32, 32, "Ultracart 32K"},
    {Cartridge::LowBank8, 8, "Low bank 8K"},
    {Cartridge::Sic128, 128, "SIC! 128K"},
    {Cartridge::Sic256, 256, "SIC! 256K"},
    {Cartridge::Sic512, 512, "SIC! 512K"},
    {Cartridge::Std2, 2, "Standard 2K"},
    {Cartridge::Std4, 4, "Standard 4K"},
    {Cartridge::Right4, 4, "Right slot 4K"},
    {Cartridge::Blizzard32, 32, "Blizzard 32K"},
    {Cartridge::Megamax2048, 2048, "MegaMax 2M"},
    {Cartridge::Mega2048, 2048, "MegaCart 2M"},
    {Cartridge::Xegs8F64, 64, "XEGS 64K (banks 8-15)"},
    {Cartridge::Atrax128, 128, "Atrax 128K"},
    {Cartridge::Adawliah32, 32, "aDawliah 32K"},
    {Cartridge::Adawliah64, 64, "aDawliah 64K"},
    {Cartridge::AtarimaxNew1024, 1024, "Atarimax 1M flash"},
    {Cartridge::Williams16, 16, "Williams 16K"},
};

const TypeInfo* info(int type) {
  for (const auto& t : kTypes) {
    if (t.type == type) {
      return &t;
    }
  }
  return nullptr;
}

std::uint32_t be32(std::span<const std::uint8_t> d, std::size_t at) {
  return static_cast<std::uint32_t>(d[at] << 24 | d[at + 1] << 16 | d[at + 2] << 8 | d[at + 3]);
}

}  // namespace

bool Cartridge::supported(int type) { return info(type) != nullptr; }

const char* Cartridge::type_name(int type) {
  const auto* t = info(type);
  return t != nullptr ? t->name : "Unknown";
}

Cartridge Cartridge::from_image(std::span<const std::uint8_t> image, std::string name) {
  Cartridge c;
  c.name_ = std::move(name);
  if (image.size() >= 16 && image[0] == 'C' && image[1] == 'A' && image[2] == 'R' && image[3] == 'T') {
    const auto type = static_cast<int>(be32(image, 4));
    const auto* t = info(type);
    if (t == nullptr) {
      throw std::runtime_error(c.name_ + ": cartridge type " + std::to_string(type) + " is not one Vitrine emulates");
    }
    const auto data = image.subspan(16);
    if (data.size() < static_cast<std::size_t>(t->kb) * 1024) {
      throw std::runtime_error(c.name_ + ": the cartridge image is shorter than its type says");
    }
    c.type_ = type;
    c.rom_ = std::make_shared<const std::vector<std::uint8_t>>(data.begin(),
                                                               data.begin() + static_cast<std::ptrdiff_t>(t->kb) * 1024);
  } else {
    // a raw image: its size picks the commonest scheme
    switch (image.size()) {
      case 2048: c.type_ = Std2; break;
      case 4096: c.type_ = Std4; break;
      case 8192: c.type_ = Std8; break;
      case 16384: c.type_ = Std16; break;
      case 32768: c.type_ = Xegs32; break;
      case 65536: c.type_ = Xegs64; break;
      case 131072: c.type_ = Xegs128; break;
      case 262144: c.type_ = Xegs256; break;
      case 524288: c.type_ = Xegs512; break;
      case 1048576: c.type_ = Xegs1024; break;
      case 40960: c.type_ = BountyBob40; break;
      default: throw std::runtime_error(c.name_ + " is not a cartridge image (CAR, or a raw ROM of 2K to 1M)");
    }
    c.rom_ = std::make_shared<const std::vector<std::uint8_t>>(image.begin(), image.end());
  }
  c.reset();
  return c;
}

void Cartridge::reset() {
  switch (type_) {
    case Oss034M: state_ = 1; break;
    case AtarimaxOld1024: state_ = 0x7F; break;
    default: state_ = 0; break;
  }
}

bool Cartridge::rd4() const {
  bool open = false;
  return page(0x80, open) != nullptr || open || page(0x90, open) != nullptr || open;
}

bool Cartridge::rd5() const {
  bool open = false;
  return page(0xA0, open) != nullptr || open || page(0xB0, open) != nullptr || open;
}

const std::uint8_t* Cartridge::page(int page, bool& open) const {
  open = false;
  const bool hi = page >= 0xA0;
  const std::size_t in_lo = static_cast<std::size_t>(page - 0x80) * 256;  // within $8000-$9FFF
  const std::size_t in_hi = static_cast<std::size_t>(page - 0xA0) * 256;  // within $A000-$BFFF
  const auto hi8k = [&](std::size_t bank) { return at(bank * 0x2000 + in_hi); };
  const auto bank_a0bf = [&](int disable, int mask) -> const std::uint8_t* {
    if (!hi || (state_ & disable) != 0) {
      return nullptr;
    }
    return hi8k(static_cast<std::size_t>(state_ & mask));
  };
  const auto xegs = [&](std::size_t main) -> const std::uint8_t* {
    if ((state_ & 0x80) != 0) {
      return nullptr;
    }
    return hi ? at(main + in_hi) : at(static_cast<std::size_t>(state_ & 0x7F) * 0x2000 + in_lo);
  };
  switch (type_) {
    case Std2:
      if (!hi) {
        return nullptr;
      }
      if (page < 0xB8) {
        open = true;
        return nullptr;
      }
      return at(static_cast<std::size_t>(page - 0xB8) * 256);
    case Std4:
      if (!hi) {
        return nullptr;
      }
      if (page < 0xB0) {
        open = true;
        return nullptr;
      }
      return at(static_cast<std::size_t>(page - 0xB0) * 256);
    case Blizzard4:
      return hi && state_ == 0 ? at((in_hi & 0x0FFF)) : nullptr;
    case Std8:
      return hi ? at(in_hi) : nullptr;
    case Phoenix8:
      return hi && state_ == 0 ? at(in_hi) : nullptr;
    case LowBank8:
    case Right8:
      return hi ? nullptr : at(in_lo);
    case Right4:
      if (hi) {
        return nullptr;
      }
      if (page < 0x90) {
        open = true;
        return nullptr;
      }
      return at(static_cast<std::size_t>(page - 0x90) * 256);
    case Std16:
      return at(hi ? 0x2000 + in_hi : in_lo);
    case Blizzard16:
      return state_ == 0 ? at(hi ? 0x2000 + in_hi : in_lo) : nullptr;
    case Oss034M:
    case Oss043M:
    case OssM091:
    case Oss8: {
      if (!hi || state_ < 0) {
        return nullptr;
      }
      const std::size_t fixed = (type_ == Oss034M || type_ == Oss043M) ? 0x3000 : 0;
      if (page >= 0xB0) {
        return at(fixed + (in_hi - 0x1000));
      }
      if (state_ == 0xFF) {
        open = true;
        return nullptr;
      }
      return at(static_cast<std::size_t>(state_) * 0x1000 + in_hi);
    }
    case Williams64:
    case Express64:
    case Diamond64:
    case Sdx64:
    case Williams32:
    case Williams16:
    case AtraxSdx64:
    case Adawliah64:
      return bank_a0bf(8, type_ == Williams16 ? 1 : 7);
    case AtraxDec128:
    case Atrax128:
    case AtarimaxOld1024:
    case AtarimaxNew1024:
      return bank_a0bf(0x80, 0x7F);
    case Atarimax128:
    case Turbosoft64:
    case Turbosoft128:
      return bank_a0bf(0x10, 0x0F);
    case Ultracart32:
    case Blizzard32:
    case Adawliah32:
      return bank_a0bf(4, 3);
    case Sdx128:
    case AtraxSdx128:
      if (!hi || (state_ & 8) != 0) {
        return nullptr;
      }
      return hi8k(static_cast<std::size_t>((state_ & 7) + ((state_ & 0x10) >> 1)));
    case Db32:
    case Xegs32:
    case SwXegs32: return xegs(0x6000);
    case Xegs64:
    case SwXegs64: return xegs(0xE000);
    case Xegs128:
    case SwXegs128: return xegs(0x1E000);
    case Xegs256:
    case SwXegs256: return xegs(0x3E000);
    case Xegs512:
    case SwXegs512: return xegs(0x7E000);
    case Xegs1024:
    case SwXegs1024: return xegs(0xFE000);
    case Xegs8F64:
      if (hi) {
        return at(0xE000 + in_hi);
      }
      if ((state_ & 8) == 0) {
        open = true;
        return nullptr;
      }
      return at(static_cast<std::size_t>(state_ & ~8) * 0x2000 + in_lo);
    case Mega16:
    case Mega32:
    case Mega64:
    case Mega128:
    case Mega256:
    case Mega512:
    case Mega1024:
    case Mega2048:
    case Megamax2048:
      if ((state_ & 0x80) != 0) {
        return nullptr;
      }
      return at(static_cast<std::size_t>(state_ & 0x7F) * 0x4000 + (hi ? 0x2000 + in_hi : in_lo));
    case Sic128:
    case Sic256:
    case Sic512: {
      const int n = type_ == Sic128 ? 7 : type_ == Sic256 ? 15 : 31;
      const auto base = static_cast<std::size_t>(state_ & n) * 0x4000;
      if (!hi) {
        return (state_ & 0x20) != 0 ? at(base + in_lo) : nullptr;
      }
      return (state_ & 0x40) != 0 ? nullptr : at(base + 0x2000 + in_hi);
    }
    case BountyBob40:
      if (hi) {
        return at(0x8000 + in_hi);
      }
      if (page < 0x90) {
        return at(static_cast<std::size_t>(state_ & 3) * 0x1000 + in_lo);
      }
      return at(0x4000 + static_cast<std::size_t>((state_ >> 2) & 3) * 0x1000 + (in_lo - 0x1000));
    default: return nullptr;
  }
}

bool Cartridge::window_access(std::uint16_t address) {
  if (type_ != BountyBob40) {
    return false;
  }
  const int old = state_;
  if (address >= 0x8FF6 && address <= 0x8FF9) {
    state_ = (state_ & 0x0C) | (address - 0x8FF6);
  } else if (address >= 0x9FF6 && address <= 0x9FF9) {
    state_ = (state_ & 0x03) | ((address - 0x9FF6) << 2);
  }
  return state_ != old;
}

bool Cartridge::cctl(std::uint8_t low, bool write, std::uint8_t data, std::uint8_t& value) {
  value = 0xFF;
  const int old = state_;
  int s = state_;
  bool handled = true;
  // write-only schemes: the byte written picks the bank
  if (write) {
    switch (type_) {
      case Xegs32: s = data & 0x03; break;
      case Xegs64: s = data & 0x07; break;
      case Xegs128:
      case Xegs8F64: s = data & 0x0F; break;
      case Xegs256: s = data & 0x1F; break;
      case Xegs512: s = data & 0x3F; break;
      case Xegs1024: s = data & 0x7F; break;
      case Mega16: s = data & 0x80; break;
      case Mega32: s = data & 0x81; break;
      case Mega64:
      case SwXegs32: s = data & 0x83; break;
      case Mega128:
      case SwXegs64: s = data & 0x87; break;
      case Mega256:
      case SwXegs128:
      case AtraxDec128:
      case Atrax128: s = data & 0x8F; break;
      case Mega512:
      case SwXegs256: s = data & 0x9F; break;
      case Mega1024:
      case SwXegs512: s = data & 0xBF; break;
      case Mega2048:
      case SwXegs1024: s = data; break;
      case Sic128:
      case Sic256:
      case Sic512:
        if ((low & 0xE0) == 0) {
          s = data;
        }
        break;
      default: handled = false; break;
    }
  } else {
    handled = false;
    if ((type_ == Sic128 || type_ == Sic256 || type_ == Sic512) && (low & 0xE0) == 0) {
      value = static_cast<std::uint8_t>(state_);
    }
  }
  if (!handled) {
    // schemes that switch on any access to $D5xx (the address picks the bank)
    switch (type_) {
      case Oss034M:
      case Oss043M:
        if ((low & 0x08) != 0) {
          s = -1;
        } else {
          switch (low & 0x07) {
            case 0x00: s = 0; break;
            case 0x03:
            case 0x07: s = type_ == Oss034M ? 1 : 2; break;
            case 0x04: s = type_ == Oss034M ? 2 : 1; break;
            default: s = 0xFF; break;
          }
        }
        break;
      case Db32: s = low & 0x03; break;
      case Williams64: s = low & 0x0F; break;
      case Williams32: s = low & 0x0B; break;
      case Williams16: s = low & 0x09; break;
      case Express64:
        if ((low & 0xF0) != 0x70) {
          return false;
        }
        s = (low ^ 7) & 0x0F;
        break;
      case Diamond64:
        if ((low & 0xF0) != 0xD0) {
          return false;
        }
        s = (low ^ 7) & 0x0F;
        break;
      case Sdx64:
      case AtraxSdx64:
        if ((low & 0xF0) != 0xE0) {
          return false;
        }
        s = (low & 0x08) != 0 ? (low & 0x0C) : ((low ^ 0x07) & 0x0F);
        break;
      case Sdx128:
      case AtraxSdx128:
        if ((low & 0xE0) != 0xE0) {
          return false;
        }
        s = (low & 0x08) != 0 ? (low & 0x0C) : ((low ^ 0x17) & 0x1F);
        break;
      case OssM091:
        switch (low & 0x09) {
          case 0x00: s = 1; break;
          case 0x01: s = 3; break;
          case 0x08: s = -1; break;
          default: s = 2; break;
        }
        break;
      case Oss8:
        switch (low & 0x09) {
          case 0x00:
          case 0x01: s = 1; break;
          case 0x08: s = -1; break;
          default: s = 0; break;
        }
        break;
      case Blizzard4:
      case Phoenix8:
      case Blizzard16: s = 1; break;
      case Atarimax128:
        if ((low & 0xE0) != 0) {
          return false;
        }
        s = low & 0x1F;
        break;
      case Turbosoft128: s = low & 0x1F; break;
      case Turbosoft64: s = low & 0x17; break;
      case AtarimaxOld1024:
      case AtarimaxNew1024:
      case Megamax2048: s = low; break;
      case Ultracart32: s = (state_ + 1) % 5; break;
      case Adawliah32: s = (state_ + 1) & 0x03; break;
      case Adawliah64: s = (state_ + 1) & 0x07; break;
      case Blizzard32:
        if (state_ >= 4) {
          return false;
        }
        s = state_ + 1;
        break;
      default: return false;
    }
  }
  state_ = s;
  return state_ != old;
}

void Cartridge::sync_state(emu::StateArchive& ar) {
  ar.section("Cartridge", 1, [&] { ar.sync("state", state_); });
}

}  // namespace vitrine::cores::atari800
