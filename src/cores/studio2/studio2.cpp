// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// RCA's Studio II of 1977, a console with a CDP1802, five games of its own and two keypads in its case; Toshiba's
// Visicom COM-100, which has it in colour; and the PAL console with a CDP1864 that Soundic made for Victory, Hanimex,
// Mustang and others.
//
//              Studio II             Visicom COM-100              MPT-02
//   0000       ROM, 1K               ROM, 2K, with the games      ROM, 1K
//   0400       games or cartridge                                 games or cartridge
//   0800       RAM, 512 bytes        cartridge, 2K                RAM, 512 bytes
//   0B00                                                          colours, 64 bytes
//   0C00       cartridge's second                                 the last game, or the cartridge's second
//   1000                             RAM, 256 bytes, and the
//                                    picture at 1100 and 1300
//
// The Studio II decodes little: its RAM answers wherever A9 is low and no ROM is.
//
//   INP 1  display on (OUT 1 too)            EF1  the video chip's EFX
//   INP 4  display off (CDP1864)             EF3  the key looked at is down on the left keypad
//   OUT 1  the next background (CDP1864)     EF4  on the right one
//   OUT 2  the key to look at                Q    tone
//   OUT 4  the CDP1864's tone
//
// The wiring is documented by MAME's driver (src/mame/rca/studio2.cpp, BSD-3-Clause, Curt Coder). See docs/studio2.md.

#include "cores/studio2/studio2.h"

#include "cores/shared/cosmac_machine.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/pixie_screen.h"
#include "cores/studio2/buzzer.h"
#include "cores/studio2/cartridge.h"
#include "devices/sound/cdp1863/cdp1863.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/cdp1861/cdp1862.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using studio2::Buzzer;
using studio2::Cartridge;
using studio2::Socket;

constexpr int kLineClocks = devices::Cdp1861::kCyclesPerLine * devices::Cdp1861::kDotsPerCycle;
constexpr std::size_t kKilobyte = 1024;

enum class Model : std::uint8_t { Studio2, Visicom, Mpt02 };

struct ModelFacts {
  Model model;
  const char* id;
  const char* name;
  int clock_hz;
  devices::Cdp1861Timing timing;
  PixieScreen::Window window;
  Socket socket;
};
constexpr std::array<ModelFacts, 3> kModels = {{
    // an oscillator of gates, not a crystal
    {Model::Studio2, "studio2", "RCA Studio II", 1'760'000, devices::kCdp1861Timing, PixieScreen::kNtsc, Socket::Rca},
    // half of 3.579545 MHz, but one was measured at 15.8387 kHz a line and 60.4533 Hz a picture, which is one clock in
    // 113
    // less: something holds the CPU for it
    {Model::Visicom, "visicom", "Toshiba Visicom COM-100", 1'773'934, devices::kCdp1861Timing, PixieScreen::kNtsc,
     Socket::Toshiba},
    {Model::Mpt02, "mpt02", "Soundic MPT-02", 1'750'000, devices::kCdp1864Timing, PixieScreen::kPal, Socket::Rca},
}};

const ModelFacts& facts_of(const SettingsValues& sync) {
  const std::string id = std::string(sync.get_string("model"));
  for (const ModelFacts& facts : kModels) {
    if (id == facts.id) {
      return facts;
    }
  }
  throw std::runtime_error("Studio II: no such model: " + id);
}

struct RomPart {
  Model model;
  const char* id;
  std::size_t address;
  std::size_t size;
};
constexpr std::array<RomPart, 8> kRoms = {{{Model::Studio2, "studio2.ic11", 0x0000, 0x200},
                                           {Model::Studio2, "studio2.ic12", 0x0200, 0x200},
                                           {Model::Studio2, "studio2.ic13", 0x0400, 0x200},
                                           {Model::Studio2, "studio2.ic14", 0x0600, 0x200},
                                           {Model::Visicom, "visicom.rom", 0x0000, 0x800},
                                           {Model::Mpt02, "mpt02.ic13", 0x0000, 0x400},
                                           {Model::Mpt02, "mpt02.ic14", 0x0400, 0x400},
                                           {Model::Mpt02, "mpt02.ic12", 0x0C00, 0x400}}};

