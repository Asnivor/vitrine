// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Kevin Thacker, Sandro Ronco
// Derived from: MAME @ db241df3f0 src/mame/ddr/kc.cpp, kc.h, kc_m.cpp, kc_keyb.cpp, kc_keyb.h (the memory map and
//   banking through the PIO, the IRM and its video modes, the keyboard pulse train, the CTC sound
//   and cassette wiring, the keyboard layout) and src/devices/bus/kc/{kc,ram,rom,d002,d004}.cpp
//   (BSD-3-Clause, Sandro Ronco: the module bus).
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Robotron KC 85 range: the HC 900 / KC 85/2 and KC 85/3 (a U880 at 1.751938 MHz, 16 KB of base
// RAM, 16 KB of IRM and CAOS in an 8 KB ROM at E000; the 85/3 adds BASIC at C000), and the KC 85/4
// and 85/5 (1.773447 MHz, 64 or 256 KB of RAM, 64 KB of IRM with two screens and the 4-colour
// high-resolution mode, CAOS paged at C000 by port 86). A Z80 PIO drives the memory banking, the
// tape motor and the 5-bit (85/2, 85/3) or 4-bit (85/4, 85/5) sound DAC; a Z80 CTC (channels 0 and 1
// toggling the two tone flip-flops, channel 2 the blink, channel 3 the keyboard pulse timer) sits
// above it in the interrupt daisy chain. The keyboard is a U807 pulse train timed by the CTC; the
// cassette is FSK through PIO port A's /ASTB and the K1 flip-flop. Expansion modules hang off the
// MEI/MEO bus: RAM and ROM modules, the D002 bus driver and the D004 floppy interface. See
// docs/kc85.md.

#include "cores/kc85/kc85.h"

#include "common/hash.h"
#include "cores/kc85/d004.h"
#include "cores/kc85/firmware.h"
#include "cores/kc85/keyboard.h"
#include "cores/kc85/modules.h"
#include "cores/kc85/video.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/io/z80ctc/z80ctc.h"
#include "devices/io/z80pio/z80pio.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/kc_cas/kc_cas_format.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <iterator>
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
using namespace vitrine::cores::kc85;

// Video timing from MAME's screen: a 14.18758 MHz pixel clock (28.37516 MHz / 2), 908 dots a line and
// 312 lines a frame (50.08 Hz), with the 320 x 256 picture at the top left of the scan.
constexpr int kPixelClock = 14'187'580;
constexpr int kLineDots = 908;
constexpr int kFrameLines = 312;
constexpr int kVblankLine = 256;
constexpr int kTapeSampleHz = 44100;
// The keyboard's U807 runs from a 4 MHz crystal divided by 64 twice: one tick is 1.024 ms.
constexpr int kKeyboardTickUs = 1024;
// The 74LS123 one-shot the cassette input edge triggers: about 10 us.
constexpr int kOneShotCycles = 32;
// A sound level unit is 1/256 of full scale, so a level unit is 128 of the synth's -32768..32767.
constexpr int kAudioScale = 128;

enum class Model : int { Kc85_2, Kc85_3, Kc85_4, Kc85_5 };

struct ModelInfo {
  const char* id;
  int clock;
  std::size_t ram_size;
  std::size_t irm_size;
  bool advanced; // KC 85/4 and 5: ports 84/86, 64 KB IRM, high-resolution mode
  bool speaker;  // KC 85/3 and later: the separate speaker driven by K0
  bool basic;    // a BASIC ROM at C000
  std::size_t basic_size;
};

constexpr ModelInfo kModels[] = {
    {"kc85_2", 1'751'938, 0x4000, 0x4000, false, false, false, 0},
    {"kc85_3", 1'751'938, 0x4000, 0x4000, false, true, true, 0x2000},
    {"kc85_4", 1'773'447, 0x10000, 0x10000, true, true, true, 0x2000},
    {"kc85_5", 1'773'447, 0x40000, 0x10000, true, true, true, 0x8000},
};

Model model_from_string(const std::string& id) {
  for (std::size_t i = 0; i < std::size(kModels); ++i) {
    if (id == kModels[i].id) {
      return static_cast<Model>(i);
    }
  }
  throw std::runtime_error("Unknown KC 85 model: " + id);
}

class Kc85;

struct Link {
  Kc85* machine_ = nullptr;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t /*address*/) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};
using Cpu = devices::Z80<Link>;

