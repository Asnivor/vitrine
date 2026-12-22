// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/apple2/apple2.h"

#include "common/hash.h"
#include "cores/apple2/cassette.h"
#include "cores/apple2/firmware.h"
#include "cores/apple2/keyboard.h"
#include "cores/apple2/video.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/cpu/m6502/m6502_disassembler.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/floppy/controllers/disk2/disk2.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/media_queue.h"

#include <array>
#include <cctype>
#include <cstdio>

namespace vitrine::cores {

namespace {

using namespace emu;
using namespace apple2;

constexpr std::array kDirections{"Left", "Right", "Up", "Down"};

const SettingsSchema& sync_schema_instance() {
  static const auto schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model", "The Apple II family member.", "IIe",
               {{"II", "Apple II"},
                {"II+", "Apple II+"},
                {"Pravetz82", "Pravetz 82"},
                {"Pravetz8M", "Pravetz 8M"},
                {"IIe", "Apple IIe"},
                {"Enhanced IIe", "Enhanced Apple IIe"},
                {"IIc", "Apple IIc"}});
    s.add_enum(
        "ram", "Memory", "Automatic selects the model's usual memory. The IIc has 128K.", "Automatic",
        {{"Automatic", "Automatic"}, {"16", "16K"}, {"32", "32K"}, {"48", "48K"}, {"64", "64K"}, {"128", "128K"}});
    s.add_enum("iic_rom", "IIc ROM revision", "The IIc's system and built-in peripheral firmware.", "255",
               {{"255", "255"}, {"0", "0"}, {"3", "3"}, {"4", "4"}});
    s.add_bool("disk_card", "Disk II card", "Install a Disk II card in slot 6 on the Apple II through IIe.", true);
    s.add_bool("programmers_aid", "Programmer's Aid #1", "Install the optional $D000 ROM on the original Apple II.",
               false);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const auto schema = [] {
    SettingsSchema s;
    s.add_enum("colour", "Colour", "NTSC composite colour or a monochrome display.", "NTSC",
               {{"NTSC", "NTSC"}, {"Green", "Green"}, {"Amber", "Amber"}, {"White", "White"}});
    s.add_enum("display", "Monitor or TV",
               "The set drawn round the picture. Automatic: a TV in colour (as most were), Apple's own monitor in "
               "monochrome (the Monitor II, or the Monitor IIc on a IIc). Monitor: Apple's in colour too (the "
               "AppleColor Composite Monitor IIe).",
               "Auto", {{"Auto", "Automatic"}, {"TV", "TV"}, {"Monitor", "Apple monitor"}});
    return s;
  }();
  return schema;
}

std::size_t ram_size(Model model, const SettingsValues& settings) {
  const auto& choice = settings.get_string("ram");
  if (choice == "Automatic" || model == Model::IIc) {
    return model >= Model::IIe                                  ? 128 * 1024
           : model == Model::Plus || model == Model::Pravetz8M ? 64 * 1024
                                                               : 48 * 1024;
  }
  const auto kb = static_cast<std::size_t>(std::stoi(choice));
  if ((model >= Model::IIe && kb < 64) || (model < Model::IIe && kb > 64)) {
    throw std::runtime_error("The selected memory is unavailable on this Apple II model.");
  }
  return kb * 1024;
}

struct Switches {
  bool text = true, mixed = false, page2 = false, hires = false;
  bool store80 = false, ramrd = false, ramwrt = false, altzp = false;
  bool intcxrom = false, slotc3 = false, intc8 = false;
  bool col80 = false, altchar = false, double_res = false, ioudis = true, rom_bank = false;
  bool lc_read = false, lc_write = false, lc_pending = false, lc_bank2 = true;

