// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/osborne/osborne1.cpp (BSD-3-Clause, copyright-holders Wilbert Pol and Vas Crabb)

// The Osborne 1: the first portable computer to sell in numbers. A Z80A at 3.99 MHz with 64K, a 5-inch screen of 52
// columns that looks at 128 columns of memory, and two 5.25-inch drives, for CP/M. docs/osborne.md has the details.
//
// Three "banks" share the addresses: the RAM; the monitor ROM at &0000 with the devices from &2000, in front of the RAM
// below &4000; and at &F000 the ninth bit of the screen's memory, a bright-or-dim bit for each character. A write to
// one of four ports changes them, and so do the CPU's own opcode fetches: after an interrupt or an NMI the ROM comes in
// by itself, as three flip-flops count the fetches.

#include "cores/osborne/osborne.h"

#include "common/least.h"
#include "cores/cpm/cpm_machine.h"
#include "cores/cpm/floppy_board.h"
#include "cores/osborne/executive.h"
#include "cores/osborne/keyboard.h"
#include "cores/osborne/phosphor.h"
#include "cores/osborne/vixen.h"
#include "devices/io/mc6821/pia6821.h"
#include "devices/io/mc6850/mc6850.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/floppy/formats/cpm/cpm_disks.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;

// One crystal of 15.9744 MHz: a quarter for the CPU, half for the dots.
constexpr std::int64_t kCpuHz = 15'974'400 / 4;
constexpr int kLineCycles = 256; // 512 dots
constexpr int kLines = 260;
constexpr int kPictureLines = 240;
constexpr int kRowLines = 10; // a character's

// The picture shown: 416 dots (832 with the SCREEN-PAC) by 240, with some of the black round it.
constexpr int kBorderX = 16;
constexpr int kBorderY = 8;
constexpr int kColumns = 52;
constexpr int kPictureWidth = kColumns * 8;
constexpr int kViewWidth = kPictureWidth + 2 * kBorderX;
constexpr int kViewHeight = kPictureLines + 2 * kBorderY;

constexpr std::size_t kRamSize = 0x10000;
constexpr std::size_t kRomSize = 0x1000;
constexpr std::size_t kFontSize = 0x800;
constexpr std::size_t kAttributeSize = 0x1000;
constexpr std::uint16_t kScreen = 0xF000;

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model", "The machine.", "osborne1",
               {{"osborne1", "Osborne 1"}, {"executive", "Osborne Executive"}, {"vixen", "Osborne Vixen"}});
    s.add_enum("rom", "Monitor ROM",
               "The version of the Osborne 1's ROM. 1.4 and later read double-density disks. 1.4 has the first "
               "character set.",
               "1.44",
               {{"1.44", "1.44 (1983)"}, {"1.43", "1.43"}, {"1.4", "1.4"}});
    s.for_models({"osborne1"});
    s.add_bool("screen_pac", "SCREEN-PAC",
               "Osborne's own expansion for the Osborne 1: a program can have 104 columns (or 80, for the BIOS) on the "
               "screen instead of 52. SETUP on a system disk of version 1.4 turns it on.",
               false);
    s.for_models({"osborne1"});
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("phosphor", "Screen",
               "The colour of the screen's phosphor. The Osborne 1's is green, the Executive's and the Vixen's amber.", "Own",
               {{"Own", "The machine's own"}, {"Green", "Green"}, {"White", "White"}, {"Amber", "Amber"}});
    s.add_int("beeper_volume", "Beeper volume", "The volume of the loudspeaker.", 60, 0, 100);
    return s;
  }();
  return schema;
}

