// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/ti/cc40.cpp (BSD-3-Clause, hap), for the memory map, the gate array's registers, the
// keys' wiring and the display's layout
// Modifications: written anew as a machine of Vitrine's

// Texas Instruments' Compact Computer 40 (1983): a TMS70C20 at 2.5 MHz, a BASIC of 32K in ROM, 6K or 18K of RAM kept
// by its batteries, a liquid crystal line of 31 characters and a cartridge port.
//
//   0000-007F  the processor's own RAM, 0100-010B its ports and timer
//   0110  the bus: bits 2 and 3 say how big the two RAM chips at 1000 are, bits 4 and 5 where a cartridge's RAM is
//   0111  bit 0 keeps the power on: cleared, the machine stops until ON is pressed
//   0115  bit 0 the sounder
//   0116  bit 0 high: the batteries are good
//   0119  bits 0-1 the system ROM's 8K at D000, bits 2-3 the cartridge's 32K at 5000
//   011A  the clock: bit 3 slows the processor by 3 to 17, as bits 0-2 say
//   011E, 011F  the HD44780
//   0800-0FFF  RAM;  1000-4FFF  two more RAM chips of 2K or 8K, one after the other
//   5000-CFFF  the cartridge;  D000-EFFF  the system ROM;  F800-FFFF  the processor's own ROM
//
// Port B's bits choose the keys' columns and port A reads their rows.
//
// The display is an HD44780 with two lines of sixteen in its memory, shown side by side as one line of 31; the last
// place's dots are the eighteen indicators round the glass.
//
// See docs/cc40.md.

#include "cores/cc40/cc40.h"

#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/tms7000_debug.h"
#include "devices/cpu/tms7000/tms7000.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/video/hd44780/hd44780.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;

constexpr int kClockHz = 2'500'000; // a 5 MHz crystal, halved
constexpr int kFramesASecond = 60;
constexpr int kFrameCycles = kClockHz / kFramesASecond;
constexpr int kCpuDivider = 2;

constexpr std::size_t kCpuRomSize = 0x800;
constexpr std::size_t kSystemRomSize = 0x8000;
constexpr std::size_t kSystemPage = 0x2000;
constexpr std::size_t kCartridgePage = 0x8000;
constexpr std::size_t kCartridgeSpace = 4 * kCartridgePage;
constexpr std::size_t kSmallChip = 0x800, kLargeChip = 0x2000;

constexpr std::uint16_t kGateArray = 0x0110;
constexpr std::uint16_t kFixedRam = 0x0800, kChipRam = 0x1000, kCartridge = 0x5000, kSystemRom = 0xD000,
                        kCpuRom = 0xF800;

// The display: 31 places of 5 by 8 dots, six dots apart, each dot `kDot` pixels; the indicators above and below.
constexpr int kPlaces = 31;
constexpr int kDot = 4;
constexpr int kMargin = 12;
constexpr int kIndicatorHeight = 10;
constexpr int kWidth = kPlaces * 6 * kDot + 2 * kMargin;
constexpr int kGlassTop = kMargin + kIndicatorHeight + 6;
constexpr int kHeight = kGlassTop + 9 * kDot + 6 + kIndicatorHeight + kMargin;
constexpr std::uint32_t kGlass = 0xFF8A9294u, kDotOn = 0xFF322D3Cu, kDotOff = 0xFF83888Bu;

MatrixKey key(const char* control, const char* label, const char* shifted, int column, int row, const char* host,
              float width = 1.0f, std::uint8_t look = MatrixKey::kPlain) {
  MatrixKey made;
  made.control = control;
  made.label = label;
  made.shifted = shifted;
  made.line = column;
  made.bit = row;
  made.host = host;
  made.width = width;
  made.look = look;
  return made;
}