class Kc85 final : public Core,
                   private MediaBay,
                   private DriveLight,
                   private TapeDeckStatus,
                   private MemoryDomains,
                   private OnScreenKeyboard,
                   private Debuggable,
                   private Disassembler,
                   private Tracer,
                   private ExecHooks {
  friend struct Link;

public:
  explicit Kc85(const CoreCreateParams& params)
      : model_(model_from_string(params.sync_settings.get_string("model"))),
        info_(kModels[static_cast<std::size_t>(model_)]), clock_(info_.clock), advanced_(info_.advanced),
        speaker_(info_.speaker), deck_(tape_link_, static_cast<double>(info_.clock) / 3'500'000.0) {
    const auto& settings = params.sync_settings;

    // ---- ROMs ----
    const std::string bios = settings.get_string("bios");
    const RomSet roms = kc85::rom_set(info_.id, bios);
    caos_.assign(0x4000, 0xFF);
    auto fetch = [&](const std::string& id, const char* what) {
      const auto data = params.firmware && !id.empty() ? params.firmware(id) : std::nullopt;
      if (!data) {
        throw std::runtime_error(std::string("Missing KC 85 firmware for ") + what + " (" + id + ")");
      }
      return *data;
    };
    {
      const auto e = fetch(roms.caos_e, "CAOS");
      if (e.size() != 0x2000) {
        throw std::runtime_error("The CAOS ROM has the wrong size");
      }
      std::copy(e.begin(), e.end(), caos_.begin() + 0x2000);
    }
    if (!roms.caos_c.empty()) {
      const auto c = fetch(roms.caos_c, "CAOS");
      if (c.size() != 0x1000 && c.size() != 0x2000) {
        throw std::runtime_error("The CAOS C000 ROM has the wrong size");
      }
      std::copy(c.begin(), c.end(), caos_.begin());
    }
    if (!roms.basic.empty()) {
      const auto b = fetch(roms.basic, "BASIC");
      if (b.size() != info_.basic_size) {
        throw std::runtime_error("The BASIC ROM has the wrong size");
      }
      basic_ = b;
    }

    ram_.assign(info_.ram_size, 0);
    vram_.assign(info_.irm_size, 0);

    // ---- the module slots ----
    slots_[0].configure(module_from_string(settings.get_string("cart1")));
    slots_[1].configure(module_from_string(settings.get_string("cart2")));
    const std::string expansion = settings.get_string("expansion");
    d002_.configure(static_cast<std::uint8_t>(std::stoul(settings.get_string("d002_id"), nullptr, 16)),
                    requested_d002_slots(settings));
    if (expansion == "d002") {
      d002_.present = true;
    } else if (expansion == "d004") {
      d004_.emplace(fetch("kc85.d004", "D004"));
      d004_->attach(disks_);
    }

    // ---- the chips ----
    pio_.in_pa = [this] { return pio_data_[0]; };
    pio_.in_pb = [this] { return pio_data_[1]; };
    pio_.out_pa = [this](std::uint8_t value) { pio_porta_w(value); };
    pio_.out_pb = [this](std::uint8_t value) { pio_portb_w(value); };
    pio_.out_ardy = [this](bool state) { ardy_ = state; };
    pio_.out_brdy = [this](bool state) { brdy_ = state; };
    ctc_.set_zero_count_listener(&Kc85::ctc_zero_count, this);
    synth_.set_rates(static_cast<double>(clock_), static_cast<double>(kAudioSampleRate));

    // ---- the controls ----
    for (const char* label :
         {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
      tape_buttons_.push_back(controller_.add_button(label, "Tape"));
    }
    reset_button_ = controller_.add_button("Reset", "Power");
    power_button_ = controller_.add_button("Power", "Power");

    // ---- media slots ----
    slots_media_.push_back(
        {"tape", "Cassette", {"kcc", "kcb", "tap", "tp2", "kcm", "sss", "853", "854", "855", "wav", "csw"}});
    slots_media_.push_back({"cartridge", "Cartridge", {"bin", "rom"}});

    if (d004_) {
      slots_media_.insert(slots_media_.end(), disks_.slots().begin(), disks_.slots().end());
    }

    // The domains point into the vectors, so they are made after those are sized.
    ram_domain_.emplace("RAM", std::span<std::uint8_t>(ram_));
    irm_domain_.emplace("IRM", std::span<std::uint8_t>(vram_));
    caos_domain_.emplace("CAOS", std::span<std::uint8_t>(caos_), false);
    if (!basic_.empty()) {
      basic_domain_.emplace("BASIC", std::span<std::uint8_t>(basic_), false);
    }
    domains_.push_back(&bus_);
    domains_.push_back(&*ram_domain_);
    domains_.push_back(&*irm_domain_);
    domains_.push_back(&*caos_domain_);
    if (basic_domain_) {
      domains_.push_back(&*basic_domain_);
    }
    if (d004_) {
      d004_domain_.emplace("D004 RAM", d004_->ram());
      domains_.push_back(&*d004_domain_);
    }

    tape_link_.machine_ = this;
    bus_.machine_ = this;
    reset(true);
  }

  const ControllerDefinition& controller() const override { return controller_; }
  std::vector<KeyboardRow> keyboard_layout() const override { return Keyboard::layout(); }
  KeyboardStyle keyboard_style() const override { return {"kc85"}; }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(kPixelClock), static_cast<std::uint64_t>(kLineDots) * kFrameLines};
  }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  AudioView audio() const override { return {audio_}; }
  VideoView video() const override { return video_.view(); }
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
      if (down && tape_held_[index] == 0) {
        tape_button(static_cast<int>(index));
      }
      tape_held_[index] = down;
    }
    polled_ = false;
    frame_start_ = now();

    std::int64_t elapsed_num = 0;
    for (int line = 0; line < kFrameLines; ++line) {
      const auto t = now();
      ctc_.run_to(t);
      ctc_.pulse_trigger(0, t);
      ctc_.pulse_trigger(1, t);
      if (line == kVblankLine) {
        ctc_.pulse_trigger(2, t);
        ctc_.pulse_trigger(3, t);
      }
      elapsed_num += static_cast<std::int64_t>(kLineDots) * clock_;
      const std::int64_t line_end = frame_start_ + elapsed_num / kPixelClock;
      while (now() < line_end) {
        service_events();
        cpu_.FlagI = interrupt_requests();
        if (reset_held_) {
          ++cpu_.TotalExecutedCycles;
        } else {
          cpu_.ExecuteOne();
        }
      }
    }
    service_events();
    catch_up_d004();
    const auto cycles = static_cast<std::uint32_t>(now() - frame_start_);
    draw_video();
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

  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(this);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(this);
    case ServiceId::DriveActivity:
      return d004_ ? static_cast<DriveActivity*>(&*d004_) : nullptr;
    case ServiceId::DiskInfo:
      return d004_ ? static_cast<DiskInfo*>(&*d004_) : nullptr;
    case ServiceId::TapeDeck:
      return static_cast<TapeDeckStatus*>(this);
    case ServiceId::OnScreenKeyboard:
      return static_cast<OnScreenKeyboard*>(this);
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

