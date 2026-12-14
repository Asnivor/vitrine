// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Juergen Buchmueller, Dirk Best
// Derived from: MAME src/mame/sharp/mz700.cpp and mz700_m.cpp
// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Miodrag Milanovic
// Derived from: MAME src/mame/sharp/mz80.cpp, mz80_m.cpp and mz80_v.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/mz/mz.h"

#include "common/hash.h"
#include "cores/mz/cassette.h"
#include "cores/mz/keyboard.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/crt_monitor/crt_monitor.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <bit>
#include <stdexcept>

namespace vitrine::cores {
namespace {
using namespace vitrine::emu;

constexpr int kMasterHz = 17'734'470;
constexpr int kColourHz = kMasterHz / 5;
constexpr int kMonoHz = 2'000'000;
constexpr int kLineDots = 568;
constexpr int kPalLines = 312;
constexpr int kMonoLines = 262;
constexpr int kColumns = 40;
constexpr int kWidth = kColumns * 8;
constexpr int kHeight = 25 * 8;
constexpr int kVideo = 0xd000;
constexpr int kAttributes = 0xd800;
constexpr int kPeripheral = 0xe000;
constexpr int kTimer = 0xe004;
constexpr int kStrobe = 0xe008;
constexpr int kScroll = 0x117d;
constexpr int kRomSize = 0x1000;
constexpr int kCursorReset = 0x80;
constexpr int kMotorPulse = 0x08;
constexpr int kInterruptEnable = 0x04;
constexpr int kWriteData = 0x02;
constexpr int kMotor = 0x10;
constexpr int kReadData = 0x20;
constexpr int kCursor = 0x40;
constexpr int kBlank = 0x80;
constexpr int kSoundGate = 1;
constexpr int kMonitorMark = 0x04ec; // SP-1002, 1Z-013A and 1Z-009B
constexpr int kDesktopMark = 0x04e3; // SA-1510
constexpr int kBasicMark = 0x0a8c;   // 1Z-013B

enum BankPort { kLowRam = 0xe0, kHighRam, kMonitor, kDisplay, kNormal, kLock, kUnlock };

// Sharp service manual section 4-2. G, R, B in descending bit order.
constexpr std::uint32_t kPalette[] = {0xff000000, 0xff0000ff, 0xffff0000, 0xffff00ff,
                                      0xff00ff00, 0xff00ffff, 0xffffff00, 0xffffffff};

devices::CrtMonitor::Profile profile(int lines) {
  devices::CrtMonitor::Profile tube;
  tube.line_pixels = tube.buffer_width = kLineDots;
  tube.pixel_hz = lines == kPalLines ? kMasterHz / 2 : kLineDots * lines * 60;
  tube.field_lines = lines;
  tube.buffer_lines = 2 * lines;
  tube.trim_left = tube.trim_right = (kLineDots - 384) / 2;
  // The beam starts at the end of the three-line sync pulse. Each
  // scanline occupies two rows in the CRT buffer.
  tube.trim_top = lines - 240 - 6;
  tube.trim_bottom = lines - 240 + 6;
  return tube;
}

class Mz;

struct Link {
  Mz* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xFF; } // (nothing drives the bus: IM 1, or &FF in IM 2)
  void OnExecFetch(std::uint16_t address);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

// Sharp's clean computers share the same I/O page. One ExecuteOne per T-state,
// carrying fractional clocks across lines. The CRT sees the entire raster,
// including the time the display grants video memory to the CPU.
class Mz final : public Core,
                 private MemoryDomains,
                 private MediaBay,
                 private OnScreenKeyboard,
                 private DriveLight,
                 private TapeDeckStatus,
                 private Debuggable,
                 private Disassembler,
                 private Tracer,
                 private ExecHooks {
  friend struct Link;
  friend class devices::Ppi8255<Mz>;

public:
  explicit Mz(const CoreCreateParams& params)
      : model_(params.sync_settings.get_string("model")), colour_(model_.starts_with("MZ-700")),
        clock_hz_(colour_ ? kColourHz : kMonoHz), lines_(colour_ ? kPalLines : kMonoLines), monitor_(profile(lines_)),
        keyboard_(controller_, model_), deck_(tape_link_, clock_hz_ / 3'500'000.0) {
    const std::string id = model_ == "MZ-700"    ? "700"
                           : model_ == "MZ-700J" ? "700j"
                           : model_ == "MZ-80A"  ? "80a"
                                                 : "80k";
    const auto load = [&](const std::string& part, auto& destination, std::size_t size) {
      const auto data = params.firmware ? params.firmware("mz." + part) : std::nullopt;
      if (!data || data->size() != size) {
        throw std::runtime_error(model_ +
                                 (part.ends_with("cg") ? " needs its character ROM" : " needs its monitor ROM"));
      }
      std::copy(data->begin(), data->end(), destination.begin());
    };
    load(id, rom_, kRomSize);
    load(id + "cg", font_, colour_ ? kRomSize : kRomSize / 2);
    accelerate_ = params.sync_settings.get_bool("accelerate");
    bus_.machine_ = this;
    tape_link_.machine_ = this;
    synth_.set_rates(clock_hz_, kAudioSampleRate);
    for (const char* label :
         {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
      tape_buttons_.push_back(controller_.add_button(label, "Tape"));
    }
    reset_button_ = controller_.add_button("Reset", "Power");
    power_button_ = controller_.add_button("Power", "Power");
    reset(true);
  }

  const ControllerDefinition& controller() const override { return controller_; }
  std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  KeyboardStyle keyboard_style() const override { return {colour_ ? "mz700" : "mz80k"}; }
  Rational refresh_rate() const override {
    return colour_ ? Rational{kMasterHz, 2 * kLineDots * kPalLines} : Rational{60, 1};
  }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  AudioView audio() const override { return {audio_}; }
  VideoView video() const override {
    return {monitor_.picture().data(),
            monitor_.width(),
            monitor_.height(),
            monitor_.width(),
            monitor_.width(),
            monitor_.virtual_height(),
            2};
  }
  void put_settings(const SettingsValues&) override {}

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    const bool power = input.pressed(power_button_);
    const bool restart = input.pressed(reset_button_);
    if ((power && !power_held_) || (restart && !reset_held_)) {
      reset(power);
    }
    power_held_ = power;
    reset_held_ = restart;
    keyboard_.sample(input);
    for (std::size_t index = 0; index < tape_buttons_.size(); ++index) {
      const bool down = input.pressed(tape_buttons_[index]);
      if (down && !tape_held_[index]) {
        tape_button(static_cast<int>(index));
      }
      tape_held_[index] = down;
    }
    polled_ = false;
    const auto start = now();
    const int top = (lines_ - kHeight) / 2;
    for (int line = 0; line < lines_; ++line) {
      const int y = line - top;
      vblank_ = y < 0 || y >= kHeight;
      draw_line(line, y, flags.render_video);
      // 568 dots at master/2 against the CPU's master/5.
      fraction_ += colour_ ? kLineDots * 2 : kMonoHz;
      const int denominator = colour_ ? 5 : lines_ * 60;
      const int cycles = fraction_ / denominator;
      fraction_ %= denominator;
      const int left = (cycles - cycles * kWidth / kLineDots) / 2;
      for (int cycle = 0; cycle < cycles; ++cycle) {
        hblank_ = cycle < left || cycle >= cycles - left;
        if (reset_held_ || video_wait()) {
          ++cpu_.TotalExecutedCycles;
        } else {
          cpu_.ExecuteOne();
        }
        tick(static_cast<std::uint32_t>(now() - start - 1));
      }
    }
    if (deck_.playing()) {
      deck_.ear_bit(now());
    }
    monitor_.end_frame();
    const auto cycles = static_cast<std::uint32_t>(now() - start);
    audio_ = synth_.end_frame(cycles);
    if (!flags.render_audio) {
      audio_ = {};
    }
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, cycles};
  }

private:
  std::int64_t now() const { return cpu_.TotalExecutedCycles; }