class Osborne final : public cpm::CpmMachine<Osborne> {
  using Base = cpm::CpmMachine<Osborne>;

public:
  explicit Osborne(const CoreCreateParams& params)
      // Siemens' and MPI's drives: one side, 40 tracks
      : Base("Osborne 1 Controller", static_cast<double>(kCpuHz), {40, 1, 300, 400, 6, 15}), floppy_(drives_, kCpuHz),
        screen_pac_(params.sync_settings.get_bool("screen_pac")) {
    has_printer_ = true;
    load_roms(params);
    view_width_ = screen_pac_ ? kViewWidth * 2 : kViewWidth;
    pixels_.assign(static_cast<std::size_t>(view_width_) * kViewHeight, osborne::kBlack);

    keyboard_.add_buttons(controller_def_);
    add_power_buttons();
    add_floppy_slots(2, {"imd", "td0", "dsk", "cpm", "img", "hfe", "scp", "mfi", "com"});

    // The PIAs' interrupts reach the CPU at once: nothing here is timed against them.
    ieee_pia_.irq_delay = 1;
    video_pia_.irq_delay = 1;
    put_settings(params.settings);
    power_on();
    next_line_at_ = kLineCycles;
    next_sync_ = 0;
  }

  // ---- Core ----
  [[nodiscard]] VideoView video() const override {
    // 416 by 240 dots fill a 4:3 screen
    constexpr int kVirtualWidth = kViewWidth * 2 * 320 / kPictureWidth;
    VideoView view{pixels_.data(), view_width_, kViewHeight, view_width_, kVirtualWidth, kViewHeight * 2};
    return view;
  }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(kCpuHz), static_cast<std::uint64_t>(kLineCycles) * kLines};
  }
  void put_settings(const SettingsValues& settings) override {
    ink_ = osborne::inks(settings.get_string("phosphor"), osborne::kGreenPhosphor);
    beeper_.set_volume(static_cast<int>(settings.get_int("beeper_volume")));
  }
  void sync_state(StateArchive& ar) override {
    ar.section("osborne", 1, [&] {
      sync_common(ar);
      ar.section("machine", 1, [&] {
        ar.sync("next_line_at", next_line_at_);
        ar.sync("line", line_);
        ar.sync("rom_mode", rom_mode_);
        ar.sync("ub4a", ub4a_);
        ar.sync("ub6a", ub6a_);
        ar.sync("attributes_in", attributes_in_);
        ar.sync("reset_key", reset_key_);
        ar.sync("scroll_y", scroll_y_);
        ar.sync("selected_drive", selected_drive_);
        ar.sync("single_density", single_density_);
        ar.sync("beep_lines", beep_lines_);
        ar.sync("wide", wide_);
        ar.sync("wide_left", wide_left_);
        ar.sync_array("ram", std::span(ram_));
        ar.sync_array("attributes", std::span(attributes_));
      });
      keyboard_.sync_state(ar);
      ar.section("ieee_pia", 1, [&] { ieee_pia_.sync_state(ar); });
      ar.section("video_pia", 1, [&] { video_pia_.sync_state(ar); });
      acia_.sync_state(ar);
      beeper_.sync_state(ar);
      floppy_.sync_state(ar);
      sync_disks(ar);
    });
  }

  // ---- the bus ----
  std::uint8_t fetch(std::uint16_t address) {
    count_fetch();
    return read(address);
  }
  std::uint8_t read(std::uint16_t address) {
    if (address < 0x4000 && rom_mode_) {
      return address < 0x2000 ? rom_[address & (kRomSize - 1)] : read_devices(address & 0xFFF);
    }
    if (address >= kScreen && attributes_in_) {
      return attributes_[address - kScreen];
    }
    return ram_[address];
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (address < 0x4000 && rom_mode_) {
      if (address >= 0x2000) {
        write_devices(address & 0xFFF, value);
      }
      return;
    }
    if (address >= kScreen && attributes_in_) {
      attributes_[address - kScreen] = static_cast<std::uint8_t>(value | 0x7F); // one bit wide: the rest reads high
      return;
    }
    ram_[address] = value;
  }
  std::uint8_t in(std::uint16_t /*port*/) { return 0xFF; }
  // The banks. Only the address counts, not the value.
  void out(std::uint16_t port, std::uint8_t /*value*/) {
    switch (port & 3) {
    case 0:
      if (!rom_mode_) {
        rom_mode_ = true;
        ub4a_ = ub6a_;
      }
      break;
    case 1:
      ub4a_ = true;
      ub6a_ = true;
      rom_mode_ = false;
      cpu_.SetNonMaskableInterrupt(false);
      break;
    case 2: attributes_in_ = true; break;
    default: attributes_in_ = false; break;
    }
  }
  void nmi_taken() { count_fetch(); }
  // An interrupt brings the ROM in for the handler's first fetch.
  std::uint8_t acknowledge() {
    if (!rom_mode_) {
      rom_mode_ = !ub4a_;
    }
    ub4a_ = false;
    set_ub6a(!reset_key_);
    if (ieee_pia_.irqa()) {
      return 0xF0;
    }
    if (video_pia_.irqa()) {
      return 0xF8;
    }
    return acia_.irq() ? 0xFC : 0xFE;
  }
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t address) const {
    if (address < 0x4000 && rom_mode_) {
      return address < 0x2000 ? rom_[address & (kRomSize - 1)] : peek_devices(address & 0xFFF);
    }
    if (address >= kScreen && attributes_in_) {
      return attributes_[address - kScreen];
    }
    return ram_[address];
  }
  void poke_bus(std::uint16_t address, std::uint8_t value) {
    if (address < 0x4000 && rom_mode_) {
      return;
    }
    write(address, value);
  }

  void catch_up_disks() { floppy_.catch_up(now()); }

  // Everything beside the CPU up to now.
  void sync() {
    const auto time = now();
    while (time >= next_line_at_) {
      line_ = line_ + 1 == kLines ? 0 : line_ + 1;
      start_line();
      next_line_at_ += kLineCycles;
    }
    ieee_pia_.run_events(time);
    video_pia_.run_events(time);
    if (acia_.transmit_ready()) {
      print(acia_.transmit());
    }
    cpu_.FlagI = ieee_pia_.irqa() || video_pia_.irqa() || acia_.irq();
    next_sync_ = std::max(time + 1, least(next_line_at_, ieee_pia_.next_event(), video_pia_.next_event()));
  }