  void sync(StateArchive& ar) {
    ar.sync("Text", text);
    ar.sync("Mixed", mixed);
    ar.sync("Page2", page2);
    ar.sync("Hires", hires);
    ar.sync("80Store", store80);
    ar.sync("RamRd", ramrd);
    ar.sync("RamWrt", ramwrt);
    ar.sync("AltZp", altzp);
    ar.sync("IntCxRom", intcxrom);
    ar.sync("SlotC3", slotc3);
    ar.sync("IntC8", intc8);
    ar.sync("80Col", col80);
    ar.sync("AltChar", altchar);
    ar.sync("DoubleRes", double_res);
    ar.sync("IouDisable", ioudis);
    ar.sync("RomBank", rom_bank);
    ar.sync("LcRead", lc_read);
    ar.sync("LcWrite", lc_write);
    ar.sync("LcPending", lc_pending);
    ar.sync("LcBank2", lc_bank2);
  }
};

class Apple2;

struct Bus {
  Apple2& machine;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};

class Apple2 final : public Core,
                     private MemoryDomains,
                     private OnScreenKeyboard,
                     private Debuggable,
                     private Disassembler,
                     private Tracer,
                     private ExecHooks,
                     private MediaBay,
                     private DriveLight,
                     private DriveActivity,
                     private DiskInfo,
                     private TapeDeckStatus {
  friend struct Bus;

public:
  explicit Apple2(const CoreCreateParams& params)
      : model_(model(params.sync_settings.get_string("model"))), later_(model_ >= Model::IIe),
        pravetz_(is_pravetz(model_)),
        variant_(model_ >= Model::Enhanced ? devices::M6502Variant::Cmos65C12 : devices::M6502Variant::Nmos6502),
        firmware_(params, model_), ram_bytes_(ram_size(model_, params.sync_settings)), bus_{*this},
        cpu_(bus_, variant_), disk_installed_(model_ == Model::IIc ||
                                              (params.sync_settings.get_bool("disk_card") && !firmware_.disk.empty())),
        disk_(model_ == Model::IIc), tape_clock_(*this), deck_(tape_clock_, kCpuHz / 3'500'000), bus_domain_(*this) {
    if (model_ != Model::IIc) {
      tape_slot_ = media_slots_.size();
      media_slots_.push_back({"tape", "Cassette", {"wav", "csw"}});
      const auto names = controls();
      tape_buttons_ = {
          controller_.add_button(names.play, "Cassette"),       controller_.add_button(names.stop, "Cassette"),
          controller_.add_button(names.rewind, "Cassette"),     controller_.add_button(names.next_block, "Cassette"),
          controller_.add_button(names.prev_block, "Cassette"), controller_.add_button(names.record, "Cassette")};
    }
    if (pravetz_) {
      for (unsigned i = 0; i < std::size(kPravetzKeys); ++i) {
        if (model_ == Model::Pravetz82 ? kPravetzKeys[i].on_82 : kPravetzKeys[i].on_8m) {
          keys_[i] = add_key(kPravetzKeys[i].name);
        }
      }
    } else {
      for (unsigned i = 0; i < std::size(kKeys); ++i) {
        if (later_ || !kKeys[i].later)
          keys_[i] = add_key(kKeys[i].name);
      }
    }
    shift_ = add_key("Shift");
    ctrl_ = add_key("Ctrl");
    if (later_) {
      caps_ = add_key("Caps Lock");
      open_ = add_key("Open Apple");
      closed_ = add_key("Closed Apple");
      if (model_ == Model::IIc)
        columns_ = add_key("80/40");
    } else if (pravetz_) {
      caps_ = add_key("Shift Lock");
      // Latin letters at power-on, which BASIC needs: the 82's lock down and the 8M's up.
      caps_lock_ = model_ == Model::Pravetz82;
      if (model_ == Model::Pravetz82) {
        repeat_ = add_key("Repeat");
      }
    } else {
      repeat_ = add_key("Repeat");
    }
    reset_ = controller_.add_button("Reset", "Power");
    power_ = controller_.add_button("Power", "Power");
    for (unsigned p = 0; p < 4; ++p) {
      paddles_[p] = controller_.add_axis("Paddle " + std::to_string(p), {0, 255, 127}, "Game port");
    }
    for (unsigned p = 0; p < 2; ++p) {
      for (unsigned direction = 0; direction < kDirections.size(); ++direction) {
        directions_[p][direction] =
            controller_.add_button("P" + std::to_string(p + 1) + " " + kDirections[direction], "Game port");
      }
    }
    for (unsigned p = 0; p < 3; ++p) {
      buttons_[p] = controller_.add_button("Button " + std::to_string(p), "Game port");
    }

    main_domain_.rebind(std::span(main_).first(std::min<std::size_t>(ram_bytes_, 0x10000)));
    rom_domain_.rebind(firmware_.system);
    char_domain_.rebind(firmware_.character);
    domain_list_ = {&main_domain_, &bus_domain_, &rom_domain_, &char_domain_};
    if (later_) {
      aux_domain_.rebind(ram_bytes_ > 0x10000 ? std::span<std::uint8_t>(aux_)
                                              : std::span<std::uint8_t>(aux_).subspan(0x400, 0x400));
      domain_list_.push_back(&aux_domain_);
    }
    if (!firmware_.disk.empty()) {
      disk_domain_.rebind(firmware_.disk);
      domain_list_.push_back(&disk_domain_);
    }
    if (firmware_.sequencer.size() == 256) {
      disk_.set_sequencer(std::span<const std::uint8_t, 256>(firmware_.sequencer.data(), 256));
    }
    synth_.set_rates(kMasterHz, kAudioSampleRate);
    // Allocate the shared synth's output before running the machine.
    synth_.end_frame((kLines + 1) * kClocksPerLine);
    synth_.clear();
    put_settings(params.settings);
  }

  const ControllerDefinition& controller() const override { return controller_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    const bool power = input.pressed(power_);
    const bool reset = input.pressed(reset_);
    if (power && !power_held_)
      power_on();
    if (!reset && reset_held_) {
      switches_ = {};
      disk_.reset();
      cpu_.reset_now();
    }
    power_held_ = power;
    reset_held_ = reset;
    read_controls(input);
    read_transport(input);
    polled_ = false;

    for (line_ = 0; line_ < kLines; ++line_) {
      video_.start_line();
      for (cycle_ = 0; cycle_ < kCyclesPerLine; ++cycle_) {
        scan(flags.render_video);
        tick_cpu();
        const unsigned clocks = cycle_ == 0 ? 16 : 14;
        if (disk_installed_)
          disk_.tick(clocks);
        ++cycles_;
        master_ += clocks;
      }
    }
    if (deck_.playing())
      deck_.ear_bit(static_cast<std::int64_t>(cycles_));
    if (flags.render_video)
      video_.render();
    const auto samples = synth_.end_frame(kLines * kClocksPerLine);
    audio_ = flags.render_audio ? samples : std::span<const std::int16_t>{};
    ++counters_.frame;
    ++flash_count_;
    counters_.is_lag = !polled_;
    if (!polled_)
      ++counters_.lag_count;
    return {!polled_, kLines * kCyclesPerLine};
  }

  VideoView video() const override { return video_.view(); }
  AudioView audio() const override { return {audio_}; }
  Rational refresh_rate() const override { return {kMasterNumerator, kMasterDenominator * kClocksPerLine * kLines}; }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues& settings) override { video_.settings(settings.get_string("colour")); }

