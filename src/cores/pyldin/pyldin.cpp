// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/ussr/pyl601.cpp (BSD-3-Clause, Miodrag Milanovic, Robbbert), for the memory map, the
// ports, the keys' wiring and how the picture is read from memory
// Modifications: written anew as a machine of Vitrine's

// The Pyldin-601 (Пълдин 601, 1988), Bulgaria's school and home computer: a CM601 (a 6800) at 1 MHz, 64K of RAM, a
// 6845 for the picture, a ROM disk of up to five chips with its BASIC, and UniDOS on 720K floppies. The 601A runs at
// 2 MHz and has 80 columns.
//
//   0000-BFFF  RAM
//   C000-DFFF  RAM, or 8K of a ROM disk chip (E6F0: bit 3 on, bits 4-6 the chip, bits 0-2 its page)
//   E000-E5FF  RAM
//   E600-E6FF  the ports
//     E600/E601 (and E604/E605)  the 6845
//     E628  the key's code, read once
//     E629  the picture's mode (bit 5: graphics); E62D reads it too
//     E62A, E62E  read: the keys' scan; write: the lamps
//     E62B  read: bit 7, 50 Hz has ticked; write: bit 3 the speaker
//     E680-E683  the RAM disk of 512K: its page, the address's two bytes, and the data, which counts on
//     E6C0  the drives: bit 0 low resets the controller, bit 1 its terminal count, bit 2 the drive, bit 3 the motor
//     E6D0/E6D1  the uPD765
//     E6F0  the ROM disk's page
//   E700-EFFF  RAM
//   F000-FFFF  the BIOS to read; writes go to the RAM beneath, which is the text that the picture shows
//
// The keys go through a ROM of their own: its address is made of Shift and Ctrl, the pressed key's line and which rows
// have nothing pressed, and its byte is the code that the BIOS reads.
//
// See docs/pyldin.md.

#include "cores/pyldin/pyldin.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/disk_station.h"
#include "cores/shared/m6800_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/m6801/m6801.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/video/crtc6845/crtc6845.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;

constexpr int kFramesASecond = 50;
constexpr int kCrtcHz = 2'000'000;
constexpr std::size_t kRamSize = 0x10000;
constexpr std::size_t kRamDiskSize = 0x80000;
constexpr std::size_t kBiosSize = 0x1000;
constexpr std::size_t kKeyRomSize = 0x800;
constexpr std::size_t kChipSpace = 0x10000; // a ROM disk chip's share of the pages
constexpr std::size_t kChips = 5;
constexpr std::size_t kPageSize = 0x2000;
constexpr std::uint16_t kPaged = 0xC000;
constexpr std::uint16_t kText = 0xF000;

constexpr std::uint8_t kGraphics = 0x20; // of the picture's mode
constexpr std::uint8_t kRomPaged = 0x08; // of the ROM disk's page
constexpr std::uint8_t kSpeaker = 0x08;  // of E62B
constexpr std::uint8_t kTicked = 0x80;   // of E62B, read
constexpr std::uint8_t kNoReset = 0x01;  // of E6C0
constexpr std::uint8_t kTerminal = 0x02;
constexpr std::uint8_t kMotor = 0x08;
constexpr std::uint8_t kNoKey = 0xFF;

constexpr int kWidth = 640;
constexpr int kHeight = 200;
constexpr std::uint32_t kDark = 0xFF001004u;
constexpr std::uint32_t kLit = 0xFF30F060u; // a green tube

constexpr devices::DiskGeometry kDiskGeometry{80, 2, 9, 512, 1, 80};

[[nodiscard]] bool is_a(const SettingsValues& sync) { return sync.get_string("model") == "pyl601a"; }
[[nodiscard]] int clock_of(const SettingsValues& sync) { return is_a(sync) ? 2'000'000 : 1'000'000; }

// ---- the keys: a row of the scan each, sixteen lines across ----