  void reset(bool power) {
    if (power) {
      ram_.fill(0);
      video_.fill(0);
    }
    cpu_.ResetLine();
    ppi_.reset();
    timer_.reset();
    timer_.gate(1, true);
    timer_.gate(2, true);
    bank(kNormal);
    keyboard_row_ = 0;
    port_c_ = 0;
    cursor_phase_ = 0;
    cursor_enabled_ = false;
    audio_divider_ = false;
    sound_gate_ = false;
  }

  bool video_wait() const {
    // Service manual p.6, HBLK versus BLNK. Assert WAIT on a video bus
    // request during display. MEMRQ holds the high-byte register at T1.
    if (!colour_ || !display_ || locked_ || hblank_ || vblank_) {
      return false;
    }
    const auto request = cpu_.MEMRQ[static_cast<std::size_t>(cpu_.bus_pntr)];
    return request != 0 && request < cpu_.Regs.size() && (cpu_.Regs[request] & 0xf0) == (kVideo >> 8);
  }

  void tick(std::uint32_t time) {
    // Service manual pp.5 and 14, PAL LOAD = 1.108404 MHz and CLK1 = H.
    // On the 80K the 8 MHz crystal supplies /4 and /256 (MAME mz80).
    sound_phase_ += colour_ ? 5 : 16;
    if (sound_phase_ >= 16) {
      sound_phase_ -= 16;
      // MZ-80K service manual p.8. A divide-by-two flip-flop follows
      // OUT0. On the 700 OUT0 feeds the amplifier directly (p.31).
      if (timer_.clock(0) != 0) {
        audio_divider_ = !audio_divider_;
      }
      const bool high = sound_gate_ && (colour_ ? timer_.output(0) : audio_divider_);
      if (high != speaker_) {
        const int delta = high ? 6000 : -6000;
        synth_.add_delta(time, delta, delta);
        speaker_ = high;
      }
    }
    clock_phase_ += colour_ ? 5 : 1;
    const int divider = colour_ ? kLineDots * 2 : 64;
    if (clock_phase_ >= divider) {
      clock_phase_ -= divider;
      if (timer_.clock(1) != 0) {
        timer_.clock(2);
      }
    }
    cpu_.FlagI = (!colour_ || (port_c_ & kInterruptEnable) != 0) && timer_.output(2);
    if (cursor_enabled_) {
      cursor_phase_ += 3; // 556, 1.5 cycles per second
      cursor_phase_ %= clock_hz_ * 2;
    }
    tempo_phase_ = (tempo_phase_ + 64) % (clock_hz_ * 2);
  }