private:
  void load_roms(const CoreCreateParams& params) {
    const auto& version = params.sync_settings.get_string("rom");
    const auto get = [&](const std::string& id, std::span<std::uint8_t> out) {
      const auto rom = params.firmware ? params.firmware(id) : std::nullopt;
      if (!rom || rom->size() != out.size()) {
        throw std::runtime_error("The Osborne 1 needs its ROM \"" + id + "\": see the firmware manager");
      }
      std::ranges::copy(*rom, out.begin());
    };
    get(version == "1.4" ? "osborne.rom140" : version == "1.43" ? "osborne.rom143" : "osborne.rom144", rom_);
    get(version == "1.4" ? "osborne.font140" : "osborne.font", font_);
  }

  // ---- the flip-flops that switch the ROM in ----
  // The names are the schematic's. In RAM each opcode fetch moves UB6A's bit on to UB4A, and UB4A's (inverted) to the
  // bank; UB6A takes the RESET key, which is an NMI.
  void count_fetch() {
    if (!rom_mode_) {
      rom_mode_ = !ub4a_;
      ub4a_ = ub6a_;
    }
    set_ub6a(!reset_key_);
  }
  void set_ub6a(bool level) {
    if (level != ub6a_) {
      ub6a_ = level;
      cpu_.SetNonMaskableInterrupt(!level);
    }
  }

  // ---- the devices, from &2000 ----
  // Each looks at two address bits only, so several may answer at once; the bus then has the AND of them.
  static constexpr bool is_floppy(int offset) { return (offset & 0x900) == 0x100; }
  static constexpr bool is_ieee(int offset) { return (offset & 0x900) == 0x900; }
  static constexpr bool is_keyboard(int offset) { return (offset & 0xA00) == 0x200; }
  static constexpr bool is_serial(int offset) { return (offset & 0xA00) == 0xA00; }
  static constexpr bool is_video(int offset) { return (offset & 0xC00) == 0xC00; }
  static constexpr bool is_screen_pac(int offset) { return (offset & 0xC00) == 0x400; }

  std::uint8_t read_devices(int offset) {
    const auto time = now();
    std::uint8_t value = 0xFF;
    if (is_floppy(offset)) {
      value &= floppy_.read(offset & 3, time);
    }
    if (is_ieee(offset)) {
      value &= ieee_pia_.read(offset & 3, time);
    }
    if (is_keyboard(offset)) {
      polled_ = true;
      value &= keyboard_.read(offset);
    }
    if (is_serial(offset)) {
      value &= acia_.read(offset & 1);
    }
    if (is_video(offset)) {
      value &= video_pia_.read(offset & 3, time);
    }
    if (screen_pac_ && is_screen_pac(offset)) {
      value &= 0xFB; // which tells the BIOS that it is there
    }
    next_sync_ = time;
    return value;
  }
  [[nodiscard]] std::uint8_t peek_devices(int offset) const {
    std::uint8_t value = 0xFF;
    if (is_floppy(offset)) {
      value &= floppy_.peek(offset & 3);
    }
    if (is_ieee(offset)) {
      value &= ieee_pia_.peek(offset & 3);
    }
    if (is_keyboard(offset)) {
      value &= keyboard_.read(offset);
    }
    if (is_serial(offset)) {
      value &= acia_.peek(offset & 1);
    }
    if (is_video(offset)) {
      value &= video_pia_.peek(offset & 3);
    }
    if (screen_pac_ && is_screen_pac(offset)) {
      value &= 0xFB;
    }
    return value;
  }
  void write_devices(int offset, std::uint8_t value) {
    const auto time = now();
    if (is_floppy(offset)) {
      floppy_.write(offset & 3, value, time);
    }
    if (is_ieee(offset)) {
      const bool strobed = (ieee_pia_.value_b() & 0x20) != 0;
      ieee_pia_.write(offset & 3, value, time);
      if (!strobed && (ieee_pia_.value_b() & 0x20) != 0) { // a parallel printer on this port: the byte is upside down
        print(static_cast<std::uint8_t>(~ieee_pia_.value_a()));
      }
    }
    if (is_serial(offset)) {
      acia_.write(offset & 1, value);
    }
    if (is_video(offset)) {
      video_pia_.write(offset & 3, value, time);
      video_latches();
    }
    if (screen_pac_ && is_screen_pac(offset)) {
      wide_ = (value & 0x01) != 0;
      wide_left_ = (value & 0x02) == 0;
    }
    next_sync_ = time;
  }

  // The video PIA's outputs. Port A: bit 0 single density, bits 1-7 the first column. Port B: bits 0-4 the first row,
  // bit 5 the beeper, bit 6 drive A, bit 7 drive B.
  void video_latches() {
    const auto time = now();
    const auto port_b = video_pia_.value_b();
    const int drive = (port_b & 0x40) != 0 ? 0 : (port_b & 0x80) != 0 ? 1 : -1;
    const bool single = (video_pia_.value_a() & 0x01) != 0;
    if (drive != selected_drive_ || single != single_density_) {
      selected_drive_ = drive;
      single_density_ = single;
      floppy_.select(drive, 0, !single, time);
      // a drive's motor runs as long as it is selected: the ROM lets go of it after a while
      floppy_.set_motor(0, drive == 0, time);
      floppy_.set_motor(1, drive == 1, time);
    }
    update_beeper();
  }
  void update_beeper() {
    beeper_.set_level(synth_, audio_time(), beep_lines_ && (video_pia_.value_b() & 0x20) != 0);
  }

  // ---- the picture ----
  void start_line() {
    // the beeper's line is let through in four of a row's ten lines: 2.4 kHz
    const bool beep = ((line_ % kRowLines) & 4) != 0;
    if (beep != beep_lines_) {
      beep_lines_ = beep;
      update_beeper();
    }
    if (line_ == 0) {
      video_pia_.set_cx1(video_pia_.a, false, next_line_at_);
      scroll_y_ = static_cast<std::uint8_t>(video_pia_.value_b() & 0x1F);
    }
    if (line_ < kPictureLines) {
      draw_line(line_);
    } else if (line_ == kPictureLines) {
      video_pia_.set_cx1(video_pia_.a, true, next_line_at_);
      frame_done_ = true;
    }
  }

  // The column counter starts in the horizontal blank, so the first column shown is one less than the blank's length in
  // characters further on: 11, or 23 in the SCREEN-PAC's 104 columns.
  void draw_line(int line) {
    const int row_line = line % kRowLines;
    const auto row = static_cast<std::size_t>((scroll_y_ + line / kRowLines) & 0x1F) * 128;
    const int scroll_x = video_pia_.value_a() >> 1;
    const bool wide = screen_pac_ && wide_;
    const int first = wide ? (scroll_x & 0x60) + (wide_left_ ? 9 : 1) + 23 : scroll_x + 11;
    const int columns = wide ? 2 * kColumns : kColumns;
    const int repeat = screen_pac_ && !wide ? 2 : 1;
    auto* out = pixels_.data() + static_cast<std::ptrdiff_t>(line + kBorderY) * view_width_ +
                (screen_pac_ ? 2 * kBorderX : kBorderX);
    const auto* glyphs = font_.data() + static_cast<std::ptrdiff_t>(row_line) * 128;
    for (int column = 0; column < columns; ++column) {
      const auto place = row | static_cast<std::size_t>((first + column) & 0x7F);
      const auto character = ram_[kScreen + place];
      const auto ink = ink_[(attributes_[place] & 0x80) != 0 ? 2 : 1];
      const bool underline = (character & 0x80) != 0 && row_line == kRowLines - 1;
      const std::uint8_t dots = underline ? 0xFF : glyphs[character & 0x7F];
      for (int mask = 0x80; mask != 0; mask >>= 1) {
        const auto colour = (dots & mask) != 0 ? ink : ink_[0];
        for (int i = 0; i < repeat; ++i) {
          *out++ = colour;
        }
      }
    }
  }

  // ---- CpmMachine's ----
  void power_on() override {
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = (i & 0x80) == 0 ? 0x00 : 0xFF;
    }
    attributes_.fill(0x7F);
    const auto cycles = cpu_.TotalExecutedCycles;
    cpu_.Reset();
    cpu_.TotalExecutedCycles = cycles;
    ieee_pia_.reset();
    ieee_pia_.b.in_source = 0xFF; // the IEEE bus's lines are pulled up, and nothing is on it
    video_pia_.reset();
    acia_.power_on();
    acia_.set_cts(false); // low: the printer on the serial port is ready
    acia_.set_dcd(false);
    floppy_.reset(now());
    rom_mode_ = true;
    ub4a_ = false;
    ub6a_ = true;
    attributes_in_ = false;
    wide_ = false;
    wide_left_ = true;
    video_latches();
    next_sync_ = now();
  }
  // The RESET key only interrupts the CPU: the ROM does the rest.
  void reset_button(bool down) override { reset_key_ = down; }

  void read_controls(const InputFrame& input) override { keyboard_.press(input); }

  [[nodiscard]] devices::FluxDisk load_floppy(std::span<const std::uint8_t> image,
                                              const std::string& name) const override {
    // A program's disk is single density, which every Osborne 1 reads, unless it needs the room of the other.
    const bool small = image.size() <= devices::cpm_file_room(devices::cpm_disk_format("osborne-sd"));
    return devices::load_cpm_disk(image, name, "osborne", small ? "osborne-sd" : "osborne-dd");
  }
  [[nodiscard]] std::optional<Written> write_floppy(const devices::FluxDisk& disk,
                                                    const std::string& name) const override {
    auto file = devices::write_cpm_disk(disk, name, "osborne", "img cpm");
    if (!file) {
      return std::nullopt;
    }
    return Written{std::move(file->image), std::move(file->extension), file->converted, std::move(file->note)};
  }

  void more_registers(std::vector<RegisterValue>& out) const override {
    out.push_back({"ROM in", rom_mode_ ? 1u : 0u, 1});
    out.push_back({"Attributes in", attributes_in_ ? 1u : 0u, 1});
  }
  void list_domains(std::vector<MemoryDomain*>& out) override {
    ram_domain_.rebind(ram_);
    attribute_domain_.rebind(attributes_);
    rom_domain_.rebind(rom_);
    font_domain_.rebind(font_);
    out.insert(out.end(), {&ram_domain_, &attribute_domain_, &rom_domain_, &font_domain_});
  }

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return osborne::keyboard_rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"osborne"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override { return keyboard_.lit(); }

  cpm::FloppyBoard floppy_;
  devices::Pia6821 ieee_pia_;
  devices::Pia6821 video_pia_;
  devices::Mc6850 acia_;
  devices::OneBitBeeper beeper_{"speaker"};
  osborne::Keyboard keyboard_;

  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, kAttributeSize> attributes_{};
  std::array<std::uint8_t, kRomSize> rom_{};
  std::array<std::uint8_t, kFontSize> font_{};

  bool rom_mode_ = true;
  bool ub4a_ = false;
  bool ub6a_ = true;
  bool attributes_in_ = false;
  bool reset_key_ = false;

  std::int64_t next_line_at_ = 0;
  int line_ = kPictureLines; // a frame ends as the picture does
  std::uint8_t scroll_y_ = 0;
  bool beep_lines_ = false;
  bool screen_pac_;
  bool wide_ = false;
  bool wide_left_ = true;
  int selected_drive_ = -1;
  bool single_density_ = false;

  int view_width_ = kViewWidth;
  std::vector<std::uint32_t> pixels_;
  std::array<std::uint32_t, 3> ink_{};

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain attribute_domain_{"Attributes", {}};
  ByteSpanDomain rom_domain_{"ROM", {}, false};
  ByteSpanDomain font_domain_{"Character ROM", {}, false};
};

class OsborneFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    std::vector<MachinePreset> presets;
    presets.push_back({"osborne1", "Osborne 1", "The Osborne 1 with its 52-column screen and two drives.",
                       {{"model", SettingValue(std::string("osborne1"))}}});
    presets.push_back({"osborne1-screen-pac",
                       "Osborne 1 with SCREEN-PAC",
                       "With Osborne's 80 and 104-column screen board.",
                       {{"model", SettingValue(std::string("osborne1"))}, {"screen_pac", SettingValue(true)}}});
    presets.push_back({"executive", "Osborne Executive",
                       "The Executive: 128K, a 7-inch screen of 80 columns and CP/M Plus.",
                       {{"model", SettingValue(std::string("executive"))}}});
    presets.push_back({"vixen", "Osborne Vixen", "The Vixen: lighter, with 80 columns and two 400K drives.",
                       {{"model", SettingValue(std::string("vixen"))}}});
    return presets;
  }
  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"osborne",
                                "Osborne",
                                "Osborne",
                                "Osborne",
                                "Vitrine contributors",
                                "The Osborne 1, the first portable computer to sell in numbers: a Z80 with 64K, a "
                                "5-inch screen and two disk drives, for CP/M; the Executive, with 128K and 80 "
                                "columns; and the lighter Vixen.",
                                "Osborne",
                                1981};
    return kInfo;
  }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"osborne1", "Zilog Z80A, 4 MHz", "52 columns by 24 (discrete logic)", "Beeper", "64K",
         "Two 5.25-inch disk drives (WD1793)"},
        {"executive", "Zilog Z80A, 4 MHz", "80 columns by 24, characters in RAM (discrete logic)", "Beeper", "128K",
         "Two 5.25-inch disk drives (MB8877)"},
        {"vixen", "Zilog Z80A, 4 MHz", "80 columns by 26 (discrete logic)", "Beeper", "64K",
         "Two 5.25-inch disk drives of 400K (FD1797)"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"osborne.rom144",
         "Osborne 1 monitor ROM 1.44",
         true,
         {{"ee6a9cc9be3ddc5949d3379351c1d58a175ce9ac", 4096, "3a10082-00rev-e.ud11", S::Ideal}}},
        {"osborne.font",
         "Osborne 1 character ROM (ROM 1.43 and 1.44)",
         true,
         {{"b04459d377a70abc9155a5486003cb795342c801", 2048, "7a3007-00.ud15", S::Ideal}}},
        {"osborne.rom143",
         "Osborne 1 monitor ROM 1.43",
         false,
         {{"c37b83f278d21e6e92d80f9c057b11f7f22d88d4", 4096, "rev1.43.ud11", S::Ideal}}},
        {"osborne.rom140",
         "Osborne 1 monitor ROM 1.4",
         false,
         {{"0c60b97a3154a75868efc6370d26995eadc7d927", 4096, "rev1.40.ud11", S::Ideal}}},
        {"osborne.font140",
         "Osborne 1 character ROM (ROM 1.4)",
         false,
         {{"e1a59d87edd66e6c226102cb0688e9cb74dbb594", 2048, "char.ua15", S::Ideal}}},
        {"osborne.executive",
         "Osborne Executive ROM 1.2",
         false,
         {{"2145a72da563bed1d6d455c77e48cc011a5f1153", 8192, "execv12.ud18", S::Ideal}}},
        {"osborne.vixen",
         "Osborne Vixen monitor ROM 1.04",
         false,
         {{"e6809fac23650bbb4689e58edc768d917d80a2df", 4096, "osborne 4 mon rom v1.04 3p40082-03 a0a9.4c", S::Ideal}}},
        {"osborne.vixen.font",
         "Osborne Vixen character ROM",
         false,
         {{"39f73afad68508c4b8a4d241c064f9978098d8f2", 4096, "v1.00 l.1j", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    if (params.sync_settings.get_string("model") == "executive") {
      return osborne::make_executive(params);
    }
    if (params.sync_settings.get_string("model") == "vixen") {
      return osborne::make_vixen(params);
    }
    return std::make_unique<Osborne>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> bindings{
        {"Key Esc", "Escape"},
        {"Key Tab", "Tab"},
        {"Key Ctrl", "Left Ctrl, Right Ctrl"},
        {"Key Shift", "Left Shift, Right Shift"},
        {"Key Alpha Lock", "CapsLock"},
        {"Key Return", "Return"},
        {"Key Space", "Space"},
        {"Key Minus", "-"},
        {"Key Equals", "="},
        {"Key Left Bracket", "["},
        {"Key Backslash", "\\"},
        {"Key Semicolon", ";"},
        {"Key Apostrophe", "'"},
        {"Key Comma", ","},
        {"Key Period", "."},
        {"Key Slash", "/"},
        {"Key Left", "Left, Backspace"}, // the keyboard has no other key that rubs out
        {"Key Right", "Right"},
        {"Key Up", "Up"},
        {"Key Down", "Down"},
        {"Key Left Brace", "]"}, // from here the Vixen's own
        {"Key Del", "Delete"},
        {"Key Func", "End"},
    };
    for (char c = '0'; c <= '9'; ++c) {
      bindings[std::string("Key ") + c] = std::string(1, c);
    }
    for (char c = 'A'; c <= 'Z'; ++c) {
      bindings[std::string("Key ") + c] = std::string(1, c);
    }
    return bindings;
  }
};

} // namespace

const CoreFactory& osborne_factory() {
  static const OsborneFactory factory;
  return factory;
}

} // namespace vitrine::cores
