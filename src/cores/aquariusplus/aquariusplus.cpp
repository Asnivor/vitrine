// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) 2024 Frank van den Hoef
// Derived from: aquarius-plus @ d6e72df81b
//               System/fpga_cores/aqplus/src/aqp_top.v, System/emulator/fpga_cores/aqplus/AqpEmuState.cpp
//               and System/emulator/esp32/FpgaCores/AquariusPlus/CoreAquariusPlus.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

// The Aquarius+ of 2023, Frank van den Hoef's successor to Mattel's Aquarius of 1983: a Z80 with 512K of RAM, a
// picture and two AY-3-8910s made in an FPGA, and an ESP32 that sees to the SD card and the USB devices.
//
//   The CPU's four banks of 16K, by ports F0 to F3: bits 0-5 the page, bit 6 the Aquarius's screen at 3000-37FF of the
//   bank, bit 7 read only (but not 3800-3FFF of a bank with the screen).
//   pages  0 to 3 the boot ROM of 256 bytes   16 to 19 the cartridge   20 the video RAM   21 the characters   32 on RAM
//
//   E0-EF  the picture, EC the DAC (write)    F6, F7  AY 1, the controllers on its ports   FC  sound and cassette
//   F0-F3  banks                              F8, F9  AY 2                                 FD  in the picture (read)
//   F4, F5 the ESP32                          FA  typed characters  FB  speed, reset       FE  printer   FF  keys
//
// Time is in ticks of 14.31818 MHz, two of the picture's dots. See docs/aquariusplus.md.

#include "cores/aquariusplus/aquariusplus.h"

#include "cores/aquarius/caq.h"
#include "cores/aquariusplus/built_in_files.h"
#include "cores/aquariusplus/coprocessor.h"
#include "cores/aquariusplus/keyboard.h"
#include "cores/aquariusplus/programs.h"
#include "cores/aquariusplus/video.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/calendar.h"
#include "cores/shared/cassette.h"
#include "cores/shared/image_file_slot.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "cores/shared/z80_tape_skip.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/dac/dac8.h"
#include "devices/storage/tape/formats/tape_formats.h"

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
using aquariusplus::Coprocessor;
using aquariusplus::Video;

constexpr int kTickHz = 14'318'180;
constexpr int kDotsPerTick = 2;
constexpr int kLineTicks = Video::kDotsPerLine / kDotsPerTick;
constexpr int kFrameTicks = kLineTicks * Video::kLines;
constexpr int kChipHz = kTickHz / 8; // the AYs'

// Ticks of the CPU's cycle at 3.58 and 7.16 MHz. At the T80's 28.6 MHz two cycles are a tick.
constexpr int kNormalCycle = 4;
constexpr int kTurboCycle = 2;

// The ESP32's line: ticks for a byte, the bytes that wait to go, and a guess at how long it thinks.
constexpr int kLineByte = 40;
constexpr int kLineQueue = 16;
constexpr int kThinking = kTickHz / 10'000;

constexpr std::size_t kBank = 0x4000;
constexpr std::size_t kRamSize = 32 * kBank;
constexpr std::size_t kBootSize = 0x100;
constexpr std::uint8_t kOpen = 0xFF;

constexpr std::uint8_t kPageBits = 0x3F;
constexpr std::uint8_t kScreenBank = 0x40;
constexpr std::uint8_t kReadOnly = 0x80;
constexpr std::uint8_t kLastBootPage = 3;
constexpr std::uint8_t kFirstCartridgePage = 16;
constexpr std::uint8_t kLastCartridgePage = 19;
constexpr std::uint8_t kVideoPage = 20;
constexpr std::uint8_t kCharacterPage = 21;
constexpr std::uint8_t kFirstRamPage = 32;
constexpr std::uint16_t kScreen = 0x3000;
constexpr std::uint16_t kOwnRam = 0x3800;

constexpr std::uint8_t kPlain = 0x01; // of port FB: the ports the Aquarius hadn't are off
constexpr std::uint8_t kQuiet = 0x02; // and the AYs
constexpr std::uint8_t kTurbo = 0x04;
constexpr std::uint8_t kFastest = 0x08;
constexpr std::uint8_t kResetBit = 0x80;

constexpr const char* kMini = "mini";
constexpr const char* kBootRom = "aquariusplus.fpgarom";
constexpr const char* kBuiltInFiles = "aquariusplus.romfs";
constexpr const char* kBootSha1 = "826b996068eece36d70373d14d12e15a6d30c26d";
constexpr const char* kFilesSha1 = "47a8616f72dab50d892b54e77a7010a5c4f6b2b8";
constexpr std::size_t kFilesSize = 241'101;