  void draw_line(int line, int y, bool render) {
    // SA-1510 keeps the display origin at &117D (MAME screen_update_mz80a).
    const int origin = model_ == "MZ-80A" ? ram_[kScroll] | (ram_[kScroll + 1] << 8) : 0;
    constexpr int kLeft = (kLineDots - kWidth) / 2;
    for (int dot = 0; dot < kLineDots; ++dot) {
      const int x = dot - kLeft;
      std::uint32_t pixel = kPalette[0];
      if (render && !vblank_ && x >= 0 && x < kWidth) {
        const int cell = (origin + y / 8 * kColumns + x / 8) & 0x7ff;
        const auto attribute = colour_ ? video_[kAttributes - kVideo + cell] : 0;
        const int character = video_[cell] | ((attribute & 0x80) << 1); // ATB selects CG bank
        const auto bits = font_[character * 8 + y % 8];
        const auto ink = colour_ ? kPalette[(attribute >> 4) & 7] : 0xff66ff88;
        // CG ROM &0029, the upright of E, is &02 on both 700s but
        // &40 on the K and A. The shift registers run opposite ways.
        const int mask = colour_ ? 1 << (x % 8) : 0x80 >> (x % 8);
        pixel = (bits & mask) != 0 ? ink : kPalette[attribute & 7];
      }
      monitor_.video_clock(pixel, dot >= kLineDots - 46 && dot < kLineDots - 6, line < 3, render);
    }
  }

  // MZ-700 memory switching, service manual p.7. Writes always
  // reach the RAM behind the monitor. E6 restores the previous upper bank.
  void bank(int port) {
    switch (port) {
    case kLowRam:
      rom_enabled_ = false;
      break;
    case kMonitor:
      rom_enabled_ = true;
      break;
    case kNormal:
      rom_enabled_ = true;
      display_ = true;
      locked_ = false;
      break;
    case kHighRam:
    case kDisplay:
      if (!locked_) {
        display_ = port == kDisplay;
      }
      break;
    case kLock:
      locked_ = true;
      break;
    case kUnlock:
      locked_ = false;
      break;
    }
  }

  std::uint8_t peek_bus(std::uint16_t address) const {
    if (address < kRomSize && rom_enabled_) {
      return rom_[address];
    }
    if (address >= kVideo) {
      if (locked_) {
        return 0xff;
      }
      if (display_) {
        return address < (colour_ ? kPeripheral : kAttributes) ? video_[address - kVideo] : 0xff;
      }
    }
    return ram_[address];
  }

  int decode(int address) const { return colour_ ? kPeripheral | (address & 15) : address; }

