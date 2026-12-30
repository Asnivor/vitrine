// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Wilbert Pol, Fabio Priuli
// Derived from: MAME @ db241df3f0
//               src/mame/sega/segaai.cpp (the memory and port maps, the interrupts and the ports' wiring)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Sega AI Computer (1986), a computer for small children, sold to schools and by Kumon in Japan: cards, tapes that
// talk, a touch panel with a paper overlay, a pad, and a ROM with a Prolog and a speech chip that reads Japanese.
//
//   &00000  RAM, 128K                    ports &00-&03  V9938, with 64K
//   &A0000  the card, 128K                     &04-&07  8255: the pad, the touch panel's lines, the tape's
//   &C0000  ROM, 256K                          &08, &09 8251: the tape's data
//                                              &0B, &14 uPD7759, with 256K of speech
//                                              &0C      SN76489A
//                                              &16, &17 which interrupts are on, and the narration
//                                              &1C-&1E  the touch panel's position
//
// The tape's transport, its reel counter and the narration's switch were read from the ROM. See docs/segaai.md.

#include "cores/segaai/segaai.h"

#include "cores/segaai/card.h"
#include "cores/segaai/tape_drive.h"
#include "cores/shared/automatic_tape.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/x86_debug.h"
#include "devices/cpu/v30/v30.h"
#include "devices/io/i8251/i8251.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/sound/sn76489/sn76489.h"
#include "devices/sound/upd7759/upd7759.h"
#include "devices/video/v9938/v9938.h"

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
using devices::V9938;
using devices::x86::BusCycle;

constexpr int kClockHz = 5'000'000;
// The VDP's frame is 262 lines of 342 dots at 5.369318 MHz, which is 83,440.6 of the processor's clocks. The two have
// their own crystals, so the difference is within what either may be out by.
constexpr int kFrameCycles = 83'441;
constexpr std::int64_t kFrameDots = std::int64_t{262} * V9938::kLineDots;
// The sound chip has 3.58 MHz, two thirds of the dots', and works at a sixteenth of that.
constexpr std::int64_t kSoundTickDots = 24;
// The 8251's transmitter, for a recording: no more than the speed that Kumon's tapes have.
constexpr int kTransmitClock = kClockHz / 7'100;

constexpr std::uint32_t kAddressMask = 0xFFFFF;
constexpr std::uint32_t kRamBytes = 0x20000;
constexpr std::uint32_t kCardBase = 0xA0000;
constexpr std::uint32_t kRomBase = 0xC0000;

struct Dump {
  const char* id;
  const char* name;
  const char* description;
  std::size_t size;
  const char* sha1;
};
constexpr std::array<Dump, 3> kRoms{{
    {"segaai.c0000", "mpr-7689.ic5", "Sega AI: ROM at C0000", 0x20000, "bf52d22b119d54410dad4949b0687bb0edf3e143"},
    {"segaai.e0000", "e000_8_24.ic3", "Sega AI: ROM at E0000", 0x10000, "cbf8473d1e3d8037ea98e9ca8b9aafdc8d16ff23"},
    {"segaai.f0000", "f000_7_21.ic4", "Sega AI: ROM at F0000", 0x10000, "68c130048f16d6a0abe1978e84440931470222d9"},
}};
constexpr std::array<Dump, 2> kSpeechRoms{{
    {"segaai.speech1", "mpr-7619.ic14", "Sega AI: speech, first half", 0x20000,
     "c8d5408bba65b17301f19cf9ebd2b635d642525a"},
    {"segaai.speech2", "mpr-7620.ic15", "Sega AI: speech, second half", 0x20000,
     "02aede7a3e2fda9cbca621b530afa4520cf16610"},
}};

template <std::size_t Count>
std::vector<std::uint8_t> load_roms(const CoreCreateParams& params, const std::array<Dump, Count>& dumps) {
  std::vector<std::uint8_t> all;
  for (const Dump& dump : dumps) {
    const auto rom = params.firmware ? params.firmware(dump.id) : std::nullopt;
    if (!rom || rom->size() != dump.size) {
      throw std::runtime_error(std::string("The Sega AI Computer needs its firmware (") + dump.id +
                               "): see the firmware manager.");
    }
    all.insert(all.end(), rom->begin(), rom->end());
  }
  return all;
}

