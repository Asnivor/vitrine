// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Apple 1, designed by Steve Wozniak and sold as a bare board in 1976: a 6502 with a monitor in 256 bytes of ROM,
// 4K or 8K of dynamic RAM (more on cards), and a terminal of 40 by 24 characters behind a PIA. There is no sound and no
// interrupt.
//
//   &0000  RAM
//   &C000  the cassette interface, when its card is in
//   &D010  the PIA: the keyboard at &D010 and &D011, the display at &D012 and &D013
//   &E000  RAM, 4K: where BASIC goes
//   &FF00  the monitor
//
// Written from the Apple 1 Operation Manual's schematics and listings and the cassette interface's manual, with MAME's
// driver (src/mame/apple/apple1.cpp, BSD-3-Clause, R. Belmont) for the PIA's wiring and the font's order. See
// docs/apple1.md.

#include "cores/apple1/apple1.h"

#include "cores/apple1/cassette_interface.h"
#include "cores/apple1/keyboard.h"
#include "cores/apple1/terminal.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/m6502_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/io/mc6821/mc6821.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/program/apple1/apple1_program.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;

// A 14.31818 MHz crystal: a dot takes two clocks and the CPU's cycle fourteen, 65 of them a line.
constexpr int kLineCycles = 65;
constexpr int kLines = 262;
constexpr int kFrameCycles = kLineCycles * kLines;
constexpr double kExactClockHz = 157'500'000.0 / 11 / 14;
constexpr int kClockHz = 1'022'727;
// The dynamic RAM is refreshed in one cycle of every sixteen, four a line, while the CPU's clock stands still.
constexpr int kRefreshPeriod = 16;
constexpr int kRefreshCycle = 15;
constexpr int kRefreshEnd = 4 * kRefreshPeriod;

// The picture on a television: 52.6 us of each line and 240 lines.
constexpr int kVisibleDots = 376;
constexpr int kVisibleLines = 240;
constexpr int kLeft = (kVisibleDots - apple1::Terminal::kPictureWidth) / 2;
constexpr int kTop = (kVisibleLines - apple1::Terminal::kPictureHeight) / 2;
constexpr int kVirtualWidth = 644; // as the Apple II's, whose dots are the same
constexpr int kVirtualHeight = 480;
constexpr int kPictureCycle = kLeft / apple1::Terminal::kCellWidth;

constexpr std::size_t kBank = 0x1000;
constexpr std::uint16_t kBasicBase = 0xE000;
constexpr std::uint16_t kPiaMask = 0xF010;
constexpr std::uint16_t kPia = 0xD010;
constexpr std::uint16_t kMonitor = 0xFF00;
constexpr std::size_t kRomSize = 256;

constexpr std::uint8_t kKeyBit = 0x80;     // port A's top bit is wired high
constexpr std::uint8_t kDisplayBusy = 0x80; // port B's is an input: the terminal hasn't taken the last character
constexpr std::uint16_t kLastTapeLevel = 0x0029;

// The cursor's 555 timer: a period of about half a second, lit for two thirds of it.
constexpr std::int64_t kCursorPeriod = kClockHz * 52 / 100;
constexpr std::int64_t kCursorLit = kCursorPeriod * 2 / 3;

constexpr std::uint32_t kBlack = 0xFF000000u;

std::vector<devices::TapeBlock> no_other_tapes(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
  throw devices::TapeFormatError("The Apple 1's tapes are WAV and CSW recordings");
}

std::uint32_t ink_of(const std::string& name) {
  return name == "green" ? 0xFF44FF60u : name == "amber" ? 0xFFFFB044u : 0xFFFFFFFFu;
}

class Apple1;

struct Link {
  Apple1& machine;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};
using Cpu = devices::M6502<Link>;