// The Visicom's four colours, as MAME has them, and the black round a picture that is off.
constexpr std::uint8_t kPaper = 4;
constexpr std::array<std::uint32_t, 16> kVisicomPalette = {0xFF000000, 0xFFAFDFE4, 0xFFB9C42F, 0xFFEF454A, 0xFF004000};

// The CDP1864's tone: the clock by 8, by 4, by the latch plus one, and by 2.
constexpr int kTonePrescaler = 32;
constexpr std::uint8_t kToneReset = 0x35;
// What the Visicom's Q sounds: a guess, MAME's.
constexpr int kVisicomToneHz = 300;

// Two keypads. The games steer with 2, 4, 6 and 8, and most fire with 5 or 0, so a gamepad has those where the thumbs
// are.
constexpr int kLeftLine = 0;
constexpr int kRightLine = 1;
std::vector<MatrixRow> pad_rows() {
  struct Cap {
    const char* left;
    const char* right;
    const char* label;
    int code;
    const char* left_host;
    const char* right_host;
  };
  static constexpr std::array<std::array<Cap, 3>, 4> kCaps = {{
      {{{"P1 1", "P2 1", "1", 1, "1, Pad1 X", "Keypad 7, Pad2 X"},
        {"P1 2", "P2 2", "2", 2, "2, Pad1 Up, Pad1 LStickUp", "Keypad 8, Pad2 Up, Pad2 LStickUp"},
        {"P1 3", "P2 3", "3", 3, "3, Pad1 Y", "Keypad 9, Pad2 Y"}}},
      {{{"P1 4", "P2 4", "4", 4, "Q, Pad1 Left, Pad1 LStickLeft", "Keypad 4, Pad2 Left, Pad2 LStickLeft"},
        {"P1 5", "P2 5", "5", 5, "W, Pad1 A", "Keypad 5, Pad2 A"},
        {"P1 6", "P2 6", "6", 6, "E, Pad1 Right, Pad1 LStickRight", "Keypad 6, Pad2 Right, Pad2 LStickRight"}}},
      {{{"P1 7", "P2 7", "7", 7, "A, Pad1 LB", "Keypad 1, Pad2 LB"},
        {"P1 8", "P2 8", "8", 8, "S, Pad1 Down, Pad1 LStickDown", "Keypad 2, Pad2 Down, Pad2 LStickDown"},
        {"P1 9", "P2 9", "9", 9, "D, Pad1 RB", "Keypad 3, Pad2 RB"}}},
      {{{"", "", "", -1, "", ""}, {"P1 0", "P2 0", "0", 0, "X, Pad1 B", "Keypad 0, Pad2 B"}, {"", "", "", -1, "", ""}}},
  }};
  std::vector<MatrixRow> rows;
  for (const auto& caps : kCaps) {
    MatrixRow row;
    for (const bool right : {false, true}) {
      for (const Cap& cap : caps) {
        MatrixKey key;
        key.control = right ? cap.right : cap.left;
        key.label = cap.label;
        key.line = cap.code < 0 ? -1 : right ? kRightLine : kLeftLine;
        key.bit = std::max(cap.code, 0);
        key.host = right ? cap.right_host : cap.left_host;
        row.keys.push_back(key);
      }
      if (!right) {
        MatrixKey gap;
        gap.width = 2.0f;
        row.keys.push_back(gap);
      }
    }
    rows.push_back(std::move(row));
  }
  return rows;
}

class Studio2 final : public CosmacMachine<Studio2>, private OnScreenKeyboard {
public:
  explicit Studio2(const CoreCreateParams& params) : Studio2(params, facts_of(params.sync_settings)) {}

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    keypads_.sample(input);
    begin_frame(input);
    const bool clear = input.pressed(clear_button_);
    if (clear && !clear_held_) {
      reset_line();
    }
    clear_held_ = clear;
    cpu_.set_mode(clear || reset_held_ ? devices::Cdp1802Mode::Reset : devices::Cdp1802Mode::Run);
    run_cpu();
    if (facts_.model != Model::Studio2) {
      tone_.end_frame(synth_, static_cast<std::uint32_t>(frame_cycles_));
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return screen_.view(); }