// The Aquarius's controllers: a disc, whose diagonals close one more contact, and six keys, some of two.
constexpr std::array<const char*, 4> kDiscNames = {"Up", "Down", "Left", "Right"};
constexpr std::array<std::uint8_t, 4> kDiscBits = {0x04, 0x01, 0x08, 0x02};
constexpr std::uint8_t kDiagonal = 0x10;
constexpr std::array<const char*, 6> kKeyNames = {"K1", "K2", "K3", "K4", "K5", "K6"};
constexpr std::array<std::uint8_t, 6> kKeyBits = {0x40, 0x84, 0xA0, 0x20, 0x82, 0x81};
// The same on the gamepad that the ESP32 turns into a controller.
constexpr std::array<std::uint16_t, 4> kPadDiscBits = {0x0800, 0x1000, 0x2000, 0x4000};
constexpr std::array<std::uint16_t, 6> kPadKeyBits = {0x0001, 0x0002, 0x0004, 0x0008, 0x0200, 0x0400};

struct Controller {
  std::array<std::size_t, kDiscNames.size()> disc{};
  std::array<std::size_t, kKeyNames.size()> keys{};
  std::array<std::size_t, 6> pad_axes{};
  std::uint8_t lines = kOpen;
};

// The waits of Microsoft's tape reader: for an edge of each kind, then the counts of a wave's halves in A.
constexpr std::array<std::uint8_t, 5> kWaitHigh = {0xED, 0x78, 0x1F, 0x38, 0xFB};
constexpr std::array<std::uint8_t, 5> kWaitLow = {0xED, 0x78, 0x1F, 0x30, 0xFB};
constexpr std::array<std::uint8_t, 7> kCountHigh = {0x3C, 0xED, 0x40, 0xCB, 0x18, 0x38, 0xF9};
constexpr std::array<std::uint8_t, 7> kCountLow = {0x3C, 0xED, 0x40, 0xCB, 0x18, 0x30, 0xF9};

std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> image, std::string_view name) {
  return aquarius::read_caq(image, std::string(name));
}

class AquariusPlus;

struct Link {
  AquariusPlus* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return kOpen; }
  void OnExecFetch(std::uint16_t address);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

constexpr std::array<Z80TapeSkip::PollLoop, 4> kPollLoops = {{{kWaitHigh, 28, 4},
                                                              {kWaitLow, 28, 4},
                                                              {kCountHigh, 36, 6, Cpu::A, false, 1, 1},
                                                              {kCountLow, 36, 6, Cpu::A, false, 1, 1}}};

std::vector<std::uint8_t> firmware_file(const CoreCreateParams& params, const char* id) {
  auto image = params.firmware ? params.firmware(id) : std::nullopt;
  if (!image) {
    throw std::runtime_error(std::string("The Aquarius+ needs its firmware (") + id + "): see the firmware manager.");
  }
  return std::move(*image);
}