// The keys by the column that port B chooses and the row that port A reads.
std::vector<MatrixRow> keyboard_rows() {
  constexpr auto kModifier = MatrixKey::kModifier;
  return {
      {{key("Key 1", "1", "!", 0, 0, "1"), key("Key 2", "2", "\"", 0, 1, "2"), key("Key 3", "3", "#", 0, 2, "3"),
        key("Key 4", "4", "$", 0, 3, "4"), key("Key 5", "5", "%", 0, 4, "5"), key("Key 6", "6", "^", 0, 5, "6"),
        key("Key 7", "7", "&", 0, 6, "7"), key("Key 8", "8", "(", 0, 7, "8"), key("Key 9", "9", ")", 5, 7, "9"),
        key("Key 0", "0", "'", 5, 0, "0"), key("Key CLR", "CLR", "UCL", 5, 1, "Delete", 1.0f, kModifier),
        key("Key OFF", "OFF", "", 7, 6, "Page Down", 1.0f, MatrixKey::kAccent),
        key("Key ON", "ON", "", -1, 0, "Page Up", 1.0f, MatrixKey::kAccent)},
       0.0f},
      {{key("Key Q", "Q", "", 1, 0, "Q"), key("Key W", "W", "", 1, 1, "W"), key("Key E", "E", "", 1, 2, "E"),
        key("Key R", "R", "", 1, 3, "R"), key("Key T", "T", "", 1, 4, "T"), key("Key Y", "Y", "", 1, 5, "Y"),
        key("Key U", "U", "", 1, 6, "U"), key("Key I", "I", "", 1, 7, "I"), key("Key O", "O", "", 4, 7, "O"),
        key("Key P", "P", "", 4, 6, "P"), key("Key /", "/", "", 5, 5, "Keypad /"),
        key("Key *", "*", "", 6, 7, "Keypad *"), key("Key BREAK", "BREAK", "", 7, 2, "End", 1.0f, kModifier)},
       0.25f},
      {{key("Key A", "A", "", 2, 0, "A"), key("Key S", "S", "", 2, 1, "S"), key("Key D", "D", "", 2, 2, "D"),
        key("Key F", "F", "", 2, 3, "F"), key("Key G", "G", "", 2, 4, "G"), key("Key H", "H", "", 2, 5, "H"),
        key("Key J", "J", "", 2, 6, "J"), key("Key K", "K", "", 2, 7, "K"), key("Key L", "L", "", 4, 4, "L"),
        key("Key ;", ";", ":", 4, 3, ";"), key("Key -", "-", "", 6, 4, "Keypad -, -"),
        key("Key +", "+", "", 6, 2, "Keypad +"), key("Key RUN", "RUN", "", 7, 3, "Home", 1.0f, kModifier)},
       0.5f},
      {{key("Key SHIFT", "SHIFT", "", 7, 1, "Left Shift, Right Shift", 1.25f, MatrixKey::kShift),
        key("Key Z", "Z", "", 3, 0, "Z"), key("Key X", "X", "", 3, 1, "X"), key("Key C", "C", "", 3, 2, "C"),
        key("Key V", "V", "", 3, 3, "V"), key("Key B", "B", "", 3, 4, "B"), key("Key N", "N", "", 3, 5, "N"),
        key("Key M", "M", "", 3, 6, "M"), key("Key ,", ",", "<", 3, 7, ","), key("Key .", ".", ">", 6, 1, "."),
        key("Key =", "=", "?", 4, 5, "="),
        key("Key ENTER", "ENTER", "", 6, 3, "Return, Keypad Enter", 1.75f, kModifier)},
       0.0f},
      {{key("Key CTL", "CTL", "", 7, 0, "Left Ctrl", 1.25f, kModifier),
        key("Key FN", "FN", "", 7, 5, "Left Alt", 1.25f, kModifier), key("Key SPACE", "", "", 4, 1, "Space", 5.5f),
        key("Key Left", "←", "DEL", 5, 2, "Left, Backspace", 1.0f, kModifier),
        key("Key Right", "→", "INS", 5, 3, "Right", 1.0f, kModifier),
        key("Key Up", "↑", "PB", 5, 4, "Up", 1.0f, kModifier), key("Key Down", "↓", "", 5, 6, "Down", 1.0f, kModifier)},
       0.0f},
  };
}

std::vector<std::uint8_t> rom_of(const CoreCreateParams& params, const char* id, std::size_t size) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != size) {
    throw std::runtime_error(std::string("The CC-40 needs its ROMs (") + id + "): see the firmware manager.");
  }
  return {data->begin(), data->end()};
}

} // namespace