MatrixKey key(const char* control, const char* label, const char* shifted, int row, int line, const char* host,
              float width = 1.0f, std::uint8_t look = MatrixKey::kPlain) {
  MatrixKey made;
  made.control = control;
  made.label = label;
  made.shifted = shifted;
  made.line = row;
  made.bit = line;
  made.host = host;
  made.width = width;
  made.look = look;
  return made;
}

std::vector<MatrixRow> keyboard_rows() {
  constexpr auto kModifier = MatrixKey::kModifier;
  return {
      {{key("Key Esc", "Esc", "", 4, 11, "Escape", 1.0f, kModifier), key("Key F1", "F1", "", 4, 12, "F1"),
        key("Key F2", "F2", "", 4, 13, "F2"), key("Key F3", "F3", "", 4, 14, "F3"),
        key("Key F4", "F4", "", 4, 15, "F4"), key("Key F5", "F5", "", 4, 10, "F5"), key("Key F6", "F6", "", 4, 9, "F6"),
        key("Key F7", "F7", "", 4, 8, "F7"), key("Key F8", "F8", "", 4, 7, "F8"), key("Key F9", "F9", "", 4, 6, "F9"),
        key("Key F10", "F10", "", 4, 5, "F10"), key("Key F11", "F11", "", 4, 4, "F11"),
        key("Key F12", "F12", "", 4, 3, "F12"), key("Key Home", "Home", "", 4, 2, "Home", 1.0f, kModifier)},
       0.0f},
      {{key("Key 1", "1", "!", 0, 11, "1"), key("Key 2", "2", "@", 0, 12, "2"), key("Key 3", "3", "#", 0, 13, "3"),
        key("Key 4", "4", "$", 0, 14, "4"), key("Key 5", "5", "%", 0, 15, "5"), key("Key 6", "6", "^", 0, 10, "6"),
        key("Key 7", "7", "&", 0, 9, "7"), key("Key 8", "8", "*", 0, 8, "8"), key("Key 9", "9", "(", 0, 7, "9"),
        key("Key 0", "0", ")", 0, 6, "0"), key("Key -", "-", "_", 0, 5, "-"), key("Key =", "=", "+", 0, 4, "="),
        key("Key \\", "\\", "|", 0, 3, "\\"), key("Key Del", "Del", "", 0, 2, "Backspace", 1.0f, kModifier)},
       0.0f},
      {{key("Key Tab", "Tab", "", 2, 11, "Tab", 1.5f, kModifier), key("Key Q", "Q", "", 2, 12, "Q"),
        key("Key W", "W", "", 2, 13, "W"), key("Key E", "E", "", 2, 14, "E"), key("Key R", "R", "", 2, 15, "R"),
        key("Key T", "T", "", 2, 10, "T"), key("Key Y", "Y", "", 2, 9, "Y"), key("Key U", "U", "", 2, 8, "U"),
        key("Key I", "I", "", 2, 7, "I"), key("Key O", "O", "", 2, 6, "O"), key("Key P", "P", "", 2, 5, "P"),
        key("Key `", "`", "~", 2, 4, "`"), key("Key Return", "Return", "", 2, 3, "Return", 1.5f, kModifier)},
       0.0f},
      {{key("Key Ctrl", "Ctrl", "", -1, 1, "Left Ctrl", 1.75f, kModifier), key("Key A", "A", "", 1, 12, "A"),
        key("Key S", "S", "", 1, 13, "S"), key("Key D", "D", "", 1, 14, "D"), key("Key F", "F", "", 1, 15, "F"),
        key("Key G", "G", "", 1, 10, "G"), key("Key H", "H", "", 1, 9, "H"), key("Key J", "J", "", 1, 8, "J"),
        key("Key K", "K", "", 1, 7, "K"), key("Key L", "L", "", 1, 6, "L"), key("Key ;", ";", ":", 1, 5, ";"),
        key("Key '", "'", "\"", 1, 4, "'"), key("Key [", "[", "{", 1, 3, "["), key("Key ]", "]", "}", 1, 2, "]")},
       0.0f},
      {{key("Key Shift", "Shift", "", -1, 0, "Left Shift, Right Shift", 2.25f, MatrixKey::kShift),
        key("Key Z", "Z", "", 3, 12, "Z"), key("Key X", "X", "", 3, 13, "X"), key("Key C", "C", "", 3, 14, "C"),
        key("Key V", "V", "", 3, 15, "V"), key("Key B", "B", "", 3, 10, "B"), key("Key N", "N", "", 3, 9, "N"),
        key("Key M", "M", "", 3, 8, "M"), key("Key ,", ",", "<", 3, 7, ","), key("Key .", ".", ">", 3, 6, "."),
        key("Key /", "/", "?", 3, 5, "/"), key("Key Up", "↑", "", 2, 0, "Up", 1.0f, kModifier),
        key("Key PgUp", "PgUp", "", 4, 1, "Page Up", 1.0f, kModifier)},
       0.0f},
      {{key("Key Lat/Cyr", "Lat", "Кир", 0, 1, "Left Alt, Right Alt", 1.5f, kModifier),
        key("Key Caps Lock", "Caps", "", 3, 2, "Caps Lock", 1.5f, kModifier),
        key("Key Space", "", "", 3, 3, "Space", 6.25f), key("Key Left", "←", "", 1, 1, "Left", 1.0f, kModifier),
        key("Key Down", "↓", "", 3, 1, "Down", 1.0f, kModifier),
        key("Key Right", "→", "", 1, 0, "Right", 1.0f, kModifier),
        key("Key PgDn", "PgDn", "", 4, 0, "Page Down", 1.0f, kModifier)},
       0.0f},
  };
}