class Apple1 final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Apple1(const CoreCreateParams& params)
      : MachineBase("Apple 1", kClockHz, kFrameCycles), cpu_(link_, devices::M6502Variant::Nmos6502),
        keyboard_(controller_), cassette_({}, no_other_tapes, clock_, kExactClockHz),
        interface_(cassette_, interface_rom_),
        program_slot_(
            {"program", "Program (straight into memory)", {"snp", "txt", "mon", "hex"}, false},
            [this](std::span<const std::uint8_t> image, const std::string&) { check_program(image); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              set_program(image, restored);
            }),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    const std::string& memory = sync.get_string("ram");
    ram_.resize(memory == "52" ? 12 * kBank : kBank);
    basic_ram_.resize(memory == "4" ? 0 : kBank);
    autostart_ = sync.get_bool("autostart");
    accelerate_ = sync.get_bool("accelerate");
    interface_fitted_ = sync.get_bool("aci");
    load_roms(params);
    synth_.set_rates(kExactClockHz, kAudioSampleRate);

    if (interface_fitted_) {
      cassette_.add_buttons(controller_);
      cassette_.set_slot_number(bay_.attach(cassette_));
      offer<TapeDeckStatus>(cassette_);
      offer<DriveLight>(cassette_);
    }
    add_power_buttons();
    bay_.attach(program_slot_);

    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    basic_domain_.rebind(std::span<std::uint8_t>(basic_ram_));
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    add_domain(ram_domain_);
    add_domain(bus_);
    if (!basic_ram_.empty()) {
      add_domain(basic_domain_);
    }
    add_domain(rom_domain_);
    screen_domain_.rebind(terminal_.cells());
    add_domain(screen_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
    draw();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    read_keyboard(input);
    if (interface_fitted_) {
      cassette_.sample(input);
    }
    schedule_terminal();
    while (frame_cycle_ < kFrameCycles) {
      run_cycle();
    }
    if (flags.render_video) {
      draw();
    }
    return end_frame(flags);
  }

  [[nodiscard]] Rational refresh_rate() const override { return {157'500'000, 11 * 14 * kFrameCycles}; }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), kVisibleDots, kVisibleLines, kVisibleDots, kVirtualWidth, kVirtualHeight};
  }

  void put_settings(const SettingsValues& settings) override {
    ink_ = ink_of(settings.get_string("colour"));
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("apple1", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("basic_ram", std::span(basic_ram_));
      archive.sync("running", running_);
      archive.sync("board_reset_held", board_reset_held_);
      cpu_.sync_state(archive);
      pia_.sync_state(archive);
      keyboard_.sync_state(archive);
      terminal_.sync_state(archive);
      interface_.sync_state(archive);
      cassette_.sync_state(archive);
      tape_sound_.sync_state(archive);
      program_slot_.sync_state(archive);
      if (archive.is_reading()) {
        draw();
      }
    });
  }

