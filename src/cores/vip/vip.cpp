// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The RCA COSMAC VIP (VP-711, 1977) and its cheaper VP-111: a CDP1802, a CDP1861 that shows memory through the CPU's
// DMA, a keypad of sixteen keys, a tone, and 512 bytes of ROM. It is the machine CHIP-8 was written for.
//
//   0000-0FFF  RAM, or 32K of it from 0000 to 7FFF; nothing where there is none
//   8000-FFFF  the ROM, over and over
//
// After a reset the ROM answers at every address until the program uses a port with N2 high (OUT 4).
//
//   INP 1  display on            EF1  the CDP1861's EFX
//   OUT 1  display off           EF2  cassette in
//   OUT 2  the key to look at    EF3  that key is down
//   Q      tone, and cassette out
//
// The boards RCA sold for it, each on or off in the settings:
//   VP-590  colour: a bit each of red, blue and green for every 8x4 dots, or every byte; OUT 5 steps the background;
//           and sockets for two more keypads, read with the same latch on EF3 and EF4
//   VP-595  a tone of 256 pitches, set by OUT 3
//   VP-550  two tones with volumes and octaves, and an interrupt 50 times a second to play from
//   VP-700  Tiny BASIC in ROM at 0000, with the VP-601 keyboard on INP 3 and EF4
//
// The wiring is documented by RCA's VIP Instruction Manual (VIP-311) and the boards' own, and by MAME's VIP driver
// (src/mame/rca/vip.cpp and src/devices/bus/vip, BSD-3-Clause, Curt Coder). See docs/vip.md.

#include "cores/vip/vip.h"

#include "cores/shared/ascii_keyboard.h"
#include "cores/shared/cosmac_machine.h"
#include "cores/shared/cosmac_programs.h"
#include "cores/shared/pixie_screen.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/cdp1863/cdp1863.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/cdp1861/cdp1862.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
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

constexpr int kClockHz = 1'760'640; // half of a 3.52128 MHz crystal
constexpr int kFrameClocks = 262 * 14 * 8;

constexpr std::size_t kRomSize = 512;
constexpr std::size_t kBasicSize = 4096;
constexpr std::uint16_t kRomSelect = 0x8000;
constexpr std::uint16_t kBoardMask = 0x0FFF; // the board's own memory decodes twelve lines

constexpr int kPadLine = 0;
constexpr int kSecondPadLine = 1;
constexpr int kAsciiLine = 2;

// The speaker's 555 timer: 470 ohm, 1 megohm and 470 pF.
constexpr int kToneHz = 1531;
constexpr int kTonePrescaler = 8;
// The VP-595's crystal.
constexpr int kSimpleSoundHz = 440'560;
constexpr std::uint8_t kSimpleSoundReset = 0x80;

enum class Sound : std::uint8_t { Speaker, Simple, Super };
enum class Keyboard : std::uint8_t { None, SecondPad, Ascii };