struct Roms {
  std::array<std::uint8_t, kBiosSize> bios{};
  std::vector<std::uint8_t> characters;
  std::array<std::uint8_t, kKeyRomSize> keys{};
  std::vector<std::uint8_t> disk = std::vector<std::uint8_t>(kChips * kChipSpace, 0xFF);
};

Roms load_roms(const CoreCreateParams& params) {
  const bool a = is_a(params.sync_settings);
  const auto take = [&params](const char* id, std::size_t size, bool needed) -> std::vector<std::uint8_t> {
    auto data = params.firmware ? params.firmware(id) : std::nullopt;
    if (!data || data->size() != size) {
      if (needed) {
        throw std::runtime_error(std::string("The Pyldin-601 needs its ROMs (") + id + "): see the firmware manager.");
      }
      return {};
    }
    return {data->begin(), data->end()};
  };
  Roms roms;
  const auto bios = take(a ? "pyldin.bios_a" : "pyldin.bios", kBiosSize, true);
  std::copy(bios.begin(), bios.end(), roms.bios.begin());
  roms.characters = take(a ? "pyldin.video_a" : "pyldin.video", a ? 0x1000 : 0x800, true);
  const auto keys = take("pyldin.keyboard", kKeyRomSize, true);
  std::copy(keys.begin(), keys.end(), roms.keys.begin());
  constexpr std::array<const char*, kChips> kIds{"pyldin.rom0", "pyldin.rom1", "pyldin.rom2", "pyldin.rom3",
                                                 "pyldin.rom4"};
  for (std::size_t chip = 0; chip < kChips; ++chip) {
    const auto data = take(kIds[chip], chip < 2 ? 0x10000 : 0x8000, false);
    std::copy(data.begin(), data.end(), roms.disk.begin() + static_cast<std::ptrdiff_t>(chip * kChipSpace));
  }
  return roms;
}