private:
  [[nodiscard]] std::int64_t now() const { return cpu_.TotalExecutedCycles; }

  [[nodiscard]] bool interrupt_requests() const {
    return ctc_.interrupt_request() || (ctc_.ieo(true) && pio_.interrupt_request());
  }

  void service_events() {
    // The keyboard's 1.024 ms clock.
    for (;;) {
      const std::int64_t tick = kb_num_ / 1'000'000;
      if (tick > now()) {
        break;
      }
      kb_num_ += static_cast<std::int64_t>(clock_) * kKeyboardTickUs;
      const bool level = keyboard_.tick();
      pio_.strobe_b(level && brdy_);
      pio_.write(1, pio_data_[1]);
    }
    // The cassette input sampler (44.1 kHz, as MAME's timer).
    for (;;) {
      const std::int64_t tick = cass_num_ / kTapeSampleHz;
      if (tick > now()) {
        break;
      }
      cass_num_ += clock_;
      const bool bit = deck_.ear_bit(tick);
      if (bit != cassette_in_) {
        cassette_in_ = bit;
        update_cassette(1);
        oneshot_pending_ = true;
        oneshot_at_ = tick + kOneShotCycles;
      }
    }
    if (oneshot_pending_ && oneshot_at_ <= now()) {
      oneshot_pending_ = false;
      update_cassette(0);
    }
    if (ctc_.next_event() <= now()) {
      ctc_.run_to(now());
    }
  }

  void update_cassette(int state) {
    const bool astb = !((state != 0) && ardy_);
    if (astb_ != astb) {
      pio_.strobe_a(astb);
      astb_ = astb;
      // MAME's re-arm for the KC 85/2 and 3: the PIO does not re-raise ARDY from the strobe alone.
      if (deck_.playing()) {
        pio_.write(0, pio_data_[0]);
      }
    }
  }

  void cassette_set_motor(bool on) {
    motor_ = on;
    if (on) {
      if (deck_.loaded() && !deck_.recording() && !deck_.playing()) {
        deck_.play();
      }
    } else if (deck_.playing()) {
      deck_.stop(false);
    }
  }

  void pio_porta_w(std::uint8_t data) {
    if (pio_data_[0] == data) {
      return;
    }
    pio_data_[0] = data;
    cassette_set_motor((data & 0x40) != 0);
  }

  void pio_portb_w(std::uint8_t data) {
    if (advanced_) {
      // TRUCK (bit 0) falling edge resets the two tone flip-flops.
      if ((pio_data_[1] & 0x01) != 0 && (data & 0x01) == 0) {
        k0_ = false;
        k1_ = false;
      }
      pio_data_[1] = data;
      dac_level_ = static_cast<std::uint8_t>((~data & 0x1E) >> 1);
      update_sound(now());
    } else {
      pio_data_[1] = data;
      dac_level_ = static_cast<std::uint8_t>(~data & 0x1F);
      update_sound(now());
    }
  }

  static void ctc_zero_count(void* context, int channel, std::int64_t cycle) {
    static_cast<Kc85*>(context)->on_zero_count(channel, cycle);
  }

  void on_zero_count(int channel, std::int64_t cycle) {
    switch (channel) {
    case 0:
      k0_ = !k0_;
      update_sound(cycle);
      break;
    case 1:
      k1_ = !k1_;
      update_sound(cycle);
      deck_.record_level(k1_, cycle);
      break;
    case 2:
      blink_ = !blink_;
      break;
    default:
      break;
    }
  }

  void update_sound(std::int64_t cycle) {
    const int sum = (k0_ ? 1 : 0) + (k1_ ? 1 : 0);
    // The DAC's value is the sum of the two tone flip-flops times the PIO B level: a 64-entry table
    // of -1 + index/32 on the 85/2 and 3 and a 32-entry one of -1 + index/16 on the 85/4 and 5.
    int units =
        advanced_ ? (sum * static_cast<int>(dac_level_) - 16) * 8 : (sum * static_cast<int>(dac_level_) - 32) * 4;
    if (speaker_) {
      const bool speaker_level = advanced_ ? (dac_level_ != 0 && k0_) : k0_;
      units += speaker_level ? 32 : -32;
    }
    const int left = (units + (k0_ ? 64 : -64)) * kAudioScale;
    const int right = (units + (k1_ ? 64 : -64)) * kAudioScale;
    if (left == emitted_left_ && right == emitted_right_) {
      return;
    }
    const auto time = static_cast<std::uint32_t>(std::max<std::int64_t>(cycle - frame_start_, 0));
    synth_.add_delta(time, left - emitted_left_, right - emitted_right_);
    emitted_left_ = left;
    emitted_right_ = right;
  }

  // ---- memory ----
  [[nodiscard]] bool ram0_on() const { return (pio_data_[0] & 0x02) != 0; }
  [[nodiscard]] bool ram0_write() const { return (pio_data_[0] & 0x08) != 0; }
  [[nodiscard]] bool irm_on() const { return (pio_data_[0] & 0x04) != 0; }
  [[nodiscard]] bool basic_on() const { return (pio_data_[0] & 0x80) != 0; }
  [[nodiscard]] bool caos_e_on() const { return (pio_data_[0] & 0x01) != 0; }
  [[nodiscard]] bool ram4_on() const { return (port86_ & 0x01) != 0; }
  [[nodiscard]] bool ram4_write() const { return (port86_ & 0x02) != 0; }
  [[nodiscard]] bool caos_c_on() const { return (port86_ & 0x80) != 0; }
  [[nodiscard]] bool ram8_on() const { return (pio_data_[1] & 0x20) != 0; }
  [[nodiscard]] bool ram8_write() const { return (pio_data_[1] & 0x40) != 0; }

  [[nodiscard]] std::size_t irm_page() const {
    return ((port84_ & 0x04) != 0 ? 0x8000 : 0) | ((port84_ & 0x02) != 0 ? 0x4000 : 0);
  }

  [[nodiscard]] std::size_t ram8_offset(std::uint16_t address) const {
    const std::size_t block = info_.ram_size == 0x40000 ? static_cast<std::size_t>((port84_ >> 4) & 0x0F)
                                                        : static_cast<std::size_t>((port84_ >> 4) & 0x01);
    const std::size_t base = info_.ram_size == 0x40000 ? (block << 14) : (0x8000 + (block << 14));
    const std::size_t offset = address < 0xA800 ? static_cast<std::size_t>(address - 0x8000)
                                                : static_cast<std::size_t>(0x2800 + (address - 0xA800));
    return base + offset;
  }

  std::uint8_t expansion_read(std::uint16_t address) const {
    std::uint8_t result = 0xFF;
    bool chain = true;
    for (int index = 0; index < 3; ++index) {
      if (index == 2 && d002_.present) {
        if (d002_.read(address, result, chain)) {
          chain = false;
        }
        continue;
      }
      if (index == 2 && d004_) {
        if (chain && d004_->rom_at(address)) {
          result = d004_->rom(address);
          chain = false;
        }
        continue;
      }
      const Module& module = slots_[static_cast<std::size_t>(index)];
      if (module.is_none()) {
        continue;
      }
      if (module.read(address, result, chain)) {
        chain = false;
      }
    }
    return result;
  }

  void expansion_write(std::uint16_t address, std::uint8_t value) {
    bool chain = true;
    for (int index = 0; index < 3; ++index) {
      if (index == 2 && d002_.present) {
        if (d002_.write(address, value, chain)) {
          chain = false;
        }
        continue;
      }
      if (index == 2 && d004_) {
        continue; // it has only a ROM
      }
      Module& module = slots_[static_cast<std::size_t>(index)];
      if (module.is_none()) {
        continue;
      }
      module.mei = chain;
      if (module.write(address, value, chain)) {
        chain = false;
      }
    }
  }

  std::uint8_t read_memory(std::uint16_t address) const {
    if (address < 0x4000) {
      if (ram0_on()) {
        return ram_[address];
      }
      return expansion_read(address);
    }
    if (address < 0x8000) {
      if (advanced_ && ram4_on()) {
        return ram_[address];
      }
      return expansion_read(address);
    }
    if (address < 0xC000) {
      if (irm_on()) {
        if (!advanced_) {
          return vram_[address - 0x8000];
        }
        if (address < 0xA800) {
          return vram_[irm_page() + (address - 0x8000)];
        }
        return vram_[0x2800 + (address - 0xA800)];
      }
      if (advanced_ && ram8_on()) {
        return ram_[ram8_offset(address)];
      }
      return expansion_read(address);
    }
    if (address < 0xE000) {
      if (advanced_) {
        if (caos_c_on()) {
          return caos_[address - 0xC000];
        }
        if (basic_on() && !basic_.empty()) {
          const std::size_t bank = basic_.size() == 0x8000 ? static_cast<std::size_t>((port86_ >> 5) & 0x03) : 0;
          return basic_[bank * 0x2000 + (address - 0xC000)];
        }
        return expansion_read(address);
      }
      if (basic_on() && !basic_.empty()) {
        return basic_[address - 0xC000];
      }
      return expansion_read(address);
    }
    if (caos_e_on()) {
      return caos_[0x2000 + (address - 0xE000)];
    }
    return expansion_read(address);
  }

  void write_memory(std::uint16_t address, std::uint8_t value) {
    if (address < 0x4000) {
      if (ram0_on()) {
        if (ram0_write()) {
          ram_[address] = value;
        }
        return;
      }
      expansion_write(address, value);
      return;
    }
    if (address < 0x8000) {
      if (advanced_ && ram4_on()) {
        if (ram4_write()) {
          ram_[address] = value;
        }
        return;
      }
      expansion_write(address, value);
      return;
    }
    if (address < 0xC000) {
      if (irm_on()) {
        if (!advanced_) {
          vram_[address - 0x8000] = value;
        } else if (address < 0xA800) {
          vram_[irm_page() + (address - 0x8000)] = value;
        } else {
          vram_[0x2800 + (address - 0xA800)] = value;
        }
        return;
      }
      if (advanced_ && ram8_on()) {
        if (ram8_write()) {
          ram_[ram8_offset(address)] = value;
        }
        return;
      }
      expansion_write(address, value);
      return;
    }
    if (address < 0xE000) {
      if (advanced_) {
        if (caos_c_on() || (basic_on() && !basic_.empty())) {
          return;
        }
        expansion_write(address, value);
        return;
      }
      if (basic_on() && !basic_.empty()) {
        return;
      }
      expansion_write(address, value);
      return;
    }
    if (caos_e_on()) {
      return;
    }
    expansion_write(address, value);
  }

  std::uint8_t expansion_io_read(std::uint16_t port) {
    std::uint8_t result = 0xFF;
    if ((port & 0xFF) == 0x80) {
      const std::uint8_t slot_id = static_cast<std::uint8_t>(port >> 8);
      if (slot_id == 0x08 || slot_id == 0x0C) {
        Module& module = slots_[static_cast<std::size_t>((slot_id - 8) >> 2)];
        if (module.is_none()) {
          return 0xFF;
        }
        return static_cast<std::uint8_t>(module_id_byte(module.kind));
      }
      if (d002_.present && d002_.io_read(port, result)) {
        return result;
      }
      return d004_ && slot_id == kc85::D004::kSlot ? kc85::D004::kIdentity : std::uint8_t{0xFF};
    }
    if (d004_ && d004_->takes_port(port)) {
      catch_up_d004();
      return d004_->read_window(port);
    }
    return 0xFF;
  }

  void expansion_io_write(std::uint16_t port, std::uint8_t value) {
    if ((port & 0xFF) == 0x80) {
      const std::uint8_t slot_id = static_cast<std::uint8_t>(port >> 8);
      if (slot_id == 0x08 || slot_id == 0x0C) {
        Module& module = slots_[static_cast<std::size_t>((slot_id - 8) >> 2)];
        if (!module.is_none()) {
          module.mei = true;
          module.control_w(value);
        }
        return;
      }
      if (d002_.present && d002_.io_write(port, value)) {
        return;
      }
      if (d004_ && slot_id == kc85::D004::kSlot) {
        d004_->control(value);
      }
      return;
    }
    if (d004_ && d004_->takes_port(port)) {
      catch_up_d004();
      d004_->write_port(port, value);
    }
  }

  std::uint8_t in(std::uint16_t port) {
    const std::uint8_t low = static_cast<std::uint8_t>(port & 0xFF);
    if (low >= 0x88 && low <= 0x8B) {
      return pio_.read(low - 0x88);
    }
    if (low >= 0x8C && low <= 0x8F) {
      ctc_.run_to(now());
      return ctc_.read(low - 0x8C, now());
    }
    if (advanced_) {
      if (low == 0x84 || low == 0x85) {
        return port84_;
      }
      if (low == 0x86 || low == 0x87) {
        return port86_;
      }
    }
    polled_ = true;
    return expansion_io_read(port);
  }

  void out(std::uint16_t port, std::uint8_t value) {
    const std::uint8_t low = static_cast<std::uint8_t>(port & 0xFF);
    if (low >= 0x88 && low <= 0x8B) {
      pio_.write(low - 0x88, value);
      return;
    }
    if (low >= 0x8C && low <= 0x8F) {
      ctc_.run_to(now());
      ctc_.write(low - 0x8C, value, now());
      return;
    }
    if (advanced_) {
      if (low == 0x84 || low == 0x85) {
        port84_ = value;
        return;
      }
      if (low == 0x86 || low == 0x87) {
        port86_ = value;
        return;
      }
    }
    expansion_io_write(port, value);
  }

  // The D004 runs beside the KC 85, and is brought up to its time before the two exchange anything.
  void catch_up_d004() {
    if (d004_) {
      d004_->catch_up(now() * kc85::D004::kClockHz / clock_);
    }
  }

  // ---- reset ----
  void reset(bool power) {
    if (power) {
      std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
      std::fill(vram_.begin(), vram_.end(), std::uint8_t{0});
      for (auto& slot : slots_) {
        std::fill(slot.ram.begin(), slot.ram.end(), std::uint8_t{0});
      }
      for (auto& slot : d002_.slots) {
        std::fill(slot.ram.begin(), slot.ram.end(), std::uint8_t{0});
      }
    }
    for (auto& slot : slots_) {
      slot.reset();
    }
    d002_.reset();
    if (d004_) {
      catch_up_d004();
      d004_->reset(power);
    }
    pio_.reset();
    ctc_.reset();
    keyboard_.reset();
    pio_data_[0] = 0x0F;
    pio_data_[1] = 0xF1;
    port84_ = 0;
    port86_ = 0;
    k0_ = false;
    k1_ = false;
    blink_ = false;
    dac_level_ = advanced_ ? static_cast<std::uint8_t>((~pio_data_[1] & 0x1E) >> 1)
                           : static_cast<std::uint8_t>(~pio_data_[1] & 0x1F);
    ardy_ = false;
    brdy_ = false;
    ack_vector_ = 0xFF;
    last_fetch_ = 0;
    motor_ = false;
    if (deck_.playing()) {
      deck_.stop(false);
    }
    astb_ = true;
    cassette_in_ = false;
    oneshot_pending_ = false;
    oneshot_at_ = 0;
    kb_num_ = static_cast<std::int64_t>(clock_) * kKeyboardTickUs;
    cass_num_ = clock_;
    cpu_.ResetLine();
    cpu_.set_reg16(Cpu::PCl, Cpu::PCh, 0xF000);
    cpu_.FlagI = false;
    synth_.clear();
    emitted_left_ = 0;
    emitted_right_ = 0;
    frame_start_ = now();
    update_sound(now());
    video_.reset();
    draw_video();
  }

  void draw_video() {
    const bool screen1 = advanced_ && (port84_ & 0x01) != 0;
    // MAME's video_control_w: FPIX (port 84 bit 3) clear selects the 4-colour mode.
    const bool high_resolution = advanced_ && (port84_ & 0x08) == 0;
    video_.render(std::span<const std::uint8_t>(vram_), advanced_, screen1, high_resolution, blink_,
                  (pio_data_[1] & 0x80) != 0);
  }

  // ---- the cassette transport ----
  struct TapeLink final : devices::TapeHost {
    Kc85* machine_ = nullptr;
    std::int64_t total_cycles() const override { return machine_->now(); }
  };

  void tape_button(int button) {
    switch (button) {
    case 0:
      if (deck_.loaded() && !deck_.recording()) {
        deck_.play();
      }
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
      record_tape();
      break;
    default:
      break;
    }
  }

  void record_tape() {
    if (!tapes_.current()) {
      const auto blank = blank_tape();
      if (blank) {
        const auto index = add(0, blank->image, "blank." + blank->extension);
        select(0, index);
      }
    }
    deck_.record();
  }

  void load_tape_media() {
    deck_.eject();
    if (const auto* entry = tapes_.current_entry()) {
      deck_.load(entry->value);
    }
  }

  // ---- MediaBay ----
  static constexpr std::size_t kFirstDisk = 2;
  std::span<const MediaSlot> slots() const override { return slots_media_; }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    if (slot == 0) {
      std::vector<devices::TapeBlock> blocks;
      if (devices::is_csw(image)) {
        blocks = devices::read_csw(image);
      } else if (devices::is_wav(image)) {
        blocks = devices::read_wav(image);
      } else {
        blocks = devices::read_kc_cas(image, name);
      }
      const auto index = tapes_.add(std::move(name), hash, std::move(blocks));
      if (!tapes_.current()) {
        select(0, index);
      }
      return index;
    }
    if (slot == 1) {
      if (!has_cart_slot()) {
        throw std::runtime_error("No ROM module is fitted in a cartridge slot");
      }
      const auto index = carts_.add(std::move(name), hash, std::move(image));
      if (!carts_.current()) {
        select(1, index);
      }
      return index;
    }
    return disks_.add(slot - kFirstDisk, std::move(image), std::move(name));
  }

  [[nodiscard]] bool has_cart_slot() const {
    for (const auto& slot : slots_) {
      if (slot.is_rom()) {
        return true;
      }
    }
    return false;
  }

  void load_cart_media() {
    const auto* entry = carts_.current_entry();
    for (auto& slot : slots_) {
      if (slot.is_rom()) {
        slot.set_rom(entry != nullptr ? entry->value : std::vector<std::uint8_t>{});
      }
    }
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == 0) {
      tapes_.set_current(index);
      load_tape_media();
      return;
    }
    if (slot == 1) {
      carts_.set_current(index);
      load_cart_media();
      return;
    }
    disks_.select(slot - kFirstDisk, index);
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (slot == 0) {
      if (tapes_.current() == index) {
        select(0, std::nullopt);
      }
      tapes_.remove(index);
      return;
    }
    if (slot == 1) {
      if (carts_.current() == index) {
        select(1, std::nullopt);
      }
      carts_.remove(index);
      return;
    }
    disks_.remove(slot - kFirstDisk, index);
  }

  std::vector<std::string> queue(std::size_t slot) const override {
    if (slot == 0) {
      return tapes_.names();
    }
    if (slot == 1) {
      return carts_.names();
    }
    return disks_.queue(slot - kFirstDisk);
  }

  std::optional<std::size_t> current(std::size_t slot) const override {
    if (slot == 0) {
      return tapes_.current();
    }
    if (slot == 1) {
      return carts_.current();
    }
    return disks_.current(slot - kFirstDisk);
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    return slot < kFirstDisk ? std::nullopt : disks_.write_protected(slot - kFirstDisk);
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    return slot >= kFirstDisk && disks_.set_write_protected(slot - kFirstDisk, on);
  }
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    return slot < kFirstDisk ? std::nullopt : disks_.merge_files(slot - kFirstDisk, files);
  }

  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != 0 || position >= deck_.blocks().size()) {
      return false;
    }
    deck_.set_current_block(static_cast<int>(position));
    return true;
  }

  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == 0 && deck_.loaded() ? std::optional<std::size_t>(static_cast<std::size_t>(deck_.current_block()))
                                       : std::nullopt;
  }

  // ---- TapeDeckStatus ----
  [[nodiscard]] std::size_t media_slot() const override { return 0; }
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
    if (slot >= kFirstDisk) {
      return disks_.written(slot - kFirstDisk, index);
    }
    if (slot != 0 || tapes_.current() != index || !deck_.has_recordings()) {
      return std::nullopt;
    }
    if (const auto* entry = tapes_.current_entry()) {
      const auto dot = entry->name.rfind('.');
      if (dot != std::string::npos) {
        std::string ext = entry->name.substr(dot + 1);
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (ext == "kcc") {
          if (const auto image = devices::write_kcc(deck_.blocks())) {
            return Written{*image, "kcc"};
          }
        }
      }
    }
    return Written{devices::write_csw(deck_.blocks()), "csw"};
  }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};
  }

  // ---- DriveLight ----
  bool light_on() const override { return deck_.playing() || deck_.recording() || (d004_ && d004_->busy()); }
  std::string light_label() const override { return d004_ && d004_->busy() ? "Disk" : "Tape"; }

  // ---- MemoryDomains ----
  struct Bus final : MemoryDomain {
    Kc85* machine_ = nullptr;
    std::string_view name() const override { return "System Bus"; }
    std::uint64_t size() const override { return 65536; }
    std::uint8_t peek(std::uint64_t address) const override {
      return machine_->read_memory(static_cast<std::uint16_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_->write_memory(static_cast<std::uint16_t>(address), value);
    }
  };
  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override {
    return ram_domain_ ? static_cast<MemoryDomain*>(&*ram_domain_) : static_cast<MemoryDomain*>(&bus_);
  }

  // ---- Debuggable ----
  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& cpu = cpu_;
    auto r16 = [&](std::uint16_t lo, std::uint16_t hi) -> std::uint64_t { return cpu.reg16(lo, hi); };
    return {{"A", cpu.Regs[Cpu::A], 8},
            {"F", cpu.Regs[Cpu::F], 8},
            {"AF", r16(Cpu::F, Cpu::A), 16},
            {"BC", r16(Cpu::C, Cpu::B), 16},
            {"DE", r16(Cpu::E, Cpu::D), 16},
            {"HL", r16(Cpu::L, Cpu::H), 16},
            {"IX", r16(Cpu::Ixl, Cpu::Ixh), 16},
            {"IY", r16(Cpu::Iyl, Cpu::Iyh), 16},
            {"SP", r16(Cpu::SPl, Cpu::SPh), 16},
            {"PC", r16(Cpu::PCl, Cpu::PCh), 16},
            {"I", cpu.Regs[Cpu::I], 8},
            {"R", cpu.Regs[Cpu::R], 8},
            {"Shadow AF", r16(Cpu::F_s, Cpu::A_s), 16},
            {"Shadow BC", r16(Cpu::C_s, Cpu::B_s), 16},
            {"Shadow DE", r16(Cpu::E_s, Cpu::D_s), 16},
            {"Shadow HL", r16(Cpu::L_s, Cpu::H_s), 16},
            {"IM", static_cast<std::uint64_t>(cpu.InterruptMode()), 8},
            {"IFF1", cpu.IFF1() ? 1u : 0u, 1},
            {"IFF2", cpu.IFF2() ? 1u : 0u, 1}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& cpu = cpu_;
    const auto v16 = static_cast<std::uint16_t>(value);
    const auto v8 = static_cast<std::uint16_t>(value & 0xFF);
    struct Pair {
      std::string_view name;
      std::uint16_t lo, hi;
    };
    static constexpr Pair kPairs[] = {
        {"AF", Cpu::F, Cpu::A},     {"BC", Cpu::C, Cpu::B},     {"DE", Cpu::E, Cpu::D},     {"HL", Cpu::L, Cpu::H},
        {"IX", Cpu::Ixl, Cpu::Ixh}, {"IY", Cpu::Iyl, Cpu::Iyh}, {"SP", Cpu::SPl, Cpu::SPh}, {"PC", Cpu::PCl, Cpu::PCh}};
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
    static constexpr Single kSingles[] = {{"A", Cpu::A}, {"F", Cpu::F}, {"I", Cpu::I}, {"R", Cpu::R}};
    for (const auto& single : kSingles) {
      if (name == single.name) {
        cpu.Regs[single.r] = v8;
        return true;
      }
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(now()); }

  // ---- Disassembler, tracer and hooks ----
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
    return [this](std::uint16_t address) { return read_memory(address); };
  }

  // ---- acknowledge and RETI ----
  void acknowledge() {
    const auto t = now();
    ctc_.run_to(t);
    if (ctc_.interrupt_request()) {
      ack_vector_ = ctc_.acknowledge();
    } else if (ctc_.ieo(true) && pio_.interrupt_request()) {
      ack_vector_ = pio_.acknowledge();
    } else {
      ack_vector_ = 0xFF;
    }
    cpu_.FlagI = interrupt_requests();
  }

  void reti() {
    ctc_.run_to(now());
    ctc_.reti();
    pio_.reti();
    cpu_.FlagI = interrupt_requests();
  }

  // ---- state ----
  void sync_state(StateArchive& archive) override {
    archive.section("kc85", 2, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("vram", std::span(vram_));
      archive.sync_array("pio_data", std::span(pio_data_));
      archive.sync("port84", port84_);
      archive.sync("port86", port86_);
      archive.sync("k0", k0_);
      archive.sync("k1", k1_);
      archive.sync("blink", blink_);
      archive.sync("dac_level", dac_level_);
      archive.sync("ardy", ardy_);
      archive.sync("brdy", brdy_);
      archive.sync("ack_vector", ack_vector_);
      archive.sync("last_fetch", last_fetch_);
      archive.sync("motor", motor_);
      archive.sync("astb", astb_);
      archive.sync("cassette_in", cassette_in_);
      archive.sync("oneshot_pending", oneshot_pending_);
      archive.sync("oneshot_at", oneshot_at_);
      archive.sync("kb_num", kb_num_);
      archive.sync("cass_num", cass_num_);
      archive.sync("emitted_left", emitted_left_);
      archive.sync("emitted_right", emitted_right_);
      archive.sync("reset_held", reset_held_);
      archive.sync("power_held", power_held_);
      archive.sync_array("tape_held", std::span(tape_held_));
      archive.sync("polled", polled_);
      archive.sync("frame", counters_.frame);
      archive.sync("lag_count", counters_.lag_count);
      archive.sync("is_lag", counters_.is_lag);
      if (archive.section_version() < 2) { // from before the D004 worked
        bool enabled = false;
        std::uint16_t rom_base = 0;
        archive.sync("d004_enabled", enabled);
        archive.sync("d004_rom_base", rom_base);
      } else if (d004_) {
        d004_->sync_state(archive);
      }
      cpu_.sync_state(archive);
      pio_.sync_state(archive);
      ctc_.sync_state(archive);
      keyboard_.sync_state(archive);
      for (std::size_t i = 0; i < 3; ++i) {
        auto& slot = slots_[i];
        archive.section("module" + std::to_string(i), 1, [&] {
          archive.sync("enabled", slot.enabled);
          archive.sync("write_enabled", slot.write_enabled);
          archive.sync("mei", slot.mei);
          archive.sync("base", slot.base);
          archive.sync("segment", slot.segment);
          archive.sync("bank", slot.bank);
          if (!slot.ram.empty()) {
            archive.sync_array("ram", std::span(slot.ram));
          }
        });
      }
      for (std::size_t i = 0; i < D002::kSlots; ++i) {
        auto& slot = d002_.slots[i];
        archive.section("d002slot" + std::to_string(i), 1, [&] {
          archive.sync("enabled", slot.enabled);
          archive.sync("write_enabled", slot.write_enabled);
          archive.sync("mei", slot.mei);
          archive.sync("base", slot.base);
          archive.sync("segment", slot.segment);
          archive.sync("bank", slot.bank);
          if (!slot.ram.empty()) {
            archive.sync_array("ram", std::span(slot.ram));
          }
        });
      }
      synth_.sync_state(archive);
      const auto previous = tapes_.current();
      tapes_.sync_state(archive, "kc85/tape");
      if (archive.is_reading() && previous != tapes_.current()) {
        load_tape_media();
      }
      deck_.sync_state(archive);
      const auto previous_cart = carts_.current();
      carts_.sync_state(archive, "kc85/cartridge");
      if (archive.is_reading() && previous_cart != carts_.current()) {
        load_cart_media();
      }
    });
    if (archive.is_reading()) {
      cpu_.FlagI = interrupt_requests();
    }
  }

  // ---- data ----
  Model model_;
  ModelInfo info_{};
  int clock_ = 0;
  bool advanced_ = false;
  bool speaker_ = false;
  std::vector<std::uint8_t> caos_;
  std::vector<std::uint8_t> basic_;
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> vram_;
  std::array<Module, 3> slots_{};
  D002 d002_;
  std::optional<kc85::D004> d004_;
  SlotBay disks_; // its drives, whose slots come after the cassette's and the cartridge's

  Cpu cpu_{Link{this}};
  devices::Z80Pio pio_;
  devices::Z80Ctc ctc_;
  devices::StereoSynth synth_;
  ControllerDefinition controller_{"Robotron KC 85"};
  Keyboard keyboard_{controller_};
  Video video_;
  FrameCounters counters_{};
  std::span<const std::int16_t> audio_;

  std::array<std::uint8_t, 2> pio_data_{};
  std::uint8_t port84_ = 0;
  std::uint8_t port86_ = 0;
  bool k0_ = false;
  bool k1_ = false;
  bool blink_ = false;
  std::uint8_t dac_level_ = 0;
  bool ardy_ = false;
  bool brdy_ = false;
  std::uint8_t ack_vector_ = 0xFF;
  std::uint8_t last_fetch_ = 0;
  bool motor_ = false;
  bool astb_ = true;
  bool cassette_in_ = false;
  bool oneshot_pending_ = false;
  std::int64_t oneshot_at_ = 0;
  std::int64_t kb_num_ = 0;
  std::int64_t cass_num_ = 0;
  int emitted_left_ = 0;
  int emitted_right_ = 0;
  bool polled_ = false;
  std::int64_t frame_start_ = 0;
  bool reset_held_ = false;
  bool power_held_ = false;
  std::vector<std::size_t> tape_buttons_;
  std::array<std::uint8_t, 6> tape_held_{};
  std::size_t reset_button_ = 0;
  std::size_t power_button_ = 0;

  TapeLink tape_link_;
  devices::TapeDeck deck_;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  MediaQueue<std::vector<std::uint8_t>> carts_;
  std::vector<MediaSlot> slots_media_;

  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;
  Bus bus_{};
  std::optional<ByteSpanDomain> ram_domain_;
  std::optional<ByteSpanDomain> irm_domain_;
  std::optional<ByteSpanDomain> caos_domain_;
  std::optional<ByteSpanDomain> basic_domain_;
  std::optional<ByteSpanDomain> d004_domain_;
  std::vector<MemoryDomain*> domains_;

  static std::array<ModuleKind, D002::kSlots> requested_d002_slots(const SettingsValues& settings) {
    static constexpr const char* kIds[] = {"d002_slot1", "d002_slot2", "d002_slot3", "d002_slot4"};
    std::array<ModuleKind, D002::kSlots> kinds{};
    for (int i = 0; i < D002::kSlots; ++i) {
      kinds[static_cast<std::size_t>(i)] = module_from_string(settings.get_string(kIds[i]));
    }
    return kinds;
  }
};

