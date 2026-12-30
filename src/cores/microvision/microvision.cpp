// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Wilbert Pol, hap
// Derived from: MAME @ db241df3f0 src/mame/miltonbradley/microvision.cpp (what the processors' pins are wired to, the
// knob's times) Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Vitrine's own machine.

// Milton Bradley's Microvision of 1979: a display of 16 by 16 dots, twelve buttons, a knob and a buzzer. The console
// has no processor. Every cartridge brings its own, with the program inside: a TMS1100, or an 8021 in the first of
// them.
//
//   TMS1100   O0 to O3  the display's data        8021   P14 to P17
//             R6, R7    its pulse and its clock          P10, P11
//             R0, R1    the buzzer's two ends            P21, P20
//             R2        charges the knob's capacitor     P22 and P23, low
//             R8 to R10 the buttons' columns             P04 to P07 and P00 to P02, either way round
//             K1 to K8  the buttons, and the knob on K8  the knob on T1
//
// See docs/microvision.md.

#include "cores/microvision/microvision.h"

#include "cores/microvision/cartridges.h"
#include "cores/microvision/microvision_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/mcs48/mcs48.h"
#include "devices/cpu/tms1000/tms1000.h"
#include "devices/video/hlcd0488/hlcd0488.h"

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

using namespace emu;
using microvision::Cartridge;
using microvision::Chip;
using microvision::kI8021Size;
using microvision::kTms1100Size;

constexpr int kClockHz = 3'000'000;
constexpr int kFrameClocks = kClockHz / 60; // the console has no frames of its own
constexpr int kMicrosecond = kClockHz / 1'000'000;

constexpr std::size_t kDots = 16; // across and down
constexpr int kDotSize = 40;
constexpr int kGap = 3; // between two of them
constexpr int kMargin = 24;
constexpr int kSide = static_cast<int>(kDots) * kDotSize + 2 * kMargin;

constexpr std::size_t kButtons = 12;
constexpr std::int32_t kKnobMost = 255;

void check_cartridge(std::span<const std::uint8_t> image) {
  if (image.size() != kTms1100Size && image.size() != kI8021Size) {
    throw std::runtime_error("This isn't a cartridge for the Microvision: their programs are 2K, or 1K for an 8021.");
  }
}

// The TMS1100's program with outputs that show the accumulator as it is. The other sort is turned round at the pins.
[[nodiscard]] devices::Tms1000Program make_program(std::span<const std::uint8_t> image) {
  static constexpr auto kStraight = [] {
    std::array<std::uint16_t, 32> outputs{};
    for (std::size_t index = 0; index < outputs.size(); ++index) {
      outputs[index] = static_cast<std::uint16_t>(index & 0x0F);
    }
    return outputs;
  }();
  std::array<std::uint8_t, kTms1100Size> rom{};
  if (image.size() == rom.size()) {
    std::ranges::copy(image, rom.begin());
  }
  devices::Tms1000Files files;
  files.rom = rom;
  files.outputs = kStraight;
  return {devices::Tms1000Model::Tms1100, files};
}

// Four bits the other way round.
[[nodiscard]] constexpr std::uint8_t turned(unsigned nibble) {
  return static_cast<std::uint8_t>((nibble & 1) << 3 | (nibble & 2) << 1 | (nibble & 4) >> 1 | (nibble & 8) >> 3);
}

// ---- the knob ----
// "P1 Knob Left" and "Right" turn it for as long as they are held, and an axis puts it anywhere at once. The axis has
// the last word only when it moves. Its name's end makes it follow the host's pointer.
class Knob {
public:
  explicit Knob(ControllerDefinition& controller)
      : left_(controller.add_button("P1 Knob Left", "Knob")), right_(controller.add_button("P1 Knob Right", "Knob")),
        axis_(controller.add_axis("P1 Knob X", {0, kKnobMost, kMiddle}, "Knob")) {}