  void sync_state(StateArchive& ar) override {
    ar.section("Apple2", 1, [&] {
      cpu_.sync_state(ar);
      ar.sync_array("MainRam", std::span(main_));
      if (later_)
        ar.sync_array("AuxRam", std::span(aux_));
      switches_.sync(ar);
      ar.sync("Cycles", cycles_);
      ar.sync("MasterClock", master_);
      ar.sync("Scanner", floating_);
      ar.sync("Speaker", speaker_);
      ar.sync("CassetteOutput", cassette_out_);
      ar.sync_array("KeyHeld", std::span(key_held_));
      ar.sync("Key", key_);
      ar.sync("KeyDown", key_down_);
      ar.sync("RepeatKey", repeat_key_);
      if (ar.is_reading() && repeat_key_ > kNoKey)
        throw StateError("Apple II keyboard repeat key out of range");
      ar.sync("RepeatDelay", repeat_delay_);
      ar.sync("CapsLock", caps_lock_);
      ar.sync("CapsHeld", caps_held_);
      ar.sync("ColumnSwitch", column_switch_);
      ar.sync("ColumnHeld", column_held_);
      ar.sync_array("Paddles", std::span(paddle_values_));
      ar.sync_array("PaddleExpiry", std::span(paddle_expiry_));
      ar.sync_array("PushButtons", std::span(push_buttons_));
      ar.sync("Flash", flash_count_);
      ar.sync("PowerHeld", power_held_);
      ar.sync("ResetHeld", reset_held_);
      ar.sync("Frame", counters_.frame);
      ar.sync("Lag", counters_.lag_count);
      ar.sync("IsLag", counters_.is_lag);
      for (unsigned drive = 0; drive < disks_.size(); ++drive) {
        auto& queue = disks_[drive];
        queue.sync_state(ar, "Disk II");
        for (auto& entry : queue.entries())
          entry.value->sync_state(ar);
        if (ar.is_reading())
          mount_disk(drive);
      }
      disk_.sync_state(ar);
      ar.sync_array("TapeHeld", std::span(tape_held_));
      ar.sync("TapeRecording", tape_recording_);
      const auto old_tape = tapes_.current_entry() ? tapes_.current_entry()->hash : 0;
      tapes_.sync_state(ar, "Cassette");
      for (auto& entry : tapes_.entries())
        entry.value.sync_state(ar);
      if (ar.is_reading() && tape_recording_ && !tapes_.current_entry()) {
        throw StateError("Apple II cassette state is recording without a tape");
      }
      if (ar.is_reading() && old_tape != (tapes_.current_entry() ? tapes_.current_entry()->hash : 0))
        mount_tape();
      deck_.sync_state(ar);
      synth_.sync_state(ar);
    });
  }

protected:
  void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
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
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(this);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(this);
    case ServiceId::DriveActivity:
      return static_cast<DriveActivity*>(this);
    case ServiceId::DiskInfo:
      return static_cast<DiskInfo*>(this);
    case ServiceId::TapeDeck:
      return tape_slot_ ? static_cast<TapeDeckStatus*>(this) : nullptr;
    default:
      return nullptr;
    }
  }