// The keypad as it is on the board, with the operating system's names for four of the keys.
std::vector<MatrixRow> pad_rows(bool second) {
  struct Cap {
    const char* control;
    const char* second;
    const char* label;
    const char* command;
    int code;
    const char* host;
  };
  static constexpr std::array<std::array<Cap, 4>, 4> kCaps = {{
      {{{"Pad 1", "P2 Pad 1", "1", "", 0x1, "1"},
        {"Pad 2", "P2 Pad 2", "2", "", 0x2, "2"},
        {"Pad 3", "P2 Pad 3", "3", "", 0x3, "3"},
        {"Pad C", "P2 Pad C", "C", "", 0xC, "4"}}},
      {{{"Pad 4", "P2 Pad 4", "4", "", 0x4, "Q"},
        {"Pad 5", "P2 Pad 5", "5", "", 0x5, "W"},
        {"Pad 6", "P2 Pad 6", "6", "", 0x6, "E"},
        {"Pad D", "P2 Pad D", "D", "", 0xD, "R"}}},
      {{{"Pad 7", "P2 Pad 7", "7", "", 0x7, "A"},
        {"Pad 8", "P2 Pad 8", "8", "", 0x8, "S"},
        {"Pad 9", "P2 Pad 9", "9", "", 0x9, "D"},
        {"Pad E", "P2 Pad E", "E", "", 0xE, "F"}}},
      {{{"Pad A", "P2 Pad A", "A", "MR", 0xA, "Z"},
        {"Pad 0", "P2 Pad 0", "0", "MW", 0x0, "X"},
        {"Pad B", "P2 Pad B", "B", "TR", 0xB, "C"},
        {"Pad F", "P2 Pad F", "F", "TW", 0xF, "V"}}},
  }};
  std::vector<MatrixRow> rows;
  for (const auto& caps : kCaps) {
    MatrixRow row;
    for (const Cap& cap : caps) {
      MatrixKey key;
      key.control = second ? cap.second : cap.control;
      key.label = cap.label;
      key.shifted = second ? "" : cap.command;
      key.line = second ? kSecondPadLine : kPadLine;
      key.bit = cap.code;
      key.host = second ? "" : cap.host;
      row.keys.push_back(key);
    }
    rows.push_back(std::move(row));
  }
  return rows;
}

std::vector<MatrixRow> keyboard_rows(Keyboard keyboard) {
  std::vector<MatrixRow> rows = pad_rows(false);
  if (keyboard == Keyboard::SecondPad) {
    const std::vector<MatrixRow> second = pad_rows(true);
    for (std::size_t index = 0; index < rows.size(); ++index) {
      MatrixKey gap;
      gap.width = 1.5f;
      rows[index].keys.push_back(gap);
      rows[index].keys.insert(rows[index].keys.end(), second[index].keys.begin(), second[index].keys.end());
    }
  } else if (keyboard == Keyboard::Ascii) {
    constexpr float kPadIndent = 5.5f; // the keypad is another unit, drawn above the keyboard's middle
    for (MatrixRow& row : rows) {
      row.indent = kPadIndent;
    }
    const std::vector<MatrixRow> ascii = AsciiKeyboard::rows(kAsciiLine);
    rows.insert(rows.end(), ascii.begin(), ascii.end());
  }
  return rows;
}