class AquariusPlus final : public MachineBase, private OnScreenKeyboard, private DriveLight {
  friend struct Link;

public:
  explicit AquariusPlus(const CoreCreateParams& params)
      : MachineBase("Aquarius+", kTickHz, kFrameTicks), mini_(params.sync_settings.get_string("model") == kMini),
        cpu_(Link{this}), boot_(firmware_file(params, kBootRom)),
        coprocessor_(aquariusplus::read_built_in_files(firmware_file(params, kBuiltInFiles)), kLineByte, kThinking),
        keyboard_(controller_, aquariusplus::keyboard_rows()),
        card_slot_({"sd", "SD card", {"img", "aqx", "baq", "bas", "caq", "rom", "bin"}},
                   [this](std::shared_ptr<devices::DiskImage> card, bool restored) {
                     coprocessor_.insert(std::move(card), restored);
                   }),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"rom", "bin"}, true},
            [](std::span<const std::uint8_t> image, const std::string&) {
              if (image.empty() || image.size() > kBank) {
                throw std::runtime_error("An Aquarius cartridge holds up to 16K.");
              }
            },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              cartridge_.assign(image.begin(), image.end());
              if (!restored && running_) {
                power_on(); // it goes in with the power off
              }
            }),
        cassette_({"caq"}, read_tape, clock_, kTickHz),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    if (boot_.size() != kBootSize) {
      throw std::runtime_error("The Aquarius+'s boot ROM is of 256 bytes.");
    }
    accelerate_ = params.sync_settings.get_bool("accelerate");
    const auto start = Calendar::from_text(params.sync_settings.get_string("clock"));
    if (!start) {
      throw std::runtime_error("The clock's start is a date and a time, as 2024-07-28 12:00:00.");
    }
    start_time_ = *start;
    typing_keys_.reserve(aquariusplus::key_characters().size());
    for (const auto& key : aquariusplus::key_characters()) {
      typing_keys_.push_back({keyboard_.key_index(key.control), key.plain, key.shifted});
    }
    shift_key_ = keyboard_.key_index("Key Shift");
    control_key_ = keyboard_.key_index("Key Ctrl");
    compose_key_ = keyboard_.key_index("Key Right Alt");
    tab_key_ = keyboard_.key_index("Key Tab");
    caps_key_ = keyboard_.key_index("Key Caps Lock");
    escape_key_ = keyboard_.key_index("Key Esc");
    for (std::size_t player = 0; player < controllers_.size(); ++player) {
      add_controller(controllers_[player], "P" + std::to_string(player + 1) + " ");
    }
    mouse_axes_ = {controller_.add_axis("P1 Mouse X", {-127, 127, 0}, "Mouse"),
                   controller_.add_axis("P1 Mouse Y", {-127, 127, 0}, "Mouse")};
    mouse_buttons_ = {controller_.add_button("P1 Mouse Left", "Mouse"),
                      controller_.add_button("P1 Mouse Right", "Mouse"),
                      controller_.add_button("P1 Mouse Middle", "Mouse")};
    mouse_wheel_ = controller_.add_axis("P1 Mouse Wheel", {-127, 127, 0}, "Mouse");
    card_slot_.make_cards({aquariusplus::is_card_image, aquariusplus::card_with,
                           "This is neither an SD card's image nor a program for the Aquarius+."});
    bay_.attach(card_slot_);
    if (!mini_) {
      cassette_.add_buttons(controller_);
      bay_.attach(cartridge_slot_);
      cassette_.set_slot_number(bay_.attach(cassette_));
      offer<TapeDeckStatus>(cassette_);
    }
    add_power_buttons();

    for (std::size_t index = 0; index < psgs_.size(); ++index) {
      psgs_[index].set_variant(devices::Ay3891x::Variant::AY_3_8910);
      psgs_[index].set_pan(devices::Ay3891x::Pan::Wide);
      psgs_[index].init_variable(kChipHz, kTickHz);
    }
    psgs_[0].port_a_input = [this] { return controllers_[0].lines; };
    psgs_[0].port_b_input = [this] { return controllers_[1].lines; };

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(video_domain_);
    add_domain(text_domain_);
    add_domain(character_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<DriveLight>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
    running_ = true;
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    light_ = coprocessor_.take_activity();
    if (!mini_) {
      cassette_.sample(input);
    }
    sample(input);
    while (frame_cycle_ < kFrameTicks) {
      if (fastest_) {
        cpu_.ExecuteOne();
        cpu_.ExecuteOne();
        advance_clock(1);
      } else {
        cpu_.ExecuteOne();
        advance_clock(cycle_);
      }
      if (frame_cycle_ >= line_end_) {
        next_line();
      }
    }
    for (devices::Ay3891x& psg : psgs_) {
      psg.end_frame(synth_, kFrameTicks);
    }
    line_end_ -= kFrameTicks;
    second_ += kFrameTicks;
    if (second_ >= kTickHz) {
      second_ -= kTickHz;
      coprocessor_.count_second();
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int kVgaWidth = 640;
    constexpr int kVgaHeight = 480;
    constexpr int kWideAspect = 620; // the 704 dots take a little less than VGA's line
    constexpr int kWidth = Video::kVisibleWidth;
    if (!wide_) {
      return {
          video_.pixels() + (kWidth - kVgaWidth) / 2, kVgaWidth, Video::kVisibleLines, kWidth, kVgaWidth, kVgaHeight};
    }
    return {video_.pixels(), kWidth, Video::kVisibleLines, kWidth, kWideAspect, kVgaHeight};
  }

  void put_settings(const SettingsValues& settings) override {
    // The FPGA adds twice an AY's channel, the DAC and the speaker as 16, 12 and 6 parts.
    constexpr int kDacPart = 78;
    constexpr int kSpeakerPart = 39;
    const int volume = static_cast<int>(settings.get_int("volume"));
    for (devices::Ay3891x& psg : psgs_) {
      psg.set_volume(volume);
    }
    dac_.set_volume(volume * kDacPart / 100);
    speaker_.set_volume(volume * kSpeakerPart / 100);
    wide_ = settings.get_string("picture") == "704";
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("aquariusplus", 2, [&] {
      card_slot_.sync_state(archive);
      if (!mini_) {
        cartridge_slot_.sync_state(archive);
        cassette_.sync_state(archive);
        tape_skip_.sync_state(archive);
      }
      cpu_.sync_state(archive);
      video_.sync_state(archive);
      coprocessor_.sync_state(archive);
      for (devices::Ay3891x& psg : psgs_) {
        psg.sync_state(archive);
      }
      dac_.sync_state(archive);
      speaker_.sync_state(archive);
      archive.sync_vector("ram", ram_);
      archive.sync_array("banks", std::span(banks_));
      archive.sync("control", control_);
      archive.sync("warm", warm_);
      archive.sync("reset_wanted", reset_wanted_);
      archive.sync("line_end", line_end_);
      archive.sync("line", line_);
      archive.sync("second", second_);
      archive.sync("line_busy", line_busy_until_);
      archive.sync_array("typed", std::span(typed_));
      archive.sync("typed_count", typed_count_);
      archive.sync_array("keys_down", std::span(keys_down_));
      archive.sync("caps_lock", caps_lock_);
      archive.sync("caps_down", caps_down_);
      archive.sync("repeating", repeating_);
      archive.sync("repeat_wait", repeat_wait_);
      archive.sync("composing", composing_);
    });
    if (archive.is_reading()) {
      set_speed();
    }
  }

private:
  struct TypingKey {
    std::size_t key;
    std::uint8_t plain;
    std::uint8_t shifted;
  };

  // ---- power and reset ----
  void power_on() override {
    ram_.assign(kRamSize, 0);
    video_.power_on();
    coprocessor_.power_on(start_time_);
    second_ = 0;
    caps_lock_ = false;
    composing_ = 0;
    reset_line();
    warm_ = false;
  }
  void reset_line() override {
    video_.reset();
    banks_.fill(0);
    control_ = 0;
    set_speed();
    for (devices::Ay3891x& psg : psgs_) {
      psg.update(synth_, frame_cycle_);
      psg.reset();
    }
    dac_.set_both(synth_, sound_time(), 0);
    speaker_.set_level(synth_, sound_time(), false);
    typed_count_ = 0;
    line_busy_until_ = 0;
    warm_ = true;
    reset_wanted_ = false;
    cpu_.ResetLine();
    interrupt_changed();
  }

  void set_speed() {
    fastest_ = mini_ && (control_ & kFastest) != 0;
    cycle_ = (control_ & (kTurbo | kFastest)) != 0 ? kTurboCycle : kNormalCycle;
  }

  // ---- time ----
  [[nodiscard]] int dot() const { return (frame_cycle_ - (line_end_ - kLineTicks)) * kDotsPerTick; }

  void next_line() {
    line_ = line_ + 1 < Video::kLines ? line_ + 1 : 0;
    line_end_ += kLineTicks;
    video_.start_line(line_);
    interrupt_changed();
  }
  void interrupt_changed() { cpu_.FlagI = video_.interrupt(); }

  void instruction_start(std::uint16_t pc) {
    if (reset_wanted_) {
      reset_line();
    }
    if (accelerate_ && !fastest_ && cassette_.playing()) {
      tape_skip_.at_instruction(cpu_, cassette_.deck(), {clock_, cycle_}, pc,
                                [this](std::uint16_t at) { return peek(at); });
    }
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    const std::uint8_t bank = banks_[address / kBank];
    const auto place = static_cast<std::uint16_t>(address % kBank);
    const std::uint8_t page = bank & kPageBits;
    if ((bank & kScreenBank) != 0 && place >= kScreen && place < kOwnRam) {
      return video_.read_text(place - kScreen);
    }
    if (page >= kFirstRamPage) {
      return ram_[(page - kFirstRamPage) * kBank + place];
    }
    if (page <= kLastBootPage) {
      return boot_[place % kBootSize];
    }
    if (page >= kFirstCartridgePage && page <= kLastCartridgePage && !cartridge_.empty()) {
      return cartridge_[place % cartridge_.size()];
    }
    if (page == kVideoPage) {
      return video_.vram()[place];
    }
    if (page == kCharacterPage) {
      return video_.characters()[place % video_.characters().size()];
    }
    return kOpen;
  }

  void poke(std::uint16_t address, std::uint8_t value) {
    const std::uint8_t bank = banks_[address / kBank];
    const auto place = static_cast<std::uint16_t>(address % kBank);
    const std::uint8_t page = bank & kPageBits;
    const bool screen = (bank & kScreenBank) != 0;
    if (screen && place >= kScreen && place < kOwnRam) {
      video_.draw_to(dot());
      video_.write_text(place - kScreen, value);
    } else if (page >= kFirstRamPage) {
      if ((bank & kReadOnly) == 0 || (screen && place >= kOwnRam)) {
        ram_[(page - kFirstRamPage) * kBank + place] = value;
      }
    } else if ((bank & kReadOnly) == 0 && page == kVideoPage) {
      video_.vram()[place] = value;
    } else if ((bank & kReadOnly) == 0 && page == kCharacterPage) {
      video_.draw_to(dot());
      video_.characters()[place % video_.characters().size()] = value;
    }
  }

  // ---- ports ----
  [[nodiscard]] bool extended() const { return (control_ & kPlain) == 0; }
  [[nodiscard]] devices::Ay3891x* psg_at(std::uint8_t port) {
    if ((control_ & kQuiet) != 0) {
      return nullptr;
    }
    return port < 0xF8 ? &psgs_[0] : extended() ? &psgs_[1] : nullptr;
  }

  std::uint8_t read_port(std::uint16_t port) {
    const auto number = static_cast<std::uint8_t>(port);
    if (number < 0xE0 || (number < 0xF6 && !extended())) {
      return kOpen;
    }
    if (number < 0xF0) {
      return video_.read(number & 0x0F);
    }
    switch (number) {
    case 0xF0:
    case 0xF1:
    case 0xF2:
    case 0xF3:
      return banks_[number & 3u];
    case 0xF4: {
      constexpr std::uint8_t kFull = 0x02;
      const bool full = line_busy_until_ - clock_ > static_cast<std::int64_t>(kLineQueue) * kLineByte;
      return static_cast<std::uint8_t>((coprocessor_.has_answer(clock_) ? 1 : 0) | (full ? kFull : 0));
    }
    case 0xF5:
      polled_ = true; // the mouse and the gamepads come this way
      return coprocessor_.read(clock_);
    case 0xF6:
    case 0xF7:
    case 0xF8:
    case 0xF9: {
      const devices::Ay3891x* psg = psg_at(number);
      polled_ = polled_ || (psg == &psgs_[0] && psg->selected_register() >= 14);
      return static_cast<std::uint8_t>(psg != nullptr ? psg->read() : kOpen);
    }
    case 0xFA:
      return next_typed();
    case 0xFB:
      return static_cast<std::uint8_t>((warm_ ? kResetBit : 0) | control_);
    case 0xFC: {
      const bool high = cassette_.playing() && cassette_.ear();
      tape_skip_.seen(high);
      return high ? 1 : 0; // the FPGA inverts what its input stage has inverted
    }
    case 0xFD:
      return video_.in_picture() ? 1 : 0;
    case 0xFE:
      return 1; // no printer
    default:
      return read_keys(static_cast<std::uint8_t>(port >> 8));
    }
  }

  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    if (port < 0xE0 || (port < 0xF6 && !extended())) {
      return;
    }
    if (port < 0xF0) {
      if (port == 0xEC) {
        dac_.set_both(synth_, sound_time(), value);
        return;
      }
      video_.draw_to(dot());
      video_.write(port & 0x0F, value);
      interrupt_changed();
      return;
    }
    switch (port) {
    case 0xF0:
    case 0xF1:
    case 0xF2:
    case 0xF3:
      banks_[port & 3u] = value;
      break;
    case 0xF4:
      if ((value & 0x80) != 0) {
        coprocessor_.start_command();
      }
      break;
    case 0xF5:
      line_busy_until_ = std::max(line_busy_until_, clock_) + kLineByte;
      coprocessor_.write(value, line_busy_until_);
      break;
    case 0xF6:
    case 0xF7:
    case 0xF8:
    case 0xF9:
      if (devices::Ay3891x* psg = psg_at(port)) {
        if ((port & 1) != 0) {
          psg->select_register(value & 0x0F);
        } else {
          psg->update(synth_, frame_cycle_);
          psg->write(value);
        }
      }
      break;
    case 0xFA:
      typed_count_ = 0;
      break;
    case 0xFB:
      control_ = value & (kPlain | kQuiet | kTurbo | (mini_ ? kFastest : 0));
      reset_wanted_ = (value & kResetBit) != 0;
      set_speed();
      break;
    case 0xFC:
      speaker_.set_level(synth_, sound_time(), (value & 1) != 0);
      cassette_.output((value & 1) != 0);
      break;
    default:
      break;
    }
  }

  // ---- keys, controllers and the mouse ----
  std::uint8_t read_keys(std::uint8_t lines) {
    polled_ = true;
    std::uint32_t closed = 0;
    for (std::size_t line = 0; line < 8; ++line) {
      if ((lines >> line & 1) == 0) {
        closed |= keyboard_.line(line);
        if (keyboard_.pressed(escape_key_)) {
          closed |= line == 4 ? 0x10u : line == 7 ? 0x20u : 0u; // the matrix has Ctrl and C for it
        }
      }
    }
    return static_cast<std::uint8_t>(~closed);
  }

  std::uint8_t next_typed() {
    polled_ = true;
    if (typed_count_ == 0) {
      return 0;
    }
    const std::uint8_t first = typed_.front();
    std::shift_left(typed_.begin(), typed_.end(), 1);
    --typed_count_;
    return first;
  }
  void type(std::uint8_t character) {
    if (typed_count_ < typed_.size()) {
      typed_[typed_count_++] = character;
    }
  }

  [[nodiscard]] std::uint8_t character_of(const TypingKey& key) const {
    std::uint8_t character = keyboard_.pressed(shift_key_) ? key.shifted : key.plain;
    if (keyboard_.pressed(control_key_)) {
      if (character == '@') {
        return 0x80;
      }
      if (character >= 'a' && character <= 'z') {
        character = static_cast<std::uint8_t>(character - 'a' + 1);
      } else if (character >= 'A' && character <= '_') {
        character = static_cast<std::uint8_t>(character - 'A' + 1);
      }
    }
    const std::uint8_t small = character | 0x20;
    return caps_lock_ && small >= 'a' && small <= 'z' ? static_cast<std::uint8_t>(character ^ 0x20) : character;
  }

  void sample_typing() {
    constexpr std::uint8_t kRepeats = 0x04; // of the key mode
    constexpr std::uint8_t kFirstRepeat = 30;
    constexpr std::uint8_t kNextRepeat = 3;
    const bool caps = keyboard_.pressed(caps_key_);
    caps_lock_ = caps_lock_ != (caps && !caps_down_);
    caps_down_ = caps;
    for (std::size_t index = 0; index < typing_keys_.size(); ++index) {
      const TypingKey& key = typing_keys_[index];
      const bool down = keyboard_.pressed(key.key);
      const bool before = std::exchange(keys_down_[index], static_cast<std::uint8_t>(down)) != 0;
      if (down && !before) {
        if (key.key == escape_key_ && keyboard_.pressed(control_key_)) {
          reset_line();
          return;
        }
        repeating_ = 0;
        if (key.key == tab_key_ && keyboard_.pressed(control_key_)) {
          continue; // the coprocessor's own
        }
        const std::uint8_t character = character_of(key);
        if (composing_ != 0) {
          repeating_ = aquariusplus::compose(std::exchange(composing_, std::uint8_t{0}), character);
        } else if (keyboard_.pressed(compose_key_)) {
          composing_ = character;
        } else {
          repeating_ = character;
        }
        if (repeating_ == 0xFF) { // not passed on, though " and y make it
          repeating_ = 0;
        }
        if (repeating_ != 0) {
          repeat_wait_ = kFirstRepeat;
          type(repeating_);
        }
      } else if (before && !down) {
        repeating_ = 0;
      }
    }
    if (repeating_ != 0 && repeat_wait_-- == 0) {
      repeat_wait_ = kNextRepeat - 1;
      if ((coprocessor_.key_mode() & kRepeats) != 0) {
        type(repeating_);
      }
    }
  }

  void add_controller(Controller& controller, const std::string& player) {
    for (std::size_t index = 0; index < kDiscNames.size(); ++index) {
      controller.disc[index] = controller_.add_button(player + kDiscNames[index], "Controllers");
    }
    for (std::size_t index = 0; index < kKeyNames.size(); ++index) {
      controller.keys[index] = controller_.add_button(player + kKeyNames[index], "Controllers");
    }
    static constexpr std::array<const char*, 6> kPadAxisNames = {"LStick X", "LStick Y",     "RStick X",
                                                                 "RStick Y", "Left Trigger", "Right Trigger"};
    static constexpr std::array<emu::AxisSpec, 6> kPadAxisSpecs = {
        emu::AxisSpec{-127, 127, 0}, emu::AxisSpec{-127, 127, 0}, emu::AxisSpec{-127, 127, 0},
        emu::AxisSpec{-127, 127, 0}, emu::AxisSpec{0, 255, 0},    emu::AxisSpec{0, 255, 0}};
    for (std::size_t index = 0; index < kPadAxisNames.size(); ++index) {
      controller.pad_axes[index] =
          controller_.add_axis(player + kPadAxisNames[index], kPadAxisSpecs[index], "Controllers");
    }
  }

  void sample(const InputFrame& input) {
    keyboard_.sample(input);
    sample_typing();
    for (std::size_t player = 0; player < controllers_.size(); ++player) {
      Controller& controller = controllers_[player];
      std::uint8_t closed = 0;
      Coprocessor::Pad pad;
      int ways = 0;
      for (std::size_t index = 0; index < controller.disc.size(); ++index) {
        if (input.pressed(controller.disc[index])) {
          closed |= kDiscBits[index];
          pad.buttons |= kPadDiscBits[index];
          ++ways;
        }
      }
      closed |= ways == 2 ? kDiagonal : 0;
      for (std::size_t index = 0; index < controller.keys.size(); ++index) {
        if (input.pressed(controller.keys[index])) {
          closed |= kKeyBits[index];
          pad.buttons |= kPadKeyBits[index];
        }
      }
      pad.sticks = {static_cast<std::int8_t>(input.axis(controller.pad_axes[0])),
                    static_cast<std::int8_t>(input.axis(controller.pad_axes[1])),
                    static_cast<std::int8_t>(input.axis(controller.pad_axes[2])),
                    static_cast<std::int8_t>(input.axis(controller.pad_axes[3]))};
      pad.triggers = {static_cast<std::uint8_t>(input.axis(controller.pad_axes[4])),
                      static_cast<std::uint8_t>(input.axis(controller.pad_axes[5]))};
      controller.lines = static_cast<std::uint8_t>(~closed);
      coprocessor_.set_pad(player, pad);
    }
    std::uint8_t buttons = 0;
    for (std::size_t index = 0; index < mouse_buttons_.size(); ++index) {
      buttons |= static_cast<std::uint8_t>(input.pressed(mouse_buttons_[index]) ? 1 << index : 0);
    }
    coprocessor_.move_mouse(input.axis(mouse_axes_[0]), input.axis(mouse_axes_[1]), input.axis(mouse_wheel_), buttons);
  }

  // ---- emu::OnScreenKeyboard and emu::DriveLight ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"aquariusplus"}; }
  [[nodiscard]] bool light_on() const override { return light_; }
  [[nodiscard]] std::string light_label() const override { return "SD card"; }

  const bool mini_; // its Z80 is inside the FPGA, and it has no cartridges or cassettes
  Cpu cpu_;
  std::vector<std::uint8_t> boot_;
  Video video_;
  Coprocessor coprocessor_;
  MatrixKeyboard keyboard_;
  std::vector<TypingKey> typing_keys_;
  std::size_t shift_key_ = 0;
  std::size_t control_key_ = 0;
  std::size_t caps_key_ = 0;
  std::size_t compose_key_ = 0;
  std::size_t tab_key_ = 0;
  std::size_t escape_key_ = 0;
  std::array<Controller, Coprocessor::kPads> controllers_;
  std::array<std::size_t, 2> mouse_axes_{};
  std::array<std::size_t, 3> mouse_buttons_{};
  std::size_t mouse_wheel_ = 0;
  ImageFileSlot card_slot_;
  ImageSlot cartridge_slot_;
  Cassette cassette_;
  SlotBay bay_;
  std::array<devices::Ay3891x, 2> psgs_;
  devices::Dac8 dac_{"dac"};
  devices::OneBitBeeper speaker_{"speaker"};

  std::vector<std::uint8_t> ram_ = std::vector<std::uint8_t>(kRamSize);
  std::vector<std::uint8_t> cartridge_;
  std::array<std::uint8_t, 4> banks_{};
  std::uint8_t control_ = 0; // port FB
  bool warm_ = false;        // the last reset was not the power's
  bool reset_wanted_ = false;
  bool fastest_ = false;
  int cycle_ = kNormalCycle;

  int line_end_ = kLineTicks; // in the frame
  int line_ = 0;              // of the picture
  int second_ = 0;            // ticks of the clock's
  std::int64_t line_busy_until_ = 0;

  std::array<std::uint8_t, 16> typed_{};
  std::uint8_t typed_count_ = 0;
  std::array<std::uint8_t, 128> keys_down_{};
  std::uint8_t composing_ = 0; // the first of two characters, typed with the right Alt
  bool caps_lock_ = false;
  bool caps_down_ = false;
  std::uint8_t repeating_ = 0;
  std::uint8_t repeat_wait_ = 0;

  Calendar start_time_;
  bool light_ = false;
  bool wide_ = true;
  bool accelerate_ = true;
  bool running_ = false; // a cartridge put in now switches the power

  Z80TapeSkip tape_skip_{kPollLoops, kTickHz / 50};
  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain video_domain_{"VRAM", video_.vram()};
  ByteSpanDomain text_domain_{"Text", video_.text()};
  ByteSpanDomain character_domain_{"Characters", video_.characters()};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->peek(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->poke(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->write_port(static_cast<std::uint8_t>(port), value);
}
void Link::OnExecFetch(std::uint16_t address) { machine_->instruction_start(address); }

class AquariusPlusFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"aquariusplus",
                                "",
                                "Aquarius+",
                                "Aquarius+",
                                "Frank van den Hoef (MIT) and Vitrine contributors",
                                "A modern expanded version of Mattel's Aquarius, with 512K of memory, sprites, tiles, "
                                "bitmap graphics, six sound channels and an SD card.",
                                "Frank van den Hoef",
                                2023};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "Zilog Z80, 3.58 or 7.16 MHz", "FPGA: text, tiles, bitmaps, 64 sprites", "Two AY-3-8910, DAC", "512K",
         "SD card, Aquarius cartridge, cassette"},
        {kMini, "Z80 in the FPGA, to 28.6 MHz", "", "", "", "SD card"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model",
                      "The Mini's processor is in its FPGA and has a faster speed. It has no cartridge port and no "
                      "cassette sockets.",
                      "standard", {{"standard", "Aquarius+"}, {kMini, "Aquarius+ Mini"}});
      schema.add_string("clock", "Clock start",
                        "The date and time when the power comes on (YYYY-MM-DD HH:MM:SS). The real machine gets them "
                        "from the network.",
                        "2024-07-28 12:00:00");
      schema
          .add_bool("accelerate", "Accelerate cassette loading",
                    "BASIC's waiting loops are cut short while a tape plays; the memory loaded is identical. Off, a "
                    "tape loads in real time.",
                    true)
          .for_models({"standard"});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_enum("picture", "Picture", "The width of the VGA signal. 640 dots leave out some of the border.",
                      "704", {{"704", "704 dots"}, {"640", "640 dots"}});
      schema.add_int("volume", "Sound volume", "Both AY-3-8910s, the DAC and the speaker.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {kBootRom, "Aquarius+ boot ROM", true, {{kBootSha1, kBootSize, "FPGA core 1.0"}}},
        {kBuiltInFiles, "Aquarius+ system files (romfs.bin)", true, {{kFilesSha1, kFilesSize, "V1.8, plusBASIC 0.71"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = MatrixKeyboard::bindings(aquariusplus::keyboard_rows());
    for (const char* player : {"1", "2"}) {
      const std::string control = std::string("P") + player + " ";
      const std::string pad = std::string("Pad") + player + " ";
      for (const char* way : kDiscNames) {
        bindings[control + way] = pad + way + ", " + pad + "LStick" + way;
      }
      constexpr std::array<const char*, 6> kPadButtons = {"A", "B", "X", "Y", "LB", "RB"};
      for (std::size_t index = 0; index < kKeyNames.size(); ++index) {
        bindings[control + kKeyNames[index]] = pad + kPadButtons[index];
      }
    }
    for (const char* button : {"Left", "Right", "Middle"}) {
      bindings[std::string("P1 Mouse ") + button] = std::string("Mouse ") + button;
    }
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<AquariusPlus>(params);
  }
};

} // namespace

const emu::CoreFactory& aquariusplus_factory() {
  static const AquariusPlusFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