private:
  static constexpr unsigned kNoKey = std::size(kKeys);
  static constexpr unsigned kNoButton = 0xffff;

  std::size_t add_key(std::string_view name) { return controller_.add_button(key_name(name), "Keyboard"); }
  static bool pressed(const InputFrame& input, std::size_t index) { return index != kNoButton && input.pressed(index); }

  void power_on() {
    main_.fill(0);
    aux_.fill(0);
    switches_ = {};
    cpu_.power_on();
    disk_.reset();
    synth_.clear();
    speaker_ = false;
    if (cassette_out_)
      toggle_cassette();
    flash_count_ = 0;
    key_ = 0;
    key_held_.fill(false);
    repeat_key_ = kNoKey;
    paddle_expiry_.fill(0);
  }

  void read_controls(const InputFrame& input) {
    const bool caps = pressed(input, caps_);
    if (caps && !caps_held_)
      caps_lock_ = !caps_lock_;
    caps_held_ = caps;
    const bool columns = pressed(input, columns_);
    if (columns && !column_held_)
      column_switch_ = !column_switch_;
    column_held_ = columns;

    const bool shifted = input.pressed(shift_);
    const bool control = input.pressed(ctrl_);
    unsigned newest = kNoKey;
    key_down_ = false;
    for (unsigned i = 0; i < std::size(kKeys); ++i) {
      const bool down = pressed(input, keys_[i]);
      if (down && !key_held_[i])
        newest = i;
      key_held_[i] = down;
      key_down_ |= down;
    }
    if (newest != kNoKey) {
      repeat_key_ = newest;
      repeat_delay_ = 30;
    } else if (repeat_key_ != kNoKey && key_held_[repeat_key_] &&
               (repeat_ == kNoButton || pressed(input, repeat_))) {
      if (repeat_delay_ > 0)
        --repeat_delay_;
      if (repeat_delay_ == 0 && (key_ & 0x80) == 0) {
        newest = repeat_key_;
        repeat_delay_ = 4;
      }
    }

    if (newest != kNoKey && pravetz_) {
      key_ = pravetz_code(kPravetzKeys[newest], model_ == Model::Pravetz82, shifted, caps_lock_, control) | 0x80;
    } else if (newest != kNoKey) {
      const auto& k = kKeys[newest];
      auto code = shifted ? k.shifted : k.normal;
      if (!later_ && shifted && k.normal == '2')
        code = '"';
      if (k.normal >= 'A' && k.normal <= 'Z') {
        if (control)
          code = k.normal & 31;
        else if (later_ && !shifted && !caps_lock_)
          code = static_cast<std::uint8_t>(k.normal + 32);
      } else if (control && code >= '@' && code <= '_') {
        code &= 31;
      }
      key_ = code | 0x80;
    }
    for (unsigned p = 0; p < 4; ++p) {
      const unsigned direction = (p % 2) * 2;
      const bool low = input.pressed(directions_[p / 2][direction]);
      const bool high = input.pressed(directions_[p / 2][direction + 1]);
      paddle_values_[p] = static_cast<std::uint8_t>(low == high ? std::clamp(input.axis(paddles_[p]), 0, 255)
                                                    : low       ? 0
                                                                : 255);
    }
    for (unsigned p = 0; p < 3; ++p)
      push_buttons_[p] = input.pressed(buttons_[p]);
    push_buttons_[0] |= pressed(input, open_);
    push_buttons_[1] |= pressed(input, closed_);
  }

  void scan(bool draw) {
    const bool text = switches_.text || (switches_.mixed && (scanner_vertical(line_) & 0xa0) == 0xa0);
    const bool hires = !text && switches_.hires;
    const auto address = scanner_address(line_, cycle_, hires, switches_.page2 && !switches_.store80, !later_);
    const std::uint8_t data = address < ram_bytes_ ? main_[address] : 0xff;
    floating_ = data;
    if (draw && line_ < kVisibleLines && cycle_ >= 25) {
      const bool wide = switches_.col80 && (text || switches_.double_res);
      video_.cell(line_, cycle_ - 25, data, wide ? aux_[aux_address(address)] : 0, text, hires, wide, switches_.altchar,
                  later_, (flash_count_ & 16) != 0, firmware_.character, pravetz_);
    }
  }

  bool auxiliary(std::uint16_t a, bool writing) const {
    if (a < 0x200)
      return switches_.altzp;
    if (switches_.store80 && ((a >= 0x400 && a < 0x800) || (switches_.hires && a >= 0x2000 && a < 0x4000))) {
      return switches_.page2;
    }
    return writing ? switches_.ramwrt : switches_.ramrd;
  }
  std::size_t aux_address(std::uint16_t a) const { return ram_bytes_ > 0x10000 ? a : 0x400 | (a & 0x3ff); }
  std::uint8_t* ram(std::uint16_t a, bool writing) {
    if (a < 0xc000) {
      if (later_ && auxiliary(a, writing))
        return &aux_[aux_address(a)];
      return a < ram_bytes_ ? &main_[a] : nullptr;
    }
    if (a >= 0xd000 && ram_bytes_ >= 0x10000 && (writing ? switches_.lc_write : switches_.lc_read)) {
      const auto physical = static_cast<std::uint16_t>(a < 0xe000 && switches_.lc_bank2 ? a - 0x1000 : a);
      return switches_.altzp ? &aux_[aux_address(physical)] : &main_[physical];
    }
    return nullptr;
  }

  std::uint8_t status(bool on) const { return static_cast<std::uint8_t>((floating_ & 127) | (on ? 128 : 0)); }
  std::uint8_t io_peek(unsigned port) const {
    if (port < 0x10)
      return key_;
    if (later_) {
      const auto keyboard_status = [this](bool on) { return static_cast<std::uint8_t>((key_ & 127) | (on ? 128 : 0)); };
      switch (port) {
      case 0x10:
        return static_cast<std::uint8_t>((key_ & 127) | (key_down_ ? 128 : 0));
      case 0x11:
        return keyboard_status(switches_.lc_bank2);
      case 0x12:
        return keyboard_status(switches_.lc_read);
      case 0x13:
        return keyboard_status(switches_.ramrd);
      case 0x14:
        return keyboard_status(switches_.ramwrt);
      case 0x15:
        return keyboard_status(switches_.intcxrom);
      case 0x16:
        return keyboard_status(switches_.altzp);
      case 0x17:
        return keyboard_status(switches_.slotc3);
      case 0x18:
        return keyboard_status(switches_.store80);
      case 0x19:
        return keyboard_status(line_ < kVisibleLines);
      case 0x1a:
        return keyboard_status(switches_.text);
      case 0x1b:
        return keyboard_status(switches_.mixed);
      case 0x1c:
        return keyboard_status(switches_.page2);
      case 0x1d:
        return keyboard_status(switches_.hires);
      case 0x1e:
        return keyboard_status(switches_.altchar);
      case 0x1f:
        return keyboard_status(switches_.col80);
      case 0x7e:
        return status(switches_.ioudis);
      case 0x7f:
        return status(switches_.double_res);
      default:
        break;
      }
    }
    if (port == 0x60 && tape_slot_)
      return status(deck_.ear_level());
    if (port == 0x63 && model_ == Model::IIc)
      return status(column_switch_ || push_buttons_[2]);
    if (port >= 0x61 && port <= 0x63)
      return status(push_buttons_[port - 0x61]);
    if (port >= 0xe0 && port <= 0xef && disk_installed_)
      return disk_.peek(port & 15, floating_);
    if (port >= 0x64 && port <= 0x67)
      return status(master_ < paddle_expiry_[port - 0x64]);
    return floating_;
  }

  void io(unsigned port, bool writing) {
    if (!writing && (port <= 0x10 || (port >= 0x61 && port <= 0x67)))
      polled_ = true;
    if (port == 0x10 || (port >= 0x10 && port <= 0x1f && (!later_ || writing)))
      key_ &= 127;
    if (port < 0x10 && writing && later_) {
      const bool on = (port & 1) != 0;
      switch (port >> 1) {
      case 0:
        switches_.store80 = on;
        break;
      case 1:
        switches_.ramrd = on;
        break;
      case 2:
        switches_.ramwrt = on;
        break;
      case 3:
        switches_.intcxrom = on;
        break;
      case 4:
        switches_.altzp = on;
        break;
      case 5:
        switches_.slotc3 = on;
        break;
      case 6:
        switches_.col80 = on;
        break;
      case 7:
        switches_.altchar = on;
        break;
      }
    } else if (port == 0x28 && model_ == Model::IIc && firmware_.system.size() > 0x4000) {
      switches_.rom_bank = !switches_.rom_bank;
    } else if (tape_slot_ && (port == 0x20 || (!later_ && (port & 0xf0) == 0x20))) {
      toggle_cassette();
    } else if ((port & 0xf0) == 0x30) {
      speaker_ = !speaker_;
      const int delta = speaker_ ? 7000 : -7000;
      synth_.add_delta(line_ * kClocksPerLine + cycle_ * 14 + (cycle_ != 0 ? 2 : 0), delta, delta);
    } else if (port >= 0x50 && port < 0x58) {
      const bool on = (port & 1) != 0;
      switch ((port - 0x50) >> 1) {
      case 0:
        switches_.text = on;
        break;
      case 1:
        switches_.mixed = on;
        break;
      case 2:
        switches_.page2 = on;
        break;
      case 3:
        switches_.hires = on;
        break;
      }
    } else if ((port == 0x5e || port == 0x5f) && later_ && switches_.ioudis) {
      switches_.double_res = port == 0x5e;
    } else if (port >= 0x70 && (port < 0x78 || (!later_ && port <= 0x7f))) {
      for (unsigned p = 0; p < 4; ++p)
        paddle_expiry_[p] = master_ + 120 + 157 * paddle_values_[p];
    } else if ((port == 0x7e || port == 0x7f) && later_ && writing) {
      switches_.ioudis = port == 0x7e;
    } else if (port >= 0x80 && port < 0x90 && ram_bytes_ >= 0x10000) {
      switches_.lc_bank2 = (port & 8) == 0;
      switches_.lc_read = (port & 3) == 0 || (port & 3) == 3;
      if ((port & 1) == 0) {
        switches_.lc_write = false;
      } else if (!writing && switches_.lc_pending) {
        switches_.lc_write = true;
      }
      switches_.lc_pending = !writing && (port & 1) != 0;
    }
  }

  std::uint8_t rom(std::uint16_t a) const {
    const auto offset = (switches_.rom_bank ? 0x4000 : 0) + a - 0xc000;
    return firmware_.system[offset];
  }
  std::uint8_t peek(std::uint16_t a) {
    if (auto* data = ram(a, false))
      return *data;
    if (a < 0xc000)
      return floating_;
    if (a < 0xc100)
      return io_peek(a & 255);
    if (a >= 0xd000 || model_ == Model::IIc)
      return rom(a);
    if (later_ &&
        (switches_.intcxrom || (a < 0xc400 && a >= 0xc300 && !switches_.slotc3) || (a >= 0xc800 && switches_.intc8))) {
      return rom(a);
    }
    if ((a >> 8) == 0xc6 && disk_installed_)
      return firmware_.disk[a & 255];
    return floating_;
  }

  void tick_cpu() {
    if (reset_held_)
      return;
    if (!(step_hook_ || exec_hook_ || trace_)) {
      cpu_.tick();
      return;
    }
    const bool starting = cpu_.sync();
    const auto a = cpu_.address();
    cpu_.decode();
    if (starting) {
      if (exec_hook_)
        exec_hook_(a);
      if (step_hook_)
        step_hook_({a, 0x100u + cpu_.S, cpu_.interrupting()});
      if (trace_) {
        char regs[96];
        std::snprintf(regs, sizeof regs, "A:%02X X:%02X Y:%02X S:%02X P:%02X Cy:%llu Ln:%03u.%02u", cpu_.A, cpu_.X,
                      cpu_.Y, cpu_.S, cpu_.P, static_cast<unsigned long long>(cycles_), line_, cycle_);
        char at[8];
        std::snprintf(at, sizeof at, "$%04X", a);
        trace_({std::string(at) + "  " + disassemble(a).text, regs});
      }
    }
    cpu_.access();
  }

  std::uint8_t read(std::uint16_t a) {
    if (!cpu_.sync() && ram_hook_ && ram(a, false)) {
      ram_hook_(a, false);
    }
    if ((a >> 4) == 0xc0e && disk_installed_)
      return disk_.access(a & 15, floating_);
    if (a == 0xc060 && tape_slot_)
      return status(deck_.ear_bit(static_cast<std::int64_t>(cycles_)));
    const auto value = peek(a);
    if ((a >> 8) == 0xc0) {
      io(a & 255, false);
    } else if (later_ && (a >> 8) == 0xc3 && !switches_.slotc3) {
      switches_.intc8 = true;
    } else if (a == 0xcfff) {
      switches_.intc8 = false;
    }
    return value;
  }

  void write(std::uint16_t a, std::uint8_t value) {
    if (auto* data = ram(a, true)) {
      if (ram_hook_)
        ram_hook_(a, true);
      *data = value;
    } else if ((a >> 8) == 0xc0) {
      if (port_hook_)
        port_hook_(a, value);
      if ((a >> 4) == 0xc0e && disk_installed_)
        disk_.access(a & 15, floating_, true, value);
      else
        io(a & 255, true);
    } else if (a == 0xcfff) {
      switches_.intc8 = false;
    }
  }

  void mount_disk(unsigned drive) {
    auto* entry = disks_[drive].current_entry();
    disk_.mount(drive, entry ? entry->value.get() : nullptr);
  }

  void mount_tape() {
    if (const auto* entry = tapes_.current_entry())
      deck_.load(entry->value.blocks);
    else
      deck_.eject();
  }

  std::span<const MediaSlot> slots() const override { return media_slots_; }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const auto dot = name.rfind('.');
    auto extension = dot == std::string::npos ? std::string() : name.substr(dot + 1);
    for (auto& c : extension)
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (slot < disks_.size()) {
      if (!disk_installed_)
        throw std::runtime_error("Apple II disk controller is disabled or its boot PROM is missing");
      auto disk = std::make_unique<devices::apple_disk::Image>(devices::apple_disk::Image::load(image, extension));
      const auto index = disks_[slot].add(std::move(name), hash, std::move(disk));
      if (!disks_[slot].current())
        select(slot, index);
      return index;
    }
    if (slot == tape_slot_) {
      auto blocks = extension == "csw" ? devices::read_csw(image) : devices::read_wav(image);
      const auto index = tapes_.add(std::move(name), hash, Cassette(std::move(blocks)));
      if (!tapes_.current())
        select(slot, index);
      return index;
    }
    throw std::runtime_error("Invalid Apple II media slot");
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot < disks_.size()) {
      disks_[slot].set_current(index);
      mount_disk(static_cast<unsigned>(slot));
    } else if (slot == tape_slot_ && tapes_.current() != index) {
      stop_recording();
      tapes_.set_current(index);
      mount_tape();
    }
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (current(slot) == index)
      select(slot, std::nullopt);
    if (slot < disks_.size())
      disks_[slot].remove(index);
    else if (slot == tape_slot_)
      tapes_.remove(index);
  }

  std::vector<std::string> queue(std::size_t slot) const override {
    if (slot < disks_.size())
      return disks_[slot].names();
    return slot == tape_slot_ ? tapes_.names() : std::vector<std::string>{};
  }
  std::optional<std::size_t> current(std::size_t slot) const override {
    if (slot < disks_.size())
      return disks_[slot].current();
    return slot == tape_slot_ ? tapes_.current() : std::nullopt;
  }
  std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot < disks_.size() && index < disks_[slot].size()) {
      const auto& image = *disks_[slot].entries()[index].value;
      if (auto data = image.export_image())
        return Written{std::move(*data), image.extension()};
    }
    if (slot == tape_slot_ && index < tapes_.size()) {
      const auto& tape = tapes_.entries()[index].value;
      if (!tape.periods.empty())
        return Written{tape.export_csw(), "csw"};
    }
    return std::nullopt;
  }
  std::optional<bool> write_protected(std::size_t slot) const override {
    const auto* entry = slot < disks_.size() ? disks_[slot].current_entry() : nullptr;
    return entry ? std::optional<bool>(entry->value->write_protected()) : std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool protect) override {
    auto* entry = slot < disks_.size() ? disks_[slot].current_entry() : nullptr;
    if (!entry)
      return false;
    entry->value->set_write_protected(protect);
    return true;
  }

  bool light_on() const override { return disk_.motor(0) || disk_.motor(1); }
  std::string light_label() const override { return "Disk"; }
  std::vector<DriveActivity::Drive> drives() const override {
    if (!disk_installed_)
      return {};
    const auto report = [&](unsigned index) -> DriveActivity::Drive {
      const auto& d = disk_.drive(index);
      return {"5.25inch", disk_.motor(index), d.image != nullptr, d.steps, 6, d.bumps};
    };
    return {report(0), report(1)};
  }

  int disk_drives() const override { return disk_installed_ ? 2 : 0; }
  std::string drive_slot_id(int drive) const override {
    return drive >= 0 && drive < disk_drives() ? media_slots_[drive].id : std::string{};
  }
  DiskInfo::Live disk_live(int drive) const override {
    if (drive < 0 || drive >= disk_drives())
      return {};
    const auto index = static_cast<unsigned>(drive);
    return {static_cast<int>(disk_.drive(index).quarter_track / 4), disk_.motor(index)};
  }
  std::optional<DiskInfo::Report> disk_report(int drive) const override {
    if (drive < 0 || drive >= disk_drives())
      return std::nullopt;
    const auto* entry = disks_[static_cast<unsigned>(drive)].current_entry();
    if (!entry)
      return std::nullopt;
    const auto& extension = entry->value->extension();
    DiskInfo::Report report;
    report.name = entry->name;
    report.cylinders = static_cast<int>(entry->value->cylinders());
    report.sides = 1;
    report.layout = extension == "woz"   ? "WOZ bitstream"
                    : extension == "nib" ? "Raw nibbles"
                                         : "16 sectors of 256 bytes";
    return report;
  }

  void toggle_cassette() {
    if (tape_recording_) {
      tape_recording_ = tapes_.current_entry()->value.edge(master_);
    }
    cassette_out_ = !cassette_out_;
  }

  void stop_recording() {
    if (!tape_recording_)
      return;
    tapes_.current_entry()->value.edge(master_);
    tape_recording_ = false;
  }

  void read_transport(const InputFrame& input) {
    if (!tape_slot_)
      return;
    const bool record = input.pressed(tape_buttons_.back());
    if (record && !tape_held_.back()) {
      if (auto* tape = tapes_.current_entry(); tape && !tape_recording_) {
        deck_.stop();
        tape->value.start(master_, cassette_out_);
        tape_recording_ = true;
      }
    }
    tape_held_.back() = record;
    for (std::size_t i = 0; i + 1 < tape_buttons_.size(); ++i) {
      const bool held = input.pressed(tape_buttons_[i]);
      if (held && !tape_held_[i]) {
        switch (i) {
        case 0:
          if (!tape_recording_)
            deck_.play();
          break;
        case 1:
          stop_recording();
          deck_.stop();
          break;
        case 2:
          stop_recording();
          deck_.rewind();
          break;
        case 3:
          deck_.skip_block(true);
          break;
        case 4:
          deck_.skip_block(false);
          break;
        }
      }
      tape_held_[i] = held;
    }
  }
  bool seek(std::size_t slot, std::size_t at) override {
    if (slot != tape_slot_ || at >= deck_.blocks().size())
      return false;
    deck_.set_current_block(static_cast<int>(at));
    return true;
  }
  std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == tape_slot_ && deck_.loaded() ? std::optional<std::size_t>(deck_.current_block()) : std::nullopt;
  }
  std::size_t media_slot() const override { return *tape_slot_; }
  bool loaded() const override { return deck_.loaded(); }
  bool playing() const override { return deck_.playing() || tape_recording_; }
  bool tape_recording() const override { return tape_recording_; }
  std::optional<BlankTape> blank_tape() const override { return BlankTape{devices::write_csw({}), "csw"}; }
  int current_block() const override { return deck_.current_block(); }
  std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < deck_.blocks().size(); ++i)
      out.push_back(deck_.block_info(static_cast<int>(i)));
    return out;
  }
  double position_seconds() const override { return static_cast<double>(deck_.elapsed_tstates()) / 3'500'000; }
  double length_seconds() const override { return static_cast<double>(deck_.length_tstates()) / 3'500'000; }
  Controls controls() const override {
    return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }

  std::vector<KeyboardRow> keyboard_layout() const override {
    if (pravetz_) {
      return pravetz_keyboard_rows(model_ == Model::Pravetz82);
    }
    auto rows = keyboard_rows(later_);
    if (model_ == Model::IIc) {
      KeyCap key;
      key.control = "Key 80/40";
      key.label = "80/40";
      rows.front().keys.insert(rows.front().keys.begin(), std::move(key));
    }
    return rows;
  }
  KeyboardStyle keyboard_style() const override {
    return {model_ == Model::Pravetz82   ? "pravetz82"
            : model_ == Model::Pravetz8M ? "pravetz8m"
            : later_                     ? "apple2e"
                                         : "apple2"};
  }

  std::vector<RegisterValue> registers() const override {
    return {{"A", cpu_.A, 8}, {"X", cpu_.X, 8}, {"Y", cpu_.Y, 8},
            {"S", cpu_.S, 8}, {"P", cpu_.P, 8}, {"PC", cpu_.PC, 16}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto byte = static_cast<std::uint8_t>(value);
    if (name == "A")
      cpu_.A = byte;
    else if (name == "X")
      cpu_.X = byte;
    else if (name == "Y")
      cpu_.Y = byte;
    else if (name == "S")
      cpu_.S = byte;
    else if (name == "P")
      cpu_.P = byte;
    else if (name == "PC") {
      const auto a = static_cast<std::uint16_t>(value);
      cpu_.jump(a, peek(a));
    } else
      return false;
    return true;
  }
  std::uint64_t total_cycles() const override { return cycles_; }
  std::string cpu_name() const override { return cpu_.cmos() ? "65C02" : "6502"; }
  std::string pc_register() const override { return "PC"; }
  Disassembly disassemble(std::uint64_t address) const override {
    const auto decoded = devices::disassemble_m6502(
        static_cast<std::uint16_t>(address), [this](std::uint16_t a) { return const_cast<Apple2*>(this)->peek(a); },
        variant_);
    return {decoded.text, decoded.length};
  }
  std::string trace_header() const override { return "6502 PC, opcode, A X Y S P, cycles, scanline.cycle"; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override { trace_ = std::move(sink); }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override { exec_hook_ = std::move(hook); }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_hook_ = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_hook_ = std::move(hook);
    return true;
  }
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override {
    port_hook_ = std::move(hook);
    return true;
  }

  class BusDomain final : public MemoryDomain {
  public:
    explicit BusDomain(Apple2& machine) : machine_(machine) {}
    std::string_view name() const override { return "System Bus"; }
    std::uint64_t size() const override { return 0x10000; }
    std::uint8_t peek(std::uint64_t a) const override { return machine_.peek(static_cast<std::uint16_t>(a)); }
    void poke(std::uint64_t a, std::uint8_t value) override {
      if (auto* data = machine_.ram(static_cast<std::uint16_t>(a), true))
        *data = value;
    }

  private:
    Apple2& machine_;
  };

  std::span<MemoryDomain* const> domains() override { return domain_list_; }
  MemoryDomain* main_memory() override { return &main_domain_; }

  Model model_;
  bool later_, pravetz_;
  devices::M6502Variant variant_;
  Firmware firmware_;
  std::size_t ram_bytes_;
  std::array<std::uint8_t, 0x10000> main_{}, aux_{};
  Switches switches_;
  Bus bus_;
  devices::M6502<Bus> cpu_;
  Video video_;
  devices::StereoSynth synth_;
  bool disk_installed_;
  devices::Disk2 disk_;
  std::array<MediaQueue<std::unique_ptr<devices::apple_disk::Image>>, 2> disks_;
  std::vector<MediaSlot> media_slots_{{"disk1", "Drive 1", {"dsk", "do", "po", "nib", "woz"}},
                                      {"disk2", "Drive 2", {"dsk", "do", "po", "nib", "woz"}}};
  struct TapeClock final : devices::TapeHost {
    explicit TapeClock(const Apple2& machine) : machine(machine) {}
    std::int64_t total_cycles() const override { return static_cast<std::int64_t>(machine.cycles_); }
    const Apple2& machine;
  };
  TapeClock tape_clock_;
  devices::TapeDeck deck_;
  MediaQueue<Cassette> tapes_;
  bool tape_recording_ = false;
  std::optional<std::size_t> tape_slot_;
  std::array<std::size_t, 6> tape_buttons_{};
  std::array<bool, 6> tape_held_{};
  std::span<const std::int16_t> audio_;
  FrameCounters counters_;
  std::uint64_t cycles_ = 0, master_ = 0;
  unsigned line_ = kLines, cycle_ = 0, flash_count_ = 0;
  std::uint8_t floating_ = 0, key_ = 0;
  bool speaker_ = false, cassette_out_ = false, polled_ = false, power_held_ = false, reset_held_ = false;
  bool caps_lock_ = true, caps_held_ = false, key_down_ = false, column_switch_ = false, column_held_ = false;
  std::array<bool, std::size(kKeys)> key_held_{};
  unsigned repeat_key_ = kNoKey, repeat_delay_ = 0;
  ControllerDefinition controller_{"Apple II Keyboard"};
  std::array<std::size_t, std::size(kKeys)> keys_ = [] {
    std::array<std::size_t, std::size(kKeys)> none{};
    none.fill(kNoButton);
    return none;
  }();
  std::size_t shift_ = kNoButton, ctrl_ = kNoButton, caps_ = kNoButton, repeat_ = kNoButton;
  std::size_t open_ = kNoButton, closed_ = kNoButton, columns_ = kNoButton, power_ = 0, reset_ = 0;
  std::array<std::size_t, 4> paddles_{};
  std::array<std::array<std::size_t, 4>, 2> directions_{};
  std::array<std::size_t, 3> buttons_{};
  std::array<std::uint8_t, 4> paddle_values_{};
  std::array<std::uint64_t, 4> paddle_expiry_{};
  std::array<bool, 3> push_buttons_{};
  BusDomain bus_domain_;
  ByteSpanDomain main_domain_{"Main RAM", {}}, aux_domain_{"Aux RAM", {}};
  ByteSpanDomain rom_domain_{"System ROM", {}, false}, char_domain_{"Character ROM", {}, false};
  ByteSpanDomain disk_domain_{"Disk II ROM", {}, false};
  std::vector<MemoryDomain*> domain_list_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, bool)> ram_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_hook_;
  std::function<void(const TraceLine&)> trace_;
};

