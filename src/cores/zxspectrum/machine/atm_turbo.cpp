// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Miodrag Milanovic
// Derived from: MAME @ db241df3f0
//               src/mame/sinclair/atm.cpp, atm.h (ports, memory manager, video modes and palette of the Turbo 2)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/zxspectrum/machine/atm_turbo.h"

#include <algorithm>
#include <string_view>
#include <utility>

namespace vitrine::cores::zx {

namespace {

constexpr int kPageSize = 0x4000;
constexpr int kDotsPerLine = 448;
constexpr int kSpectrumLeft = 118;  // the dot of a line where the Spectrum's picture starts
constexpr int kSpectrumTop = 64;    // the line of the frame, from the interrupt
constexpr int kSpectrumWidth = 256;
constexpr int kSpectrumHeight = 192;
// The other modes' 320 by 200 dots start this far left of it and above it.
constexpr int kWideLeft = 32;
constexpr int kWideTop = 4;
constexpr int kWideWidth = 320;
constexpr int kWideHeight = 200;
constexpr int kWideRowBytes = 40;
constexpr int kTextStart = 0x1C0;
constexpr int kTextRowBytes = 64;
constexpr int kOtherHalf = 0x2000;  // the modes interleave the two halves of each page
constexpr int kBorder = -1;

constexpr std::uint8_t kBright = 8;

// The RAM each model has, in 16K pages.
constexpr std::size_t kPages512K = 32;
constexpr std::size_t kPages1024K = 64;
constexpr std::size_t kPagesInBase = 16;

// An attribute's two colours.
constexpr std::uint8_t ink_of(int attribute) {
  return static_cast<std::uint8_t>((attribute & 0x07) | ((attribute & 0x40) >> 3));
}
constexpr std::uint8_t paper_of(int attribute) {
  return static_cast<std::uint8_t>(((attribute & 0x38) >> 3) | ((attribute & 0x80) >> 4));
}
// A Spectrum's, whose bright bit is for both.
constexpr std::uint8_t spectrum_paper_of(int attribute) {
  return static_cast<std::uint8_t>(((attribute & 0x38) >> 3) | ((attribute & 0x40) >> 3));
}

// Port groups, by the address lines that each decodes.
constexpr bool is_ula_port(std::uint16_t port) { return (port & 0x0007) == 0x0006; }
constexpr bool is_dac_port(std::uint16_t port) { return (port & 0x0007) == 0x0003; }  // &FB, and &7B with A7 low
constexpr bool is_7ffd(std::uint16_t port) { return (port & 0x8202) == 0x0200; }
constexpr bool is_7dfd(std::uint16_t port) { return (port & 0x8202) == 0x0000; }
constexpr bool is_sound_port(std::uint16_t port) { return (port & 0x8202) == 0x8200; }
constexpr bool is_sound_read(std::uint16_t port) { return (port & 0xC202) == 0xC200; }
constexpr bool is_fdfd(std::uint16_t port) { return (port & 0xC202) == 0xC000; }
constexpr bool is_disk_port(std::uint16_t port) {
  const int low = port & 0xFF;
  return low == 0x1F || low == 0x3F || low == 0x5F || low == 0x7F || low == 0xFF;
}
constexpr std::uint16_t kAddressA7 = 0x0080;

constexpr std::uint8_t kPrinterReady = 0x7F;

} // namespace

// ---- what they share ----

AtmTurbo::AtmTurbo(const MachineConfig& config) : SpectrumBase(config) {
  const std::size_t pages = config.type == MachineType::AtmTurbo2Plus ? kPages1024K : kPages512K;
  ram_extended.resize(pages - kPagesInBase);
}

void AtmTurbo::init_rom(std::span<const std::uint8_t> image) {
  const std::size_t font_at = image.size() / kRomPage * kRomPage;
  rom_image_.assign(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(font_at));
  if (rom_image_.empty()) {
    rom_image_.assign(kRomPage, 0xFF);
  }
  const auto font = image.subspan(font_at);
  std::copy_n(font.begin(), std::min(font.size(), font_.size()), font_.begin());
  // (for whoever looks at the ROMs: the last four pages, which are BASIC 48, TR-DOS, BASIC 128 and CP/M)
  for (std::size_t bank = 0; bank < rom.size() && bank < rom_pages(); ++bank) {
    const std::size_t page = rom_pages() - std::min(rom.size(), rom_pages()) + bank;
    std::copy_n(rom_image_.begin() + static_cast<std::ptrdiff_t>(page * kRomPage), kRomPage, rom[bank].begin());
  }
  trdos_paged = dos_at_reset();
  reset_picture();
  reset_paging();
  rebuild_memory_map();
}

std::uint8_t AtmTurbo::read_bus(std::uint16_t addr) { return read_map_[addr >> 14][addr & 0x3FFF]; }

void AtmTurbo::write_bus(std::uint16_t addr, std::uint8_t value) {
  if (auto* bank = write_map_[addr >> 14]) {
    bank[addr & 0x3FFF] = value;
  }
}

std::uint8_t AtmTurbo::fetch_screen_memory(std::uint16_t addr) { return ram[shadow_paged ? 7 : 5][addr & 0x3FFF]; }

void AtmTurbo::map_rom(int window, int page) {
  const auto at = static_cast<std::size_t>(window);
  read_map_[at] = rom_image_.data() + (static_cast<std::size_t>(page) & (rom_pages() - 1)) * kPageSize;
  write_map_[at] = nullptr;
}

void AtmTurbo::map_ram(int window, int page) {
  const auto at = static_cast<std::size_t>(window);
  read_map_[at] = ram_page(page & (ram_pages() - 1)).data();
  write_map_[at] = read_map_[at];
}

void AtmTurbo::hard_reset() {
  shadow_paged = false;
  reset_picture();
  reset_paging();
  SpectrumBase::hard_reset();
}

void AtmTurbo::soft_reset() {
  shadow_paged = false;
  reset_picture();
  reset_paging();
  SpectrumBase::soft_reset();
}

void AtmTurbo::prepare_for_snapshot() {
  trdos_paged = false;
  mode_ = Mode::Spectrum;
}

void AtmTurbo::reset_picture() {
  mode_ = Mode::Spectrum;
  bright_border_ = false;
  // The registers' power-on contents aren't known: a Spectrum's colours, which is what every ROM sets first.
  for (std::size_t i = 0; i < kColours; ++i) {
    const PaletteBits& bits = palette_bits();
    int lit = 0;
    for (const auto& [chosen, gun] : {std::pair{1, bits.blue}, std::pair{2, bits.red}, std::pair{4, bits.green}}) {
      if ((i & static_cast<std::size_t>(chosen)) != 0) {
        lit |= 1 << gun.strong;
        lit |= (i & kBright) != 0 ? 1 << gun.weak : 0;
      }
    }
    palette_[i] = static_cast<std::uint8_t>(~lit);
    set_colour(i);
  }
}

// Two bits for each colour, low for lit.
const AtmTurbo::PaletteBits& AtmTurbo::palette_bits() const {
  // (the first Turbo's as its ROM sets the Spectrum's colours: &FF to &F8, then &FF, &F6, &ED, &E4...)
  static constexpr PaletteBits kTurbo1{.red = {1, 4}, .green = {2, 5}, .blue = {0, 3}};
  static constexpr PaletteBits kTurbo2{.red = {1, 6}, .green = {4, 7}, .blue = {0, 5}};
  return config_.type == MachineType::AtmTurbo1 ? kTurbo1 : kTurbo2;
}

void AtmTurbo::set_colour(std::size_t index) {
  constexpr int kStrong = 0xAA;
  constexpr int kWeak = 0x55;
  const int lit = ~palette_[index];
  const auto level = [&](const GunBits& gun) {
    return static_cast<std::uint32_t>(((lit >> gun.strong) & 1) * kStrong + ((lit >> gun.weak) & 1) * kWeak);
  };
  const PaletteBits& bits = palette_bits();
  colours_[index] = Ula::rgb(level(bits.red), level(bits.green), level(bits.blue));
}

void AtmTurbo::write_palette(std::uint8_t value) {
  const auto index = static_cast<std::size_t>(ula_->border_color | (bright_border_ ? kBright : 0));
  palette_[index] = value;
  set_colour(index);
}

bool AtmTurbo::write_7ffd(std::uint8_t value) {
  if (paging_disabled) {
    return false;
  }
  last_7ffd = value;
  ram_paged = value & 0x07;
  shadow_paged = (value & 0x08) != 0;
  rom_paged = (value & 0x10) != 0 ? 1 : 0;
  paging_disabled = (value & 0x20) != 0;
  rebuild_memory_map();
  return true;
}

void AtmTurbo::write_fe(std::uint16_t port, std::uint8_t value) {
  constexpr std::uint16_t kDull = 0x0008;
  last_fe = value;
  last_ula_out_byte = value;
  bright_border_ = (port & kDull) == 0;
  ula_out(port, value);
}

std::uint8_t AtmTurbo::read_keys(std::uint16_t port) {
  int result = 0xFF;
  (void)keyboard_.read_port(port, result);
  input_read_ = true;
  (void)tape_->read_port(port, result);
  return static_cast<std::uint8_t>(result);
}

void AtmTurbo::print(std::uint8_t value) {
  if (config_.printer && printed_.size() < kPrintedRoom) {
    printed_.push_back(value);
  }
}

std::uint8_t AtmTurbo::attribute_now() {
  const int cycle = static_cast<int>(current_frame_cycle());
  const int x = cycle % kDotsPerLine - kSpectrumLeft;
  const int y = cycle / kDotsPerLine - kSpectrumTop;
  if (x < 0 || x >= kSpectrumWidth || y < 0 || y >= kSpectrumHeight) {
    return 0xFF;
  }
  constexpr int kAttributes = 0x1800;
  return fetch_screen_memory(static_cast<std::uint16_t>(kAttributes + (y / 8) * 32 + x / 8));
}

// The colour of half a dot (the wide modes have two pixels to a dot), counted from the Spectrum's picture; kBorder's
// outside it.
std::uint8_t AtmTurbo::pixel(int half_dot, int line) const {
  const auto& screen = ram[shadow_paged ? 7 : 5];
  const auto& other = ram[shadow_paged ? 3 : 1];
  const auto border = static_cast<std::uint8_t>(ula_->border_color | (bright_border_ ? kBright : 0));
  const int x = (half_dot >> 1) + kWideLeft;
  const int y = line + kWideTop;
  const bool in_wide = x >= 0 && x < kWideWidth && y >= 0 && y < kWideHeight;
  const auto at = [](int offset) { return static_cast<std::size_t>(offset); };
  switch (mode_) {
  case Mode::Pairs320: {
    if (!in_wide) {
      return border;
    }
    // Four pages' halves in turn, two dots to the byte.
    const int offset = (x >> 3) + y * kWideRowBytes + ((x & 4) != 0 ? kOtherHalf : 0);
    const int pair = (x & 2) != 0 ? screen[at(offset)] : other[at(offset)];
    return (x & 1) != 0 ? paper_of(pair) : ink_of(pair);
  }
  case Mode::HighResolution: {
    if (!in_wide) {
      return border;
    }
    const int offset = (x >> 3) + y * kWideRowBytes + ((x & 4) != 0 ? kOtherHalf : 0);
    const int bit = 7 - (((x & 3) << 1) | (half_dot & 1));
    const int attribute = other[at(offset)];
    return ((screen[at(offset)] >> bit) & 1) != 0 ? ink_of(attribute) : paper_of(attribute);
  }
  case Mode::Text: {
    if (!in_wide) {
      return border;
    }
    const int cell = kTextStart + (x >> 3) + (y >> 3) * kTextRowBytes;
    const bool odd = (x & 4) != 0;
    const int character = screen[at(cell + (odd ? kOtherHalf : 0))];
    const int attribute = other[at(odd ? cell + 1 : cell + kOtherHalf)];
    const int bit = 7 - (((x & 3) << 1) | (half_dot & 1));
    return ((font_[at(character * 8 + (y & 7))] >> bit) & 1) != 0 ? ink_of(attribute) : paper_of(attribute);
  }
  default: break;
  }
  const int column = half_dot >> 1;
  if (column < 0 || column >= kSpectrumWidth || line < 0 || line >= kSpectrumHeight) {
    return border;
  }
  const int bitmap = screen[at(((line & 0xC0) << 5) | ((line & 7) << 8) | ((line & 0x38) << 2) | (column >> 3))];
  const int attribute = screen[at(0x1800 + (line >> 3) * 32 + (column >> 3))];
  const bool swapped = (attribute & 0x80) != 0 && ula_->flash_on;
  const bool set = ((bitmap >> (7 - (column & 7))) & 1) != 0;
  return set != swapped ? ink_of(attribute) : spectrum_paper_of(attribute);
}

void AtmTurbo::draw_picture(const Ula::Canvas& canvas, int from, int to) {
  const int first_dot = kSpectrumLeft - canvas.left_border;
  const int first_line = kSpectrumTop - canvas.top_border;
  const int dots = canvas.width / 2;
  int cycle = from;
  while (cycle < to) {
    const int line = cycle / kDotsPerLine;
    const int line_start = line * kDotsPerLine;
    const int row = line - first_line;
    const int start = std::max(cycle - line_start - first_dot, 0);
    const int end = std::min(to - line_start - first_dot, dots);
    if (row >= 0 && row < canvas.height) {
      auto* pixels = canvas.pixels + static_cast<std::ptrdiff_t>(row) * canvas.width;
      for (int dot = start; dot < end; ++dot) {
        const int half_dot = (dot - canvas.left_border) * 2;
        const int y = line - kSpectrumTop;
        pixels[dot * 2] = colours_[pixel(half_dot, y)];
        pixels[dot * 2 + 1] = colours_[pixel(half_dot + 1, y)];
      }
    }
    cycle = line_start + kDotsPerLine;
  }
}

void AtmTurbo::sync_model_state(emu::StateArchive& ar) {
  ar.section("atm_turbo", 1, [&] {
    ar.sync("mode", mode_);
    ar.sync("bright_border", bright_border_);
    ar.sync_array("palette", std::span(palette_));
    ar.sync("extra_clocks", extra_clocks_per_cycle_);
    sync_paging(ar);
  });
  if (ar.is_reading()) {
    for (std::size_t i = 0; i < kColours; ++i) {
      set_colour(i);
    }
    rebuild_memory_map();
  }
}

// ---- the ATM Turbo ----

namespace {

// Its ROM pages.
constexpr int kTurbo1RomSystem = 0;
constexpr int kTurbo1RomDos = 1;
constexpr int kTurbo1Rom128 = 2;
constexpr int kTurbo1Rom48 = 3;

} // namespace

void AtmTurbo1::reset_paging() {
  system_ = true;
  user_map_ = false;
  high_page_ = 0;
  set_turbo(config_.turbo);
}

void AtmTurbo1::prepare_for_snapshot() {
  AtmTurbo::prepare_for_snapshot();
  system_ = false;
  user_map_ = false;
}

void AtmTurbo1::rebuild_memory_map() {
  SpectrumBase::rebuild_memory_map();
  const int top_page = ram_paged | (high_page_ << 3);
  if (system_ && user_map_) {
    map_ram(0, 0);
    map_ram(1, 4);
  } else {
    map_rom(0, system_          ? kTurbo1RomSystem
               : trdos_paged    ? kTurbo1RomDos
               : rom_paged != 0 ? kTurbo1Rom48
                                : kTurbo1Rom128);
    map_ram(1, 5);
  }
  map_ram(2, 2);
  map_ram(3, top_page);
  write_map_valid_ = true;
}

void AtmTurbo1::trap_trdos(std::uint16_t addr) {
  const bool before = trdos_paged;
  if (!trdos_paged) {
    trdos_paged = !system_ && rom_paged == 1 && (addr & 0xFF00) == 0x3D00;
  } else if (addr >= 0x4000) {
    trdos_paged = false;
  }
  if (trdos_paged != before) {
    rebuild_memory_map();
  }
}

std::uint8_t AtmTurbo1::read_port(std::uint16_t port) {
  if (std::uint8_t mouse = 0; kempston_mouse_read(port, mouse)) [[unlikely]] {
    return mouse;
  }
  if ((system_ || trdos_paged) && is_disk_port(port)) {
    int result = 0xFF;
    (void)disk_->read_port(port, result);
    return static_cast<std::uint8_t>(result);
  }
  if (is_ula_port(port)) {
    return read_keys(port);
  }
  if (is_dac_port(port)) {
    // Reading the printer's port also switches the CP/M ROM: &7B out, &FB in.
    const bool in = (port & kAddressA7) != 0;
    if (in != system_) {
      system_ = in;
      rebuild_memory_map();
    }
    return config_.printer ? kPrinterReady : std::uint8_t{0xFF};
  }
  if (int result = 0xFF; is_sound_read(port) && ay_read_port(port, result)) {
    return static_cast<std::uint8_t>(result);
  }
  if (const auto* joystick = kempston(); joystick != nullptr && (port & 0xFF) == 0x1F) {
    input_read_ = true;
    return static_cast<std::uint8_t>(joystick->line());
  }
  return 0xFF;
}

void AtmTurbo1::write_port(std::uint16_t port, std::uint8_t value) {
  if ((system_ || trdos_paged) && is_disk_port(port)) {
    (void)disk_->write_port(port, value);
    return;
  }
  if (is_ula_port(port)) {
    // The address chooses the video mode (A5 and A6) and CP/M's map (A7) as well.
    constexpr std::uint16_t kNotPairs = 0x0020;
    constexpr std::uint16_t kSpectrum = 0x0040;
    write_fe(port, value);
    mode_ = (port & kSpectrum) != 0 ? Mode::Spectrum : (port & kNotPairs) != 0 ? Mode::HighResolution : Mode::Pairs320;
    const bool user = (port & kAddressA7) == 0;
    if (user != user_map_) {
      user_map_ = user;
      rebuild_memory_map();
    }
    return;
  }
  if (is_dac_port(port)) {
    if ((port & kAddressA7) == 0) {
      print(value);
    }
    return;
  }
  if (is_7ffd(port)) {
    if (system_) {
      paging_disabled = false;
    }
    (void)write_7ffd(value);
  } else if (is_7dfd(port)) {
    write_palette(value);
  } else if (is_fdfd(port)) {
    if (!paging_disabled) {
      high_page_ = value & 0x03;
      rebuild_memory_map();
    }
  } else if (is_sound_port(port)) {
    (void)ay_write_port(port, value);
  }
}

void AtmTurbo1::sync_paging(emu::StateArchive& ar) {
  ar.sync("system", system_);
  ar.sync("user_map", user_map_);
  ar.sync("high_page", high_page_);
}

// ---- the ATM Turbo 2 and 2+ ----

namespace {

// Port &77, by address and by data.
constexpr std::uint16_t kControlManagerOn = 0x0100;
constexpr std::uint16_t kControlNotCpm = 0x0200;
constexpr std::uint16_t kControlPaletteLocked = 0x4000;
constexpr std::uint8_t kControlMode = 0x07;
constexpr std::uint8_t kControlTurbo = 0x08;
constexpr std::uint8_t kControlInterrupts = 0x20;  // (the 2+'s)

// Port &F7: the page (inverted), and what it is.
constexpr std::uint8_t kPageBits = 0x3F;
constexpr std::uint8_t kPageIsRam = 0x40;
constexpr std::uint8_t kPageFollows = 0x80;  // its low bits are port &7FFD's page, or for ROM whether DOS is in

// The map the ROMs set up for the Spectrum: BASIC (with TR-DOS over it), and pages 5, 2 and &7FFD's.
constexpr std::array<std::uint8_t, 8> kSpectrumPages{0x99, 0x7A, 0x7D, 0xFF, 0x9B, 0x7A, 0x7D, 0xFF};

constexpr std::uint8_t kIdeMask = 0x1F;
constexpr std::uint8_t kIdePort = 0x0F;
constexpr std::uint16_t kIdeHighByte = 0x0100;

// The keyboard controller.
constexpr std::uint8_t kCommandAddress = 0x55;
constexpr std::uint8_t kCommandAccepted = 0xAA;
constexpr std::array<std::uint8_t, 4> kKeyboardVersion{6, 0, 1, 0};
enum Command : std::uint8_t {
  kReadKey = 0x00,
  kReadVersion = 0x01,
  kClearKeys = 0x07,
  kSetKeyMode = 0x08,
  kReadKeyToo = 0x09,
  kRussian = 0x0A,
  kLatin = 0x0B,
  kReadTime = 0x10,
  kSetTime = 0x11,
  kReadDate = 0x12,
  kSetDate = 0x13,
  kSetPortBits = 0x14,
  kClearPortBits = 0x15,
};
constexpr std::uint8_t kFlagShift = 0x01;
constexpr std::uint8_t kFlagControl = 0x02;
constexpr std::uint8_t kFlagAlt = 0x04;
constexpr std::uint8_t kFlagCapsLock = 0x10;
constexpr std::uint8_t kFlagRussian = 0x80;
constexpr std::uint8_t kRepeatAfter = 25;  // frames
constexpr std::uint8_t kRepeatEvery = 4;

// A PC keyboard's keys: the Spectrum's forty in Keyboard::kMatrix's order, then those a Spectrum hasn't, with the
// codes they give (plain and shifted) and, where there is one, the Spectrum keys they press in its own mode (an index
// in the matrix for the shift and one for the key; -1 for none).
struct PcKey {
  std::string_view control;
  std::uint8_t plain = 0;
  std::uint8_t shifted = 0;
  int zx_shift = -1;
  int zx_key = -1;
};
constexpr std::size_t kMatrixKeys = 40;
constexpr std::string_view kPlain{"\0zxcvasdfgqwert1234509876poiuy\rlkjh \0mnb", kMatrixKeys};
constexpr std::string_view kShifted{"\0ZXCVASDFGQWERT!@#$%)(*&^POIUY\rLKJH \0MNB", kMatrixKeys};
constexpr int kZxCapsShift = 0;
constexpr int kZxSymbolShift = 36;
constexpr int kZx1 = 15;
constexpr int kZx3 = 17;
constexpr int kZx4 = 18;
constexpr int kZxJ = 33;
constexpr int kZxL = 31;
constexpr int kZxV = 4;
constexpr PcKey kPcKeys[] = {
    {"Key Escape", 0x1B, 0x1B, kZxCapsShift, kZx1},
    {"Key Tab", 0x09, 0x09, kZxCapsShift, kZxSymbolShift},
    {"Key Delete", 0x08, 0x08},
    {"Key Caps Lock"},
    {"Key Minus", '-', '_', kZxSymbolShift, kZxJ},
    {"Key Equals", '=', '+', kZxSymbolShift, kZxL},
    {"Key Left Bracket", '[', '{'},
    {"Key Right Bracket", ']', '}'},
    {"Key Semi-Colon", ';', ':'},
    {"Key Quote", '\'', '"'},
    {"Key Backslash", '\\', '|'},
    {"Key Comma", ',', '<'},
    {"Key Period", '.', '>'},
    {"Key Slash", '/', '?', kZxSymbolShift, kZxV},
    {"Key Control", 0, 0, -1, kZxSymbolShift},
    {"Key Alt"},
    {"Key Up Cursor", 0x70, 0x70},
    {"Key Down Cursor", 0x71, 0x71},
    {"Key Left Cursor", 0x72, 0x72},
    {"Key Right Cursor", 0x73, 0x73},
    {"Key Page Down", 0x74, 0x74, kZxCapsShift, kZx4},
    {"Key Page Up", 0x75, 0x75, kZxCapsShift, kZx3},
    {"Key F1", 0x61, 0x61},
    {"Key F2", 0x62, 0x62},
    {"Key F3", 0x63, 0x63},
    {"Key F4", 0x64, 0x64},
    {"Key F5", 0x65, 0x65},
    {"Key F6", 0x66, 0x66},
    {"Key F7", 0x67, 0x67},
    {"Key F8", 0x68, 0x68},
    {"Key F9", 0x69, 0x69},
    {"Key F10", 0x6A, 0x6A},
};
constexpr std::size_t kCapsLockKey = kMatrixKeys + 3;
constexpr std::size_t kControlKey = kMatrixKeys + 14;
constexpr std::size_t kAltKey = kMatrixKeys + 15;
static_assert(kPcKeys[kCapsLockKey - kMatrixKeys].control == "Key Caps Lock");
static_assert(kPcKeys[kControlKey - kMatrixKeys].control == "Key Control");
static_assert(kPcKeys[kAltKey - kMatrixKeys].control == "Key Alt");

} // namespace

void AtmTurbo2::reset_paging() {
  pages_.fill(0xFF);
  manager_on_ = false;
  cpm_ = true;
  palette_locked_ = true;
  control_ = static_cast<std::uint8_t>(Mode::Spectrum);
  ata_high_ = 0;
  set_turbo(false);
  ula_->display_control = config_.type == MachineType::AtmTurbo2Plus ? Ula::kInterruptOff : std::uint8_t{0};
  key_mode_ = KeyMode::Matrix;
  command_next_ = false;
  argument_next_ = false;
  key_code_ = 0;
}

void AtmTurbo2::reset_line() {
  AtmTurbo::reset_line();
  ata_.reset();
}

void AtmTurbo2::prepare_for_snapshot() {
  AtmTurbo::prepare_for_snapshot();
  pages_ = kSpectrumPages;
  manager_on_ = true;
  cpm_ = false;
  palette_locked_ = true;
  control_ = static_cast<std::uint8_t>(Mode::Spectrum) | kControlInterrupts;
  ula_->display_control = 0;
}

void AtmTurbo2::rebuild_memory_map() {
  SpectrumBase::rebuild_memory_map();
  for (int window = 0; window < kWindows; ++window) {
    if (!manager_on_) {
      map_rom(window, kPageBits);
      continue;
    }
    const std::uint8_t written = pages_[static_cast<std::size_t>(rom_paged * kWindows + window)];
    int page = ~written & kPageBits;
    if ((written & kPageIsRam) != 0) {
      if ((written & kPageFollows) != 0) {
        page = (page & ~0x07) | ram_paged;
      }
      map_ram(window, page);
    } else {
      if ((written & kPageFollows) != 0) {
        page = (page & ~0x01) | (dos_active() ? 1 : 0);
      }
      map_rom(window, page);
    }
  }
  write_map_valid_ = true;
}

void AtmTurbo2::trap_trdos(std::uint16_t addr) {
  if (!trdos_paged) {
    if ((addr & 0xFF00) == 0x3D00 && (cpm_ || write_map_[0] == nullptr)) {
      trdos_paged = true;
      rebuild_memory_map();
    }
  } else if (addr >= 0x4000 && !cpm_) {
    trdos_paged = false;
    rebuild_memory_map();
  }
}

std::uint8_t AtmTurbo2::read_port(std::uint16_t port) {
  if (std::uint8_t mouse = 0; kempston_mouse_read(port, mouse)) [[unlikely]] {
    return mouse;
  }
  if (is_ula_port(port)) {
    return read_keyboard(port);
  }
  if (dos_active()) {
    if (is_disk_port(port)) {
      int result = 0xFF;
      (void)disk_->read_port(port, result);
      return static_cast<std::uint8_t>(result);
    }
    if ((port & kIdeMask) == kIdePort) {
      const int chosen = (port >> 5) & 7;
      if (chosen == 0 && (port & kIdeHighByte) != 0) {
        return ata_high_;
      }
      if (!ata_.attached()) {
        return 0xFF;
      }
      const std::uint16_t value = ata_.read(devices::AtaDevice::Block::Command, chosen);
      if (chosen == 0) {
        ata_high_ = static_cast<std::uint8_t>(value >> 8);
      }
      return static_cast<std::uint8_t>(value);
    }
  }
  if (is_dac_port(port)) {
    return config_.printer ? kPrinterReady : std::uint8_t{0xFF};
  }
  if (int result = 0xFF; is_sound_read(port) && ay_read_port(port, result)) {
    return static_cast<std::uint8_t>(result);
  }
  if (const auto* joystick = kempston(); joystick != nullptr && (port & 0xFF) == 0x1F) {
    input_read_ = true;
    return static_cast<std::uint8_t>(joystick->line());
  }
  return (port & 0xFF) == 0xFF ? attribute_now() : std::uint8_t{0xFF};
}

void AtmTurbo2::write_control(std::uint16_t port, std::uint8_t value) {
  control_ = value;
  manager_on_ = (port & kControlManagerOn) != 0;
  cpm_ = (port & kControlNotCpm) == 0;
  palette_locked_ = (port & kControlPaletteLocked) != 0;
  switch (value & kControlMode) {
  case 0: mode_ = Mode::Pairs320; break;
  case 2: mode_ = Mode::HighResolution; break;
  case 6: mode_ = Mode::Text; break;
  default: mode_ = Mode::Spectrum; break;
  }
  set_turbo((value & kControlTurbo) != 0);
  // (the first Turbo 2 hasn't the switch: its ROM waits for interrupts with the bit low)
  const bool interrupts = (value & kControlInterrupts) != 0 || config_.type != MachineType::AtmTurbo2Plus;
  ula_->display_control = interrupts ? std::uint8_t{0} : Ula::kInterruptOff;
  rebuild_memory_map();
}

void AtmTurbo2::write_port(std::uint16_t port, std::uint8_t value) {
  if (is_ula_port(port)) {
    write_fe(port, value);
    return;
  }
  if (is_dac_port(port)) {
    if ((port & kAddressA7) == 0) {
      print(value);
    }
    return;
  }
  if (dos_active()) {
    const int low = port & 0xFF;
    if (low == 0x77) {
      write_control(port, value);
      return;
    }
    if (low == 0xF7) {
      pages_[static_cast<std::size_t>(rom_paged * kWindows + (port >> 14))] = value;
      rebuild_memory_map();
      return;
    }
    if (low == 0xFF && !palette_locked_) {
      write_palette(value);
      return;
    }
    if (is_disk_port(port)) {
      (void)disk_->write_port(port, value);
      return;
    }
    if ((port & kIdeMask) == kIdePort) {
      const int chosen = (port >> 5) & 7;
      if (chosen == 0 && (port & kIdeHighByte) != 0) {
        ata_high_ = value;
      } else if (ata_.attached()) {
        const int word = chosen == 0 ? value | (ata_high_ << 8) : value;
        ata_.write(devices::AtaDevice::Block::Command, chosen, static_cast<std::uint16_t>(word));
      }
      return;
    }
  }
  if (is_7ffd(port)) {
    (void)write_7ffd(value);
  } else if (is_sound_port(port)) {
    (void)ay_write_port(port, value);
  }
}

// ---- the 2+'s keyboard controller ----

void AtmTurbo2::start_extended_keys() {
  keys_before_ = keys_;
  keys_.fill(false);
  for (std::size_t i = 0; i < kMatrixKeys; ++i) {
    keys_[i] = keyboard_.key(static_cast<int>(i));
  }
}

void AtmTurbo2::press_extended_key(const std::string& name) {
  for (std::size_t i = 0; i < std::size(kPcKeys); ++i) {
    const auto& key = kPcKeys[i];
    if (name == key.control) {
      keys_[kMatrixKeys + i] = true;
      if (key.zx_shift >= 0) {
        keyboard_.set_key(key.zx_shift, true);
      }
      if (key.zx_key >= 0) {
        keyboard_.set_key(key.zx_key, true);
      }
      break;
    }
  }
  SpectrumBase::press_extended_key(name);
}

void AtmTurbo2::finish_extended_keys() {
  static_assert(kMatrixKeys + std::size(kPcKeys) <= kKeys);
  if (repeating_ != 0) {
    const std::size_t held = repeating_ - 1U;
    if (!keys_[held]) {
      repeating_ = 0;
    } else if (--repeat_frames_ == 0) {
      strike(held);
      repeat_frames_ = kRepeatEvery;
    }
  }
  for (std::size_t i = 0; i < keys_.size(); ++i) {
    if (!keys_[i] || keys_before_[i]) {
      continue;
    }
    if (i == kCapsLockKey) {
      caps_lock_ = !caps_lock_;
      continue;
    }
    strike(i);
    repeating_ = static_cast<std::uint8_t>(i + 1);
    repeat_frames_ = kRepeatAfter;
  }
}

void AtmTurbo2::strike(std::size_t key) {
  const bool in_matrix = key < kMatrixKeys;
  if (!in_matrix && key - kMatrixKeys >= std::size(kPcKeys)) {
    return;
  }
  const auto plain = in_matrix ? static_cast<std::uint8_t>(kPlain[key]) : kPcKeys[key - kMatrixKeys].plain;
  const auto shifted = in_matrix ? static_cast<std::uint8_t>(kShifted[key]) : kPcKeys[key - kMatrixKeys].shifted;
  const bool letter = in_matrix && plain >= 'a' && plain <= 'z';
  bool shift = keys_[static_cast<std::size_t>(kZxCapsShift)];
  if (letter && caps_lock_) {
    shift = !shift;
  }
  std::uint8_t code = shift ? shifted : plain;
  if (letter && (keys_[kControlKey] || keys_[static_cast<std::size_t>(kZxSymbolShift)])) {
    code &= 0x1F;
  }
  if (code != 0) {
    key_code_ = code;
    last_key_ = code;
  }
}

std::uint8_t AtmTurbo2::take_key_code() {
  const std::uint8_t code = key_code_;
  key_code_ = 0;
  return code;
}

std::uint8_t AtmTurbo2::read_keyboard(std::uint16_t port) {
  if (config_.type != MachineType::AtmTurbo2Plus) {
    return read_keys(port);
  }
  const auto high = static_cast<std::uint8_t>(port >> 8);
  if (command_next_) {
    command_next_ = false;
    command_ = high & 0x3F;
    return keyboard_command(port);
  }
  if (argument_next_) {
    argument_next_ = false;
    if (command_ == kSetKeyMode) {
      key_mode_ = static_cast<KeyMode>(high & 3);
    }
    return 0xFF;
  }
  if (high == kCommandAddress) {
    command_next_ = true;
    return kCommandAccepted;
  }
  input_read_ = true;
  switch (key_mode_) {
  case KeyMode::Code: return take_key_code();
  case KeyMode::CodeAndFlags:
    command_ = kReadKey;
    switch (high) {
    case 0x00: return take_key_code();
    case 0x40: return 0;
    case 0x80: return keyboard_command(static_cast<std::uint16_t>(high << 8));
    default: return 0xFF;
    }
  case KeyMode::Direct: return 0xFF;
  default: return read_keys(port);
  }
}

// A command's answer; the top two address lines choose which of its bytes.
std::uint8_t AtmTurbo2::keyboard_command(std::uint16_t port) {
  const auto chosen = static_cast<std::size_t>(port >> 14);
  // The clock counts the machine's own time, from noon on 1 January 1995.
  const int seconds = frame_count / 50;
  switch (command_) {
  case kReadVersion: return kKeyboardVersion[chosen];
  case kReadKey:
  case kReadKeyToo:
    input_read_ = true;
    switch (chosen) {
    case 0: return take_key_code();
    case 1: return last_key_;
    case 2: {
      int flags = 0;
      flags |= keys_[static_cast<std::size_t>(kZxCapsShift)] ? kFlagShift : 0;
      flags |= keys_[kControlKey] || keys_[static_cast<std::size_t>(kZxSymbolShift)] ? kFlagControl : 0;
      flags |= keys_[kAltKey] ? kFlagAlt : 0;
      flags |= caps_lock_ ? kFlagCapsLock : 0;
      flags |= russian_ ? kFlagRussian : 0;
      return static_cast<std::uint8_t>(flags);
    }
    default: return 0;
    }
  case kClearKeys: key_code_ = 0; return 0xFF;
  case kRussian: russian_ = true; return 0xFF;
  case kLatin: russian_ = false; return 0xFF;
  case kReadTime:
    return static_cast<std::uint8_t>(chosen == 0   ? seconds % 60
                                     : chosen == 1 ? seconds / 60 % 60
                                     : chosen == 2 ? (12 + seconds / 3600) % 24
                                                   : 0xFF);
  case kReadDate: return static_cast<std::uint8_t>(chosen == 0 || chosen == 1 ? 1 : chosen == 2 ? 95 : 0xFF);
  case kSetKeyMode:
  case kSetTime:
  case kSetDate:
  case kSetPortBits:
  case kClearPortBits: argument_next_ = true; return 0xFF;
  default: return 0xFF;
  }
}

void AtmTurbo2::sync_paging(emu::StateArchive& ar) {
  ar.sync_array("pages", std::span(pages_));
  ar.sync("manager_on", manager_on_);
  ar.sync("cpm", cpm_);
  ar.sync("palette_locked", palette_locked_);
  ar.sync("control", control_);
  ar.sync("ata_high", ata_high_);
  ata_.sync_state(ar);
  ar.sync("key_mode", key_mode_);
  ar.sync("command_next", command_next_);
  ar.sync("argument_next", argument_next_);
  ar.sync("command", command_);
  ar.sync("key_code", key_code_);
  ar.sync("last_key", last_key_);
  ar.sync("caps_lock", caps_lock_);
  ar.sync("russian", russian_);
  ar.sync("repeat_frames", repeat_frames_);
  ar.sync("repeating", repeating_);
  for (std::size_t i = 0; i < keys_.size(); ++i) {
    ar.sync("key" + std::to_string(i), keys_[i]);
  }
}

std::unique_ptr<SpectrumBase> make_atm_machine(const MachineConfig& config) {
  if (config.type == MachineType::AtmTurbo1) {
    return std::make_unique<AtmTurbo1>(config);
  }
  return std::make_unique<AtmTurbo2>(config);
}

} // namespace vitrine::cores::zx