  std::uint8_t read(std::uint16_t address) {
    if (address < kPeripheral || !display_ || locked_) {
      return peek_bus(address);
    }
    const int device = decode(address);
    if (device < kTimer) {
      return static_cast<std::uint8_t>(ppi_.read(device & 3));
    }
    if (device < kStrobe) {
      return timer_.read(device & 3);
    }
    if (device < kStrobe + 4) {
      polled_ = polled_ || colour_;
      const int pins = colour_ ? keyboard_.joystick() | (hblank_ ? kBlank : 0) : 0x7e;
      return static_cast<std::uint8_t>(pins | (tempo_phase_ >= clock_hz_ ? 1 : 0));
    }
    return 0xff;
  }

  void write(std::uint16_t address, std::uint8_t value) {
    if (address < kVideo || (!display_ && !locked_)) {
      if (colour_ || address >= kRomSize) {
        ram_[address] = value;
      }
    } else if (!locked_ && address < (colour_ ? kPeripheral : kAttributes)) {
      video_[address - kVideo] = value;
    } else if (!locked_ && address >= kPeripheral) {
      const int device = decode(address);
      if (device < kTimer) {
        ppi_.write(device & 3, value);
        if (device == kPeripheral + 3 && (value & 0x80) != 0) {
          port_c_ = 0; // 8255 mode set clears the output latches.
          ppi_port_a_output(0);
        }
      } else if (device < kStrobe) {
        timer_.write(device & 3, value);
      } else if (device < kStrobe + 4) {
        sound_gate_ = (value & kSoundGate) != 0;
        timer_.gate(0, sound_gate_);
      }
    }
  }

  // MZ-700 service manual pp.12-14, MZ-80K service manual p.7.
  void ppi_port_a_output(int value) {
    keyboard_row_ = value & 15;
    cursor_enabled_ = !colour_ || (value & kCursorReset) != 0;
    if (!cursor_enabled_) {
      cursor_phase_ = 0;
    }
  }
  int ppi_port_a_input() const { return 0xff; }
  int ppi_port_b_input() {
    polled_ = true;
    return keyboard_.row(keyboard_row_);
  }
  int ppi_port_c_pins() {
    int pins = vblank_ ? kBlank : 0;
    if (cursor_phase_ >= clock_hz_) {
      pins |= kCursor;
    }
    if (deck_.playing() || deck_.recording()) {
      pins |= kMotor;
      if (deck_.playing() && deck_.ear_bit(now())) {
        pins |= kReadData;
      }
    }
    return pins;
  }
  void ppi_port_c_output(int value, bool lower, bool) {
    if (!lower) {
      return;
    }
    // PC3 clocks the motor flip-flop, PC4 reads it back (mz700_m.cpp).
    if ((value & kMotorPulse) != 0 && (port_c_ & kMotorPulse) == 0 && play_pressed_) {
      if (deck_.playing()) {
        deck_.stop(false);
      } else {
        deck_.play();
      }
    }
    if (deck_.recording()) {
      deck_.record_level(((value & kWriteData) != 0) == colour_, now());
    }
    port_c_ = value;
  }

  // After the motor check and before the CALL to find the tape mark, BC
  // is the requested length and HL the destination. Rejoin at XOR A before
  // POP HL/BC/DE so the monitor handles the motor, interrupts and return.
  void accelerate_load(std::uint16_t address) {
    // 1Z-013B copies its own loader to low RAM. &0a8c calls the mark
    // and data readers conditionally, then &0a92 branches to motor stop.
    constexpr std::array<std::uint8_t, 6> kReadCalls{0xd4, 0x2a, 0x0c, 0xd4, 0x66, 0x0c};
    const bool basic = !rom_enabled_ && address == kBasicMark && (cpu_.Regs[Cpu::F] & 1) == 0 &&
                       std::equal(kReadCalls.begin(), kReadCalls.end(), ram_.begin() + kBasicMark);
    const int checksum_address = basic ? 0x0ebf : 0x1197;
    const bool desktop = model_ == "MZ-80A";
    const int mark = desktop ? kDesktopMark : kMonitorMark;
    const int success = desktop ? 0x0551 : colour_ ? 0x0553 : 0x0562;
    const bool monitor = rom_enabled_ && address == mark && rom_[mark] == 0xcd && rom_[success] == 0xaf;
    if (!accelerate_ || (!monitor && !basic) || !deck_.playing()) {
      return;
    }
    const auto index = static_cast<std::size_t>(deck_.current_block());
    const auto& blocks = deck_.blocks();
    if (index >= blocks.size() || blocks[index].type != devices::TapeBlockType::PureData) {
      return; // Sampled recordings always go through the ROM.
    }
    const auto& data = blocks[index].data;
    if (data.size() != cpu_.reg16(Cpu::C, Cpu::B)) {
      return;
    }
    auto destination = cpu_.reg16(Cpu::L, Cpu::H);
    int checksum = 0;
    for (auto byte : data) {
      write(destination++, byte);
      checksum += std::popcount(byte);
    }
    ram_[checksum_address] = static_cast<std::uint8_t>(checksum);
    ram_[checksum_address + 1] = static_cast<std::uint8_t>(checksum >> 8);
    deck_.set_current_block(static_cast<int>(index + 1));
    if (basic) {
      cpu_.set_reg16(Cpu::F, Cpu::A, 0x0044); // XOR A at &0CA8
      cpu_.RegPC = static_cast<std::uint16_t>(kBasicMark + kReadCalls.size());
    } else {
      cpu_.RegPC = static_cast<std::uint16_t>(success);
    }
  }