  void sample(const InputFrame& input) {
    const std::int32_t axis = input.axis(axis_);
    if (axis != axis_at_) {
      axis_at_ = axis;
      position_ = axis;
    }
    position_ += input.pressed(right_) ? kTurn : 0;
    position_ -= input.pressed(left_) ? kTurn : 0;
    position_ = std::clamp(position_, std::int32_t{0}, kKnobMost);
  }
  [[nodiscard]] int position() const { return static_cast<int>(position_); }

  void sync_state(StateArchive& archive) {
    archive.sync("knob_position", position_);
    archive.sync("knob_axis_at", axis_at_);
    position_ = std::clamp(position_, std::int32_t{0}, kKnobMost);
  }

private:
  static constexpr std::int32_t kMiddle = 128;
  static constexpr std::int32_t kTurn = 8; // in a frame
  std::size_t left_;
  std::size_t right_;
  std::size_t axis_;
  std::int32_t position_ = kMiddle;
  std::int32_t axis_at_ = kMiddle;
};

// ---- the display ----
// The program lights the rows in turns, and the liquid is too slow to follow.
class Display {
public:
  void set(std::uint8_t data, bool pulse, bool clock, int now) {
    count_to(now);
    driver_.set(data, pulse, clock);
  }

  // The end of a frame: how dark each dot has become.
  void end_frame() {
    count_to(kFrameClocks);
    since_ = 0;
    for (std::size_t dot = 0; dot < darkness_.size(); ++dot) {
      const int wanted = std::min(kDark, on_[dot] * kGain * (kDark / kFrameClocks));
      darkness_[dot] += (wanted - darkness_[dot]) / kSlowness;
      on_[dot] = 0;
    }
  }
  void draw() {
    for (std::size_t dot = 0; dot < darkness_.size(); ++dot) {
      const std::uint32_t colour = colour_of(darkness_[dot]);
      const auto left = kMargin + static_cast<int>(dot % kDots) * kDotSize;
      const auto top = kMargin + static_cast<int>(dot / kDots) * kDotSize;
      for (int y = top; y < top + kDotSize - kGap; ++y) {
        const auto start = pixels_.begin() + static_cast<std::ptrdiff_t>(y) * kSide + left;
        std::fill(start, start + kDotSize - kGap, colour);
      }
    }
  }
  void power_on() {
    driver_.power_on();
    darkness_.fill(0);
    on_.fill(0);
  }

  [[nodiscard]] const std::uint32_t* pixels() const { return pixels_.data(); }

  void sync_state(StateArchive& archive) {
    driver_.sync_state(archive);
    archive.sync_array("darkness", std::span(darkness_));
    for (int& darkness : darkness_) {
      darkness = std::clamp(darkness, 0, kDark);
    }
  }

private:
  static constexpr int kDark = kFrameClocks * 40;
  static constexpr int kGain = 33;    // a dot in every sixteenth of the time is as dark as they get
  static constexpr int kSlowness = 4; // of the way in a frame
  using Colour = std::array<int, 3>;
  static constexpr Colour kPaper = {182, 188, 160};
  static constexpr Colour kInk = {42, 46, 54};
  static constexpr int kFaint = 24; // a dot that is off, out of 1024 to the darkest

  [[nodiscard]] static std::uint32_t colour_of(int darkness) {
    const int part = kFaint + (1024 - kFaint) * (darkness / 1000) / (kDark / 1000);
    std::uint32_t colour = 0xFF;
    for (std::size_t index = 0; index < kPaper.size(); ++index) {
      const int level = kPaper[index] + (kInk[index] - kPaper[index]) * part / 1024;
      colour = colour << 8 | static_cast<std::uint32_t>(level);
    }
    return colour;
  }