private:
  // ---- what is fitted ----
  void load_roms(const CoreCreateParams& params) {
    const auto load = [&](const char* id, std::size_t size) {
      auto data = params.firmware ? params.firmware(id) : std::nullopt;
      if (!data || data->size() != size) {
        throw std::runtime_error(std::string("The Apple 1 needs its ROMs (") + id + "): see the firmware manager.");
      }
      return *data;
    };
    // Each PROM has half of every byte, in its low four bits.
    const auto load_pair = [&](const char* low_id, const char* high_id, std::array<std::uint8_t, kRomSize>& rom) {
      const auto low = load(low_id, kRomSize);
      const auto high = load(high_id, kRomSize);
      for (std::size_t index = 0; index < kRomSize; ++index) {
        rom[index] = static_cast<std::uint8_t>((high[index] << 4) | (low[index] & 0x0F));
      }
    };
    load_pair("apple1.a1", "apple1.a2", rom_);
    if (interface_fitted_) {
      load_pair("apple1.a4", "apple1.a3", interface_rom_);
    }
    if (params.sync_settings.get_bool("basic") && !basic_ram_.empty() && params.firmware) {
      const auto basic = params.firmware("apple1.basic");
      if (basic && basic->size() == kBank) {
        basic_ = *basic;
      }
    }
    const auto font = load("apple1.s2513", apple1::Terminal::kFontSize);
    std::copy(font.begin(), font.end(), font_.begin());
  }

  // ---- power and reset ----
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    std::fill(basic_ram_.begin(), basic_ram_.end(), std::uint8_t{0});
    std::copy(basic_.begin(), basic_.end(), basic_ram_.begin());
    pia_ = {};
    pia_.set_ca1(false);
    pia_.set_cb1(false);
    terminal_.power_on();
    cpu_.power_on();
    running_ = false; // nothing resets the CPU by itself
    if (autostart_) {
      terminal_.clear();
      reset_line();
    }
    store_program();
  }
  void reset_line() override {
    pia_.reset();
    cpu_.reset_now();
    running_ = true;
  }

  // ---- the keyboard and the terminal ----
  void read_keyboard(const InputFrame& input) {
    keyboard_.sample(input);
    if (keyboard_.clear_down()) {
      terminal_.clear();
    }
    const bool reset = keyboard_.reset_down();
    if (reset && !board_reset_held_) {
      reset_line();
    }
    board_reset_held_ = reset;
    if (const auto code = keyboard_.struck()) {
      pia_.input_a = static_cast<std::uint8_t>(*code | kKeyBit);
      pia_.set_ca1(true);
      pia_.set_ca1(false);
    }
  }

  // When the beam comes to the cursor this frame.
  void schedule_terminal() {
    const int line = kTop + terminal_.cursor_row() * apple1::Terminal::kCellHeight;
    terminal_cycle_ = line * kLineCycles + kPictureCycle + terminal_.cursor_column();
  }

  void run_terminal() {
    if (pia_.cb2()) {
      return; // nothing waits
    }
    terminal_.put(pia_.b_output());
    pia_.set_cb1(true); // the character is in: CB2 goes back
    pia_.set_cb1(false);
  }

  // ---- the CPU's clock ----
  void run_cycle() {
    if (frame_cycle_ == terminal_cycle_) {
      run_terminal();
    }
    const int line_cycle = frame_cycle_ % kLineCycles;
    const bool refresh = line_cycle < kRefreshEnd && line_cycle % kRefreshPeriod == kRefreshCycle;
    if (!refresh && running_ && !board_reset_held_) {
      if (accelerate_ && interface_fitted_ && cassette_.playing() && cpu_.sync()) {
        const int passes = interface_.skip_passes(cpu_.address(), ram_[kLastTapeLevel], clock_);
        cpu_.Y = static_cast<std::uint8_t>(cpu_.Y - passes);
      }
      debug_.tick();
    }
    advance_clock(1);
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t* ram_at(std::uint16_t address) {
    if (address < ram_.size()) {
      return &ram_[address];
    }
    const std::size_t offset = static_cast<std::size_t>(address) - kBasicBase;
    return address >= kBasicBase && offset < basic_ram_.size() ? &basic_ram_[offset] : nullptr;
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) {
    if (const std::uint8_t* place = ram_at(address)) {
      return *place;
    }
    if (address >= kMonitor) {
      return rom_[address & 0xFF];
    }
    if ((address & kPiaMask) == kPia) {
      update_display_pins();
      return pia_.read(address & 3);
    }
    if (interface_fitted_ && apple1::CassetteInterface::selected(address)) {
      return interface_.peek(address);
    }
    return 0xFF;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (std::uint8_t* place = ram_at(address)) {
      *place = value;
    }
  }

  std::uint8_t read(std::uint16_t address) {
    if (const std::uint8_t* place = ram_at(address)) {
      debug_.ram_access(address, false);
      return *place;
    }
    if ((address & kPiaMask) == kPia) {
      polled_ = polled_ || (address & 2) == 0;
      update_display_pins();
      return pia_.read_access(address & 3);
    }
    if (interface_fitted_ && apple1::CassetteInterface::selected(address)) {
      const std::uint8_t value = interface_.read(address);
      update_tape_sound();
      return value;
    }
    return peek(address);
  }

  void write(std::uint16_t address, std::uint8_t value) {
    if (std::uint8_t* place = ram_at(address)) {
      debug_.ram_access(address, true);
      *place = value;
      return;
    }
    if ((address & kPiaMask) == kPia) {
      debug_.port_write(address, value);
      pia_.write(address & 3, value);
      return;
    }
    if (interface_fitted_ && apple1::CassetteInterface::selected(address)) {
      debug_.port_write(address, value);
      interface_.write(address);
      update_tape_sound();
    }
  }

  void update_display_pins() {
    pia_.input_b = static_cast<std::uint8_t>(pia_.cb2() ? ~kDisplayBusy : 0xFF);
  }
  void update_tape_sound() { tape_sound_.set_level(synth_, sound_time(), interface_.output()); }

  // ---- a program put straight into memory ----
  void check_program(std::span<const std::uint8_t> image) {
    for (const auto& block : devices::read_apple1_program(image).blocks) {
      const std::size_t last = block.load + block.data.size() - 1;
      if (last > 0xFFFF || ram_at(block.load) == nullptr || ram_at(static_cast<std::uint16_t>(last)) == nullptr) {
        throw std::runtime_error("This program needs memory that this Apple 1 doesn't have.");
      }
    }
  }
  void set_program(std::span<const std::uint8_t> image, bool restored) {
    program_ = image.empty() ? devices::Apple1Program{} : devices::read_apple1_program(image);
    if (!restored) {
      store_program();
    }
  }
  void store_program() {
    for (const auto& block : program_.blocks) {
      for (std::size_t index = 0; index < block.data.size(); ++index) {
        poke(static_cast<std::uint16_t>(block.load + index), block.data[index]);
      }
    }
  }

  // ---- the picture ----
  void draw() {
    framebuffer_.fill(kBlack);
    const bool lit = clock_ % kCursorPeriod < kCursorLit;
    terminal_.draw(font_, lit, ink_, kBlack, framebuffer_.data() + kTop * kVisibleDots + kLeft, kVisibleDots);
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"apple1"}; }

  Link link_{*this};
  Cpu cpu_;
  devices::Mc6821 pia_;
  apple1::Keyboard keyboard_;
  apple1::Terminal terminal_;
  Cassette cassette_;
  std::array<std::uint8_t, kRomSize> interface_rom_{};
  apple1::CassetteInterface interface_;
  ImageSlot program_slot_;
  SlotBay bay_;
  devices::OneBitBeeper tape_sound_{"tape_out"};

  std::array<std::uint8_t, kRomSize> rom_{};
  std::array<std::uint8_t, apple1::Terminal::kFontSize> font_{};
  std::vector<std::uint8_t> ram_;       // from &0000
  std::vector<std::uint8_t> basic_ram_; // at &E000
  std::vector<std::uint8_t> basic_;     // what is there when the power comes on, or nothing
  std::array<std::uint32_t, static_cast<std::size_t>(kVisibleDots) * kVisibleLines> framebuffer_{};
  std::uint32_t ink_ = 0xFFFFFFFFu;

  bool running_ = false;          // the CPU has been reset since the power came on
  bool board_reset_held_ = false; // the keyboard's RESET
  bool autostart_ = true;
  bool accelerate_ = true;
  bool interface_fitted_ = true;
  int terminal_cycle_ = 0; // when in this frame the terminal can take a character
  devices::Apple1Program program_;

  M6502Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain basic_domain_{"RAM at E000", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
  ByteSpanDomain screen_domain_{"Terminal", std::span<std::uint8_t>{}};
};