class SegaAi;

// The V20's bus.
struct Link {
  SegaAi* machine_;
  bool second_acknowledge_ = false;

  void bus_start(BusCycle /*kind*/, std::uint32_t /*address*/, bool /*word*/) {}
  bool ready() { return true; }
  std::uint16_t bus_read(BusCycle kind, std::uint32_t address, bool word);
  void bus_write(BusCycle kind, std::uint32_t address, std::uint16_t value, bool word);
  void tick();
  void instruction_start(std::uint16_t segment, std::uint16_t offset, bool interrupt);
};
using Cpu = devices::NecV30<Link, false>;

class SegaAi final : public MachineBase {
  friend struct Link;

public:
  explicit SegaAi(const CoreCreateParams& params)
      : MachineBase("Sega AI Computer", kClockHz, kFrameCycles), rom_(load_roms(params, kRoms)),
        speech_rom_(load_roms(params, kSpeechRoms)), ram_(kRamBytes, 0), link_{this}, cpu_(link_),
        card_slot_(
            {"card", "Sega AI Card", {"bin", "rom"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) {
              if (!segaai::Card::is_card(image)) {
                throw std::runtime_error("This isn't a Sega AI Card: they hold up to 256K and begin with 00 00 55 AA");
              }
            },
            [this](std::span<const std::uint8_t> image, const std::string&, bool) { card_.insert(image); }),
        tape_(serial_, kClockHz), debug_(
                                      cpu_, [this](std::uint32_t address) { return peek(address & kAddressMask); },
                                      devices::X86Isa::kV20, "V20") {
    speech_.set_clock(kClockHz);
    speech_.set_rom(speech_rom_);

    for (const char* name : {"P1 Up", "P1 Down", "P1 Left", "P1 Right", "P1 PL", "P1 PR"}) {
      pad_.push_back(controller_.add_button(name, "Pad"));
    }
    grey_button_ = controller_.add_button("Grey Button", "Touch panel");
    touch_ = controller_.add_button("Touch", "Touch panel");
    constexpr AxisSpec kPosition{0, 255, 128};
    touch_x_ = controller_.add_axis("Touch X", kPosition, "Touch panel");
    touch_y_ = controller_.add_axis("Touch Y", kPosition, "Touch panel");
    add_power_buttons();

    bay_.attach(card_slot_);
    bay_.attach(tape_);
    offer<MediaBay>(bay_);
    offer<DriveLight>(tape_);
    offer<TapeDeckStatus>(deck_);
    offer_debugger(debug_);
    add_domain(ram_domain_);
    add_domain(bus_);
    vram_domain_.rebind(std::span<std::uint8_t>(vdp_.vram()));
    add_domain(vram_domain_);
    add_domain(rom_domain_);

    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    sample(input);
    while (frame_cycle_ < kFrameCycles) {
      cpu_.step();
    }
    run_devices();
    speech_.end_frame(kFrameCycles, synth_);
    tape_.end_frame(kFrameCycles, synth_);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    // A dot is 5.369 MHz, and square pixels are 12.27 MHz at 480 lines.
    const int height = vdp_.visible_lines() * 2;
    return {vdp_.pixels(), V9938::kWidth, height, V9938::kWidth, V9938::kWidth * 8 / 7, height};
  }

  void put_settings(const SettingsValues& settings) override {
    psg_.set_volume(static_cast<int>(settings.get_int("psg_volume")));
    speech_.set_volume(static_cast<int>(settings.get_int("speech_volume")));
    tape_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("segaai", 1, [&] {
      archive.sync_vector("ram", ram_);
      archive.sync("next_event", next_event_);
      archive.sync("sound_ticks", sound_ticks_);
      archive.sync("second_acknowledge", link_.second_acknowledge_);
      archive.sync("pad_lines", pad_lines_);
      archive.sync("grey_pressed", grey_pressed_);
      archive.sync("touched", touched_);
      archive.sync("panel_x", panel_x_);
      archive.sync("panel_y", panel_y_);
      archive.sync("panel_axis", panel_axis_);
      archive.sync("panel_idle", panel_idle_);
      archive.sync("speech_control", speech_control_);
      archive.sync("speech_bank", speech_bank_);
      archive.sync("enabled", enabled_);
      archive.sync("waiting", waiting_);
      archive.sync("lines", lines_);
      cpu_.sync_state(archive);
      vdp_.sync_state(archive);
      ppi_.sync_state(archive);
      serial_.sync_state(archive);
      psg_.sync_state(archive);
      speech_.sync_state(archive);
      card_slot_.sync_state(archive);
      card_.sync_state(archive);
      tape_.sync_state(archive);
    });
  }

private:
  // The interrupts, by their bits in the enable register; their vectors follow one another from F8.
  enum Interrupt : std::uint8_t { kVideo = 0x01, kSend = 0x02, kReceive = 0x04, kSpeech = 0x08 };
  static constexpr std::uint8_t kInterrupts = 0x0F;
  static constexpr std::uint8_t kFirstVector = 0xF8;
  static constexpr std::uint8_t kNarration = 0x10; // in the same register: the tape's left track is heard

  // The 8255: A is the pad, B the panel's lines and the tape's, C the tape's motor and solenoids.
  struct Ports {
    SegaAi& machine;
    void ppi_port_a_output(int /*value*/) {}
    int ppi_port_a_input() { return machine.port_a(); }
    int ppi_port_b_input() { return machine.port_b(); }
    void ppi_port_c_output(int /*latch*/, bool /*lower*/, bool /*upper*/) {}
    int ppi_port_c_pins() const { return 0xF0; } // no keyboard
  };

  class BusDomain final : public MemoryDomain {
  public:
    explicit BusDomain(SegaAi& machine) : machine_(machine) {}
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return kAddressMask + 1; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return machine_.peek(static_cast<std::uint32_t>(address) & kAddressMask);
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      if (address < kRamBytes) {
        machine_.ram_[address] = value;
      }
    }

  private:
    SegaAi& machine_;
  };