class Pyldin final : public MachineBase, private OnScreenKeyboard {
  using Cpu = devices::M6800<Pyldin>;
  using Crtc = devices::Crtc6845<Pyldin>;
  friend Cpu;
  friend Crtc;

public:
  explicit Pyldin(const CoreCreateParams& params)
      : MachineBase(is_a(params.sync_settings) ? "Pyldin-601A" : "Pyldin-601", clock_of(params.sync_settings),
                    clock_of(params.sync_settings) / kFramesASecond),
        a_(is_a(params.sync_settings)), clock_hz_now_(clock_of(params.sync_settings)),
        frame_cycles_now_(clock_hz_now_ / kFramesASecond), roms_(load_roms(params)), cpu_(*this),
        crtc_(Crtc::Type::Type0, *this), keyboard_(controller_, keyboard_rows()),
        disks_(kDiskGeometry, {"img", "dsk", "imd", "td0"}, clock_hz_now_), light_(disks_),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }),
        shift_key_(keyboard_.key_index("Key Shift")), ctrl_key_(keyboard_.key_index("Key Ctrl")) {
    add_power_buttons();
    disks_.attach(bay_);
    // UniDOS's A: is the drive that the controller calls 1, and B: its 0.
    std::swap(disks_.controller().drives[0], disks_.controller().drives[1]);

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(bios_domain_);
    add_domain(ram_disk_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<DriveLight>(light_);
    offer<DriveActivity>(disks_);
    offer<DiskInfo>(disks_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    render_ = flags.render_video;
    ticked_ = true; // the field's interrupt, held until it is taken
    cpu_.set_irq(true);
    ++frames_;
    while (frame_cycle_ < frame_cycles_now_) {
      const int cycles = reset_held_ ? 1 : static_cast<int>(cpu_.step());
      advance_clock(cycles);
      crtc_due_ += cycles * kCrtcHz;
      while (crtc_due_ >= clock_hz_now_) {
        crtc_due_ -= clock_hz_now_;
        run_character();
      }
    }
    disks_.set_motors((drives_ & kMotor) != 0);
    disks_.catch_up(clock_);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    // as wide as the 6845 is set: 40 columns on the 601, 80 on the 601A
    const int width = std::clamp(crtc_.reg(1) * 8, 320, kWidth);
    return {framebuffer_.data(), width, kHeight, kWidth, 640, 480, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    speaker_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("pyldin", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("ram_disk", std::span(ram_disk_));
      cpu_.sync_state(archive);
      archive.section("crtc", 1, [&] { crtc_.sync_state(archive); });
      disks_.sync_state(archive);
      speaker_.sync_state(archive);
      archive.sync("rom_page", rom_page_);
      archive.sync("ram_disk_at", ram_disk_at_);
      archive.sync("key_code", key_code_);
      archive.sync("key_clock", key_clock_);
      archive.sync("mode", mode_);
      archive.sync("ticked", ticked_);
      archive.sync("drives", drives_);
      archive.sync("crtc_due", crtc_due_);
      archive.sync("frames", frames_);
    });
  }

private:
  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    ram_disk_.fill(0);
    std::fill(framebuffer_.begin(), framebuffer_.end(), kDark);
    crtc_.hard_reset();
    cpu_.power_on();
    reset_line();
  }
  void reset_line() override {
    rom_page_ = 0;
    ram_disk_at_ = 0;
    key_code_ = kNoKey;
    key_clock_ = false;
    mode_ = 0;
    drives_ = 0;
    crtc_.reset();
    disks_.reset(clock_);
    cpu_.reset();
  }

  // ---- the picture ----
  void crtc_hsync_on() {}
  void crtc_hsync_off() {}
  void crtc_vsync_on() {}
  void crtc_vsync_off() {}
  void crtc_hsync_final_character() {}
  [[nodiscard]] int crtc_split_address(int /*row*/, int /*raster*/) const { return -1; }
  [[nodiscard]] bool crtc_has_split() const { return false; }

  // Whether the cursor is on the character at `address`. The 601's cursor is two characters before the 6845's own.
  [[nodiscard]] bool cursor_at(int address, int raster) const {
    if (a_) {
      return crtc_.cudisp();
    }
    constexpr int kAddresses = 0x3FFF;
    const int cursor = (crtc_.reg(14) << 8 | crtc_.reg(15)) & kAddresses;
    const int start = crtc_.reg(10);
    if (((address + 2) & kAddresses) != cursor || raster < (start & 0x1F) || raster > (crtc_.reg(11) & 0x1F)) {
      return false;
    }
    switch (start >> 5 & 3) {
    case 0:
      return true;
    case 1:
      return false;
    case 2:
      return (frames_ & 8) != 0;
    default:
      return (frames_ & 16) != 0;
    }
  }

  void run_character() {
    crtc_.clock();
    if (!render_ || !crtc_.disptmg()) {
      return;
    }
    const int raster = crtc_.ra();
    const int x = crtc_.c0() * 8;
    const int y = crtc_.c4() * (crtc_.reg(9) + 1) + crtc_.c9();
    if (x < 0 || x + 8 > kWidth || y < 0 || y >= kHeight) {
      return;
    }
    const int address = crtc_.vma();
    std::uint8_t dots = 0;
    if ((mode_ & kGraphics) != 0) {
      dots = ram_[static_cast<std::size_t>((address << 3 | (raster & 7)) & 0xFFFF)];
    } else if (cursor_at(address, raster)) {
      dots = 0xFF;
    } else {
      const std::uint8_t code = ram_[kText + static_cast<std::size_t>(address & 0xFFF)];
      if (a_) {
        dots = roms_.characters[static_cast<std::size_t>(code << 4 | (raster & 7)) & 0xFFF];
      } else {
        const auto turned = static_cast<std::uint8_t>(code << 1 | code >> 7);
        dots = roms_.characters[static_cast<std::size_t>(turned << 3 | (raster & 7)) & 0x7FF];
      }
    }
    std::uint32_t* out = &framebuffer_[static_cast<std::size_t>(y) * kWidth + static_cast<std::size_t>(x)];
    for (int dot = 0; dot < 8; ++dot) {
      out[dot] = (dots & (0x80 >> dot)) != 0 ? kLit : kDark;
    }
  }

  // ---- memory ----
  [[nodiscard]] const std::uint8_t* paged_rom() const {
    if ((rom_page_ & kRomPaged) == 0) {
      return nullptr;
    }
    const std::size_t chip = static_cast<std::size_t>(rom_page_ >> 4) % kChips;
    return &roms_.disk[chip * kChipSpace + static_cast<std::size_t>(rom_page_ & 7) * kPageSize];
  }
  [[nodiscard]] static bool is_port(std::uint16_t address) { return (address & 0xFF00) == 0xE600; }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address >= kText) {
      return roms_.bios[address - kText];
    }
    if (address >= kPaged && address < kPaged + kPageSize) {
      if (const std::uint8_t* rom = paged_rom()) {
        return rom[address - kPaged];
      }
    }
    return is_port(address) ? std::uint8_t{0xFF} : ram_[address];
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (is_port(address) || (address >= kPaged && address < kPaged + kPageSize && paged_rom() != nullptr)) {
      return;
    }
    ram_[address] = value;
  }

  // ---- the keys ----
  [[nodiscard]] std::uint8_t scan_keys() {
    polled_ = true;
    std::array<std::uint32_t, 5> rows{};
    std::uint32_t all = 0;
    for (unsigned row = 0; row < rows.size(); ++row) {
      rows[row] = keyboard_.line(row) & 0xFFFF;
      all |= rows[row];
    }
    std::uint8_t value = 0x3F;
    if (all == 0) {
      return value;
    }
    unsigned line = 0;
    while ((all >> line & 1) == 0) {
      ++line;
    }
    // Shift and Ctrl are 1 when up; then the line, and a bit for each row with nothing down, the fifth row's first.
    unsigned address = (keyboard_.pressed(shift_key_) ? 0u : 1u) | (keyboard_.pressed(ctrl_key_) ? 0u : 2u) | line << 2;
    for (unsigned row = 0; row < rows.size(); ++row) {
      if (rows[row] == 0) {
        address |= 1u << (10 - row);
      }
    }
    key_code_ = roms_.keys[address & (kKeyRomSize - 1)];
    key_clock_ = !key_clock_;
    if (key_clock_) {
      value |= 0x80;
    }
    return value;
  }

  // ---- the ports ----
  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) {
    switch (port) {
    case 0x00:
    case 0x04:
      return crtc_.status_read();
    case 0x01:
    case 0x05:
      return static_cast<std::uint8_t>(crtc_.read_data());
    case 0x28: {
      const std::uint8_t code = key_code_;
      key_code_ = kNoKey;
      return code;
    }
    case 0x29:
    case 0x2D:
      return mode_;
    case 0x2A:
    case 0x2E:
      return scan_keys();
    case 0x2B: {
      const auto value = static_cast<std::uint8_t>((ticked_ ? kTicked : 0) | 0x37);
      ticked_ = false;
      return value;
    }
    case 0x83: {
      const std::uint8_t value = ram_disk_[ram_disk_at_ & (kRamDiskSize - 1)];
      ram_disk_at_ = (ram_disk_at_ + 1) & (kRamDiskSize - 1);
      return value;
    }
    case 0xC0:
      return drives_;
    case 0xD0:
      disks_.catch_up(clock_);
      return disks_.controller().read_status();
    case 0xD1:
      disks_.catch_up(clock_);
      return disks_.controller().read_data();
    case 0xF0:
      return rom_page_;
    default:
      return 0xFF;
    }
  }
  void write_port(std::uint8_t port, std::uint8_t value) {
    switch (port) {
    case 0x00:
    case 0x04:
      crtc_.write_index(value);
      break;
    case 0x01:
    case 0x05:
      crtc_.write_data(value);
      break;
    case 0x29:
      mode_ = value;
      break;
    case 0x2B:
      speaker_.set_level(synth_, sound_time(), (value & kSpeaker) != 0);
      break;
    case 0x80:
      ram_disk_at_ = (ram_disk_at_ & 0x0FFFF) | static_cast<std::uint32_t>(value & 0x0F) << 16;
      break;
    case 0x81:
      ram_disk_at_ = (ram_disk_at_ & 0xF00FF) | static_cast<std::uint32_t>(value) << 8;
      break;
    case 0x82:
      ram_disk_at_ = (ram_disk_at_ & 0xFFF00) | value;
      break;
    case 0x83:
      ram_disk_[ram_disk_at_ & (kRamDiskSize - 1)] = value;
      ram_disk_at_ = (ram_disk_at_ + 1) & (kRamDiskSize - 1);
      break;
    case 0xC0:
      disks_.set_motors((value & kMotor) != 0);
      disks_.catch_up(clock_);
      if ((value & kNoReset) == 0) {
        disks_.controller().reset();
      }
      if ((value & kTerminal) != 0 && (drives_ & kTerminal) == 0) {
        disks_.controller().terminal_count();
      }
      drives_ = value;
      break;
    case 0xD1:
      disks_.catch_up(clock_);
      disks_.controller().write_data(value);
      break;
    case 0xF0:
      rom_page_ = value;
      break;
    default:
      break;
    }
  }

  // ---- the processor's bus ----
  [[nodiscard]] std::uint8_t read(std::uint16_t address) {
    if (is_port(address)) {
      return read_port(static_cast<std::uint8_t>(address));
    }
    if (!cpu_.opcode_fetch()) {
      debug_.ram_access(address, false);
    }
    return peek(address);
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (is_port(address)) {
      debug_.port_write(address, value);
      write_port(static_cast<std::uint8_t>(address), value);
      return;
    }
    debug_.ram_access(address, true);
    poke(address, value);
  }
  void instruction_start(std::uint16_t address) { debug_.instruction(address); }
  void interrupt_taken(std::uint16_t /*vector*/) {
    cpu_.set_irq(false);
    debug_.interrupt();
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"pyldin"}; }

  const bool a_;
  const int clock_hz_now_;
  const int frame_cycles_now_;
  Roms roms_;
  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, kRamDiskSize> ram_disk_{};
  Cpu cpu_;
  Crtc crtc_;
  MatrixKeyboard keyboard_;
  SlotBay bay_;
  Upd765Station disks_;
  DiskLight light_;
  devices::OneBitBeeper speaker_{"speaker"};
  std::vector<std::uint32_t> framebuffer_ =
      std::vector<std::uint32_t>(static_cast<std::size_t>(kWidth) * kHeight, kDark);
  M6800Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain bios_domain_{"BIOS", std::span(roms_.bios), false};
  ByteSpanDomain ram_disk_domain_{"RAM disk", std::span(ram_disk_)};
  const std::size_t shift_key_;
  const std::size_t ctrl_key_;

  std::uint8_t rom_page_ = 0;
  std::uint32_t ram_disk_at_ = 0;
  std::uint8_t key_code_ = kNoKey;
  bool key_clock_ = false;
  std::uint8_t mode_ = 0;
  bool ticked_ = false;
  std::uint8_t drives_ = 0;
  std::int64_t crtc_due_ = 0;
  std::uint32_t frames_ = 0;
  bool render_ = true;
};

class PyldinFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"pyldin",
                                "",
                                "Pyldin-601",
                                "Pyldin-601",
                                "Vitrine contributors",
                                "Bulgaria's school computer: a 6800, UniDOS on floppies and a BASIC in ROM.",
                                "Mikroelektronika",
                                1988};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"pyl601", "CM601 (Motorola 6800), 1 MHz", "CM607 (6845): 40 columns, 320 by 200 graphics", "speaker",
         "64K and a 512K RAM disk", "two 720K floppies (uPD765), ROM disk"},
        {"pyl601a", "CM601 (Motorola 6800), 2 MHz", "CM607 (6845): 80 columns, 640 by 200 graphics", "speaker",
         "64K and a 512K RAM disk", "two 720K floppies (uPD765), ROM disk"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "", "pyl601", {{"pyl601", "Pyldin-601"}, {"pyl601a", "Pyldin-601A"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The speaker.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"pyldin.bios", "BIOS (601)", true, {{"d8ca92aea0eb283e8d7779cb976bcdfa03e81aea", 0x1000, "Pyldin-601 BIOS"}}},
        {"pyldin.video",
         "Characters (601)",
         true,
         {{"eb1cfc139858abd0aedbbf3d523f8ba55d27a11d", 0x800, "Pyldin-601 characters"}}},
        {"pyldin.keyboard", "Keys", true, {{"875adaef53bc37e92ad0b6b6ee3d8fd28344d358", 0x800, "Pyldin-601 keys"}}},
        {"pyldin.bios_a",
         "BIOS (601A)",
         false,
         {{"884d59abd5fa5af1295d1b5a53693facc7945b63", 0x1000, "Pyldin-601A BIOS"}}},
        {"pyldin.video_a",
         "Characters (601A)",
         false,
         {{"d39d15969a08bdb768d08bea4ec9a9cb498232fd", 0x1000, "Pyldin-601A characters"}}},
        {"pyldin.rom0", "ROM disk 0", false, {{"ee5b4ee5b513c4a0204da751e53d63b8c6c0aab9", 0x10000, "ROM disk 0"}}},
        {"pyldin.rom1", "ROM disk 1", false, {{"dd09e4ba35b8d1a6f60e6e262aaf2f156367e385", 0x10000, "ROM disk 1"}}},
        {"pyldin.rom2", "ROM disk 2", false, {{"c02ad1f2a6f484cd9d178d8b060c21c0d4e53442", 0x8000, "ROM disk 2"}}},
        {"pyldin.rom3", "ROM disk 3", false, {{"96e6bb9ffd66f81fca63bf7491fbba81c4ff1fd2", 0x8000, "ROM disk 3"}}},
        {"pyldin.rom4", "ROM disk 4", false, {{"022db11fdcf8db81ce9efd9cd9fa50ebca88e79e", 0x8000, "ROM disk 4"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Pyldin>(params);
  }
};

} // namespace

const emu::CoreFactory& pyldin_factory() {
  static const PyldinFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