  void sync_state(StateArchive& archive) override {
    archive.section("mz", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("video", std::span(video_));
      archive.sync_array("tape_held", std::span(tape_held_));
      archive.sync("frame", counters_.frame);
      archive.sync("lag_count", counters_.lag_count);
      archive.sync("is_lag", counters_.is_lag);
      archive.sync("fraction", fraction_);
      archive.sync("sound_phase", sound_phase_);
      archive.sync("clock_phase", clock_phase_);
      archive.sync("cursor_phase", cursor_phase_);
      archive.sync("cursor_enabled", cursor_enabled_);
      archive.sync("tempo_phase", tempo_phase_);
      archive.sync("sound_gate", sound_gate_);
      archive.sync("speaker", speaker_);
      archive.sync("audio_divider", audio_divider_);
      archive.sync("keyboard_row", keyboard_row_);
      archive.sync("port_c", port_c_);
      archive.sync("rom_enabled", rom_enabled_);
      archive.sync("display", display_);
      archive.sync("locked", locked_);
      archive.sync("reset_held", reset_held_);
      archive.sync("power_held", power_held_);
      archive.sync("play_pressed", play_pressed_);
      cpu_.sync_state(archive);
      timer_.sync_state(archive);
      ppi_.sync_state(archive);
      synth_.sync_state(archive);
      monitor_.sync_state(archive);
      const auto previous = tapes_.current();
      tapes_.sync_state(archive, "mz/tape");
      if (archive.is_reading() && previous != tapes_.current()) {
        load_tape();
      }
      deck_.sync_state(archive);
    });
  }

  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(this);
    case ServiceId::OnScreenKeyboard:
      return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(this);
    case ServiceId::TapeDeck:
      return static_cast<TapeDeckStatus*>(this);
    case ServiceId::Debuggable:
      return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler:
      return static_cast<Disassembler*>(this);
    case ServiceId::Tracer:
      return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks:
      return static_cast<ExecHooks*>(this);