  // ---- power and reset ----
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    vdp_.power_on(dot_at(frame_base()));
    psg_.reset(true);
    cpu_.power_on();
    reset_devices();
  }
  void reset_line() override {
    run_devices();
    vdp_.reset();
    cpu_.reset();
    reset_devices();
  }
  void reset_devices() {
    link_.second_acknowledge_ = false;
    ppi_.reset();
    serial_.reset();
    speech_.reset();
    tape_.power_on();
    card_.reset();
    speech_control_ = 0;
    speech_bank_ = 0;
    speech_.set_bank(0);
    panel_axis_ = 0;
    panel_idle_ = 0;
    enabled_ = 0;
    waiting_ = 0;
    lines_ = 0;
    cpu_.set_intr(false);
    schedule();
  }

  // ---- time ----
  [[nodiscard]] std::int64_t frame_base() const { return clock_ - frame_cycle_; }
  [[nodiscard]] static std::int64_t dot_at(std::int64_t cycle) { return cycle * kFrameDots / kFrameCycles; }
  // The first cycle by whose end a dot is over.
  [[nodiscard]] static std::int64_t cycle_of(std::int64_t dot) {
    return (dot * kFrameCycles + kFrameDots - 1) / kFrameDots;
  }
  [[nodiscard]] std::int64_t sound_tick_cycle() const { return cycle_of(sound_ticks_ * kSoundTickDots); }
  // A frame ends with an instruction, so the last one's sounds may be in the next.
  [[nodiscard]] int device_time() const { return std::min(frame_cycle_, kFrameCycles); }

  void tick() {
    advance_clock(1);
    if (clock_ >= next_event_) {
      run_devices();
    }
  }

  // Brings everything to the present, and works out when something will happen next.
  void run_devices() {
    vdp_.run_to(dot_at(clock_));
    speech_.run_to(device_time(), synth_);
    serial_.run_to(clock_ / kTransmitClock);
    tape_.run_to(device_time(), synth_);
    run_psg();
    update_interrupts();
    schedule();
  }
  void schedule() {
    next_event_ = std::min(cycle_of(vdp_.next_event()),
                           clock_ + std::max(std::min(speech_.ticks_to_event(), tape_.ticks_to_event()), 1));
    if (serial_.next_event() != INT64_MAX) {
      next_event_ = std::min(next_event_, serial_.next_event() * kTransmitClock);
    }
    next_event_ = std::max(next_event_, clock_ + 1);
  }

  void run_psg() {
    while (sound_tick_cycle() <= clock_) {
      psg_tick(false, 0);
    }
  }
  void psg_tick(bool write, std::uint8_t value) {
    const std::int64_t time = std::clamp<std::int64_t>(sound_tick_cycle() - frame_base(), 0, kFrameCycles - 1);
    psg_.tick(write, value, synth_, static_cast<std::uint32_t>(time));
    ++sound_ticks_;
  }

  // ---- interrupts ----
  // A source that comes on waits until it is taken or switched off. MAME has it so, and the ROM sets up an 8259 at 0E
  // and 0F that it can't depend on, as it leaves the speech masked there.
  void update_interrupts() {
    int now = 0;
    now |= vdp_.interrupt() ? kVideo : 0;
    now |= serial_.transmit_ready() ? kSend : 0;
    now |= serial_.receive_ready() ? kReceive : 0;
    waiting_ = static_cast<std::uint8_t>(waiting_ | (now & ~lines_));
    // The 8251's go away by themselves when it has been served.
    constexpr int kSerial = kSend | kReceive;
    waiting_ = static_cast<std::uint8_t>(waiting_ & (now | ~kSerial));
    if (speech_.take_request()) {
      waiting_ = static_cast<std::uint8_t>(waiting_ | kSpeech);
    }
    lines_ = static_cast<std::uint8_t>(now);
    cpu_.set_intr((waiting_ & enabled_ & kInterrupts) != 0);
  }
  std::uint8_t acknowledge() {
    const int taken = waiting_ & enabled_ & kInterrupts;
    int source = 0;
    while (source < 3 && ((taken >> source) & 1) == 0) {
      ++source;
    }
    waiting_ = static_cast<std::uint8_t>(waiting_ & ~(1 << source));
    cpu_.set_intr((waiting_ & enabled_ & kInterrupts) != 0);
    return static_cast<std::uint8_t>(kFirstVector + source);
  }
  void enable_interrupts(std::uint8_t value) {
    enabled_ = value;
    waiting_ = static_cast<std::uint8_t>(waiting_ & (value | ~kInterrupts));
    tape_.set_narration((value & kNarration) != 0);
    update_interrupts();
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    if (address < kRamBytes) {
      return ram_[address];
    }
    if (address >= kRomBase) {
      return rom_[address - kRomBase];
    }
    return address >= kCardBase ? card_.read(address - kCardBase) : 0xFF;
  }
  void write(std::uint32_t address, std::uint8_t value) {
    if (address < kRamBytes) {
      ram_[address] = value;
    } else if (address >= kCardBase && address < kRomBase) {
      card_.write(address - kCardBase, value);
    }
  }

  // ---- ports ----
  std::uint8_t in(std::uint16_t port) {
    run_devices();
    std::uint8_t value = 0xFF;
    switch (port) {
    case 0x00: value = vdp_.read_data(dot_at(clock_)); break;
    case 0x01: value = vdp_.read_status(dot_at(clock_)); break;
    case 0x04:
    case 0x05:
    case 0x06:
    case 0x07: value = static_cast<std::uint8_t>(ppi_.read(port & 3)); break;
    case 0x08: value = serial_.read_data(); break;
    case 0x09: value = serial_.status(); break;
    case 0x16: value = enabled_; break;
    case 0x1E:
      polled_ = true;
      value = (panel_axis_ & 1) != 0 ? panel_y_ : panel_x_;
      break;
    default: break;
    }
    update_interrupts();
    schedule();
    return value;
  }

  void out(std::uint16_t port, std::uint8_t value) {
    run_devices();
    const std::int64_t dot = dot_at(clock_);
    switch (port) {
    case 0x00: vdp_.write_data(value, dot); break;
    case 0x01: vdp_.write_control(value, dot); break;
    case 0x02: vdp_.write_palette(value, dot); break;
    case 0x03: vdp_.write_indirect(value, dot); break;
    case 0x04:
    case 0x05:
    case 0x06:
    case 0x07:
      ppi_.write(port & 3, value);
      tape_.set_control(static_cast<std::uint8_t>(ppi_.dir_cl_input() ? 0 : ppi_.port_c_latch() & 0x0F));
      break;
    case 0x08: serial_.write_data(value); break;
    case 0x09: serial_.write_control(value); break;
    case 0x0B: write_speech_control(value); break;
    case 0x0C: psg_tick(true, value); break;
    case 0x14:
    case 0x15: speech_.write(value); break;
    case 0x16: enable_interrupts(value); break;
    case 0x17: {
      // One bit of the same register.
      const int bit = 1 << ((value >> 1) & 7);
      enable_interrupts(static_cast<std::uint8_t>((value & 1) != 0 ? enabled_ | bit : enabled_ & ~bit));
      break;
    }
    case 0x1C: panel_axis_ = value; break;
    case 0x1D: panel_idle_ = value; break;
    default: break;
    }
    update_interrupts();
    schedule();
  }

  // Bit 0 puts the chip into its slave mode. The ROM's upper half follows a flip-flop, which each write turns over
  // while the bit is 0, and which taking the bit to 0 clears.
  void write_speech_control(std::uint8_t value) {
    const bool was_slave = (speech_control_ & 1) != 0;
    const bool slave = (value & 1) != 0;
    speech_control_ = value;
    if (!was_slave) {
      speech_bank_ ^= 1;
    } else if (!slave) {
      speech_bank_ = 0;
    }
    speech_.set_bank(speech_bank_);
    speech_.set_slave(slave);
  }

  [[nodiscard]] int port_a() {
    polled_ = true;
    constexpr int kQuiet = 0x40;
    constexpr int kNoMicrophone = 0x80;
    return pad_lines_ | (speech_.busy() ? 0 : kQuiet) | kNoMicrophone;
  }
  [[nodiscard]] int port_b() {
    polled_ = true;
    constexpr int kNoGrey = 0x01;
    constexpr int kNoTouch = 0x02;
    constexpr int kNoPosition = 0x04;
    constexpr int kNoKeyboard = 0x08;
    constexpr int kProtected = 0x10; // nothing can be recorded here
    constexpr int kNoTape = 0x20;
    constexpr int kHeadOff = 0x40;
    constexpr int kReel = 0x80;
    int value = kNoKeyboard | kProtected;
    value |= grey_pressed_ ? 0 : kNoGrey;
    // The panel says either that it is touched or that there is a position to read.
    if ((panel_idle_ & 1) != 0) {
      value |= kNoPosition | (touched_ ? 0 : kNoTouch);
    } else {
      value |= kNoTouch;
    }
    value |= tape_.loaded() ? 0 : kNoTape;
    value |= tape_.head_engaged() ? 0 : kHeadOff;
    value |= tape_.reel_line() ? kReel : 0;
    return value;
  }

  void sample(const InputFrame& input) {
    int pressed = 0;
    for (std::size_t line = 0; line < pad_.size(); ++line) {
      pressed |= input.pressed(pad_[line]) ? 1 << line : 0;
    }
    pad_lines_ = static_cast<std::uint8_t>(0x3F & ~pressed);
    grey_pressed_ = input.pressed(grey_button_);
    touched_ = input.pressed(touch_);
    panel_x_ = static_cast<std::uint8_t>(std::clamp(input.axis(touch_x_), 0, 255));
    panel_y_ = static_cast<std::uint8_t>(std::clamp(input.axis(touch_y_), 0, 255));
  }

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> speech_rom_;
  std::vector<std::uint8_t> ram_;
  Link link_;
  Cpu cpu_;
  V9938 vdp_{V9938::Model::V9938, false, 64};
  Ports ports_{*this};
  devices::Ppi8255<Ports> ppi_{ports_};
  devices::I8251 serial_;
  devices::Sn76489 psg_;
  devices::Upd7759 speech_;
  segaai::Card card_;
  ImageSlot card_slot_;
  segaai::TapeDrive tape_;
  AutomaticTape deck_{1, [this] {
                        return AutomaticTape::Now{tape_.loaded(), tape_.light_on(), false, tape_.position_seconds(),
                                                  tape_.length_seconds()};
                      }};
  SlotBay bay_;

  std::vector<std::size_t> pad_; // in the port's order
  std::size_t grey_button_ = 0;
  std::size_t touch_ = 0;
  std::size_t touch_x_ = 0;
  std::size_t touch_y_ = 0;

  std::int64_t next_event_ = 0;
  std::int64_t sound_ticks_ = 0; // the sound chip's, since the start
  std::uint8_t pad_lines_ = 0x3F;
  bool grey_pressed_ = false;
  bool touched_ = false;
  std::uint8_t panel_x_ = 128;
  std::uint8_t panel_y_ = 128;
  std::uint8_t panel_axis_ = 0; // bit 0: Y is to be read
  std::uint8_t panel_idle_ = 0; // bit 0: the panel is asked about touches, not about the position
  std::uint8_t speech_control_ = 0;
  std::uint8_t speech_bank_ = 0;
  std::uint8_t enabled_ = 0;
  std::uint8_t waiting_ = 0;
  std::uint8_t lines_ = 0; // the sources when last looked at

  X86Debug<Cpu> debug_;
  BusDomain bus_{*this};
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain vram_domain_{"VRAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>(rom_), false};
};