std::uint8_t Link::read(std::uint16_t address) { return machine.read(address); }
void Link::write(std::uint16_t address, std::uint8_t value) { machine.write(address, value); }

class Apple1Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    auto presets = model_presets(sync_schema(), "model", "");
    presets.push_back({"apple1-1976",
                       "Apple 1 as sold (8K)",
                       "The board with 8K of RAM and the cassette interface, which waits for CLEAR SCREEN and RESET.",
                       {{"model", std::string("apple1")}, {"ram", std::string("8")}, {"basic", false}, {"autostart", false}}});
    return presets;
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"apple1",
                                "",
                                "Apple 1",
                                "Apple 1",
                                "Vitrine contributors",
                                "Apple's first computer, a bare board of 1976: a 6502 with a monitor in 256 bytes, a "
                                "terminal that writes 60 characters a second, and BASIC from a cassette.",
                                "Apple",
                                1976};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "MOS 6502, 1.023 MHz", "discrete logic with a Signetics 2513, 40x24 text", "", "4K to 52K",
         "cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "Apple made one.", "apple1", {{"apple1", "Apple 1"}});
      schema.add_enum("ram", "Memory",
                      "The board holds 4K or 8K; with 8K, the second half goes to E000, where BASIC is loaded. Cards "
                      "gave it more, which most programs of today need.",
                      "52", {{"4", "4K"}, {"8", "8K (4K, and 4K at E000)"}, {"52", "52K (48K, and 4K at E000)"}});
      schema.add_bool("aci", "Cassette interface", "Apple's card for a cassette recorder.", true);
      schema.add_bool("basic", "BASIC already loaded",
                      "BASIC is in the memory at E000 from the start, as after loading its cassette, when its file is "
                      "found. Off, it has to be loaded first, as on the real one.",
                      true);
      schema.add_bool("autostart", "Start by itself",
                      "The real one shows signs at random when it is switched on, until CLEAR SCREEN and then RESET are "
                      "pressed. On, that is done for you.",
                      true);
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "The loader's waiting loop is cut short while a tape plays; the memory loaded is identical. Off, "
                      "a tape loads in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_enum("colour", "Screen", "The colour of the monitor's phosphor.", "white",
                      {{"white", "White"}, {"green", "Green"}, {"amber", "Amber"}});
      schema.add_int("tape_volume", "Tape output volume",
                     "The signal sent to the cassette recorder: the only sound there is.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"apple1.a1",
         "Apple 1 monitor PROM A1 (low halves)",
         true,
         {{"9deee2d39903209b20c3fc6b58e16372f8efece1", 256, "apple-a1.a1"}}},
        {"apple1.a2",
         "Apple 1 monitor PROM A2 (high halves)",
         true,
         {{"b6468b72295b7d8ac288d104d252f24de1f1d611", 256, "apple-a2.a2"}}},
        {"apple1.s2513",
         "Apple 1 character generator (Signetics 2513)",
         true,
         {{"b18aae0a2d4f92f5a7e22640719bbc4652f3f4ee", 512, "s2513.d2"}}},
        {"apple1.a3",
         "Apple 1 cassette interface PROM A3 (high halves)",
         true,
         {{"71906932727ef70952ef6afe6b08708df15cd67d", 256, "apple-a3.3"}}},
        {"apple1.a4",
         "Apple 1 cassette interface PROM A4 (low halves)",
         true,
         {{"851f3bd6863859a1a6909179a5e5bf744b3d807e", 256, "apple-a4.4"}}},
        {"apple1.basic",
         "Apple 1 BASIC, as its cassette A1T001X leaves it at E000",
         false,
         {{"04269c1c66e7d5b4aa5035462c6e612bf2ae9b91", 4096, "basic.bin"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return apple1::Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Apple1>(params);
  }
};

} // namespace

const emu::CoreFactory& apple1_factory() {
  static const Apple1Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