    default:
      return nullptr;
    }
  }

  struct TapeLink final : devices::TapeHost {
    Mz* machine_ = nullptr;
    std::int64_t total_cycles() const override { return machine_->now(); }
  };

  void tape_button(int button) {
    play_pressed_ = button == 0;
    switch (button) {
    case 0:
      deck_.play();
      break;
    case 1:
      deck_.stop();
      break;
    case 2:
      deck_.rewind();
      break;
    case 3:
      deck_.skip_block(true);
      break;
    case 4:
      deck_.skip_block(false);
      break;
    case 5:
      deck_.record();
      break;
    default:
      break;
    }
  }

  void load_tape() {
    deck_.eject();
    if (const auto* entry = tapes_.current_entry()) {
      deck_.load(entry->value);
    }
  }

  static constexpr std::size_t kTapeSlot = 0;
  std::span<const MediaSlot> slots() const override { return slots_; }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot != kTapeSlot) {
      throw std::out_of_range("No such cassette deck");
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const auto index = tapes_.add(std::move(name), hash, mz::read_cassette(image));
    if (!tapes_.current()) {
      select(slot, index);
    }
    return index;
  }
  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == kTapeSlot) {
      play_pressed_ = false;
      tapes_.set_current(index);
      load_tape();
    }
  }
  void remove(std::size_t slot, std::size_t index) override {
    if (slot == kTapeSlot) {
      if (tapes_.current() == index) {
        select(slot, std::nullopt);
      }
      tapes_.remove(index);
    }
  }
  std::vector<std::string> queue(std::size_t) const override { return tapes_.names(); }
  std::optional<std::size_t> current(std::size_t) const override { return tapes_.current(); }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != kTapeSlot || position >= deck_.blocks().size()) {
      return false;
    }
    deck_.set_current_block(static_cast<int>(position));
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == kTapeSlot && deck_.loaded()
               ? std::optional<std::size_t>(static_cast<std::size_t>(deck_.current_block()))
               : std::nullopt;
  }
  [[nodiscard]] std::size_t media_slot() const override { return kTapeSlot; }
  [[nodiscard]] bool loaded() const override { return deck_.loaded(); }
  [[nodiscard]] bool playing() const override { return deck_.playing(); }
  [[nodiscard]] int current_block() const override { return deck_.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    for (const auto& block : deck_.blocks()) {
      std::string title;
      for (const auto& [kind, value] : block.info) {
        if (kind == devices::TapeInfo::Title) {
          title = value;
        }
      }
      out.push_back(title.empty() ? devices::tape_block_type_name(block.type) : title);
    }
    return out;
  }
  [[nodiscard]] double position_seconds() const override {
    return static_cast<double>(deck_.elapsed_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] double length_seconds() const override {
    return static_cast<double>(deck_.length_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] Controls controls() const override {
    return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }
  [[nodiscard]] bool tape_recording() const override { return deck_.recording(); }
  std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot != kTapeSlot || tapes_.current() != index || !deck_.has_recordings()) {
      return std::nullopt;
    }
    return Written{devices::write_csw(deck_.blocks()), "csw"};
  }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};
  }

  bool light_on() const override { return deck_.playing() || deck_.recording(); }
  std::string light_label() const override { return "Tape"; }

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& cpu = cpu_;
    using C = Cpu;
    auto r16 = [&](std::uint16_t lo, std::uint16_t hi) -> std::uint64_t { return cpu.reg16(lo, hi); };
    return {{"A", cpu.Regs[C::A], 8},
            {"F", cpu.Regs[C::F], 8},
            {"AF", r16(C::F, C::A), 16},
            {"BC", r16(C::C, C::B), 16},
            {"DE", r16(C::E, C::D), 16},
            {"HL", r16(C::L, C::H), 16},
            {"IX", r16(C::Ixl, C::Ixh), 16},
            {"IY", r16(C::Iyl, C::Iyh), 16},
            {"SP", r16(C::SPl, C::SPh), 16},
            {"PC", r16(C::PCl, C::PCh), 16},
            {"I", cpu.Regs[C::I], 8},
            {"R", cpu.Regs[C::R], 8},
            {"Shadow AF", r16(C::F_s, C::A_s), 16},
            {"Shadow BC", r16(C::C_s, C::B_s), 16},
            {"Shadow DE", r16(C::E_s, C::D_s), 16},
            {"Shadow HL", r16(C::L_s, C::H_s), 16},
            {"IM", static_cast<std::uint64_t>(cpu.InterruptMode()), 8},
            {"IFF1", cpu.IFF1() ? 1u : 0u, 1},
            {"IFF2", cpu.IFF2() ? 1u : 0u, 1}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& cpu = cpu_;
    using C = Cpu;
    const auto v16 = static_cast<std::uint16_t>(value);
    const auto v8 = static_cast<std::uint16_t>(value & 0xFF);
    struct Pair {
      std::string_view name;
      std::uint16_t lo, hi;
    };
    static constexpr Pair kPairs[] = {{"AF", C::F, C::A},     {"BC", C::C, C::B},     {"DE", C::E, C::D},
                                      {"HL", C::L, C::H},     {"IX", C::Ixl, C::Ixh}, {"IY", C::Iyl, C::Iyh},
                                      {"SP", C::SPl, C::SPh}, {"PC", C::PCl, C::PCh}};
    for (const auto& pair : kPairs) {
      if (name == pair.name) {
        cpu.set_reg16(pair.lo, pair.hi, v16);
        return true;
      }
    }
    struct Single {
      std::string_view name;
      std::uint16_t r;
    };
    static constexpr Single kSingles[] = {{"A", C::A}, {"F", C::F}, {"I", C::I}, {"R", C::R}};
    for (const auto& single : kSingles) {
      if (name == single.name) {
        cpu.Regs[single.r] = v8;
        return true;
      }
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(now()); }

  [[nodiscard]] std::string cpu_name() const override { return "Z80"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    auto instruction = devices::disassemble_z80(static_cast<std::uint16_t>(address), peek());
    return {std::move(instruction.text), instruction.length};
  }
  [[nodiscard]] std::string trace_header() const override { return devices::kZ80TraceHeader; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override {
    trace_sink_ = std::move(sink);
    hook_cpu();
  }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override {
    exec_hook_ = std::move(hook);
    hook_cpu();
  }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_hook_ = std::move(hook);
    hook_cpu();
    return true;
  }
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override {
    port_write_hook_ = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_access_hook_ = std::move(hook);
    return true;
  }
  void hook_cpu() {
    if (!trace_sink_ && !exec_hook_ && !step_hook_) {
      cpu_.TraceCallback = nullptr;
      return;
    }
    cpu_.TraceCallback = [this](const char* event) {
      if (event != nullptr) {
        if (trace_sink_) {
          trace_sink_({event, {}});
        }
        interrupt_taken_ = true;
        return;
      }
      const auto pc = cpu_.reg16(Cpu::PCl, Cpu::PCh);
      if (trace_sink_) {
        trace_sink_({devices::z80_trace_disassembly(pc, peek()), devices::z80_trace_registers(cpu_)});
      }
      if (exec_hook_) {
        exec_hook_(pc);
      }
      if (step_hook_) {
        step_hook_({pc, cpu_.reg16(Cpu::SPl, Cpu::SPh), interrupt_taken_});
      }
      interrupt_taken_ = false;
    };
  }
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek() const {
    return [this](std::uint16_t address) { return peek_bus(address); };
  }

  struct Bus final : MemoryDomain {
    Mz* machine_ = nullptr;
    std::string_view name() const override { return "System Bus"; }
    std::uint64_t size() const override { return 65536; }
    std::uint8_t peek(std::uint64_t address) const override {
      return machine_->peek_bus(static_cast<std::uint16_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_->write(static_cast<std::uint16_t>(address), value);
    }
  };
  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &ram_domain_; }

  std::string model_;
  bool colour_;
  int clock_hz_, lines_;
  Cpu cpu_{Link{this}};
  devices::Ppi8255<Mz> ppi_{*this};
  devices::I8253 timer_;
  devices::StereoSynth synth_;
  devices::CrtMonitor monitor_;
  ControllerDefinition controller_{"Sharp MZ"};
  mz::Keyboard keyboard_;
  FrameCounters counters_{};
  std::span<const std::int16_t> audio_;
  std::array<std::uint8_t, 65536> ram_{};
  std::array<std::uint8_t, kRomSize> font_{}, rom_{}, video_{};
  bool display_ = true, locked_ = false, rom_enabled_ = true;
  bool vblank_ = false, hblank_ = false, polled_ = false;
  bool sound_gate_ = false, speaker_ = false, cursor_enabled_ = false;
  bool audio_divider_ = false;
  int fraction_ = 0, clock_phase_ = 0, sound_phase_ = 0, cursor_phase_ = 0, tempo_phase_ = 0;
  int keyboard_row_ = 0, port_c_ = 0;
  std::size_t reset_button_ = 0, power_button_ = 0;
  bool reset_held_ = false, power_held_ = false;
  TapeLink tape_link_;
  devices::TapeDeck deck_;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::vector<MediaSlot> slots_{{"tape", "Cassette", {"mzf", "m12", "wav", "csw"}}};
  std::vector<std::size_t> tape_buttons_;
  std::array<std::uint8_t, 6> tape_held_{};
  bool play_pressed_ = false;
  bool accelerate_ = false;

  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;
  Bus bus_;
  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain video_domain_{"VRAM", video_};
  ByteSpanDomain monitor_domain_{"Monitor ROM", rom_, false};
  std::array<MemoryDomain*, 4> domains_{&ram_domain_, &bus_, &video_domain_, &monitor_domain_};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->read(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (machine_->ram_access_hook_) {
    machine_->ram_access_hook_(address, false);
  }
  return machine_->read(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  if (machine_->ram_access_hook_) {
    machine_->ram_access_hook_(address, true);
  }
  machine_->write(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t) { return 0xff; }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  if (machine_->port_write_hook_) {
    machine_->port_write_hook_(port, value);
  }
  if (machine_->colour_) {
    machine_->bank(port & 0xff);
  }
}
void Link::OnExecFetch(std::uint16_t address) {
  if (address == kMonitorMark || address == kDesktopMark || address == kBasicMark) {
    machine_->accelerate_load(address);
  }
}

class MzFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"mz",
                                "MZ",
                                "Sharp MZ",
                                "MZ",
                                "Vitrine contributors",
                                "Sharp MZ-80K, MZ-80A and MZ-700 computers with a built-in cassette deck.",
                                "Sharp"};
    return kInfo;
  }
  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum(
          "model", "Model", "Select the computer and its monitor ROM.", "MZ-700",
          {{"MZ-700", "MZ-700 (Europe)"}, {"MZ-700J", "MZ-700 (Japan)"}, {"MZ-80K", "MZ-80K"}, {"MZ-80A", "MZ-80A"}});
      schema.add_bool("accelerate", "Accelerate cassette loading", "Skip the monitor's PWM loop for Sharp files.",
                      true);
      return schema;
    }();
    return kSync;
  }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings{};
    return kSettings;
  }
  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware{
        {"mz.700",
         "MZ-700 monitor ROM (1Z-013A)",
         false,
         {{"ef8f7399e86c1dc638a5cb83efdb73369c2b5735", 4096, "MZ-700 monitor ROM (1Z-013A)"}}},
        {"mz.700cg",
         "MZ-700 character ROM (Europe)",
         false,
         {{"5128ad179a702f8e0bd9910a58bad8fbe4c20167", 4096, "MZ-700 character ROM (Europe)"}}},
        {"mz.700j",
         "MZ-700 monitor ROM (1Z-009B)",
         false,
         {{"7b10d7965c541393e33a265bcf71a00314d2db7a", 4096, "MZ-700 monitor ROM (1Z-009B)"}}},
        {"mz.700jcg",
         "MZ-700 character ROM (Japan)",
         false,
         {{"bd2cc750f2d2f63e50a59786668509e81a276e32", 4096, "MZ-700 character ROM (Japan)"}}},
        {"mz.80k",
         "MZ-80K monitor ROM (SP-1002)",
         false,
         {{"518ffbe2333582ab36e6d76d1e03879a246ffa1c", 4096, "MZ-80K monitor ROM (SP-1002)"}}},
        {"mz.80kcg",
         "MZ-80K character ROM (Europe)",
         false,
         {{"6d4d120bd0e3a8c781c581e3c379a39db610a4d2", 2048, "MZ-80K character ROM (Europe)"}}},
        {"mz.80kjcg",
         "MZ-80K character ROM (Japan)",
         false,
         {{"7058e565f338f5ec2bba85c19c9671e5c4fe258e", 2048, "MZ-80K character ROM (Japan)"}}},
        {"mz.80a",
         "MZ-80A monitor ROM (SA-1510)",
         false,
         {{"3c2180c52fc470131ba668a6c16e77656adeccf8", 4096, "MZ-80A monitor ROM (SA-1510)"}}},
        {"mz.80acg",
         "MZ-80A character ROM",
         false,
         {{"e8aefbdb48a63e5f96692af868c353ca7e1bfcd2", 2048, "MZ-80A character ROM"}}},
        {"mz.80ktc",
         "MZ-80K monitor ROM (TC)",
         false,
         {{"2bbeff916c2fa8991e718070ca4195beb45e0848", 4096, "MZ-80K monitor ROM (TC)"}}},
        {"mz.80kv44",
         "MZ-80K monitor ROM (V4.4)",
         false,
         {{"718904c011dfcfcfabbb7dbdaaa35b9f3ac41baf", 4096, "MZ-80K monitor ROM (V4.4)"}}},
        {"mz.80kfd",
         "MZ-80K floppy interface ROM",
         false,
         {{"1f60027e8739313962a37edbf98172df7062df49", 1024, "MZ-80K floppy interface ROM"}}},
    };
    return kFirmware;
  }
  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Mz>(params); }
  std::map<std::string, std::string> default_bindings() const override { return mz::Keyboard::bindings(); }
};
} // namespace

const emu::CoreFactory& mz_factory() {
  static const MzFactory kFactory;
  return kFactory;
}
} // namespace vitrine::cores