  void count_to(int now) {
    const int passed = now - since_;
    since_ = now;
    const unsigned rows = driver_.rows();
    const unsigned columns = driver_.columns();
    if (passed <= 0 || rows == 0 || columns == 0) {
      return;
    }
    for (std::size_t row = 0; row < kDots; ++row) {
      if ((rows >> (kDots - 1 - row) & 1) == 0) {
        continue;
      }
      for (std::size_t column = 0; column < kDots; ++column) {
        on_[row * kDots + column] += (columns >> (kDots - 1 - column) & 1) != 0 ? passed : 0;
      }
    }
  }

  devices::Hlcd0488 driver_;
  std::array<int, kDots * kDots> on_{}; // the clocks that each dot was driven for in this frame
  std::array<int, kDots * kDots> darkness_{};
  int since_ = 0; // the frame's clock up to which that is counted
  std::vector<std::uint32_t> pixels_ =
      std::vector<std::uint32_t>(static_cast<std::size_t>(kSide) * static_cast<std::size_t>(kSide), 0xFFB6BCA0);
};

// ---- the machine ----

class Microvision;
struct I8021Link {
  Microvision* machine_;
  std::uint8_t port_in(int /*port*/) { return 0xFF; }
  void port_out(int port, std::uint8_t value);
  std::uint8_t bus_in();
  void bus_out(std::uint8_t value);
  [[nodiscard]] bool t0() const { return true; }
  [[nodiscard]] bool t1() const;
  [[nodiscard]] bool irq() const { return false; }
};
using I8021 = devices::Mcs48<I8021Link>;

class Microvision final : public MachineBase, private OnScreenKeyboard {
  friend struct I8021Link;
  using Tms1100 = devices::Tms1000<Microvision>;

public:
  explicit Microvision(const CoreCreateParams& params)
      : MachineBase("Microvision", kClockHz, kFrameClocks), knob_(controller_), program_(make_program({})),
        tms_(*this, program_), mcs_(I8021Link{this}, {}, kI8021Ram, I8021::Variant::I8021),
        debug_(tms_, mcs_, program_, clock_), outputs_(params.sync_settings.get_string("outputs")),
        has_knob_(params.sync_settings.get_string("knob")), ram_domain_("RAM", tms_.ram()),
        program_domain_("Program", std::span(listing_), false),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"bin", "rom", "mvc"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { check_cartridge(image); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              plug_in(image);
              if (!restored) {
                power_on();
              }
            }) {
    for (std::size_t button = 0; button < kButtons; ++button) {
      buttons_[button] = controller_.add_button("P1 Button " + std::to_string(button + 1), "Buttons");
    }
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(program_domain_);
    offer<MediaBay>(bay_);
    offer_debugger(debug_);
    offer<OnScreenKeyboard>(*this);
    put_settings(params.settings);
    plug_in({});
    power_on();
    display_.draw();
  }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    sample(input);
    while (frame_cycle_ < frame_cycles_) {
      step();
    }
    display_.end_frame();
    if (flags.render_video) {
      display_.draw();
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return {display_.pixels(), kSide, kSide, kSide, kSide, kSide}; }
  void put_settings(const SettingsValues& settings) override {
    constexpr int kLoudest = 12000;
    amplitude_ = static_cast<int>(settings.get_int("volume")) * kLoudest / 100;
    play();
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    cartridge_slot_.sync_state(archive); // the processor's state fits only its own cartridge
    archive.section("microvision", 1, [&] {
      archive.sync("remainder", remainder_);
      archive.sync("knob_ready", knob_ready_);
      archive.sync("strobes", strobes_);
      archive.sync("port0", port0_);
      archive.sync("port2", port2_);
      archive.sync("buzzer", buzzer_);
      archive.sync("heard", heard_);
      archive.sync("data", data_);
      knob_.sync_state(archive);
      display_.sync_state(archive);
      tms_.sync_state(archive);
      mcs_.sync_state(archive);
    });
  }

  // ---- the TMS1100's pins ----
  void instruction_start(std::uint16_t address) { debug_.instruction(debug_.order().order(address), false); }
  [[nodiscard]] std::uint8_t read_k() {
    unsigned inputs = 0;
    for (std::size_t column = 0; column < kColumns; ++column) {
      if ((strobes_ >> (kFirstColumn + column) & 1) != 0) {
        inputs |= held(column);
        polled_ = true;
      }
    }
    if (cartridge_.knob && clock_ > knob_ready_ && (strobes_ & kCharge) != 0) {
      inputs |= kKnobInput;
    }
    return static_cast<std::uint8_t>(inputs);
  }
  void write_o(std::uint16_t lines) {
    data_ = cartridge_.straight ? static_cast<std::uint8_t>(lines & 0x0F) : turned(lines & 0x0F);
    send_to_display();
  }
  void write_r(std::uint32_t lines) {
    // MAME reckons with up to 2 ms, but Block Buster's paddle goes from wall to wall between 650 and 1235 microseconds:
    // with these the knob's middle is the middle of the display
    constexpr int kShortest = 550 * kMicrosecond;
    constexpr int kLongest = 1350 * kMicrosecond;
    if (cartridge_.knob && (lines & ~strobes_ & kCharge) != 0) {
      knob_ready_ = clock_ + kShortest + knob_.position() * (kLongest - kShortest) / kKnobMost;
    }
    strobes_ = lines;
    buzzer_ = static_cast<int>(lines >> 1 & 1) - static_cast<int>(lines & 1);
    play();
    send_to_display();
  }
  void power_off() {}