std::uint8_t Bus::read(std::uint16_t address) { return machine.read(address); }
void Bus::write(std::uint16_t address, std::uint8_t value) { machine.write(address, value); }

class Apple2Factory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "");
    return presets;
  }

  const CoreInfo& info() const override {
    static const CoreInfo info{
        "apple2",
        "AppleII",
        "Apple II",
        "Apple II",
        "Vitrine contributors",
        "Apple II, II+, IIe, enhanced IIe and IIc home computers, and the Bulgarian Pravetz 82 and 8M.",
        "Apple", 1977};
    return info;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "MOS 6502, 1.02 MHz", "discrete logic", "beeper", "64K", "5.25-inch disk (Disk II), cassette"},
        {"II", "", "", "", "48K", ""},
        {"II+|Pravetz82|Pravetz8M", "", "", "", "64K", ""},
        {"IIe", "", "Apple IOU and MMU", "", "128K", ""},
        {"Enhanced IIe|IIc", "65C02 (a CMOS 6502), 1.02 MHz", "Apple IOU and MMU", "", "128K", ""},
        {"IIc", "", "", "", "", "5.25-inch disk (IWM)"},
    };
    return kParts;
  }
  const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  std::span<const FirmwareRequirement> firmware() const override {
    static const auto requirements = [] {
      std::vector<FirmwareRequirement> entries;
      const auto add = [&](std::span<const Rom> chips) {
        for (const auto& chip : chips) {
          entries.push_back({firmware_id(chip), chip.file, false, {{chip.sha1, chip.size, chip.file}}});
        }
      };
      add(kInteger);
      add(kApplesoft);
      add(kPravetz);
      add(kPravetzCharacter);
      add(std::span(&kPravetz8cCharacter, 1));
      add(kIIe);
      add(kEnhanced);
      add(kIIc);
      add(kCharacter);
      add(kKeyboard);
      add(std::span(&kAid, 1));
      add(std::span(&kDisk, 1));
      add(std::span(&kSequencer, 1));
      return entries;
    }();
    return requirements;
  }
  std::vector<std::string> per_model_sync_keys() const override {
    return {"ram", "iic_rom", "programmers_aid", "disk_card"};
  }
  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Apple2>(params);
  }
  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> bindings;
    for (const auto& key : kKeys)
      bindings[key_name(key.name)] = key.binding;
    for (const auto& key : kPravetzKeys) {
      bindings.try_emplace(key_name(key.name), key.binding);
    }
    bindings["Key Shift Lock"] = "CapsLock";
    bindings["Key Shift"] = "Left Shift, Right Shift";
    bindings["Key Ctrl"] = "Left Ctrl, Right Ctrl";
    bindings["Key Caps Lock"] = "CapsLock";
    bindings["Key Open Apple"] = "Left Alt";
    bindings["Key Closed Apple"] = "Right Alt";
    bindings["Key Repeat"] = "Right Alt";
    bindings["Key 80/40"] = "Insert";
    bindings["Reset"] = "Ctrl+Pause";
    bindings["Button 0"] = "Pad1 A";
    bindings["Button 1"] = "Pad1 B";
    bindings["Button 2"] = "Pad2 A";
    for (unsigned p = 1; p <= 2; ++p) {
      const auto pad = "Pad" + std::to_string(p) + " ";
      const auto player = "P" + std::to_string(p) + " ";
      for (const auto* direction : kDirections) {
        bindings[player + direction] = pad + direction + ", " + pad + "LStick" + direction;
      }
    }
    return bindings;
  }
};

} // namespace

const emu::CoreFactory& apple2_factory() {
  static const Apple2Factory factory;
  return factory;
}

} // namespace vitrine::cores