  void put_settings(const SettingsValues& settings) override {
    constexpr int kTonePerPercent = 100;
    constexpr int kBuzzerPerPercent = 220; // only its edges are heard
    volume_ = static_cast<int>(settings.get_int("volume")) * kBuzzerPerPercent;
    tone_.set_amplitude(static_cast<int>(settings.get_int("volume")) * kTonePerPercent);
  }

  void sync_state(StateArchive& archive) override {
    sync_common(archive);
    archive.section("studio2", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("key_latch", key_latch_);
      archive.sync("clear_held", clear_held_);
      screen_.chip().sync_state(archive);
      colours_.sync_state(archive);
      buzzer_.sync_state(archive);
      tone_.sync_state(archive);
      cartridge_slot_.sync_state(archive);
    });
  }

  // ---- what CosmacMachine calls ----
  static constexpr int kTapeFlag = 1; // which nothing is on

  void bus_cycle(devices::Cdp1802State state) {
    screen_.machine_cycle(state);
    if (facts_.model == Model::Studio2) {
      buzzer_.step(synth_, sound_time(), volume_);
    }
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (cartridge_.answers(address)) {
      return cartridge_.read(address);
    }
    if (is_rom(address)) {
      return rom_[address];
    }
    const std::uint8_t* cell = ram_cell(address);
    return cell != nullptr ? *cell : 0xFF;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (cartridge_.answers(address) || is_rom(address)) {
      return;
    }
    if (const std::uint8_t* cell = ram_cell(address); cell != nullptr) {
      ram_[static_cast<std::size_t>(cell - ram_.data())] = value;
    }
  }
  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) const { return peek(address); }
  void write_memory(std::uint16_t address, std::uint8_t value) { poke(address, value); }

  std::uint8_t read_port(int port) {
    if (port == 1) {
      screen_.chip().display_on();
    } else if (port == 4 && facts_.model == Model::Mpt02) {
      screen_.chip().display_off();
    }
    return 0xFF;
  }
  void write_port(int port, std::uint8_t value) {
    const bool colour_chip = facts_.model == Model::Mpt02;
    switch (port) {
    case 1:
      if (colour_chip) {
        colours_.step_background();
        screen_.chip().set_background(colours_.background());
      } else {
        screen_.chip().display_on();
      }
      break;
    case 2:
      key_latch_ = value & 0x0F;
      break;
    case 4:
      if (colour_chip) {
        tone_.run_until(synth_, sound_time());
        tone_.set_latch(value);
      }
      break;
    default:
      break;
    }
  }

  [[nodiscard]] std::uint8_t dma_in() const { return 0xFF; }
  void dma_out(std::uint8_t value) {
    const std::uint16_t address = cpu_.R[0];
    devices::Cdp1861& chip = screen_.chip();
    switch (facts_.model) {
    case Model::Studio2:
      chip.dma(value);
      break;
    case Model::Visicom: {
      // two bits a dot, whatever page the program points at
      const std::uint8_t low = ram_[kFirstPlane + (address & 0xFF)];
      const std::uint8_t high = ram_[kSecondPlane + (address & 0xFF)];
      chip.dma(low, 1);
      chip.dma(high, 2);
      chip.dma(low & high, 3);
      break;
    }
    case Model::Mpt02: {
      // a colour for every eight dots of four lines
      const std::uint8_t colour = ram_[kColours + (((address & 0xE0) >> 2) | (address & 0x07))];
      chip.dma(value, colours_.dot((colour & 1) != 0, (colour & 4) != 0, (colour & 2) != 0));
      break;
    }
    }
  }
  [[nodiscard]] bool dma_in_request() const { return false; }
  [[nodiscard]] bool dma_out_request() { return screen_.chip().dma_request(); }
  [[nodiscard]] bool interrupt_request() { return screen_.chip().interrupt_request(); }

  [[nodiscard]] bool read_flag(int line) {
    switch (line) {
    case 0:
      return screen_.chip().efx();
    case kTapeFlag:
      return false;
    default:
      polled_ = true;
      return ((keypads_.line(line == 2 ? kLeftLine : kRightLine) >> key_latch_) & 1) != 0;
    }
  }

  void q_changed(bool level) {
    if (facts_.model == Model::Studio2) {
      buzzer_.set_q(level);
      return;
    }
    tone_.run_until(synth_, sound_time());
    tone_.set_output_enabled(level);
    if (!level && facts_.model == Model::Mpt02) {
      tone_.set_latch(kToneReset);
    }
  }