class Cc40 final : public MachineBase, private OnScreenKeyboard, private SaveRam {
  using Cpu = devices::Tms7000<Cc40>;
  friend Cpu;

public:
  explicit Cc40(const CoreCreateParams& params)
      : MachineBase("CC-40", kClockHz, kFrameCycles), cpu_rom_(rom_of(params, "cc40.cpu", kCpuRomSize)),
        system_rom_(rom_of(params, "cc40.system", kSystemRomSize)),
        cpu_(*this, devices::Tms7000Variant::Tms7020, kCpuDivider), lcd_(kClockHz),
        keyboard_(controller_, keyboard_rows()), on_key_(keyboard_.key_index("Key ON")),
        debug_(cpu_,
               [this](std::uint16_t address) { return address >= kFixedRam ? read(address) : std::uint8_t{0xFF}; }) {
    lcd_.set_font(rom_of(params, "cc40.lcd_font", devices::Hd44780::kFontSize));
    // 6K is the fixed 2K and two chips of 2K; 18K has two of 8K
    const std::size_t chip = params.sync_settings.get_string("ram") == "18" ? kLargeChip : kSmallChip;
    chip_size_ = {chip, chip};
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(chips_domain_);
    add_domain(display_domain_);
    add_domain(text_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<SaveRam>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    const bool on = keyboard_.pressed(on_key_);
    if (on && !on_held_) { // ON starts the machine, whether it was off or not
      switch_on();
    }
    on_held_ = on;
    while (frame_cycle_ < kFrameCycles) {
      int cycles = 16;
      if (powered_ && !reset_held_) {
        cycles = cpu_.step() * kCpuDivider * slowing();
      }
      lcd_.advance(cycles);
      advance_clock(cycles);
    }
    if (flags.render_video) {
      draw();
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), kWidth, kHeight, kWidth, kWidth, kHeight, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    sounder_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("cc40", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("chips", std::span(chips_));
      cpu_.sync_state(archive);
      lcd_.sync_state(archive);
      sounder_.sync_state(archive);
      cartridge_slot_.sync_state(archive);
      archive.sync("bus", bus_);
      archive.sync("powered", powered_);
      archive.sync("banks", banks_);
      archive.sync("clock_control", clock_control_);
      archive.sync("columns", columns_);
      archive.sync("on_held", on_held_);
    });
  }

private:
  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    chips_.fill(0);
    lcd_.reset();
    cpu_.power_on();
    switch_on();
  }
  void reset_line() override { switch_on(); }
  void switch_on() {
    powered_ = true;
    bus_ = 0;
    banks_ = 0;
    clock_control_ = 0;
    cpu_.reset();
  }

  // The gate array divides the clock by 3 to 17 when it is told to.
  [[nodiscard]] int slowing() const { return (clock_control_ & 8) != 0 ? (~clock_control_ & 7) * 2 + 1 : 1; }

  // ---- memory ----
  // The two RAM chips come one after the other from 1000, each as long as the bus register says it is.
  [[nodiscard]] std::uint8_t* chip_cell(std::uint16_t address) {
    const std::size_t first = (bus_ & 8) != 0 ? kSmallChip : kLargeChip;
    const std::size_t second = (bus_ & 4) != 0 ? kSmallChip : kLargeChip;
    const std::size_t offset = address - kChipRam;
    if (offset < first) {
      return &chips_[offset & (chip_size_[0] - 1)];
    }
    if (offset < first + second) {
      return &chips_[kLargeChip + ((offset - first) & (chip_size_[1] - 1))];
    }
    return nullptr;
  }
  [[nodiscard]] std::uint8_t read_gate_array(std::uint16_t address) {
    switch (address & 0x0F) {
    case 0x0:
      return bus_;
    case 0x1:
      return powered_ ? 1 : 0;
    case 0x6:
      return 1; // the batteries are good
    case 0x9:
      return banks_;
    case 0xA:
      return clock_control_;
    case 0xE:
    case 0xF:
      return lcd_.read((address & 1) != 0);
    default:
      return 0xFF;
    }
  }
  void write_gate_array(std::uint16_t address, std::uint8_t value) {
    switch (address & 0x0F) {
    case 0x0:
      bus_ = value;
      break;
    case 0x1:
      powered_ = (value & 1) != 0;
      break;
    case 0x5:
      sounder_.set_level(synth_, sound_time(), (value & 1) != 0);
      break;
    case 0x9:
      banks_ = value & 0x0F;
      break;
    case 0xA:
      clock_control_ = value & 0x0F;
      break;
    case 0xE:
    case 0xF:
      lcd_.write((address & 1) != 0, value);
      break;
    default:
      break;
    }
  }

  // ---- the processor's bus ----
  [[nodiscard]] std::uint8_t read(std::uint16_t address) {
    if (address >= kCpuRom) {
      return cpu_rom_[address - kCpuRom];
    }
    if (address >= kSystemRom) {
      return address < kSystemRom + kSystemPage ? system_rom_[(banks_ & 3) * kSystemPage + (address - kSystemRom)]
                                                : std::uint8_t{0xFF};
    }
    if (address >= kCartridge) {
      return cartridge_.empty() ? std::uint8_t{0xFF}
                                : cartridge_[(banks_ >> 2 & 3) * kCartridgePage + (address - kCartridge)];
    }
    if (address >= kChipRam) {
      const std::uint8_t* cell = chip_cell(address);
      return cell != nullptr ? *cell : std::uint8_t{0xFF};
    }
    if (address >= kFixedRam) {
      return ram_[address - kFixedRam];
    }
    return (address & 0xFFF0) == kGateArray ? read_gate_array(address) : std::uint8_t{0xFF};
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (address >= kCartridge) {
      return;
    }
    if (address >= kChipRam) {
      if (std::uint8_t* cell = chip_cell(address)) {
        *cell = value;
      }
    } else if (address >= kFixedRam) {
      ram_[address - kFixedRam] = value;
    } else if ((address & 0xFFF0) == kGateArray) {
      write_gate_array(address, value);
    }
  }
  // Port A reads the rows of the columns that port B has chosen.
  [[nodiscard]] std::uint8_t port_in(int port) {
    if (port != 0) {
      return 0xFF;
    }
    polled_ = true;
    std::uint32_t rows = 0;
    for (unsigned column = 0; column < 8; ++column) {
      if ((columns_ >> column & 1) != 0) {
        rows |= keyboard_.line(column);
      }
    }
    return static_cast<std::uint8_t>(rows);
  }
  void port_out(int port, std::uint8_t value) {
    debug_.port_write(static_cast<std::uint32_t>(port), value);
    if (port == 1) {
      columns_ = value;
    }
  }
  void instruction_start(std::uint16_t pc, std::uint8_t /*sp*/, bool interrupt) { debug_.instruction(pc, interrupt); }
  void data_access(std::uint16_t address, bool write) { debug_.ram_access(address, write); }

  // ---- the display ----
  void fill(int x, int y, int width, int height, std::uint32_t colour) {
    for (int row = y; row < y + height; ++row) {
      std::fill_n(framebuffer_.begin() + static_cast<std::ptrdiff_t>(row) * kWidth + x, width, colour);
    }
  }
  void draw() {
    constexpr int kRows = 8;
    constexpr int kLeft = devices::Hd44780::kCharacterWidth - 1;
    std::fill(framebuffer_.begin(), framebuffer_.end(), kGlass);
    std::array<std::uint8_t, kRows> marks{};
    for (int place = 0; place <= kPlaces; ++place) {
      const int line = place / 16;
      const int position = place % 16;
      for (int row = 0; row < kRows; ++row) {
        const std::uint8_t dots = lcd_.dots(line, position, row);
        if (place == kPlaces) { // the last place's dots are the indicators
          marks[static_cast<std::size_t>(row)] = dots;
          continue;
        }
        // the cursor's row is a little below the letter
        const int y = kGlassTop + (row == kRows - 1 ? row + 1 : row) * kDot;
        for (int x = 0; x <= kLeft; ++x) {
          const bool on = (dots >> (kLeft - x) & 1) != 0;
          fill(kMargin + (place * 6 + x) * kDot, y, kDot - 1, kDot - 1, on ? kDotOn : kDotOff);
        }
      }
    }
    // Above: <, SHIFT, CTL, FN, DEG, RAD, GRAD, I/O, UCL, >; below: ERROR, six arrows, LOW. Each is a dot of the last
    // place: rows 1 and 0 above, rows 6 and 5 below.
    const auto mark = [&](int row, int x) { return (marks[static_cast<std::size_t>(row)] >> (kLeft - x) & 1) != 0; };
    constexpr int kAbove = 10, kBelow = 8;
    const int span = kWidth - 2 * kMargin;
    for (int index = 0; index < kAbove; ++index) {
      const bool on = index < 5 ? mark(1, index) : mark(0, index - 5);
      fill(kMargin + span * index / kAbove + 6, kMargin, span / kAbove - 12, kIndicatorHeight, on ? kDotOn : kDotOff);
    }
    for (int index = 0; index < kBelow; ++index) {
      const bool on = index < 4 ? mark(6, index) : mark(5, index - 4);
      fill(kMargin + span * index / kBelow + 6, kHeight - kMargin - kIndicatorHeight, span / kBelow - 12,
           kIndicatorHeight, on ? kDotOn : kDotOff);
    }
    display_[0] = marks[0];
    display_[1] = marks[1];
    display_[2] = marks[5];
    display_[3] = marks[6];
    for (int place = 0; place < kPlaces; ++place) {
      text_[static_cast<std::size_t>(place)] = lcd_.character(place / 16, place % 16);
    }
  }

  void set_cartridge(std::span<const std::uint8_t> image, bool restored) {
    cartridge_.assign(image.begin(), image.end());
    if (!cartridge_.empty()) {
      cartridge_.resize(kCartridgeSpace, 0xFF);
    }
    if (!restored) {
      switch_on();
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"cc40"}; }

  // ---- emu::SaveRam: the fixed RAM and the two battery-backed RAM chips ----
  [[nodiscard]] std::string save_ram_name() const override {
    return chip_size_[0] == kLargeChip ? "CC-40-18K" : "CC-40-6K";
  }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override {
    std::vector<std::uint8_t> kept(ram_.begin(), ram_.end());
    kept.insert(kept.end(), chips_.begin(), chips_.begin() + static_cast<std::ptrdiff_t>(chip_size_[0]));
    kept.insert(kept.end(), chips_.begin() + kLargeChip,
                chips_.begin() + kLargeChip + static_cast<std::ptrdiff_t>(chip_size_[1]));
    return kept;
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    const std::size_t kept_size = ram_.size() + chip_size_[0] + chip_size_[1];
    if (data.size() != kept_size) {
      power_on();
      return;
    }
    std::copy_n(data.begin(), ram_.size(), ram_.begin());
    data = data.subspan(ram_.size());
    std::copy_n(data.begin(), chip_size_[0], chips_.begin());
    data = data.subspan(chip_size_[0]);
    std::copy_n(data.begin(), chip_size_[1], chips_.begin() + kLargeChip);
    switch_on(); // the ROM performs its normal warm start with the retained memory
  }

  std::vector<std::uint8_t> cpu_rom_;
  std::vector<std::uint8_t> system_rom_;
  std::vector<std::uint8_t> cartridge_;
  std::array<std::uint8_t, kSmallChip> ram_{};
  std::array<std::uint8_t, 2 * kLargeChip> chips_{}; // the two chips' cells, the second from kLargeChip
  std::array<std::size_t, 2> chip_size_{};
  Cpu cpu_;
  Tms7000Debug<Cpu> debug_;
  devices::Hd44780 lcd_;
  MatrixKeyboard keyboard_;
  SlotBay bay_;
  devices::OneBitBeeper sounder_{"sounder"};
  std::vector<std::uint32_t> framebuffer_ =
      std::vector<std::uint32_t>(static_cast<std::size_t>(kWidth) * kHeight, kGlass);
  std::array<std::uint8_t, 4> display_{};    // the indicators' rows, for tests
  std::array<std::uint8_t, kPlaces> text_{}; // the line's characters, as the display has them
  const std::size_t on_key_;

  std::uint8_t bus_ = 0;
  bool powered_ = true;
  std::uint8_t banks_ = 0;
  std::uint8_t clock_control_ = 0;
  std::uint8_t columns_ = 0;
  bool on_held_ = false;

  ImageSlot cartridge_slot_{{"cartridge", "Cartridge", {"bin", "rom", "256"}, false},
                            [](std::span<const std::uint8_t> image, const std::string&) {
                              if (image.empty() || image.size() > kCartridgeSpace) {
                                throw std::runtime_error("A CC-40 cartridge is 128K at the most.");
                              }
                            },
                            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
                              set_cartridge(image, restored);
                            }};
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain chips_domain_{"RAM chips", std::span(chips_)};
  ByteSpanDomain display_domain_{"Indicators", std::span(display_), false};
  ByteSpanDomain text_domain_{"Display", std::span(text_), false};
};

namespace {

class Cc40Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "cc40",
        "",
        "TI CC-40",
        "CC-40",
        "hap, Vitrine contributors",
        "Texas Instruments' Compact Computer 40, a portable BASIC computer with a 31-character display and cartridges.",
        "Texas Instruments",
        1983};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "TI TMS70C20, 2.5 MHz", "liquid crystal: one line of 31 characters (HD44780)", "a sounder", "6K or 18K",
         "cartridges"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("ram", "Memory", "", "18", {{"6", "6K"}, {"18", "18K"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The sounder.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"cc40.cpu",
         "The processor's own ROM",
         true,
         {{"3da8435ecbee143e7fa149ee8e1c92949bade1d8", kCpuRomSize, "C11002"}}},
        {"cc40.system",
         "System ROM",
         true,
         {{"1b5c4052a53654363c458f75eac7a27f0752def6", kSystemRomSize, "HN61256PC09"}}},
        {"cc40.lcd_font",
         "HD44780 character generator",
         true,
         {{"65cf075a988cdcbb316b9afdd0529b374a1a65ec", devices::Hd44780::kFontSize, "hd44780_a00.bin"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Cc40>(params); }
};

} // namespace

const emu::CoreFactory& cc40_factory() {
  static const Cc40Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