class Vip final : public CosmacMachine<Vip>, private OnScreenKeyboard {
public:
  explicit Vip(const CoreCreateParams& params)
      : CosmacMachine(*this, "COSMAC VIP", kClockHz, kFrameClocks, {}, no_other_tapes),
        ram_(ram_size(params.sync_settings)), expansion_(has_expansion(params.sync_settings)),
        colour_board_(expansion_ && params.sync_settings.get_bool("colour")),
        basic_board_(expansion_ && params.sync_settings.get_bool("basic")),
        sound_board_(expansion_ ? sound_of(params.sync_settings.get_string("sound")) : Sound::Speaker),
        keyboard_type_(keyboard_of(params.sync_settings)), keyboard_(controller_, keyboard_rows(keyboard_type_)) {
    accelerate_ = params.sync_settings.get_bool("accelerate");
    if (keyboard_type_ == Keyboard::Ascii) {
      ascii_ = std::make_unique<AsciiKeyboard>(keyboard_, kAsciiLine);
    }
    load_firmware(params);
    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));
    bay_.attach(program_slot_);

    ram_domain_.rebind(ram_);
    add_domain(ram_domain_);
    add_domain(bus_);
    if (colour_board_) {
      add_domain(colour_domain_);
    }
    add_domain(rom_domain_);
    offer_common();
    offer<OnScreenKeyboard>(*this);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    keyboard_.sample(input);
    begin_frame(input);
    cassette_.sample(input);
    if (ascii_) {
      ascii_->sample();
    }
    // The RUN switch is down while Reset is held.
    cpu_.set_mode(reset_held_ ? devices::Cdp1802Mode::Reset : devices::Cdp1802Mode::Run);
    run_cpu();
    start_key_frames_ = std::max(start_key_frames_ - 1, 0);
    for (devices::Cdp1863& tone : tones_) {
      tone.end_frame(synth_, static_cast<std::uint32_t>(kFrameClocks));
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return screen_.view(); }

  void put_settings(const SettingsValues& settings) override {
    volume_ = static_cast<int>(settings.get_int("volume"));
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
    const bool stereo = sound_board_ == Sound::Super && settings.get_bool("stereo");
    tones_[0].set_gain(100, stereo ? 0 : 100);
    tones_[1].set_gain(stereo ? 0 : 100, 100);
    set_volumes();
  }

  void sync_state(StateArchive& archive) override {
    sync_common(archive);
    archive.section("vip", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("colour_ram", std::span(colour_ram_));
      archive.sync("starting", starting_);
      archive.sync("start_key_frames", start_key_frames_);
      archive.sync("key_latch", key_latch_);
      archive.sync("fine_colour", fine_colour_);
      archive.sync_array("channel_volumes", std::span(channel_volumes_));
      archive.sync("music_interrupts", music_interrupts_);
      archive.sync("music_interrupt", music_interrupt_);
      archive.sync("next_music_tick", next_music_tick_);
      screen_.chip().sync_state(archive);
      colours_.sync_state(archive);
      for (devices::Cdp1863& tone : tones_) {
        tone.sync_state(archive);
      }
      tape_sound_.sync_state(archive);
      if (ascii_) {
        ascii_->sync_state(archive);
      }
      program_slot_.sync_state(archive);
    });
    if (archive.is_reading()) {
      set_volumes();
    }
  }

  // ---- what CosmacMachine calls ----
  static constexpr int kTapeFlag = 1;

  void bus_cycle(devices::Cdp1802State state) {
    screen_.machine_cycle(state);
    if (state == devices::Cdp1802State::Interrupt) {
      music_interrupt_ = false;
    }
    if (sound_board_ == Sound::Super && clock_ >= next_music_tick_) {
      constexpr int kMusicHz = 50; // the VP-550's own timer
      next_music_tick_ += kClockHz / kMusicHz;
      music_interrupt_ = music_interrupt_ || music_interrupts_;
    }
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (starting_ || (address & kRomSelect) != 0) {
      return rom_[address % kRomSize];
    }
    if (basic_board_ && address < kBasicSize) {
      return basic_[address];
    }
    const std::size_t at = ram_address(address);
    return at < ram_.size() ? ram_[at] : 0xFF;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (starting_ || (address & kRomSelect) != 0 || (basic_board_ && address < kBasicSize)) {
      return;
    }
    const std::size_t at = ram_address(address);
    if (at < ram_.size()) {
      ram_[at] = value;
    }
  }
  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) const { return peek(address); }
  void write_memory(std::uint16_t address, std::uint8_t value) {
    constexpr std::uint16_t kColourBlock = 0xE000;
    constexpr std::uint16_t kColourBase = 0xC000;
    constexpr std::uint16_t kFineColour = 0x1000;
    if (colour_board_ && (address & kColourBlock) == kColourBase) {
      fine_colour_ = (address & kFineColour) != 0;
      colour_ram_[colour_address(address)] = value;
      colours_.enable_colour();
    }
    if (sound_board_ == Sound::Super && (address & kRomSelect) != 0) {
      write_super_sound(address, value);
    }
    poke(address, value);
  }

  std::uint8_t read_port(int port) {
    end_start_up(port);
    if (port == 1) {
      screen_.chip().display_on();
    } else if (port == 3 && ascii_) {
      return ascii_->read();
    }
    return 0xFF;
  }
  void write_port(int port, std::uint8_t value) {
    end_start_up(port);
    switch (port) {
    case 1:
      screen_.chip().display_off();
      break;
    case 2:
      key_latch_ = value & 0x0F;
      break;
    case 3:
      if (sound_board_ == Sound::Simple) {
        tones_[0].run_until(synth_, sound_time());
        tones_[0].set_latch(value == 0 ? kSimpleSoundReset : value);
      }
      break;
    case 5:
      if (colour_board_) {
        colours_.step_background();
        screen_.chip().set_background(colours_.background());
      }
      break;
    default:
      break;
    }
  }

  [[nodiscard]] std::uint8_t dma_in() const { return 0xFF; }
  void dma_out(std::uint8_t value) {
    if (!colour_board_) {
      screen_.chip().dma(value);
      return;
    }
    const std::uint8_t colour = colour_ram_[colour_address(cpu_.R[0])];
    screen_.chip().dma(value, colours_.dot((colour & 1) != 0, (colour & 4) != 0, (colour & 2) != 0));
  }
  [[nodiscard]] bool dma_in_request() const { return false; }
  [[nodiscard]] bool dma_out_request() { return screen_.chip().dma_request(); }
  [[nodiscard]] bool interrupt_request() { return screen_.chip().interrupt_request() || music_interrupt_; }

  [[nodiscard]] bool read_flag(int line) {
    switch (line) {
    case 0:
      return screen_.chip().efx();
    case kTapeFlag:
      return tape_low();
    case 2:
      polled_ = true;
      return ((keyboard_.line(kPadLine) >> key_latch_) & 1) != 0 ||
             (start_key_frames_ > 0 && key_latch_ == kOperatingSystemKey);
    default:
      polled_ = true;
      if (ascii_) {
        return ascii_->ready();
      }
      return ((keyboard_.line(kSecondPadLine) >> key_latch_) & 1) != 0;
    }
  }

  void q_changed(bool level) {
    cassette_.output(level);
    tape_sound_.set_level(synth_, sound_time(), level);
    for (devices::Cdp1863& tone : tones_) {
      tone.run_until(synth_, sound_time());
      tone.set_output_enabled(level);
    }
  }