private:
  // Where in ram_ what is.
  static constexpr std::size_t kFirstPlane = 0x100; // the Visicom's, at 1100
  static constexpr std::size_t kSecondPlane = 0x300;
  static constexpr std::size_t kColours = 0x200; // the MPT-02's, at 0B00
  static constexpr std::size_t kColourCells = 64;

  Studio2(const CoreCreateParams& params, const ModelFacts& facts)
      : CosmacMachine(*this, facts.name, facts.clock_hz, facts.timing.lines * kLineClocks, {}, no_tapes), facts_(facts),
        keypads_(controller_, pad_rows()), screen_(facts.timing, facts.window), tone_("tone", facts.clock_hz),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"bin", "rom", "st2"}, false},
            [this](std::span<const std::uint8_t> image, const std::string&) { Cartridge::check(image, facts_.socket); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              cartridge_.insert(image, facts_.socket);
              if (!restored) {
                reset_line();
              }
            }) {
    accelerate_ = false;
    load_firmware(params);
    clear_button_ = controller_.add_button("Clear", "Console");
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    if (facts_.model == Model::Visicom) {
      screen_.set_palette(kVisicomPalette);
    }

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  static std::vector<devices::TapeBlock> no_tapes(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
    throw devices::TapeFormatError("The Studio II takes no tapes.");
  }

  void load_firmware(const CoreCreateParams& params) {
    rom_.fill(0xFF);
    for (const RomPart& part : kRoms) {
      if (part.model != facts_.model) {
        continue;
      }
      const auto data = params.firmware ? params.firmware(part.id) : std::nullopt;
      if (!data || data->size() != part.size) {
        throw std::runtime_error(std::string("The ") + facts_.name + " needs its firmware (" + part.id +
                                 "): see the firmware manager.");
      }
      std::copy(data->begin(), data->end(), rom_.begin() + static_cast<std::ptrdiff_t>(part.address));
    }
  }

  // ---- memory ----
  [[nodiscard]] bool is_rom(std::uint16_t address) const {
    return address < 2 * kKilobyte || (facts_.model == Model::Mpt02 && address >= 0x0C00 && address < 0x1000);
  }
  // Null where there is none. Only for addresses that no ROM has.
  [[nodiscard]] const std::uint8_t* ram_cell(std::uint16_t address) const {
    switch (facts_.model) {
    case Model::Studio2:
      return (address & 0x0200) == 0 ? &ram_[address & 0x01FF] : nullptr;
    case Model::Visicom:
      return address >= 0x1000 && address < 0x1400 && (address & 0x0300) != 0x0200 ? &ram_[address & 0x03FF] : nullptr;
    case Model::Mpt02:
      if (address >= 0x0800 && address < 0x0A00) {
        return &ram_[address & 0x01FF];
      }
      return address >= 0x0B00 && address < 0x0B00 + kColourCells ? &ram_[kColours + (address & (kColourCells - 1))]
                                                                  : nullptr;
    }
    return nullptr;
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    key_latch_ = 0;
    cpu_.power_on();
    reset_line();
  }
  void reset_line() override {
    colours_.reset();
    colours_.enable_colour(); // the pin that turns it on is tied
    screen_.chip().reset();
    screen_.chip().set_background(facts_.model == Model::Mpt02     ? colours_.background()
                                  : facts_.model == Model::Visicom ? kPaper
                                                                   : devices::Cdp1861::kBlack);
    cpu_.set_mode(devices::Cdp1802Mode::Reset);
    q_changed(false);
    if (facts_.model == Model::Visicom) {
      constexpr int kPrescaler = 8;
      tone_.set_clock(kVisicomToneHz * kPrescaler * 2, kPrescaler);
    } else if (facts_.model == Model::Mpt02) {
      tone_.set_clock(facts_.clock_hz, kTonePrescaler);
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keypads_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"studio2"}; }

  const ModelFacts& facts_;
  std::array<std::uint8_t, 0x1000> rom_{};
  std::array<std::uint8_t, 0x400> ram_{};
  MatrixKeyboard keypads_;
  std::size_t clear_button_ = 0;
  PixieScreen screen_;
  devices::Cdp1862 colours_; // the CDP1864's
  Buzzer buzzer_;            // the Studio II's
  devices::Cdp1863 tone_;    // the others'
  Cartridge cartridge_;
  ImageSlot cartridge_slot_;

  std::uint8_t key_latch_ = 0;
  bool clear_held_ = false;
  int volume_ = 0;

  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain rom_domain_{"ROM", std::span(rom_), false};
};