std::uint8_t Link::FetchMemory(std::uint16_t address) {
  const std::uint8_t value = machine_->read_memory(address);
  if (value == 0x4D && machine_->last_fetch_ == 0xED) {
    machine_->reti();
  }
  machine_->last_fetch_ = value;
  return value;
}

std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (machine_->ram_access_hook_) [[unlikely]] {
    machine_->ram_access_hook_(address, false);
  }
  return machine_->read_memory(address);
}

void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  if (machine_->ram_access_hook_) [[unlikely]] {
    machine_->ram_access_hook_(address, true);
  }
  machine_->write_memory(address, value);
}

std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->in(port); }

void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  if (machine_->port_write_hook_) [[unlikely]] {
    machine_->port_write_hook_(port, value);
  }
  machine_->out(port, value);
}

std::uint8_t Link::FetchDB() { return machine_->ack_vector_; }
void Link::IRQACKCallback() { machine_->acknowledge(); }

class Kc85Factory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "Robotron ");
    presets.push_back(
        {"kc85_4-d004",
         "Robotron KC 85/4 with its floppy unit",
         "The KC 85/4 with the D004 and two 5.25-inch drives, for MicroDOS and CAOS disks.",
         {{"model", emu::SettingValue(std::string("kc85_4"))}, {"expansion", emu::SettingValue(std::string("d004"))}}});
    return presets;
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"kc85",
                                "KC85",
                                "Robotron KC 85",
                                "KC 85",
                                "Vitrine contributors",
                                "Robotron's KC 85 computers from the HC 900 / KC 85/2 through the KC 85/3, "
                                "KC 85/4 and KC 85/5, with their modules.",
                                "Robotron", 1984};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "U880 (a Z80), 1.75 MHz", "discrete logic", "U857 counter (a Z80 CTC)", "16K", "cassette"},
        {"kc85_4", "", "", "", "64K", ""},
        {"kc85_5", "", "", "", "256K", ""},
    };
    return kParts;
  }
  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSchema = [] {
      SettingsSchema schema;
      schema.add_enum(
          "model", "Model", "Choose the Robotron KC 85 model.", "kc85_3",
          {{"kc85_3", "KC 85/3"}, {"kc85_2", "HC 900 / KC 85/2"}, {"kc85_4", "KC 85/4"}, {"kc85_5", "KC 85/5"}});
      schema.add_enum("bios", "CAOS ROM", "The system ROM fitted; the default is the model's usual one.", "auto",
                      {{"auto", "Default for the model"},
                       {"caos22", "CAOS 2.2 (KC 85/2)"},
                       {"hc900", "HC 900 CAOS (KC 85/2)"},
                       {"caos31", "CAOS 3.1 (KC 85/3)"},
                       {"caos33", "CAOS 3.3 (KC 85/3)"},
                       {"caos34", "CAOS 3.4 (KC 85/3)"},
                       {"pi88ge", "OS PI/88 yellow/blue (KC 85/3)"},
                       {"pi88sw", "OS PI/88 black/white (KC 85/3)"},
                       {"pi88ws", "OS PI/88 white/blue (KC 85/3)"},
                       {"caos41", "CAOS 4.1 (KC 85/4)"},
                       {"caos42", "CAOS 4.2 (KC 85/4)"},
                       {"caos43", "CAOS 4.3 (KC 85/5)"},
                       {"caos44", "CAOS 4.4 (KC 85/5)"}});
      const std::vector<SettingOption> modules = {{"none", "Empty"},           {"m011", "M011 64 KB RAM"},
                                                  {"m022", "M022 16 KB RAM"},  {"m032", "M032 256 KB RAM"},
                                                  {"m034", "M034 512 KB RAM"}, {"m035", "M035 1 MB RAM"},
                                                  {"m036", "M036 128 KB RAM"}, {"m006", "M006 BASIC ROM"},
                                                  {"m012", "M012 Texor ROM"},  {"m033", "M033 TypeStar ROM"},
                                                  {"rom8", "8 KB ROM module"}};
      schema.add_enum("cart1", "Module slot 1", "The module in the first cartridge slot.", "m011", modules);
      schema.add_enum("cart2", "Module slot 2", "The module in the second cartridge slot.", "none", modules);
      schema.add_enum(
          "expansion", "Expansion bus", "The module on the expansion bus.", "none",
          {{"none", "Empty"}, {"d002", "D002 bus driver"}, {"d004", "D004 floppy disk interface and drives"}});
      schema.add_enum("d002_id", "D002 device id", "The D002's jumper-selected device id.", "0x10",
                      {{"0x10", "0x10"},
                       {"0x20", "0x20"},
                       {"0x30", "0x30"},
                       {"0x40", "0x40"},
                       {"0x50", "0x50"},
                       {"0x60", "0x60"},
                       {"0x70", "0x70"},
                       {"0x80", "0x80"},
                       {"0x90", "0x90"},
                       {"0xA0", "0xA0"},
                       {"0xB0", "0xB0"},
                       {"0xC0", "0xC0"},
                       {"0xD0", "0xD0"},
                       {"0xE0", "0xE0"}});
      schema.add_enum("d002_slot1", "D002 slot 1", "The module in the D002's first slot.", "none", modules);
      schema.add_enum("d002_slot2", "D002 slot 2", "The module in the D002's second slot.", "none", modules);
      schema.add_enum("d002_slot3", "D002 slot 3", "The module in the D002's third slot.", "none", modules);
      schema.add_enum("d002_slot4", "D002 slot 4", "The module in the D002's fourth slot.", "none", modules);
      return schema;
    }();
    return kSchema;
  }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings{};
    return kSettings;
  }
  std::span<const FirmwareRequirement> firmware() const override { return kc85::firmware(); }
  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Kc85>(params); }
  std::map<std::string, std::string> default_bindings() const override { return Keyboard::bindings(); }
};

} // namespace

const emu::CoreFactory& kc85_factory() {
  static const Kc85Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