private:
  static constexpr int kI8021Ram = 64;
  static constexpr int kI8021Clocks = 30; // in one of its cycles
  static constexpr std::size_t kColumns = 3;
  static constexpr std::size_t kFirstColumn = 8;
  static constexpr std::uint32_t kCharge = 1u << 2;
  static constexpr unsigned kKnobInput = 8;
  static constexpr std::uint8_t kLowCharge = 0x0C; // of the 8021's port 2

  // ---- the cartridge ----
  void plug_in(std::span<const std::uint8_t> image) {
    image_.assign(image.begin(), image.end());
    cartridge_ = image_.empty() ? Cartridge{} : microvision::read_cartridge(image_);
    if (outputs_ != "auto") {
      cartridge_.straight = outputs_ == "straight";
    }
    if (has_knob_ != "auto") {
      cartridge_.knob = has_knob_ == "yes";
    }
    const bool tms = cartridge_.chip == Chip::Tms1100;
    program_ = make_program(image_);
    mcs_.set_rom(tms ? std::span<const std::uint8_t>{} : std::span<const std::uint8_t>(image_));
    debug_.set_cartridge(cartridge_.chip, image_);
    listing_ = image_;
    for (std::size_t at = 0; tms && at < listing_.size(); ++at) { // in the order that it runs in
      listing_[at] = image_[debug_.order().address(static_cast<std::uint32_t>(at))];
    }
    program_domain_.rebind(std::span(listing_));
    ram_domain_.rebind(tms ? tms_.ram() : mcs_.ram());
  }

  // ---- power ----
  void power_on() override {
    display_.power_on();
    remainder_ = 0;
    knob_ready_ = clock_;
    strobes_ = 0;
    port0_ = port2_ = 0xFF;
    data_ = 0;
    std::ranges::fill(mcs_.ram(), std::uint8_t{0});
    if (cartridge_.chip == Chip::I8021 && !image_.empty()) {
      mcs_.reset();
    } else {
      tms_.power_on();
    }
  }
  void reset_line() override { power_on(); } // there is no such button: the switch, off and on

  void step() {
    if (image_.empty()) {
      advance_clock(frame_cycles_ - frame_cycle_);
      return;
    }
    if (cartridge_.chip == Chip::I8021) {
      debug_.instruction(mcs_.pc(), false);
      advance_clock(mcs_.step() * kI8021Clocks);
      return;
    }
    tms_.step();
    remainder_ += Tms1100::kPeriods * kClockHz;
    advance_clock(remainder_ / cartridge_.clock_hz);
    remainder_ %= cartridge_.clock_hz;
  }

  // ---- the buttons ----
  void sample(const InputFrame& input) {
    pressed_ = 0;
    for (std::size_t button = 0; button < kButtons; ++button) {
      // the columns are read from the right, and each from the lowest row
      const std::size_t column = kColumns - 1 - button % kColumns;
      const std::size_t row = kButtons / kColumns - 1 - button / kColumns;
      pressed_ |= input.pressed(buttons_[button]) ? 1u << (column * 4 + row) : 0u;
    }
    knob_.sample(input);
  }
  [[nodiscard]] unsigned held(std::size_t column) const {
    return (pressed_ & cartridge_.buttons) >> (column * 4) & 0x0F;
  }

  // ---- the 8021's pins ----
  // The buttons' columns and rows are both on port 0, and a low line on one side comes through to the other.
  [[nodiscard]] std::uint8_t read_port0() {
    unsigned low = 0;
    for (std::size_t column = 0; column < kColumns; ++column) {
      if ((~(static_cast<unsigned>(port0_) >> 4) & held(column)) != 0) {
        low |= 1u << column;
      }
      if ((port0_ >> column & 1) == 0) {
        low |= held(column) << 4;
      }
    }
    polled_ = polled_ || port0_ != 0xFF;
    return static_cast<std::uint8_t>(~low);
  }
  void write_port1(std::uint8_t value) {
    data_ = static_cast<std::uint8_t>(value >> 4);
    display_.set(data_, (value & 1) != 0, (value & 2) != 0, frame_cycle_);
  }
  void write_port2(std::uint8_t value) {
    constexpr int kShortest = 10 * kMicrosecond;
    constexpr int kLongest = 1000 * kMicrosecond;
    if ((port2_ & kLowCharge) != 0 && (value & kLowCharge) == 0) {
      knob_ready_ = clock_ + kShortest + (kKnobMost - knob_.position()) * (kLongest - kShortest) / kKnobMost;
    }
    port2_ = value;
    buzzer_ = (value & 1) - (value >> 1 & 1);
    play();
  }
  // Low once the knob's capacitor is full.
  [[nodiscard]] bool read_t1() const { return !cartridge_.knob || (port2_ & kLowCharge) != 0 || knob_ready_ > clock_; }

  // ---- outputs ----
  void send_to_display() { display_.set(data_, (strobes_ >> 6 & 1) != 0, (strobes_ >> 7 & 1) != 0, frame_cycle_); }
  void play() {
    const int level = buzzer_ * amplitude_;
    if (level != heard_) {
      synth_.add_delta(sound_time(), level - heard_, level - heard_);
      heard_ = level;
    }
  }

  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"handheld"}; }
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override {
    std::vector<KeyboardRow> rows;
    for (std::size_t button = 0; button < kButtons; ++button) {
      if (button % kColumns == 0) {
        rows.emplace_back();
      }
      KeyCap cap;
      cap.control = "P1 Button " + std::to_string(button + 1);
      cap.label = std::to_string(button + 1);
      cap.width = 1.5f;
      rows.back().keys.push_back(std::move(cap));
    }
    rows.emplace_back();
    for (const auto& [control, label] :
         {std::pair{"P1 Knob Left", "Knob left"}, std::pair{"P1 Knob Right", "Knob right"}}) {
      KeyCap cap;
      cap.control = control;
      cap.label = label;
      cap.width = 2.25f;
      rows.back().keys.push_back(std::move(cap));
    }
    return rows;
  }

  Knob knob_;
  std::array<std::size_t, kButtons> buttons_{};
  unsigned pressed_ = 0; // this frame's input (not state)

  std::vector<std::uint8_t> image_;
  Cartridge cartridge_;
  Display display_;
  int remainder_ = 0;           // of a clock, from the TMS1100's periods
  std::int64_t knob_ready_ = 0; // when its capacitor is full
  std::uint32_t strobes_ = 0;   // the TMS1100's outputs R
  std::uint8_t port0_ = 0xFF;   // the 8021's
  std::uint8_t port2_ = 0xFF;
  std::uint8_t data_ = 0; // for the display
  int buzzer_ = 0;        // -1, 0 or 1, by its two ends
  int heard_ = 0;         // the level in the synthesizer
  int amplitude_ = 0;     // a setting (not state)

  devices::Tms1000Program program_;
  Tms1100 tms_;
  I8021 mcs_;
  microvision::MicrovisionDebug<Tms1100, I8021> debug_;
  std::string outputs_; // the settings for a cartridge that isn't known
  std::string has_knob_;
  std::vector<std::uint8_t> listing_; // the program in the debugger's order
  ByteSpanDomain ram_domain_;
  ByteSpanDomain program_domain_;
  SlotBay bay_;
  ImageSlot cartridge_slot_;
};