class Studio2Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"studio2",
                                "",
                                "Studio II",
                                "RCA Studio II",
                                "Vitrine contributors",
                                "RCA's console of 1977, with two keypads and five games in its case, and the ones in "
                                "colour that Toshiba and Soundic made from it.",
                                "RCA and others",
                                1977};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {{"studio2", "RCA CDP1802, 1.76 MHz",
                                             "RCA CDP1861, 64x32 dots, black and white",
                                             "one tone (555 timer), own loudspeaker", "512 bytes", "cartridge"},
                                            {"visicom", "RCA CDP1802, 1.79 MHz", "RCA CDP1861, 64x32 dots, 4 colours",
                                             "one tone", "768 bytes", "cartridge"},
                                            {"mpt02", "RCA CDP1802, 1.75 MHz", "RCA CDP1864, 64x32 dots, 8 colours",
                                             "one tone (CDP1864)", "512 bytes, 64 for colours", "cartridge"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum(
          "model", "Model",
          "The console. The MPT-02 was sold under many names, among them Hanimex, Mustang 9016, Sheen M1200 "
          "and Conic M-1200. It takes the Studio II's cartridges; the Visicom has its own.",
          "studio2",
          {{"studio2", "RCA Studio II"}, {"visicom", "Toshiba Visicom COM-100"}, {"mpt02", "Soundic Victory MPT-02"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The console's loudspeaker, or the television's.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"studio2.ic11",
         "Studio II ROM 1 (84932)",
         true,
         {{"4b6d21cde59712ecb5941ff63d8eb161420b0aac", 0x200, "84932"}}},
        {"studio2.ic12",
         "Studio II ROM 2 (84933)",
         true,
         {{"023517f67af61790e6916b6c4dbe2d9dc07ae3ff", 0x200, "84933"}}},
        {"studio2.ic13",
         "Studio II ROM 3 (85456), games",
         true,
         {{"d489f41f1125c76cc8ed9defa82a877ae014ef21", 0x200, "85456"}}},
        {"studio2.ic14",
         "Studio II ROM 4 (85457), games",
         true,
         {{"085832f29e0d2a387c75463d66c54fb6c1e9e72c", 0x200, "85457"}}},
        {"visicom.rom",
         "Visicom COM-100 ROM",
         false,
         {{"a0a8be23f70621a2bd8010b1134e8a0019075bf1", 0x800, "Visicom COM-100"}}},
        {"mpt02.ic13", "MPT-02 ROM 1 (86676)", false, {{"e1881ab4d67a5d735dd2c8d7e924e41df6f2aeec", 0x400, "86676"}}},
        {"mpt02.ic14",
         "MPT-02 ROM 2 (86677B), games",
         false,
         {{"37e02089d611db10bad070d89c8801de41521189", 0x400, "86677B"}}},
        {"mpt02.ic12",
         "MPT-02 ROM 3 (87201), games",
         false,
         {{"b67612d98231485fce55d604915abd19b6d64eac", 0x400, "87201"}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto out = MatrixKeyboard::bindings(pad_rows());
    out["Clear"] = "Return, Pad1 Start, Pad2 Start";
    return out;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Studio2>(params);
  }
};

} // namespace

const emu::CoreFactory& studio2_factory() {
  static const Studio2Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