std::uint16_t Link::bus_read(BusCycle kind, std::uint32_t address, bool word) {
  if (kind == BusCycle::kInterruptAcknowledge) {
    second_acknowledge_ = !second_acknowledge_;
    return second_acknowledge_ ? 0xFF : machine_->acknowledge();
  }
  const auto read = [&](std::uint32_t at) {
    return kind == BusCycle::kIoRead ? machine_->in(static_cast<std::uint16_t>(at)) : machine_->peek(at & kAddressMask);
  };
  const int low = read(address);
  return static_cast<std::uint16_t>(word ? low | read(address + 1) << 8 : low);
}
void Link::bus_write(BusCycle kind, std::uint32_t address, std::uint16_t value, bool word) {
  const auto write = [&](std::uint32_t at, std::uint8_t byte) {
    if (kind == BusCycle::kIoWrite) {
      machine_->debug_.port_write(static_cast<std::uint16_t>(at), byte);
      machine_->out(static_cast<std::uint16_t>(at), byte);
    } else {
      machine_->write(at & kAddressMask, byte);
    }
  };
  write(address, static_cast<std::uint8_t>(value & 0xFF));
  if (word) {
    write(address + 1, static_cast<std::uint8_t>(value >> 8));
  }
}
void Link::tick() { machine_->tick(); }
void Link::instruction_start(std::uint16_t /*segment*/, std::uint16_t /*offset*/, bool interrupt) {
  machine_->debug_.instruction(interrupt);
}

class SegaAiFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return {{"segaai", "Sega AI Computer", "The Japanese machine, for its cards and its talking tapes.", {}}};
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "segaai",
        "",
        "AI Computer",
        "Sega AI Computer",
        "Vitrine contributors",
        "Sega's computer for young children, sold in Japan, with programs on cards and tapes, recorded speech and a "
        "touch panel. Use the mouse for the panel, and the arrow keys, Z and X for the control pad.",
        "Sega",
        1986};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "NEC V20 (uPD70108), 5 MHz", "Yamaha V9938", "TI SN76489A, NEC uPD7759 speech, the tape's narration",
         "128K, and 64K of video memory", "Cards, tapes"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The machine.", "segaai", {{"segaai", "Sega AI Computer (1986)"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("psg_volume", "SN76489A volume", "The sound chip.", 75, 0, 100);
      schema.add_int("speech_volume", "Speech volume", "The machine's own voice.", 100, 0, 100);
      schema.add_int("tape_volume", "Tape volume", "The speech and music on the tapes.", 100, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      const auto add = [&](const Dump& dump) {
        list.push_back({dump.id, dump.description, true, {{dump.sha1, dump.size, dump.name}}});
      };
      std::ranges::for_each(kRoms, add);
      std::ranges::for_each(kSpeechRoms, add);
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return {
        {"P1 Up", "Up, Pad1 Up, Pad1 LStickUp"},
        {"P1 Down", "Down, Pad1 Down, Pad1 LStickDown"},
        {"P1 Left", "Left, Pad1 Left, Pad1 LStickLeft"},
        {"P1 Right", "Right, Pad1 Right, Pad1 LStickRight"},
        {"P1 PL", "Z, Pad1 A"},
        {"P1 PR", "X, Pad1 B"},
        {"Grey Button", "Space, Pad1 X"},
        {"Touch", "Mouse Left"},
    };
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<SegaAi>(params);
  }
};

} // namespace

const CoreFactory& segaai_factory() {
  static const SegaAiFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