void I8021Link::port_out(int port, std::uint8_t value) {
  port == 1 ? machine_->write_port1(value) : machine_->write_port2(value);
}
std::uint8_t I8021Link::bus_in() { return machine_->read_port0(); }
void I8021Link::bus_out(std::uint8_t value) { machine_->port0_ = value; }
bool I8021Link::t1() const { return machine_->read_t1(); }

class MicrovisionFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"microvision",
                                "",
                                "Microvision",
                                "Milton Bradley Microvision",
                                "Vitrine contributors",
                                "The first handheld console with cartridges: 16 by 16 dots, a knob, and a processor in "
                                "every cartridge.",
                                "Milton Bradley",
                                1979};
    return kInfo;
  }

  bool flat_screen(std::string_view /*model*/) const override { return true; }
  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {{"", "TMS1100 or Intel 8021, in the cartridge",
                                             "Hughes HLCD 0488, liquid crystal display", "1-bit",
                                             "64 bytes, in the cartridge", "cartridge"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("knob", "The cartridge reads the knob",
                      "Whether the cartridge has the parts that read the knob. Automatic knows Milton Bradley's; for a "
                      "homemade one it means no.",
                      "auto", {{"auto", "Automatic"}, {"yes", "Yes"}, {"no", "No"}});
      schema.add_enum("outputs", "TMS1100 outputs",
                      "The order of the processor's four data lines to the display, which its maker could choose. "
                      "Automatic knows Milton Bradley's cartridges. If a homemade one shows a jumbled picture, try the "
                      "others.",
                      "auto", {{"auto", "Automatic"}, {"turned", "Highest first"}, {"straight", "Lowest first"}});
      return schema;
    }();
    return kSync;
  }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The console's buzzer.", 40, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::map<std::string, std::string> default_bindings() const override {
    // A gamepad has them where the thumbs expect them: the cross in the middle of the block, the letters below.
    return {{"P1 Button 1", "1, Pad1 LB"},
            {"P1 Button 2", "2, Pad1 Up"},
            {"P1 Button 3", "3, Pad1 RB"},
            {"P1 Button 4", "Q, Pad1 Left"},
            {"P1 Button 5", "W, Pad1 Y"},
            {"P1 Button 6", "E, Pad1 Right"},
            {"P1 Button 7", "A, Pad1 LT"},
            {"P1 Button 8", "S, Pad1 Down"},
            {"P1 Button 9", "D, Pad1 RT"},
            {"P1 Button 10", "Z, Pad1 X"},
            {"P1 Button 11", "X, Space, Pad1 A"},
            {"P1 Button 12", "C, Pad1 B"},
            {"P1 Knob Left", "Left, Pad1 LStickLeft"},
            {"P1 Knob Right", "Right, Pad1 LStickRight"},
            {"Reset", "Backspace, Pad1 Start"}};
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Microvision>(params);
  }
};

} // namespace

const emu::CoreFactory& microvision_factory() {
  static const MicrovisionFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