private:
  static constexpr int kChannels = 2;
  static constexpr int kFullVolume = 15;
  static constexpr int kStartKeyFrames = 10;
  static constexpr std::uint8_t kOperatingSystemKey = 0xC;

  static std::vector<devices::TapeBlock> no_other_tapes(std::span<const std::uint8_t> /*image*/,
                                                        std::string_view /*name*/) {
    throw devices::TapeFormatError("The VIP takes tapes as WAV or CSW recordings.");
  }
  static bool has_expansion(const SettingsValues& sync) { return sync.get_string("model") == "vp-711"; }
  static std::size_t ram_size(const SettingsValues& sync) {
    constexpr std::size_t kKilobyte = 1024;
    const std::string size = std::string(sync.get_string("ram"));
    if (size == "32") {
      return has_expansion(sync) ? 32 * kKilobyte : 4 * kKilobyte;
    }
    return (size == "1" ? 1 : size == "2" ? 2 : 4) * kKilobyte;
  }
  static Sound sound_of(std::string_view name) {
    return name == "vp-595" ? Sound::Simple : name == "vp-550" ? Sound::Super : Sound::Speaker;
  }
  static Keyboard keyboard_of(const SettingsValues& sync) {
    if (!has_expansion(sync)) {
      return Keyboard::None;
    }
    if (sync.get_bool("basic")) {
      return Keyboard::Ascii; // the board is no use without it
    }
    const std::string name = std::string(sync.get_string("keyboard"));
    return name == "keypad" ? Keyboard::SecondPad : name == "ascii" ? Keyboard::Ascii : Keyboard::None;
  }

  void load_firmware(const CoreCreateParams& params) {
    const auto load = [&](const char* id) { return params.firmware ? params.firmware(id) : std::nullopt; };
    const auto rom = load("vip.rom");
    if (!rom || rom->size() != rom_.size()) {
      throw std::runtime_error("The COSMAC VIP needs its firmware (vip.rom): see the firmware manager.");
    }
    std::copy(rom->begin(), rom->end(), rom_.begin());
    if (basic_board_) {
      const auto basic = load("vp700.rom");
      if (!basic || basic->size() != basic_.size()) {
        throw std::runtime_error("The VP-700 board needs its firmware (vp700.rom): see the firmware manager.");
      }
      std::copy(basic->begin(), basic->end(), basic_.begin());
    }
    for (const auto& [id, kind] : {std::pair{"chip8", devices::CosmacProgramKind::Chip8},
                                   std::pair{"chip8x", devices::CosmacProgramKind::Chip8X}}) {
      if (const auto data = load(id)) {
        programs_.set_interpreter(kind, std::vector{devices::CosmacBlock{0, *data}});
      }
    }
  }

  // ---- power and reset ----
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    colour_ram_.fill(0);
    cpu_.power_on();
    programs_.write_to(ram_);
    reset_line();
    // Memory without a program would stop the CPU at once, so then the machine is switched on as its manual says for
    // entering one: with key C held, for the operating system.
    start_key_frames_ = programs_.loaded() || basic_board_ ? 0 : kStartKeyFrames;
  }
  void reset_line() override {
    start_key_frames_ = 0;
    starting_ = true;
    key_latch_ = 0;
    fine_colour_ = false;
    music_interrupts_ = false;
    music_interrupt_ = false;
    next_music_tick_ = clock_;
    colours_.reset();
    screen_.chip().reset();
    screen_.chip().set_background(colour_board_ ? colours_.background() : devices::Cdp1861::kBlack);
    if (ascii_) {
      ascii_->reset();
    }
    cpu_.set_mode(devices::Cdp1802Mode::Reset);
    reset_sound();
  }
  void reset_sound() {
    for (devices::Cdp1863& tone : tones_) {
      tone.run_until(synth_, sound_time());
      tone.reset();
    }
    channel_volumes_.fill(kFullVolume);
    if (sound_board_ == Sound::Speaker) {
      tones_[0].set_clock(kToneHz * kTonePrescaler * 2, kTonePrescaler);
    } else if (sound_board_ == Sound::Simple) {
      tones_[0].set_clock(kSimpleSoundHz, kTonePrescaler);
      tones_[0].set_latch(kSimpleSoundReset);
    }
    set_volumes();
  }
  void set_volumes() {
    constexpr int kPerPercent = 80; // two channels at full volume stay within the output
    for (std::size_t channel = 0; channel < tones_.size(); ++channel) {
      tones_[channel].set_amplitude(volume_ * kPerPercent * channel_volumes_[channel] / kFullVolume);
    }
  }

  void insert_program(std::span<const std::uint8_t> image, const std::string& name, bool restored) {
    programs_.insert(image, name);
    if (!restored && programs_.loaded()) {
      programs_.write_to(ram_);
      reset_line();
    }
  }

  // ---- memory ----
  [[nodiscard]] std::size_t ram_address(std::uint16_t address) const {
    return ram_.size() > kBoardMask + std::size_t{1} ? address : address & kBoardMask;
  }
  // The last write chose what a colour covers: a byte of the picture, or four lines of one.
  [[nodiscard]] std::size_t colour_address(std::uint16_t address) const {
    constexpr std::uint16_t kFineMask = 0xFF;
    constexpr std::uint16_t kCoarseMask = 0xE7;
    return address & (fine_colour_ ? kFineMask : kCoarseMask);
  }
  void end_start_up(int port) {
    if ((port & 4) != 0) {
      starting_ = false;
    }
  }

  // ---- the VP-550: two CDP1863s, their volumes, their octaves and the interrupt's switch ----
  void write_super_sound(std::uint16_t address, std::uint8_t value) {
    for (devices::Cdp1863& tone : tones_) {
      tone.run_until(synth_, sound_time());
    }
    switch (address & 3) {
    case 1:
      tones_[0].set_latch(value);
      break;
    case 2:
      tones_[1].set_latch(value);
      break;
    case 3: {
      const bool on = (value & 0x10) != 0;
      tones_[(value >> 2) & 1].set_clock(on ? kClockHz >> (3 - (value & 3)) : 0, kTonePrescaler);
      break;
    }
    default:
      break;
    }
    switch ((address >> 4) & 3) {
    case 1:
      channel_volumes_[0] = value & 0x0F;
      set_volumes();
      break;
    case 2:
      channel_volumes_[1] = value & 0x0F;
      set_volumes();
      break;
    case 3:
      music_interrupts_ = (value & 1) != 0;
      break;
    default:
      break;
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"vip"}; }

  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, kRomSize> rom_{};
  std::array<std::uint8_t, kBasicSize> basic_{};
  std::array<std::uint8_t, 256> colour_ram_{};
  const bool expansion_; // the VP-111 has no socket for the boards
  const bool colour_board_;
  const bool basic_board_;
  const Sound sound_board_;
  const Keyboard keyboard_type_;

  MatrixKeyboard keyboard_;
  std::unique_ptr<AsciiKeyboard> ascii_;
  PixieScreen screen_{devices::kCdp1861Timing, PixieScreen::kNtsc};
  devices::Cdp1862 colours_;
  std::array<devices::Cdp1863, kChannels> tones_ = {devices::Cdp1863{"a", kClockHz}, devices::Cdp1863{"b", kClockHz}};
  devices::OneBitBeeper tape_sound_{"tape_out"};

  int start_key_frames_ = 0; // for how long key C is still held after switching on
  bool starting_ = true;     // since the reset, the ROM has answered at every address
  std::uint8_t key_latch_ = 0;
  bool fine_colour_ = false;
  std::array<int, kChannels> channel_volumes_{};
  bool music_interrupts_ = false;
  bool music_interrupt_ = false;
  std::int64_t next_music_tick_ = 0;
  int volume_ = 0;

  CosmacPrograms programs_;
  ImageSlot program_slot_{{"program", "Program", {"ch8", "c8", "c8x", "hex", "ram", "bin"}, false},
                          [this](std::span<const std::uint8_t> image, const std::string& name) {
                            programs_.check(image, name, ram_.size());
                          },
                          [this](std::span<const std::uint8_t> image, const std::string& name, bool restored) {
                            insert_program(image, name, restored);
                          }};
  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain colour_domain_{"Colour RAM", std::span(colour_ram_)};
  ByteSpanDomain rom_domain_{"ROM", std::span(rom_), false};
};

class VipFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    auto list = model_presets(sync_schema(), "model", "RCA ");
    list.push_back({"vp-711-colour",
                    "RCA COSMAC VIP with colour and sound (VP-590, VP-595)",
                    "The boards CHIP-8X was written for.",
                    {{"model", std::string("vp-711")}, {"colour", true}, {"sound", std::string("vp-595")}}});
    list.push_back({"vp-711-basic",
                    "RCA COSMAC VIP with Tiny BASIC (VP-700, VP-601)",
                    "BASIC in ROM, with a typewriter keyboard, colour and sound.",
                    {{"model", std::string("vp-711")},
                     {"colour", true},
                     {"sound", std::string("vp-595")},
                     {"basic", true},
                     {"keyboard", std::string("ascii")}}});
    return list;
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"vip",
                                "",
                                "COSMAC VIP",
                                "COSMAC VIP",
                                "Vitrine contributors",
                                "The machine CHIP-8 was written for: a CDP1802, a picture made by its DMA, sixteen "
                                "keys and 512 bytes of ROM.",
                                "RCA",
                                1977};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"vp-711", "RCA CDP1802, 1.76 MHz", "RCA CDP1861, 64x128; CDP1862 colour (VP-590)",
         "one tone; CDP1863 (VP-595, VP-550)", "2K, up to 32K", "cassette"},
        {"vp-111", "RCA CDP1802, 1.76 MHz", "RCA CDP1861, 64x128", "one tone", "1K, up to 4K", "cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      const std::vector<std::string> kExpandable = {"vp-711"};
      SettingsSchema schema;
      schema.add_enum(
          "model", "Model",
          "The VIP in its case, or the cheaper board sold a year later without a case, a power supply or an "
          "expansion socket.",
          "vp-711", {{"vp-711", "COSMAC VIP (VP-711)"}, {"vp-111", "COSMAC VIP (VP-111)"}});
      schema.add_enum("ram", "Memory",
                      "The VP-711 came with 2K and the VP-111 with 1K; both hold 4K on the board, which most CHIP-8 "
                      "programs want. 32K is an expansion board's.",
                      "4", {{"1", "1K"}, {"2", "2K"}, {"4", "4K"}, {"32", "32K"}});
      schema.option_models("ram", "32", kExpandable);
      schema
          .add_bool(
              "colour", "VP-590 Color Board",
              "Colour for the picture and four backgrounds, for programs written for it, such as those in CHIP-8X. "
              "The background is blue until a program changes it.",
              false)
          .for_models(kExpandable);
      schema
          .add_enum("sound", "Sound board", "In place of the one tone of the VIP's own speaker.", "speaker",
                    {{"speaker", "None"},
                     {"vp-595", "VP-595 Simple Sound (one voice)"},
                     {"vp-550", "VP-550 Super Sound (two voices)"}})
          .for_models(kExpandable);
      schema
          .add_bool("basic", "VP-700 Tiny BASIC",
                    "BASIC in ROM, in place of the lowest 4K of memory. It comes with the ASCII keyboard.", false)
          .for_models(kExpandable);
      schema
          .add_enum("keyboard", "Second keyboard",
                    "What is on flag line 4: a keypad for a second player (VP-580), or a typewriter keyboard (VP-601).",
                    "keypad", {{"none", "None"}, {"keypad", "VP-580 keypad"}, {"ascii", "VP-601 ASCII keyboard"}})
          .for_models(kExpandable);
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "The loader's waiting loops are cut short while a tape plays; the memory loaded is identical. "
                      "Off, a tape loads in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The speaker, or the sound board.", 50, 0, 100);
      schema.add_bool("stereo", "Super Sound in stereo",
                      "The VP-550's two voices on two amplifiers, one each side, as its manual suggests.", false);
      schema.add_int("tape_volume", "Tape output volume", "The signal sent to the cassette recorder.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"vip.rom",
         "COSMAC VIP operating system",
         true,
         {{"20c9bf689766c09611547db4b3c7a6911c3eb381", kRomSize, "COSMAC VIP operating system"}}},
        {"chip8",
         "CHIP-8 interpreter, for .ch8 programs",
         false,
         {{"8aa634c239004ff041c9adbf9144bd315ab5fc77", 512, "RCA CHIP-8 interpreter"}}},
        {"chip8x",
         "CHIP-8X interpreter, for .c8x programs",
         false,
         {{"91f126c0bedea2aa5760b15f4dc67f3eeb384f89", 768, "RCA CHIP-8X interpreter"},
          {"ed438747b577399f6ccbf20fe14156f768842898", 768, "RCA CHIP-8X interpreter (MAME's dump)"}}},
        {"vp700.rom",
         "VP-700 Tiny BASIC",
         false,
         {{"8fa88740cae82d8d62ea34891a657d3ca1fb732a", kBasicSize, "VP-700 Tiny BASIC"}}},
    };
    return kFirmware;
  }

  std::vector<std::string> per_model_sync_keys() const override { return {"ram"}; }
  std::map<std::string, SettingValue> model_sync_defaults(std::string_view /*model*/) const override { return {}; }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = MatrixKeyboard::bindings(pad_rows(false));
    bindings.merge(MatrixKeyboard::bindings(AsciiKeyboard::rows(kAsciiLine)));
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Vip>(params); }
};

} // namespace

const emu::CoreFactory& vip_factory() {
  static const VipFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
