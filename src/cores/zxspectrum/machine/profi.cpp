// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (C) 2009 SAM style; Copyright (C) Andy Karpov and the Karabas-Pro authors
// Derived from: Xpeccy @ 87e5c3a803
//               src/libxpeccy/hardware/profi.c, video/video.c; Karabas-Pro firmware/src/fpga/profi/rtl
// (memory.vhd,
//   video/profi_video.vhd, video/video.vhd, karabas_pro.vhd)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/zxspectrum/machine/profi.h"

#include <algorithm>

namespace vitrine::cores::zx {
namespace {

constexpr std::size_t kRomPage = 0x4000;
// The ROM's pages, in the order that A15 (TR-DOS out) and A14 (&7FFD's bit 4) give.
enum Page : std::size_t { kSystem, kTrDos, kEditor, kBasic48 };

constexpr std::uint8_t kPage = 0x07; // port &7FFD
constexpr std::uint8_t kShadowScreen = 0x08;
constexpr std::uint8_t kRom48 = 0x10;
constexpr std::uint8_t kLock = 0x20;

// The picture, in T-states from the interrupt.
constexpr int kLine = 224;
constexpr int kLines = 312;
constexpr int kSpectrumLeft = 43;
constexpr int kSpectrumTop = 79;
constexpr int kSpectrumWidth = 256;
constexpr int kSpectrumHeight = 192;
constexpr int kWideTop = 24; // the wide picture's lines above the Spectrum's
constexpr int kWideHeight = 240;
constexpr int kWideDots = 512;
constexpr std::size_t kOtherHalf = 0x2000; // an even column's bytes, before the odd one's at the same address

// The pages of the wide picture: bitmap and colours, for each of the two screens.
constexpr int kBitmap0 = 0x04;
constexpr int kColours0 = 0x38;
constexpr int kBitmap1 = 0x06;
constexpr int kColours1 = 0x3A;

constexpr std::uint8_t kBright = 0x08;

constexpr std::uint8_t ink_of(int attribute) {
  return static_cast<std::uint8_t>((attribute & 0x07) | ((attribute & 0x40) >> 3));
}
// The Spectrum's bright bit is for both colours; the wide picture's paper has bit 7.
constexpr std::uint8_t paper_of(int attribute, bool wide) {
  return static_cast<std::uint8_t>(((attribute >> 3) & 0x07) |
                                   (wide ? (attribute & 0x80) >> 4 : (attribute & 0x40) >> 3));
}

constexpr std::uint16_t kDiskSystem = 0xFF; // the interface's own port

// The clock's address and data, with A6 or without.
constexpr bool is_clock_address(std::uint16_t port) { return (port & 0xFF) == 0xFF || (port & 0xFF) == 0xBF; }
constexpr bool is_clock_data(std::uint16_t port) { return (port & 0xFF) == 0xDF || (port & 0xFF) == 0x9F; }
// The hard disk: its registers by A10 to A8, and the high byte of its data.
constexpr bool is_ata_port(std::uint16_t port) { return (port & 0xFF) == 0xCB; }
constexpr bool is_ata_high(std::uint16_t port) { return (port & 0xFF) == 0xEB; }

constexpr std::uint8_t kSixthLine = 0x20;
constexpr std::string_view kSymbolShift = "Key Symbol Shift";
constexpr std::string_view kCapsShift = "Key Caps Shift";

// What the keyboard's controller presses besides one letter: Symbol Shift, Caps Shift or the sixth line.
constexpr char kWithSymbolShift = '+';
constexpr char kWithCapsShift = '^';
constexpr char kWithSixthLine = '*';

// Those with two meanings first (pc_keys_down_).
constexpr std::size_t kPairs = 11;
constexpr std::size_t kSpectrumsOwn = 4; // the first of them, buttons that every Spectrum here has
constexpr Profi::PcKey kPcKeys[] = {
    {"Key Semi-Colon", "+O", "+Z"},
    {"Key Quote", "+7", "+P"},
    {"Key Comma", "+N", "+R"},
    {"Key Period", "+M", "+T"},
    {"Key Minus", "+J", "+0"},
    {"Key Equals", "+L", "+K"},
    {"Key Left Bracket", "+Y", "+F"},
    {"Key Right Bracket", "+U", "+G"},
    {"Key Backslash", "+D", "+S"},
    {"Key Slash", "+V", "+C"},
    {"Key Grave", "+X", "+A"},
    {"Key Escape", "^1", ""},
    {"Key Tab", "^I", ""},
    {"Key Alt", "+\r", ""},
    {"Key Insert", "*O", ""},
    {"Key Forward Delete", "*P", ""},
    {"Key Home", "*K", ""},
    {"Key End", "*L", ""},
    {"Key Page Up", "*M", ""},
    {"Key Page Down", "*N", ""},
    {"Key F1", "*A", ""},
    {"Key F2", "*B", ""},
    {"Key F3", "*C", ""},
    {"Key F4", "*D", ""},
    {"Key F5", "*E", ""},
    {"Key F6", "*F", ""},
    {"Key F7", "*G", ""},
    {"Key F8", "*H", ""},
    {"Key F9", "*I", ""},
    {"Key F10", "*J", ""},
};

} // namespace

Profi::Profi(const MachineConfig& config) : SpectrumBase(config) {
  ram_extended.resize(static_cast<std::size_t>(kPages) - 16);
  // (CP/M's date and time are in binary, and nothing sets the chip so: its battery kept what its set-up program had)
  constexpr std::uint8_t kModes = 0x0B;
  constexpr std::uint8_t kBinary24Hours = 0x06;
  clock_.set_address(kModes);
  clock_.write(kBinary24Hours);
  // The clock starts at noon on the first of January 1995, as the ATM Turbo's, whenever the machine does.
  clock_.set_time(95, 1, 1, 1, 12, 0, 0);
  reset_palette();
}

// The EPROMs that are about have their halves either way round, for different boards. BASIC 48 begins alike in all.
void Profi::init_rom(std::span<const std::uint8_t> image) {
  constexpr std::array<std::uint8_t, 5> kBasicStart{0xF3, 0xAF, 0x11, 0xFF, 0xFF};
  const auto second = image.subspan(std::min(kRomPage, image.size()));
  const bool swapped =
      second.size() >= kBasicStart.size() && std::equal(kBasicStart.begin(), kBasicStart.end(), second.begin());
  for (std::size_t i = 0; i < 4 && (i + 1) * kRomPage <= image.size(); ++i) {
    std::ranges::copy(image.subspan(i * kRomPage, kRomPage), rom[swapped ? i ^ 2 : i].begin());
  }
  rebuild_memory_map();
}

// ---- resets ----

void Profi::reset_board() {
  port_dffd_ = 0;
  shadow_paged = false;
  ata_high_ = 0;
  slow_rest_ = 0;
}

void Profi::reset_line() {
  reset_board();
  ata_.reset();
  SpectrumBase::reset_line();
}

void Profi::hard_reset() {
  reset_board();
  reset_palette();
  for (int page = 8; page < kPages; ++page) {
    ram_page(page).fill(0);
  }
  SpectrumBase::hard_reset();
}

void Profi::soft_reset() {
  reset_board();
  SpectrumBase::soft_reset();
}

void Profi::prepare_for_snapshot() {
  port_dffd_ = 0;
  trdos_paged = false;
}

// ---- memory ----

void Profi::rebuild_memory_map() {
  SpectrumBase::rebuild_memory_map();
  const auto map = [&](std::size_t window, int page) {
    read_map_[window] = ram_page(page).data();
    write_map_[window] = read_map_[window];
  };
  const int chosen = ram_paged | (port_dffd_ & kHighPage) << 3;
  const bool window_at_4000 = (port_dffd_ & kWindowAt4000) != 0;
  if ((port_dffd_ & kNoRom) != 0) {
    map(0, 0);
  } else {
    read_map_[0] = rom[(trdos_paged ? 0U : 2U) | (rom_paged != 0 ? 1U : 0U)].data();
    write_map_[0] = nullptr;
  }
  map(1, window_at_4000 ? chosen : 5);
  map(2, (port_dffd_ & kPage6At8000) != 0 ? 6 : 2);
  map(3, window_at_4000 ? 7 : chosen);
  write_map_valid_ = true;
}

std::uint8_t Profi::read_bus(std::uint16_t addr) { return read_map_[addr >> 14][addr & 0x3FFF]; }

void Profi::write_bus(std::uint16_t addr, std::uint8_t value) {
  if (auto* bank = write_map_[addr >> 14]) {
    bank[addr & 0x3FFF] = value;
  }
}

std::uint8_t Profi::fetch_screen_memory(std::uint16_t addr) { return ram[shadow_paged ? 7 : 5][addr & 0x3FFF]; }

void Profi::trap_trdos(std::uint16_t addr) {
  slow_down();
  const bool before = trdos_paged;
  if ((port_dffd_ & kNoRom) != 0) {
    trdos_paged = false;
  } else if (!trdos_paged) {
    trdos_paged = rom_paged != 0 && (addr & 0xFF00) == 0x3D00;
  } else if (addr >= 0x4000) {
    trdos_paged = false;
  }
  if (trdos_paged != before) {
    rebuild_memory_map();
  }
}

void Profi::on_nmi() {
  if ((port_dffd_ & (kNoRom | kWide)) == 0) {
    trdos_paged = true;
    rebuild_memory_map();
  }
}

// The wide picture's crystal is of 12 MHz where the Spectrum's is of 14, and the processor's clock comes from the same
// one: 6 T-states take the time of 7, counted at the end of each instruction.
void Profi::slow_down() {
  constexpr int kSix = 6;
  const auto now = cpu_.TotalExecutedCycles;
  if (wide() && now > slowed_to_) {
    slow_rest_ += static_cast<int>(now - slowed_to_);
    cpu_.TotalExecutedCycles += slow_rest_ / kSix;
    slow_rest_ %= kSix;
  }
  slowed_to_ = cpu_.TotalExecutedCycles;
}

// ---- the PC's keyboard ----

std::span<const Profi::PcKey> Profi::pc_keys() { return std::span(kPcKeys).subspan(kSpectrumsOwn); }

void Profi::start_extended_keys() {
  pc_keys_down_ = 0;
  sixth_line_ = false;
}

void Profi::press_extended_key(const std::string& name) {
  const auto* key = std::ranges::find(kPcKeys, std::string_view(name), &PcKey::control);
  if (name == "Key Caps Lock") {
    keyboard_.set_key(Keyboard::matrix_index(kCapsShift), true);
    keyboard_.set_key(Keyboard::matrix_index(kSymbolShift), true);
  } else if (key == std::end(kPcKeys)) {
    keyboard_.press_extended(name);
  } else if (const auto place = static_cast<std::size_t>(key - std::begin(kPcKeys)); place < kPairs) {
    pc_keys_down_ = static_cast<std::uint16_t>(pc_keys_down_ | 1U << place);
  } else {
    press(key->plain);
  }
}

// (when every other key is known: Symbol Shift chooses)
void Profi::finish_extended_keys() {
  const bool shifted = keyboard_.key(Keyboard::matrix_index(kSymbolShift));
  for (std::size_t i = 0; i < kPairs; ++i) {
    if ((pc_keys_down_ & (1U << i)) != 0) {
      press(shifted ? kPcKeys[i].shifted : kPcKeys[i].plain);
    }
  }
}

void Profi::press(std::string_view keys) {
  const auto hold = [&](std::string_view control) { keyboard_.set_key(Keyboard::matrix_index(control), true); };
  switch (keys.front()) {
  case kWithSymbolShift:
    hold(kSymbolShift);
    break;
  case kWithCapsShift:
    hold(kCapsShift);
    break;
  case kWithSixthLine:
    sixth_line_ = true;
    break;
  default:
    break;
  }
  const char letter[] = {'K', 'e', 'y', ' ', keys.back()};
  hold(keys.back() == '\r' ? std::string_view("Key Return") : std::string_view(letter, sizeof letter));
}

// ---- ports ----

std::uint16_t Profi::disk_port(std::uint16_t port) const {
  constexpr std::uint16_t kRegister = 0x60;
  const std::uint16_t low = port & 0xFF;
  const auto chosen = static_cast<std::uint16_t>((low & kRegister) | 0x1F);
  if (extended_ports()) {
    if ((low & 0x9F) == 0x83) {
      return chosen;
    }
    if (cpm() || config_.later_board) {
      return (low & 0xE3) == 0x23 ? kDiskSystem : std::uint16_t{0};
    }
  }
  // With TR-DOS in it is where the Beta 128 has it, for the system's ROM too on the first boards, and in CP/M with the
  // ROM out all but its own port, whose place the clock's address has.
  const bool from_ram = cpm() && rom_paged == 0;
  if (from_ram || (!cpm() && trdos_paged)) {
    if ((low & 0x83) == 0x03) {
      return chosen;
    }
    return (low & 0xE3) == (from_ram ? 0xA3 : 0xE3) ? kDiskSystem : std::uint16_t{0};
  }
  return 0;
}

std::uint8_t Profi::read_port(std::uint16_t port) {
  if (std::uint8_t mouse = 0; kempston_mouse_read(port, mouse)) [[unlikely]] {
    return mouse;
  }
  int result = 0xFF;
  if ((port & 0x0001) == 0) {
    (void)keyboard_.read_port(port, result);
    input_read_ = true;
    (void)tape_->read_port(port, result);
    if (sixth_line_) {
      result &= ~kSixthLine;
    }
    return static_cast<std::uint8_t>(result);
  }
  if (const auto place = disk_port(port); place != 0) {
    (void)disk_->read_port(place, result);
    return static_cast<std::uint8_t>(result);
  }
  if (extended_ports()) {
    if (is_clock_data(port)) {
      return clock_.read();
    }
    if (is_ata_high(port)) {
      return ata_high_;
    }
    if (is_ata_port(port) && ata_.attached()) {
      const int chosen = (port >> 8) & 0x07;
      const std::uint16_t value = ata_.read(devices::AtaDevice::Block::Command, chosen);
      if (chosen == 0) {
        ata_high_ = static_cast<std::uint8_t>(value >> 8);
      }
      return static_cast<std::uint8_t>(value);
    }
  }
  if (ay_read_port(port, result)) {
    return static_cast<std::uint8_t>(result);
  }
  if (const auto* joystick = kempston(); joystick != nullptr && (port & 0xFF) == 0x1F && !trdos_paged && !cpm()) {
    input_read_ = true;
    return static_cast<std::uint8_t>(joystick->line());
  }
  return 0xFF;
}

void Profi::write_dffd(std::uint8_t value) {
  slow_down(); // up to here at the old speed
  port_dffd_ = value;
  if ((value & kNoRom) != 0) {
    trdos_paged = false;
  }
  rebuild_memory_map();
}

void Profi::write_port(std::uint16_t port, std::uint8_t value) {
  if ((port & 0x0001) == 0) {
    if (wide() && (port & 0x0080) == 0) {
      write_palette(port);
    }
    last_fe = value;
    last_ula_out_byte = value;
    ula_out(port, value);
    return;
  }
  if (const auto place = disk_port(port); place != 0) {
    (void)disk_->write_port(place, value);
    return;
  }
  if (extended_ports()) {
    if (is_clock_address(port)) {
      clock_.set_address(value);
      return;
    }
    if (is_clock_data(port)) {
      clock_.write(value);
      return;
    }
    if (is_ata_high(port)) {
      ata_high_ = value;
      return;
    }
    if (is_ata_port(port)) {
      if (ata_.attached()) {
        const int chosen = (port >> 8) & 0x07;
        const int word = chosen == 0 ? value | (ata_high_ << 8) : value;
        ata_.write(devices::AtaDevice::Block::Command, chosen, static_cast<std::uint16_t>(word));
      }
      return;
    }
  }
  if ((port & 0x8002) == 0) {
    if (!paging_disabled || (port_dffd_ & kNoRom) != 0) {
      last_7ffd = value;
      ram_paged = value & kPage;
      shadow_paged = (value & kShadowScreen) != 0;
      rom_paged = (value & kRom48) != 0 ? 1 : 0;
      paging_disabled = (value & kLock) != 0;
      rebuild_memory_map();
    }
  } else if ((port & 0x2002) == 0) {
    write_dffd(value);
  } else {
    (void)ay_write_port(port, value);
  }
}

// ---- the picture ----

void Profi::reset_palette() {
  for (std::size_t i = 0; i < kColours; ++i) {
    const std::uint32_t level = (i & kBright) != 0 ? 0xFF : 0xD7;
    colours_[i] = Ula::rgb((i & 2) != 0 ? level : 0, (i & 4) != 0 ? level : 0, (i & 1) != 0 ? level : 0);
  }
}

// The colour is A15 to A8 and its number what port &FE last had, both the other way round: GGGRRRBB.
void Profi::write_palette(std::uint16_t port) {
  static constexpr std::array<std::uint8_t, 8> kLevels{0, 40, 80, 120, 160, 200, 228, 255};
  const auto index = static_cast<std::size_t>(~last_fe & 0x0F);
  const auto colour = static_cast<std::uint8_t>(~port >> 8);
  colours_[index] = Ula::rgb(kLevels[(colour >> 2) & 7U], kLevels[colour >> 5], kLevels[(colour & 3U) << 1]);
}

// The colour of half a dot, counted from the Spectrum's picture. The wide picture's 512 dots are drawn in the same
// width as the Spectrum's 256; the 12 MHz crystal makes them a sixth wider on a real screen.
std::uint8_t Profi::pixel(int half_dot, int line) const {
  if (wide()) {
    const int y = line + kWideTop;
    if (half_dot < 0 || half_dot >= kWideDots || y < 0 || y >= kWideHeight) {
      return static_cast<std::uint8_t>(~last_fe & 0x0F);
    }
    const auto at = static_cast<std::size_t>((y & 0xC0) << 5 | (y & 7) << 8 | (y & 0x38) << 2 | (half_dot >> 4)) |
                    ((half_dot & 8) == 0 ? kOtherHalf : 0);
    // (every page above 15 is in ram_extended)
    const auto& bitmap = ram[shadow_paged ? kBitmap1 : kBitmap0];
    const auto& attributes = ram_extended[static_cast<std::size_t>((shadow_paged ? kColours1 : kColours0) - 16)];
    const int attribute = attributes[at];
    return ((bitmap[at] >> (7 - (half_dot & 7))) & 1) != 0 ? ink_of(attribute) : paper_of(attribute, true);
  }
  const int x = half_dot >> 1;
  if (x < 0 || x >= kSpectrumWidth || line < 0 || line >= kSpectrumHeight) {
    return static_cast<std::uint8_t>(ula_->border_color & 0x07);
  }
  const auto& screen = ram[shadow_paged ? 7 : 5];
  const int bitmap =
      screen[static_cast<std::size_t>((line & 0xC0) << 5 | (line & 7) << 8 | (line & 0x38) << 2 | x >> 3)];
  const int attribute = screen[static_cast<std::size_t>(0x1800 + (line >> 3) * 32 + (x >> 3))];
  const bool swapped = (attribute & 0x80) != 0 && ula_->flash_on;
  const bool set = ((bitmap >> (7 - (x & 7))) & 1) != 0;
  return set != swapped ? ink_of(attribute) : paper_of(attribute, false);
}

void Profi::draw_picture(const Ula::Canvas& canvas, int from, int to) {
  constexpr int kPerCycle = 4; // of the canvas's dots
  const int first = kSpectrumLeft * kPerCycle - canvas.left_border * 2;
  for (int cycle = from; cycle < to;) {
    const int scanned = cycle / kLine;
    const int line_start = scanned * kLine;
    // (the last lines of a picture come after the next interrupt)
    const int line = scanned < kSpectrumTop - canvas.top_border ? scanned + kLines : scanned;
    const int row = line - kSpectrumTop + canvas.top_border;
    if (row >= 0 && row < canvas.height) {
      auto* pixels = canvas.pixels + static_cast<std::ptrdiff_t>(row) * canvas.width;
      const int start = std::max((cycle - line_start) * kPerCycle - first, 0);
      const int end = std::min((to - line_start) * kPerCycle - first, canvas.width);
      for (int dot = start; dot < end; ++dot) {
        pixels[dot] = colours_[pixel(dot - canvas.left_border * 2, line - kSpectrumTop)];
      }
    }
    cycle = line_start + kLine;
  }
}

void Profi::end_model_sound() {
  // (called once a frame: a frame is 19968 microseconds)
  constexpr int kFrameMicroseconds = 19968;
  clock_.advance(kFrameMicroseconds);
}

void Profi::sync_model_state(emu::StateArchive& ar) {
  ar.section("profi", 1, [&] {
    ar.sync("port_dffd", port_dffd_);
    ar.sync("ata_high", ata_high_);
    ar.sync("pc_keys_down", pc_keys_down_);
    ar.sync("sixth_line", sixth_line_);
    ar.sync("slowed_to", slowed_to_);
    ar.sync("slow_rest", slow_rest_);
    ar.sync_array("colours", std::span(colours_));
    clock_.sync_state(ar);
    ata_.sync_state(ar);
  });
  if (ar.is_reading()) {
    rebuild_memory_map();
  }
}

} // namespace vitrine::cores::zx
