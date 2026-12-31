// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/apple2/apple2.h"

#include "common/hash.h"
#include "cores/apple2/cassette.h"
#include "cores/apple2/clone_keyboards.h"
#include "cores/apple2/clone_keys.h"
#include "cores/apple2/clones.h"
#include "cores/apple2/firmware.h"
#include "cores/apple2/keyboard.h"
#include "cores/apple2/laser128.h"
#include "cores/apple2/plus.h"
#include "cores/apple2/ports.h"
#include "cores/apple2/video.h"
#include "devices/bus/apple2/block_card/block_card.h"
#include "devices/bus/apple2/clock_card/clock_card.h"
#include "devices/bus/apple2/mockingboard/mockingboard.h"
#include "devices/bus/apple2/mouse_card/mouse_card.h"
#include "devices/bus/apple2/parallel_card/parallel_card.h"
#include "devices/bus/apple2/softcard/softcard.h"
#include "devices/bus/apple2/videoterm/videoterm.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/cpu/m6502/m6502_disassembler.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/floppy/controllers/disk2/disk2.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/apple2_tape/apple2_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <iterator>
#include <optional>
#include <variant>

namespace vitrine::cores {

namespace {

using namespace emu;
using namespace apple2;

constexpr std::array kDirections{"Left", "Right", "Up", "Down"};
constexpr unsigned kHurry = 8; // how many times faster a tape loads
constexpr const char* kBadClockStart = "The clock's start must be a date and time, such as 1987-06-15 10:00:00.";

const SettingsSchema& sync_schema_instance() {
  static const auto schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model", "The Apple II family member.", "IIe",
               {{"II", "Apple II"},
                {"II+", "Apple II+"},
                {"Ace100", "Franklin Ace 100"},
                {"Ace1000", "Franklin Ace 1000"},
                {"Unitron", "Unitron AP II"},
                {"IvelUltra", "Ivasim Ivel Ultra"},
                {"Pravetz82", "Pravetz 82"},
                {"Pravetz8M", "Pravetz 8M"},
                {"IIe", "Apple IIe"},
                {"MPF3", "Multitech MPF-III"},
                {"CEC1", "China Education Computer I"},
                {"CECE", "China Education Computer E"},
                {"CECG", "China Education Computer G"},
                {"CECM", "China Education Computer M"},
                {"CEC2000", "China Education Computer 2000"},
                {"Enhanced IIe", "Enhanced Apple IIe"},
                {"TK3000", "Microdigital TK3000 //e"},
                {"Ace2200", "Franklin Ace 2200"},
                {"IIc", "Apple IIc"},
                {"IIc Plus", "Apple IIc Plus"},
                {"Ace500", "Franklin Ace 500"},
                {"Laser128", "VTech Laser 128"},
                {"Laser128EX", "VTech Laser 128EX"},
                {"Laser128EX2", "VTech Laser 128EX/2"}});
    s.add_enum(
        "ram", "Memory", "Automatic selects the model's usual memory. The IIc and the Laser 128 have 128K.",
        "Automatic",
        {{"Automatic", "Automatic"}, {"16", "16K"}, {"32", "32K"}, {"48", "48K"}, {"64", "64K"}, {"128", "128K"}});
    s.add_enum("iic_rom", "IIc ROM revision", "The IIc's system and built-in peripheral firmware.", "255",
               {{"255", "255"}, {"0", "0"}, {"3", "3"}, {"4", "4"}})
        .for_models({"IIc"});
    s.add_enum("laser_rom", "Laser 128 ROM",
               "VTech's ROM. Those up to 3.3 are for the first hardware, which has no memory expansion.", "Automatic",
               {{"Automatic", "Automatic (the latest)"},
                {"860801", "August 1986"},
                {"860915", "September 1986"},
                {"2.9", "2.9"},
                {"3.0", "3.0"},
                {"3.3", "3.3"},
                {"4.1", "4.1"},
                {"4.2", "4.2"},
                {"4.3", "4.3"},
                {"4.5", "4.5"},
                {"6.0", "6.0"}})
        .for_models({"Laser128", "Laser128EX"});
    for (const auto& rom : kLaser) {
      if (rom.model != Model::Laser128Ex2) {
        s.option_models("laser_rom", rom.key, {rom.model == Model::Laser128 ? "Laser128" : "Laser128EX"});
      }
    }
    s.add_enum("laser_characters", "Character set", "The Laser 128's character ROM has two sets.", "American",
               {{"American", "American"}, {"French", "French"}})
        .for_models({"Laser128", "Laser128EX", "Laser128EX2"});
    s.add_enum("laser_keyboard", "Keyboard layout", "The switch beside the Laser 128's keyboard.", "Standard",
               {{"Standard", "Standard (QWERTY)"}, {"Alternate", "Alternate (Dvorak)"}})
        .for_models({"Laser128", "Laser128EX", "Laser128EX2"});
    s.add_enum("printer", "Printer", "The Laser 128's switch: a printer on its parallel or its serial port.",
               "Parallel", {{"Parallel", "Parallel"}, {"Serial", "Serial"}})
        .for_models({"Laser128", "Laser128EX", "Laser128EX2"});
    s.add_enum("unitron_language", "Language", "BASIC's messages and the characters, in the ROMs of each.",
               "Portuguese", {{"Portuguese", "Portuguese"}, {"English", "English"}})
        .for_models({"Unitron"});
    s.add_enum("mpf3_rom", "MPF-III ROM", "The version of Multitech's system ROM.", "1.3",
               {{"1.3", "MOS 1.3"}, {"1.1", "MOS 1.1"}})
        .for_models({"MPF3"});
    s.add_enum("cec_rom", "CEC-I ROM", "The China Education Computer I's ROM.", "1.21",
               {{"1.21", "1.21"}, {"1.1", "1.1"}, {"SelfTest", "Self test"}})
        .for_models({"CEC1"});
    s.add_enum("ace_characters", "Character set", "The switch for the Franklin's second character set.", "Standard",
               {{"Standard", "Standard"}, {"MouseText", "MouseText"}})
        .for_models({"Ace2200", "Ace500"});
    s.add_enum(
         "expansion", "Memory expansion",
         "More memory, which ProDOS uses as a disk. The IIc needs ROM 3 or 4, and the Laser 128 ROM 4.1 or later.",
         "None", {{"None", "None"}, {"256", "256K"}, {"512", "512K"}, {"768", "768K"}, {"1024", "1024K"}})
        .for_models({"IIc", "IIc Plus", "Laser128", "Laser128EX", "Laser128EX2"});
    s.add_bool("disk_card", "Disk II card", "Install a Disk II card in slot 6 on the Apple II through IIe.", true);
    s.add_bool("mockingboard", "Mockingboard", "Install a Mockingboard, a stereo sound card, in slot 4.", true)
        .for_models({"II", "II+", "Ace100", "Ace1000", "Unitron", "IvelUltra", "Pravetz82", "Pravetz8M", "IIe", "MPF3",
                     "Enhanced IIe", "TK3000", "Ace2200"});
    s.add_bool("parallel_card", "Printer card",
               "Install Apple's parallel card in slot 1, with a printer. What it prints goes to a file.", true)
        .for_models({"II", "II+", "Ace100", "Ace1000", "Unitron", "IvelUltra", "Pravetz82", "Pravetz8M", "IIe",
                     "Enhanced IIe", "TK3000"});
    s.add_bool("mouse_card", "Mouse card",
               "Install Apple's mouse card, in slot 4 or, beside a Mockingboard, in slot 5.", false)
        .for_models({"II", "II+", "Ace100", "Ace1000", "Unitron", "IvelUltra", "Pravetz82", "Pravetz8M", "IIe", "MPF3",
                     "Enhanced IIe", "TK3000", "Ace2200"});
    s.add_bool("hard_disk_card", "Hard disk card",
               "Install a card for two hard disks in slot 7. It is out of the way until there is a disk in it.", true)
        .for_models({"II", "II+", "Ace100", "Ace1000", "Unitron", "IvelUltra", "Pravetz82", "Pravetz8M", "IIe", "MPF3",
                     "Enhanced IIe", "TK3000", "Ace2200"});
    s.add_bool("accelerate", "Accelerate cassette loading", "Runs eight times as fast while a program reads the tape.",
               true)
        .for_models({"II", "II+", "Unitron", "Pravetz82", "Pravetz8M", "IIe", "MPF3", "Enhanced IIe", "TK3000", "CEC1",
                     "CECE", "CECG", "CECM", "CEC2000"});
    s.add_bool("clock", "Clock card",
               "Install a clock in slot 5, which ProDOS uses by itself to date files. A mouse card in the same slot "
               "takes its place.",
               true)
        .for_models({"II", "II+", "Ace100", "Ace1000", "Unitron", "IvelUltra", "Pravetz82", "Pravetz8M", "IIe", "MPF3",
                     "Enhanced IIe", "TK3000", "Ace2200"});
    s.add_string("rtc_start", "Clock start",
                 "The clock card's date and time when the power comes on (YYYY-MM-DD HH:MM:SS). It keeps no year: "
                 "ProDOS works that out from the weekday, for a few years only.",
                 "1987-06-15 10:00:00")
        .for_models({"II", "II+", "Ace100", "Ace1000", "Unitron", "IvelUltra", "Pravetz82", "Pravetz8M", "IIe", "MPF3",
                     "Enhanced IIe", "TK3000", "Ace2200"});
    s.add_bool(
         "softcard", "SoftCard",
         "Install Microsoft's SoftCard, a Z80 processor to run CP/M, in slot 2. It does nothing until a CP/M disk "
         "is started.",
         true)
        .for_models({"II", "II+", "Ace100", "Ace1000", "Unitron", "IvelUltra", "Pravetz82", "Pravetz8M", "IIe",
                     "Enhanced IIe", "TK3000"});
    s.add_bool(
         "videoterm", "80-column card",
         "Install Videx's Videoterm in slot 3. CP/M and many word processors use it by themselves; in BASIC, type "
         "PR#3. The picture changes to the card's while it is in use.",
         true)
        .for_models({"II", "II+", "Ace100", "Ace1000", "Unitron"});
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
  if (is_cec(model)) {
    return 64 * 1024;
  }
  if (choice == "Automatic" || is_compact(model)) {
    return model >= Model::IIe ? 128 * 1024 : model != Model::II && model != Model::Pravetz82 ? 64 * 1024 : 48 * 1024;
  }
  const auto kb = static_cast<std::size_t>(std::stoi(choice));
  if ((model >= Model::IIe && kb < 64) || (model < Model::IIe && kb > 64)) {
    throw std::runtime_error("The selected memory is unavailable on this Apple II model.");
  }
  return kb * 1024;
}

std::size_t expansion_size(const Firmware& firmware, Model model, const SettingsValues& settings) {
  const auto& choice = settings.get_string("expansion");
  const auto& revision = settings.get_string("iic_rom");
  if (choice == "None" || !is_compact(model) || firmware.first_laser ||
      (model == Model::IIc && revision != "3" && revision != "4")) {
    return 0;
  }
  return static_cast<std::size_t>(std::stoi(choice)) * 1024;
}

LaserBoard::Kind laser_kind(const Firmware& firmware, Model model) {
  return firmware.first_laser          ? LaserBoard::Kind::First
         : model == Model::Laser128Ex  ? LaserBoard::Kind::Ex
         : model == Model::Laser128Ex2 ? LaserBoard::Kind::Ex2
                                       : LaserBoard::Kind::Later;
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
                     private Printer,
                     private TapeDeckStatus {
  friend struct Bus;

public:
  explicit Apple2(const CoreCreateParams& params)
      : model_(model(params.sync_settings.get_string("model"))), later_(model_ >= Model::IIe),
        pravetz_(is_pravetz(model_)),
        variant_(model_ >= Model::Enhanced ? devices::M6502Variant::Cmos65C12 : devices::M6502Variant::Nmos6502),
        iic_(is_iic(model_) || model_ == Model::Ace500), firmware_(params, model_),
        ram_bytes_(ram_size(model_, params.sync_settings)), bus_{*this}, cpu_(bus_, variant_),
        compact_(is_compact(model_)), ports_(expansion_size(firmware_, model_, params.sync_settings)),
        disk_installed_((compact_ && model_ != Model::IIcPlus) || (is_cec(model_) && model_ != Model::CecM) ||
                        model_ == Model::Ace2200 ||
                        (params.sync_settings.get_bool("disk_card") && !firmware_.disk.empty())),
        disk_(compact_ || model_ == Model::Ace2200), tape_clock_(*this), deck_(tape_clock_, kCpuHz / 3'500'000),
        bus_domain_(*this) {
    if (is_laser(model_)) {
      column_switch_ = true; // at 40, the ROM hides its 80-column firmware
      laser_.emplace(laser_kind(firmware_, model_), firmware_.system,
                     params.sync_settings.get_string("printer") == "Parallel");
      if (!firmware_.keyboard.empty()) {
        laser_keyboard_.emplace(firmware_.keyboard, params.sync_settings.get_string("laser_keyboard") == "Alternate");
      }
    }
    fit_clone();
    if (model_ == Model::IIcPlus) {
      plus_.emplace();
      const std::vector<std::string> images{"2mg", "po", "dsk", "do", "woz", "a2r", "dc42", "image", "img"};
      media_slots_[0].label = "5.25\" drive 1";
      media_slots_[1].label = "5.25\" drive 2";
      media_slots_.push_back({"disk35_1", "Built-in 3.5\" drive", images});
      media_slots_.push_back({"disk35_2", "External 3.5\" drive", images});
    }
    if (!compact_ && !is_cec(model_)) {
      fit_cards(params);
    }
    if (compact_ || prints_in_parallel()) {
      printed_.reserve(devices::Mos6551::kSentRoom);
    }
    if (has_cassette(model_)) {
      accelerate_ = params.sync_settings.get_bool("accelerate");
      tape_slot_ = media_slots_.size();
      media_slots_.push_back({"tape", "Cassette", {"wav", "csw"}});
      const auto names = controls();
      tape_buttons_ = {
          controller_.add_button(names.play, "Cassette"),       controller_.add_button(names.stop, "Cassette"),
          controller_.add_button(names.rewind, "Cassette"),     controller_.add_button(names.next_block, "Cassette"),
          controller_.add_button(names.prev_block, "Cassette"), controller_.add_button(names.record, "Cassette")};
    }
    if (block_card_) {
      hard_slot_ = media_slots_.size();
      const std::vector<std::string> images{"hdv", "2mg", "po"};
      media_slots_.push_back({"hard1", "Hard disk 1", images});
      media_slots_.push_back({"hard2", "Hard disk 2", images});
    }
    if (pravetz_) {
      for (unsigned i = 0; i < std::size(kPravetzKeys); ++i) {
        if (model_ == Model::Pravetz82 ? kPravetzKeys[i].on_82 : kPravetzKeys[i].on_8m) {
          keys_[i] = add_key(kPravetzKeys[i].name);
        }
      }
    } else if (!clone_keys_.empty()) {
      for (unsigned i = 0; i < clone_keys_.size(); ++i) {
        keys_[i] = add_key(clone_keys_[i].name);
      }
    } else {
      for (unsigned i = 0; i < std::size(kKeys); ++i) {
        const bool pad = std::string_view(kKeys[i].name).starts_with("Pad ");
        if (kKeys[i].laser ? laser_ || (pad && is_late_ace(model_)) : later_ || !kKeys[i].later)
          keys_[i] = add_key(kKeys[i].name);
      }
      if (is_late_ace(model_)) {
        for (unsigned i = 0; i < function_keys_.size(); ++i) {
          function_keys_[i] = add_key("F" + std::to_string(i + 1));
        }
      }
    }
    shift_ = add_key("Shift");
    ctrl_ = add_key("Ctrl");
    if (model_ == Model::IvelUltra) {
      caps_ = add_key("TTY Lock");
    } else if (is_cec(model_) || is_early_ace(model_)) {
      caps_ = add_key("Caps Lock");
    } else if (later_) {
      if (model_ == Model::Mpf3) { // whose Caps Lock is a key of its matrix
        alt_ = add_key("Alt");
      } else {
        caps_ = add_key("Caps Lock");
      }
      open_ = add_key("Open Apple");
      closed_ = add_key("Closed Apple");
      if (compact_ && model_ != Model::Ace500 && !plus_)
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
    if (compact_ || mouse_card_) {
      mouse_x_ = controller_.add_axis("P1 Mouse X", {-127, 127, 0}, "Mouse");
      mouse_y_ = controller_.add_axis("P1 Mouse Y", {-127, 127, 0}, "Mouse");
      mouse_button_ = controller_.add_button("P1 Mouse Left", "Mouse");
    }

    main_domain_.rebind(std::span(main_).first(std::min<std::size_t>(ram_bytes_, 0x10000)));
    rom_domain_.rebind(firmware_.system);
    char_domain_.rebind(firmware_.character);
    domain_list_ = {&main_domain_, &bus_domain_, &rom_domain_, &char_domain_};
    if (later_ && !(board_ && !board_->has_auxiliary())) {
      aux_domain_.rebind(ram_bytes_ > 0x10000 ? std::span<std::uint8_t>(aux_)
                                              : std::span<std::uint8_t>(aux_).subspan(0x400, 0x400));
      domain_list_.push_back(&aux_domain_);
    }
    if (!firmware_.disk.empty()) {
      disk_domain_.rebind(firmware_.disk);
      domain_list_.push_back(&disk_domain_);
    }
    if (!firmware_.chinese.empty()) {
      chinese_domain_.rebind(firmware_.chinese);
      domain_list_.push_back(&chinese_domain_);
    }
    if (ports_.expansion.fitted()) {
      expansion_domain_.rebind(ports_.expansion.ram());
      domain_list_.push_back(&expansion_domain_);
    }
    if (videoterm_) {
      videoterm_domain_.rebind(videoterm_->ram());
      domain_list_.push_back(&videoterm_domain_);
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
      reset_disks();
      reset_ports();
      cpu_.reset_now();
    }
    power_held_ = power;
    reset_held_ = reset;
    read_controls(input);
    read_transport(input);
    polled_ = false;
    printed_.clear();

    for (line_ = 0; line_ < kLines; ++line_) {
      video_.start_line();
      if (!clone_keys_.empty() || board_) {
        start_clone_line();
      }
      if (compact_) {
        start_compact_line();
      }
      for (cycle_ = 0; cycle_ < kCyclesPerLine; ++cycle_) {
        scan(flags.render_video);
        const unsigned clocks = cycle_ == 0 ? 16 : 14;
        if (plus_) {
          tick_plus(clocks);
        } else if (laser_) {
          tick_laser(clocks);
        } else {
          for (unsigned extra = hurried() ? kHurry - 1 : 0; extra != 0; --extra) {
            tick_cpu();
            ++cycles_;
          }
          if (mockingboard_ || mouse_card_ || softcard_) {
            tick_cards();
          } else {
            tick_cpu();
          }
        }
        if (disk_installed_)
          disk_.tick(clocks);
        ++cycles_;
        master_ += clocks;
      }
    }
    if (plus_) {
      end_plus_frame();
    }
    if (deck_.playing())
      deck_.ear_bit(static_cast<std::int64_t>(cycles_));
    if (flags.render_video)
      video_.render();
    if (videoterm_) {
      videoterm_->end_frame(flags.render_video && shows_videoterm(), video_.text_colour());
    }
    if (compact_) {
      auto& sent = ports_.printer_port.sent;
      if (!prints_in_parallel()) {
        std::ranges::transform(sent, std::back_inserter(printed_),
                               [this](std::uint8_t value) { return ports_.printer.receive(value); });
      }
      sent.clear();
      ports_.modem_port.sent.clear();
    }
    if (clock_card_) {
      clock_card_->advance(kLines * kCyclesPerLine, static_cast<int>(kCpuHz));
    }
    if (block_card_) {
      light_hard_disks();
    }
    if (mockingboard_) {
      mockingboard_->end_frame(synth_, kLines * kClocksPerLine);
    }
    if (sound_chip_) {
      sound_chip_->end_frame(synth_);
    }
    const auto samples = synth_.end_frame(kLines * kClocksPerLine);
    audio_ = flags.render_audio ? samples : std::span<const std::int16_t>{};
    ++counters_.frame;
    ++flash_count_;
    counters_.is_lag = !polled_;
    if (!polled_)
      ++counters_.lag_count;
    return {!polled_, kLines * kCyclesPerLine};
  }

  VideoView video() const override { return shows_videoterm() ? videoterm_->view() : video_.view(); }
  AudioView audio() const override { return {audio_}; }
  Rational refresh_rate() const override { return {kMasterNumerator, kMasterDenominator * kClocksPerLine * kLines}; }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues& settings) override { video_.settings(settings.get_string("colour")); }

  void sync_state(StateArchive& ar) override {
    ar.section("Apple2", 7, [&] {
      const bool old = ar.is_reading() && ar.section_version() < 2; // before the IIc's ports and the Laser 128
      cpu_.sync_state(ar);
      ar.sync_array("MainRam", std::span(main_));
      if (later_)
        ar.sync_array("AuxRam", std::span(aux_));
      switches_.sync(ar);
      ar.sync("Cycles", cycles_);
      if (!(ar.is_reading() && ar.section_version() < 7)) {
        ar.sync("TapeRead", tape_read_);
      }
      ar.sync("MasterClock", master_);
      ar.sync("Scanner", floating_);
      ar.sync("Speaker", speaker_);
      ar.sync("CassetteOutput", cassette_out_);
      ar.sync_array("KeyHeld", std::span(key_held_).first(!clone_keys_.empty()            ? clone_keys_.size()
                                                          : laser_ || is_late_ace(model_) ? std::size(kKeys)
                                                                                          : kAppleKeys));
      ar.sync("Key", key_);
      ar.sync("KeyDown", key_down_);
      ar.sync("RepeatKey", repeat_key_);
      if (old ? repeat_key_ == kAppleKeys
              : ar.is_reading() && ar.section_version() < 3 && repeat_key_ == std::size(kKeys))
        repeat_key_ = kNoKey;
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
      if (compact_ && !old) {
        ports_.sync_state(ar);
      }
      if (laser_) {
        laser_->sync_state(ar);
        ar.sync("FastClocks", fast_clocks_);
      }
      if (plus_) {
        plus_->accelerator.sync_state(ar);
        ar.sync("FastClocks", fast_clocks_);
      }
      if (laser_keyboard_) {
        laser_keyboard_->sync_state(ar);
      }
      if (board_) {
        board_->sync_state(ar);
      }
      if (is_late_ace(model_)) {
        ar.sync("FunctionKeys", function_held_);
      }
      if (has_clone_keyboard()) {
        ar.sync("Annunciators", annunciators_);
      }
      std::visit(
          [&ar](auto& keyboard) {
            if constexpr (requires { keyboard.sync_state(ar); }) {
              keyboard.sync_state(ar);
            }
          },
          clone_keyboard_);
      ar.sync("PowerHeld", power_held_);
      ar.sync("ResetHeld", reset_held_);
      ar.sync("Frame", counters_.frame);
      ar.sync("Lag", counters_.lag_count);
      ar.sync("IsLag", counters_.is_lag);
      for (unsigned drive = 0; drive < drive_count(); ++drive) {
        auto& queue = disks_[drive];
        queue.sync_state(ar, "Disk II");
        for (auto& entry : queue.entries())
          entry.value->sync_state(ar);
        if (ar.is_reading())
          mount_disk(drive);
      }
      disk_.sync_state(ar);
      if (plus_) {
        plus_->disks.sync_state(ar);
      }
      ar.sync_array("TapeHeld", std::span(tape_held_));
      ar.sync("TapeRecording", tape_recording_);
      const auto recorded = [this] { return tapes_.current_entry() && !tapes_.current_entry()->value.periods.empty(); };
      const bool had_recording = recorded();
      const auto old_tape = tapes_.current_entry() ? tapes_.current_entry()->hash : 0;
      tapes_.sync_state(ar, "Cassette");
      for (auto& entry : tapes_.entries())
        entry.value.sync_state(ar);
      if (ar.is_reading() && tape_recording_ && !tapes_.current_entry()) {
        throw StateError("Apple II cassette state is recording without a tape");
      }
      if (ar.is_reading() &&
          (had_recording || recorded() || old_tape != (tapes_.current_entry() ? tapes_.current_entry()->hash : 0)))
        mount_tape();
      deck_.sync_state(ar);
      if (mockingboard_ && !(ar.is_reading() && ar.section_version() < 4)) {
        mockingboard_->sync_state(ar);
      }
      const bool before_cards = ar.is_reading() && ar.section_version() < 5;
      if (parallel_card_ && !before_cards) {
        parallel_card_->sync_state(ar);
      }
      if (mouse_card_ && !before_cards) {
        mouse_card_->sync_state(ar);
      }
      if (softcard_ && !(ar.is_reading() && ar.section_version() < 6)) {
        softcard_->sync_state(ar);
      }
      if (block_card_ && !(ar.is_reading() && ar.section_version() < 6)) {
        for (auto& queue : hard_disks_) {
          queue.sync_state(ar, "Hard disk");
          for (auto& entry : queue.entries())
            entry.value->sync_state(ar);
        }
        if (ar.is_reading())
          mount_hard_disks();
        block_card_->sync_state(ar);
      }
      if (videoterm_ && !(ar.is_reading() && ar.section_version() < 7)) {
        ar.sync("Annunciators", annunciators_);
        videoterm_->sync_state(ar);
      }
      if (clock_card_ && !(ar.is_reading() && ar.section_version() < 7)) {
        clock_card_->sync_state(ar);
      }
      if (sound_chip_) {
        ar.section("Sound", 1, [&] { sound_chip_->sync_state(ar); });
      }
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
    case ServiceId::Printer:
      return compact_ || prints_in_parallel() ? static_cast<Printer*>(this) : nullptr;
    case ServiceId::TapeDeck:
      return tape_slot_ ? static_cast<TapeDeckStatus*>(this) : nullptr;
    default:
      return nullptr;
    }
  }

private:
  static constexpr unsigned kKeyRoom = std::max(std::size(kKeys), kCloneKeyRoom);
  static constexpr unsigned kNoKey = kKeyRoom;
  static constexpr unsigned kNoButton = 0xffff;

  std::size_t add_key(std::string_view name) { return controller_.add_button(key_name(name), "Keyboard"); }
  static bool pressed(const InputFrame& input, std::size_t index) { return index != kNoButton && input.pressed(index); }

  void power_on() {
    main_.fill(0);
    aux_.fill(0);
    switches_ = {};
    cpu_.power_on();
    reset_disks();
    reset_ports();
    ports_.expansion.power_on();
    if (laser_keyboard_) {
      laser_keyboard_->reset();
    }
    std::visit(
        [](auto& keyboard) {
          if constexpr (requires { keyboard.reset(); }) {
            keyboard.reset();
          }
        },
        clone_keyboard_);
    function_held_ = 0;
    annunciators_ = 0;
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

  // ---- the IIc's and the Laser 128's own ----
  void reset_ports() {
    ports_.reset();
    if (laser_) {
      laser_->reset();
    }
    if (board_) {
      board_->reset();
    }
    if (sound_chip_) {
      sound_chip_->reset();
    }
    if (mockingboard_) {
      mockingboard_->reset();
    }
    if (parallel_card_) {
      parallel_card_->reset();
    }
    if (mouse_card_) {
      mouse_card_->reset();
    }
    if (softcard_) {
      softcard_->reset();
    }
    if (videoterm_) {
      videoterm_->reset();
    }
    if (block_card_) {
      block_card_->reset();
    }
    cpu_.set_irq(false);
  }

  // ---- the cards in the II's to the IIe's slots ----
  void fit_cards(const CoreCreateParams& params) {
    const auto& settings = params.sync_settings;
    if (settings.get_bool("mockingboard")) {
      mockingboard_.emplace(static_cast<int>(kCpuHz), static_cast<int>(kMasterHz));
    }
    if (settings.get_bool("parallel_card") && !(board_ && board_->parallel_printer())) {
      if (auto rom = load(params, kParallelCard, false); !rom.empty()) {
        parallel_card_.emplace(std::move(rom));
      }
    }
    if (settings.get_bool("hard_disk_card")) {
      block_card_.emplace();
    }
    if (settings.get_bool("videoterm") && !later_ && !pravetz_ && !board_) {
      auto rom = load(params, kVideotermProgram[0], false);
      if (rom.empty()) {
        rom = load(params, kVideotermProgram[1], false);
      }
      if (auto font = load(params, kVideotermCharacters, false); !rom.empty() && !font.empty()) {
        videoterm_.emplace(std::move(rom), std::move(font));
      }
    }
    if (settings.get_bool("softcard")) {
      softcard_.emplace(bus_);
    }
    if (settings.get_bool("mouse_card")) {
      auto rom = load(params, kMouseCard[0], false), program = load(params, kMouseCard[1], false);
      if (!rom.empty() && !program.empty()) {
        mouse_card_.emplace(std::move(rom), std::move(program));
        mouse_slot_ = mockingboard_ ? kClockSlot : 4;
      } else if (params.message) {
        params.message("The mouse card's ROMs are missing. The card isn't fitted.");
      }
    }
    if (settings.get_bool("clock") && !(mouse_card_ && mouse_slot_ == kClockSlot)) {
      const auto start = devices::parse_start_time(settings.get_string("rtc_start"));
      if (!start) {
        throw std::runtime_error(kBadClockStart);
      }
      clock_card_.emplace(*start);
    }
  }
  void tick_cards() {
    if (mockingboard_) {
      mockingboard_->begin_cycle();
    }
    if (mouse_card_) {
      mouse_card_->tick();
    }
    cpu_.set_irq((mockingboard_ && mockingboard_->irq()) || (mouse_card_ && mouse_card_->irq()));
    if (softcard_ && softcard_->active() && !reset_held_) {
      softcard_->tick();
    } else {
      tick_cpu();
    }
    if (mockingboard_) {
      mockingboard_->end_cycle();
    }
  }
  // Whether `a` is in the page of the slot, which the IIe's own firmware can cover.
  [[nodiscard]] bool in_slot(std::uint16_t a, unsigned slot) const {
    return (a >> 8) == 0xc0U + slot && !switches_.intcxrom;
  }
  [[nodiscard]] static bool in_ports(std::uint16_t a, unsigned slot) { return (a >> 4) == 0xc08U + slot; }
  static constexpr unsigned kPrinterSlot = 1;
  static constexpr unsigned kSoftCardSlot = 2;
  static constexpr unsigned kDisplaySlot = 3;
  static constexpr unsigned kClockSlot = 5;
  static constexpr unsigned kHardDiskSlot = 7;

  // What a card shows at `a`, or -1.
  [[nodiscard]] int peek_card(std::uint16_t a) const {
    if (parallel_card_) {
      if (in_slot(a, kPrinterSlot)) {
        return parallel_card_->peek_rom(static_cast<std::uint8_t>(a), cycles_);
      }
      if (in_ports(a, kPrinterSlot)) {
        return parallel_card_->peek_port(a & 15, floating_, cycles_);
      }
    }
    if (mouse_card_) {
      if (in_slot(a, mouse_slot_)) {
        return mouse_card_->rom(static_cast<std::uint8_t>(a));
      }
      if (in_ports(a, mouse_slot_)) {
        return mouse_card_->peek_port(a & 15);
      }
    }
    if (clock_card_) {
      if (in_slot(a, kClockSlot)) {
        return devices::ClockCard::rom(static_cast<std::uint8_t>(a));
      }
      if (in_ports(a, kClockSlot)) {
        return clock_card_->read_port();
      }
    }
    if (block_card_ && block_card_->present()) {
      if (in_slot(a, kHardDiskSlot)) {
        return devices::BlockCard::rom(static_cast<std::uint8_t>(a));
      }
      if (in_ports(a, kHardDiskSlot)) {
        return block_card_->peek_port(a & 15);
      }
    }
    if (videoterm_) {
      if (in_slot(a, kDisplaySlot)) {
        return videoterm_->page(static_cast<std::uint8_t>(a));
      }
      if (in_ports(a, kDisplaySlot)) {
        return videoterm_->peek_port(a & 15);
      }
      if (a >= 0xc800) {
        return videoterm_->peek_expansion(a - 0xc800U);
      }
    }
    return -1;
  }
  int read_card(std::uint16_t a) {
    if (parallel_card_ && in_slot(a, kPrinterSlot)) {
      return parallel_card_->read_rom(static_cast<std::uint8_t>(a), cycles_);
    }
    if (mouse_card_ && in_ports(a, mouse_slot_)) {
      return mouse_card_->read_port(a & 15);
    }
    if (block_card_ && block_card_->present() && in_ports(a, kHardDiskSlot)) {
      return block_card_->read_port(a & 15);
    }
    touch_videoterm(a);
    const int value = peek_card(a);
    if (parallel_card_ && in_ports(a, kPrinterSlot)) {
      parallel_card_->read_port(a & 15);
    }
    return value;
  }
  // What any access does to the 80-column card, before it is answered.
  void touch_videoterm(std::uint16_t a) {
    if (!videoterm_) {
      return;
    }
    if (in_ports(a, kDisplaySlot)) {
      videoterm_->read_port(a & 15);
    } else if (in_slot(a, kDisplaySlot)) {
      videoterm_->open();
    } else if (a == 0xcfff) {
      videoterm_->close();
    }
  }
  // Videx's Soft Video Switch: annunciator 0 puts the card's picture on the monitor, except over graphics.
  [[nodiscard]] bool shows_videoterm() const { return videoterm_ && (annunciators_ & 1) != 0 && switches_.text; }
  // Whether the write was a card's.
  bool write_card(std::uint16_t a, std::uint8_t value) {
    if (parallel_card_ && in_slot(a, kPrinterSlot)) {
      parallel_card_->write_rom();
      return true;
    }
    if (parallel_card_ && in_ports(a, kPrinterSlot)) {
      const auto printed = parallel_card_->write_port(a & 15, value, cycles_);
      if (printed && printed_.size() < printed_.capacity()) {
        printed_.push_back(*printed);
      }
      return true;
    }
    if (mouse_card_ && in_ports(a, mouse_slot_)) {
      mouse_card_->write_port(a & 15, value);
      return true;
    }
    if (block_card_ && block_card_->present() && in_ports(a, kHardDiskSlot)) {
      block_card_->write_port(a & 15, value);
      return true;
    }
    if (clock_card_ && in_ports(a, kClockSlot)) {
      clock_card_->write_port(value);
      return true;
    }
    if (softcard_ && in_slot(a, kSoftCardSlot)) {
      softcard_->toggle();
      return true;
    }
    touch_videoterm(a);
    if (videoterm_ && in_ports(a, kDisplaySlot)) {
      videoterm_->write_port(a & 15, value);
      return true;
    }
    if (videoterm_ && a >= 0xc800) {
      videoterm_->write_expansion(a - 0xc800U, value);
    }
    return false;
  }

  // ---- the machines that weren't Apple's ----
  void fit_clone() {
    clone_keys_ = clone_keys(model_);
    if (CloneBoard::wanted(model_)) {
      board_.emplace(model_, firmware_.system, firmware_.chinese);
    }
    if (!firmware_.keyboard.empty()) {
      if (model_ == Model::Unitron) {
        clone_keyboard_.emplace<UnitronKeyboard>(firmware_.keyboard);
      } else if (model_ == Model::IvelUltra) {
        clone_keyboard_.emplace<IvelKeyboard>(firmware_.keyboard);
      } else if (model_ == Model::Tk3000) {
        clone_keyboard_.emplace<Tk3000Keyboard>(firmware_.keyboard);
      } else if (model_ == Model::Mpf3) {
        clone_keyboard_.emplace<Mpf3Keyboard>(firmware_.keyboard);
      }
    }
    if (model_ == Model::Mpf3) {
      constexpr int kChipHz = 894'886; // the 7 MHz clock over eight, as MAME has it
      sound_chip_.emplace();
      sound_chip_->set_variant(devices::Ay3891x::Variant::AY_3_8912);
      sound_chip_->set_pan(devices::Ay3891x::Pan::Mono);
      sound_chip_->init(kChipHz, static_cast<int>(kMasterHz), kLines * kClocksPerLine);
    }
  }
  [[nodiscard]] bool prints_in_parallel() const {
    return (laser_ && laser_->parallel()) || (board_ && board_->parallel_printer()) || parallel_card_;
  }
  [[nodiscard]] CloneBoard::View view() const {
    return {switches_.intcxrom, switches_.slotc3, switches_.intc8, switches_.ramrd, switches_.altzp, switches_.lc_read};
  }
  void start_clone_line() {
    if (board_ && !board_->has_auxiliary()) {
      video_.burst(board_->colour());
    }
    clone_matrix_.annunciator1 = (annunciators_ & 2) != 0;
    clone_matrix_.annunciator3 = (annunciators_ & 8) != 0;
    clone_matrix_.blanking = line_ >= kVisibleLines;
    clone_matrix_.waiting = (key_ & 0x80) != 0;
    std::visit(
        [this](auto& keyboard) {
          if constexpr (requires { keyboard.run_line(clone_matrix_, kClocksPerLine); }) {
            if (keyboard.run_line(clone_matrix_, kClocksPerLine)) {
              key_ = keyboard.code() | 0x80;
            }
            key_down_ = keyboard.any_key();
          }
        },
        clone_keyboard_);
  }
  [[nodiscard]] bool has_clone_keyboard() const { return clone_keyboard_.index() != 0; }

  void read_clone_keys(const InputFrame& input) {
    clone_matrix_.clear();
    clone_matrix_.shift = input.pressed(shift_);
    clone_matrix_.control = input.pressed(ctrl_);
    clone_matrix_.alt = pressed(input, alt_);
    clone_matrix_.repeat = pressed(input, repeat_);
    clone_matrix_.caps = pressed(input, caps_);
    for (unsigned i = 0; i < clone_keys_.size(); ++i) {
      if (pressed(input, keys_[i])) {
        clone_matrix_.press(clone_keys_[i].line, clone_keys_[i].bit);
      }
    }
  }
  // What a clone's key sends when its keyboard is only a table, or its ROM is missing. 0 is nothing.
  [[nodiscard]] std::uint8_t clone_code(const CloneKey& key, bool shifted, bool control) const {
    const auto code = shifted ? key.shifted : key.plain;
    if (key.plain >= 'A' && key.plain <= 'Z') {
      const bool capital = shifted || caps_lock_ || caps_ == kNoButton;
      return control ? key.plain & 0x1F : capital ? code : static_cast<std::uint8_t>(key.plain | 0x20);
    }
    return control && code >= '@' && code <= '_' ? code & 0x1F : code;
  }
  void read_function_keys(const InputFrame& input) {
    constexpr std::uint8_t kFirstCode = 0x20;
    std::uint16_t held = 0;
    for (unsigned i = 0; i < function_keys_.size(); ++i) {
      if (input.pressed(function_keys_[i])) {
        held = static_cast<std::uint16_t>(held | 1u << i);
        if ((function_held_ >> i & 1) == 0) {
          key_ = static_cast<std::uint8_t>(kFirstCode + i) | 0x80;
          board_->press_function_key();
        }
      }
    }
    function_held_ = held;
  }

  void start_compact_line() {
    ports_.mouse.tick();
    if (line_ == kVisibleLines && ports_.vbl_enabled) {
      ports_.vbl_irq = true;
    }
    if (laser_) {
      laser_->advance_clock(kCyclesPerLine);
    }
    cpu_.set_irq(ports_.irq());
  }

  // One of the video's cycles: the keyboard's processor, and the main one at its own speed.
  void tick_laser(unsigned clocks) {
    if (laser_keyboard_ && laser_keyboard_->tick(clocks)) {
      key_ = laser_keyboard_->code() | 0x80;
    }
    const auto length = laser_->clocks_per_cycle(master_);
    if (length == 0) {
      fast_clocks_ = 0;
      tick_cpu();
      return;
    }
    fast_clocks_ += clocks;
    while (fast_clocks_ >= length) {
      fast_clocks_ -= length;
      into_cycle_ = clocks - std::min(clocks, fast_clocks_);
      tick_cpu();
    }
    into_cycle_ = 0;
  }

  // ---- the IIc Plus's own ----
  struct Plus {
    PlusDisks disks;
    Accelerator accelerator;
  };
  // The 14 MHz clock, within a cycle of the video's too.
  [[nodiscard]] std::uint64_t now() const { return master_ + into_cycle_; }
  [[nodiscard]] std::size_t drive_count() const { return plus_ ? PlusDisks::kDrives : PlusDisks::kDrives525; }
  void reset_disks() {
    disk_.reset();
    if (plus_) {
      plus_->disks.reset(master_);
      plus_->accelerator.reset();
    }
  }
  void tick_plus(unsigned clocks) {
    if (!plus_->accelerator.fast(master_)) {
      fast_clocks_ = 0;
      tick_cpu();
      return;
    }
    // both clocks' common factor taken out
    constexpr unsigned kPerClock = Accelerator::kHz / 2, kPerCycle = kMasterNumerator / kMasterDenominator / 2;
    fast_clocks_ += clocks * kPerClock;
    while (fast_clocks_ >= kPerCycle) {
      fast_clocks_ -= kPerCycle;
      into_cycle_ = clocks - std::min(clocks, fast_clocks_ / kPerClock);
      tick_cpu();
    }
    into_cycle_ = 0;
  }
  // Brings the disks up to now, and takes out what the machine ejected.
  void end_plus_frame() {
    plus_->disks.run_to(master_);
    for (unsigned drive = PlusDisks::kDrives525; drive < PlusDisks::kDrives; ++drive) {
      if (plus_->disks.take_ejected(drive)) {
        disks_[drive].set_current(std::nullopt);
        mount_disk(drive);
      }
    }
  }
  // The I/O page runs at the ordinary speed: the processor waits for the video's next cycle.
  void access_plus(unsigned port, bool writing, std::uint8_t value) {
    auto& accelerator = plus_->accelerator;
    fast_clocks_ = 0;
    if (writing) {
      accelerator.write(port, value);
    }
    if (port >= 0x90) {
      accelerator.slot((port >> 4) - 8, now());
    } else if ((port & 0xF0) == 0x30) {
      accelerator.speaker(now());
    } else if ((port & 0xF0) == 0x70) {
      accelerator.paddles(now());
    }
  }
  [[nodiscard]] std::uint8_t plus_switches() const {
    const auto bit = [](bool on, unsigned number) { return on ? 1u << number : 0u; };
    return static_cast<std::uint8_t>(bit(switches_.altzp, 7) | bit(switches_.ramrd, 6) | bit(switches_.ramwrt, 5) |
                                     bit(switches_.store80, 4) | bit(switches_.hires, 3) | bit(switches_.page2, 2) |
                                     bit(!switches_.lc_bank2, 1) | bit(!switches_.lc_read, 0));
  }
  [[nodiscard]] bool shows_mig(std::uint16_t a) const { return plus_ && switches_.rom_bank && PlusDisks::is_mig(a); }

  void read_mouse(const InputFrame& input) {
    ports_.mouse.move(input.axis(mouse_x_), input.axis(mouse_y_));
    ports_.mouse_button = input.pressed(mouse_button_);
  }

  void read_laser_keys(const InputFrame& input) {
    for (std::size_t row = 0; row < kLaserMatrix.size(); ++row) {
      for (std::size_t column = 0; column < kLaserColumns; ++column) {
        const auto key = laser_matrix_[row][column];
        laser_keyboard_->set_key(row, column, key != kNoKey && pressed(input, keys_[key]));
      }
    }
    laser_keyboard_->set_modifiers(input.pressed(shift_), input.pressed(ctrl_), pressed(input, caps_));
    key_down_ = laser_keyboard_->any_key();
  }

  // The registers that the IIc puts among the IOU's and the Laser 128 at C0C0. -1 is not one of them.
  [[nodiscard]] int peek_ports(unsigned port) const {
    const auto keyboard_status = [this](bool on) { return (key_ & 127) | (on ? 128 : 0); };
    const auto& mouse = ports_.mouse;
    switch (port) {
    case 0x60:
      return status(!column_switch_); // set for 40 columns
    case 0x63:
      return status(!ports_.mouse_button || push_buttons_[2]);
    case 0x66:
      return status(mouse.x.direction);
    case 0x67:
      return status(mouse.y.direction);
    default:
      break;
    }
    if (port >= 0x98 && port <= 0x9B && model_ != Model::Ace500) {
      return ports_.printer_port.peek(static_cast<int>(port & 3));
    }
    if (port >= 0xA8 && port <= 0xAB) {
      return ports_.modem_port.peek(static_cast<int>(port & 3));
    }
    if ((port & 0xFC) == (laser_ ? 0xD0 : 0xC0) && ports_.expansion.fitted()) {
      return ports_.expansion.peek(port);
    }
    if (laser_) {
      switch (port) {
      case 0x78:
        return laser_->has_clock() ? laser_->peek_clock() : -1;
      case 0xC8:
        return status(mouse.x.falling);
      case 0xC9:
        return status(mouse.y.falling);
      case 0xCA:
        return status(mouse.enabled);
      case 0xCB:
        return status(ports_.vbl_enabled);
      case 0xCC:
        return status(mouse.x.interrupt);
      case 0xCD:
        return status(mouse.y.interrupt);
      case 0xCE:
        return status(ports_.vbl_irq);
      default:
        return -1;
      }
    }
    switch (port) {
    case 0x15:
      return keyboard_status(mouse.x.interrupt);
    case 0x17:
      return keyboard_status(mouse.y.interrupt);
    case 0x19:
      return keyboard_status(ports_.vbl_irq);
    case 0x40:
      return status(mouse.enabled);
    case 0x41:
      return status(ports_.vbl_enabled);
    case 0x42:
      return status(mouse.x.falling);
    case 0x43:
      return status(mouse.y.falling);
    default:
      return -1;
    }
  }

  // The switches for the mouse and the vertical blanking interrupt, in the order that the IIc has them.
  void set_mouse_switch(unsigned index) {
    const bool on = (index & 1) != 0;
    switch (index >> 1) {
    case 0:
      ports_.mouse.enabled = on;
      break;
    case 1:
      ports_.vbl_enabled = on;
      if (!on) {
        ports_.vbl_irq = false;
      }
      break;
    case 2:
      ports_.mouse.x.falling = on;
      break;
    default:
      ports_.mouse.y.falling = on;
      break;
    }
  }

  void access_ports(unsigned port, bool writing, std::uint8_t value) {
    const auto serial = [&](devices::Mos6551& chip) {
      const int reg = static_cast<int>(port & 3);
      if (writing) {
        chip.write(reg, value);
      } else {
        static_cast<void>(chip.read(reg));
      }
    };
    if (port >= 0x98 && port <= 0x9B && model_ != Model::Ace500) {
      serial(ports_.printer_port);
    } else if (port >= 0xA8 && port <= 0xAB) {
      serial(ports_.modem_port);
    } else if ((port & 0xFC) == (laser_ ? 0xD0 : 0xC0) && ports_.expansion.fitted()) {
      if (writing) {
        ports_.expansion.write(port, value);
      } else {
        static_cast<void>(ports_.expansion.read(port));
      }
    } else if (laser_) {
      access_laser(port, writing, value);
    } else if (!writing && (port == 0x15 || port == 0x17)) {
      ports_.mouse.irq = false;
    } else if (port == 0x48) {
      ports_.mouse.clear();
    } else if (port >= 0x58 && port <= 0x5F && !switches_.ioudis) {
      set_mouse_switch(port - 0x58);
    } else if (port >= 0x70 && port <= 0x7F) {
      ports_.vbl_irq = false;
    } else {
      return;
    }
    cpu_.set_irq(ports_.irq());
  }

  void access_laser(unsigned port, bool writing, std::uint8_t value) {
    if (port >= 0x80) {
      laser_->slow_down((port - 0x80) >> 4, master_);
    }
    if (port == 0xE8 || port == 0xE9) {
      laser_->drive(port == 0xE9);
    } else if (port == 0xED && writing) {
      laser_->write_drive_port(value);
    } else if (port == 0x78 && laser_->has_clock()) {
      if (writing) {
        laser_->write_clock(value);
      } else {
        static_cast<void>(laser_->read_clock());
      }
    }
    if (!writing) {
      return;
    }
    if (port >= 0x70 && port <= 0x7F) {
      ports_.vbl_irq = false;
      if (port == 0x74) {
        laser_->set_speed(value);
      }
    } else if (port >= 0x90 && port <= 0x97) {
      if (laser_->parallel() && printed_.size() < printed_.capacity()) {
        printed_.push_back(value);
      }
    } else if (port >= 0xC0 && port <= 0xC7) {
      // (the edges come first here, and what the IIc has first after them)
      set_mouse_switch(port < 0xC4 ? port - 0xC0 + 4 : port - 0xC4);
    } else if (port == 0xCF) {
      ports_.mouse.clear();
    }
  }

  // Whether C100-CFFF shows the Laser 128's ports rather than the system's own firmware.
  [[nodiscard]] bool shows_laser_slot(std::uint16_t a) const {
    return laser_ && a >= 0xc100 && a < 0xd000 && !switches_.intcxrom && !((a >> 8) == 0xc3 && !switches_.slotc3) &&
           !(a >= 0xc800 && switches_.intc8);
  }
  void touch_laser(std::uint16_t a) {
    if (shows_laser_slot(a)) {
      laser_->touch(a, master_);
    } else if (a == 0xcfff && !switches_.intcxrom) {
      laser_->release();
    }
  }
  std::span<const std::uint8_t> printed() const override { return printed_; }

  void read_controls(const InputFrame& input) {
    if (compact_) {
      read_mouse(input);
    } else if (mouse_card_) {
      mouse_card_->move(input.axis(mouse_x_), input.axis(mouse_y_));
      mouse_card_->set_button(input.pressed(mouse_button_));
    }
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
    for (unsigned i = 0; i < keys_.size(); ++i) {
      const bool down = pressed(input, keys_[i]);
      if (down && !key_held_[i])
        newest = i;
      key_held_[i] = down;
      key_down_ |= down;
    }
    if (newest != kNoKey) {
      repeat_key_ = newest;
      repeat_delay_ = 30;
    } else if (repeat_key_ != kNoKey && key_held_[repeat_key_] && (repeat_ == kNoButton || pressed(input, repeat_))) {
      if (repeat_delay_ > 0)
        --repeat_delay_;
      if (repeat_delay_ == 0 && (key_ & 0x80) == 0) {
        newest = repeat_key_;
        repeat_delay_ = 4;
      }
    }

    if (laser_keyboard_) {
      read_laser_keys(input);
    } else if (has_clone_keyboard()) {
      read_clone_keys(input);
    } else if (newest != kNoKey && !clone_keys_.empty()) {
      if (const auto code = clone_code(clone_keys_[newest], shifted, control); code != 0) {
        key_ = code | 0x80;
      }
    } else if (newest != kNoKey && pravetz_) {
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
    if (is_late_ace(model_)) {
      read_function_keys(input);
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
      video_.cell(line_, cycle_ - 25, data, wide ? second_page(address) : 0, text, hires, wide, switches_.altchar,
                  later_, (flash_count_ & 16) != 0 || model_ == Model::IvelUltra, characters(), all_codes_);
    }
  }

  std::uint8_t second_page(std::uint16_t address) const {
    return board_ && !board_->has_auxiliary() ? main_[address] : aux_[aux_address(address)];
  }
  std::span<const std::uint8_t> characters() const {
    constexpr std::size_t kSetSize = 0x800;
    if (const auto* ivel = std::get_if<IvelKeyboard>(&clone_keyboard_)) {
      return std::span(firmware_.character).subspan(ivel->ascii() ? kSetSize : 0, kSetSize);
    }
    const auto* keyboard = std::get_if<Tk3000Keyboard>(&clone_keyboard_);
    return std::span(firmware_.character).subspan(keyboard != nullptr && keyboard->english() ? kSetSize : 0);
  }

  bool auxiliary(std::uint16_t a, bool writing) const {
    if (board_ && !board_->has_auxiliary())
      return false;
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
      return switches_.altzp && !(board_ && !board_->has_auxiliary()) ? &aux_[aux_address(physical)] : &main_[physical];
    }
    return nullptr;
  }

  std::uint8_t status(bool on) const { return static_cast<std::uint8_t>((floating_ & 127) | (on ? 128 : 0)); }
  std::uint8_t io_peek(unsigned port) const {
    if (plus_) {
      if (port >= 0xe0 && port <= 0xef)
        return plus_->disks.peek(port & 15);
      if (const int value = plus_->accelerator.peek(port, now(), plus_switches()); value >= 0)
        return static_cast<std::uint8_t>(value);
    }
    if (compact_) {
      if (const int value = peek_ports(port); value >= 0)
        return static_cast<std::uint8_t>(value);
    }
    if (board_) {
      if (const int value = board_->peek_port(port, switches_.altzp); value >= 0)
        return static_cast<std::uint8_t>(value);
    }
    if (sound_chip_ && port == 0x75) { // the MPF-III's
      return static_cast<std::uint8_t>(sound_chip_->read());
    }
    if (const auto* keyboard = std::get_if<Mpf3Keyboard>(&clone_keyboard_); keyboard != nullptr && port == 0x27) {
      return status(keyboard->alternate());
    }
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
    if (port >= 0x61 && port <= 0x63)
      return status(push_buttons_[port - 0x61]);
    if (port >= 0xe0 && port <= 0xef && disk_installed_)
      return disk_.peek(port & 15, floating_);
    if (port >= 0x64 && port <= 0x67)
      return status(master_ < paddle_expiry_[port - 0x64]);
    return floating_;
  }

  void access_board(unsigned port, bool writing, std::uint8_t value) {
    if (!writing) {
      if (board_->read_port(port)) {
        polled_ = true;
        key_ &= 127;
      }
      return;
    }
    board_->write_port(port, value);
    if (board_->prints(port) && printed_.size() < printed_.capacity()) {
      printed_.push_back(value);
    }
    if (sound_chip_ && port == 0x77) {
      sound_chip_->select_register(value & 0x0F);
    } else if (sound_chip_ && port == 0x76) {
      sound_chip_->update(synth_, frame_clock());
      sound_chip_->write(value);
    }
  }

  void io(unsigned port, bool writing, std::uint8_t value = 0) {
    if (plus_) {
      access_plus(port, writing, value);
      if (plus_->accelerator.takes(port))
        return;
    }
    if (compact_)
      access_ports(port, writing, value);
    if (board_)
      access_board(port, writing, value);
    if (port >= 0x58 && port <= 0x5f) {
      const unsigned line = (port - 0x58) >> 1;
      annunciators_ = static_cast<std::uint8_t>((annunciators_ & ~(1u << line)) | (port & 1u) << line);
    }
    if (!writing && (port <= 0x10 || (port >= 0x61 && port <= 0x67)))
      polled_ = true;
    if (port == 0x10 || (port >= 0x10 && port <= 0x1f && (!later_ || writing))) {
      key_ &= 127;
      if (auto* keyboard = std::get_if<Tk3000Keyboard>(&clone_keyboard_)) {
        keyboard->taken();
      }
    }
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
    } else if (port == 0x28 && is_iic(model_) && firmware_.system.size() > 0x4000) {
      switches_.rom_bank = !switches_.rom_bank;
      if (plus_ && !switches_.rom_bank)
        plus_->disks.leave_bank(now());
    } else if (tape_slot_ && (port == 0x20 || (!later_ && (port & 0xf0) == 0x20))) {
      toggle_cassette();
    } else if ((port & 0xf0) == 0x30) {
      speaker_ = !speaker_;
      const int delta = speaker_ ? 7000 : -7000;
      synth_.add_delta(frame_clock() + into_cycle_, delta, delta);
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
    } else if (port >= 0x70 && (port < 0x78 || (!later_ && port <= 0x7f)) && !(sound_chip_ && port >= 0x75)) {
      for (unsigned p = 0; p < 4; ++p)
        paddle_expiry_[p] = master_ + 120 + 157 * paddle_values_[p];
    } else if ((port == 0x7e || port == 0x7f || (iic_ && port >= 0x78)) && port <= 0x7f && later_ && writing) {
      switches_.ioudis = (port & 1) == 0; // the IIc's mouse firmware uses 78 and 79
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
  // The master clocks since the frame began.
  [[nodiscard]] std::uint32_t frame_clock() const {
    return line_ * kClocksPerLine + cycle_ * 14 + (cycle_ != 0 ? 2 : 0);
  }
  [[nodiscard]] bool shows_mockingboard(std::uint16_t a) const {
    return (a >> 8) == 0xc4 && mockingboard_ && !switches_.intcxrom;
  }

  std::uint8_t peek(std::uint16_t a) {
    if (shows_mockingboard(a))
      return mockingboard_->peek(static_cast<std::uint8_t>(a));
    if (board_ && a >= 0x4000) {
      if (const int value = board_->peek(a, view()); value >= 0)
        return static_cast<std::uint8_t>(value);
    }
    if (auto* data = ram(a, false))
      return *data;
    if (a < 0xc000)
      return floating_;
    if (const int value = peek_card(a); value >= 0)
      return static_cast<std::uint8_t>(value);
    if (a < 0xc100)
      return io_peek(a & 255);
    if (shows_mig(a)) {
      const int value = plus_->disks.peek_mig(a);
      return value >= 0 ? static_cast<std::uint8_t>(value) : floating_;
    }
    if (a >= 0xd000 || is_iic(model_))
      return rom(a);
    if (shows_laser_slot(a)) {
      constexpr std::uint16_t kPrinterBusy = 0xc1c1; // the parallel port's line, in its firmware's page
      return a == kPrinterBusy ? (laser_->parallel() ? 0 : 0xff) : laser_->peek(a, floating_);
    }
    if (later_ &&
        (switches_.intcxrom || (a < 0xc400 && a >= 0xc300 && !switches_.slotc3) || (a >= 0xc800 && switches_.intc8))) {
      return rom(a);
    }
    if ((a >> 8) == 0xc6 && disk_installed_)
      return firmware_.disk[a & 255];
    return floating_;
  }

  // Whether a program is reading the tape: the machine then runs eight times as fast,
  // and the picture, the sound and the cards' timers don't.
  [[nodiscard]] bool hurried() const {
    constexpr std::uint64_t kReading = 2'000; // cycles from one look at the tape to the next
    return accelerate_ && deck_.playing() && cycles_ - tape_read_ < kReading && !(softcard_ && softcard_->active());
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
    if (plus_ && (a >> 4) == 0xc0e) {
      access_plus(a & 255, false, 0);
      return plus_->disks.read(a & 15, now());
    }
    if (shows_mig(a)) {
      const int value = plus_->disks.read_mig(a, now());
      return value >= 0 ? static_cast<std::uint8_t>(value) : floating_;
    }
    if ((a >> 4) == 0xc0e && disk_installed_) {
      if (laser_)
        access_ports(a & 255, false, 0);
      return disk_.access(a & 15, floating_);
    }
    if (a == 0xc060 && tape_slot_) {
      tape_read_ = cycles_;
      return status(deck_.ear_bit(static_cast<std::int64_t>(cycles_)));
    }
    if (shows_mockingboard(a))
      return mockingboard_->read(static_cast<std::uint8_t>(a));
    if ((a >> 12) == 0xc) {
      if (const int value = read_card(a); value >= 0)
        return static_cast<std::uint8_t>(value);
    }
    const auto value = peek(a);
    if (a == 0xcfff && mouse_card_)
      mouse_card_->see_strobe(value);
    if (laser_)
      touch_laser(a);
    if (board_)
      board_->touch(a, view());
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
    if (plus_) {
      plus_->accelerator.watch(a, value);
      if (shows_mig(a)) {
        plus_->disks.write_mig(a, value, now());
        return;
      }
      if ((a >> 4) == 0xc0e) {
        if (port_hook_)
          port_hook_(a, value);
        access_plus(a & 255, true, value);
        plus_->disks.write(a & 15, value, now());
        return;
      }
    }
    if (shows_mockingboard(a)) {
      mockingboard_->write(static_cast<std::uint8_t>(a), value, synth_, static_cast<int>(frame_clock()));
      return;
    }
    if ((a >> 12) == 0xc && write_card(a, value)) {
      return;
    }
    if (auto* data = ram(a, true)) {
      if (ram_hook_)
        ram_hook_(a, true);
      *data = value;
    } else if ((a >> 8) == 0xc0) {
      if (port_hook_)
        port_hook_(a, value);
      if ((a >> 4) == 0xc0e && disk_installed_) {
        if (laser_)
          access_ports(a & 255, true, value);
        disk_.access(a & 15, floating_, true, value);
      } else {
        io(a & 255, true, value);
      }
      return;
    }
    if (laser_) {
      if (shows_laser_slot(a))
        laser_->write(a, value);
      touch_laser(a);
    }
    if (board_ && (a >> 12) == 0xc) {
      board_->write(a, value, cpu_.PC, view());
      board_->touch(a, view());
    }
    if (a == 0xcfff) {
      switches_.intc8 = false;
    }
  }

  void mount_disk(unsigned drive) {
    auto* entry = disks_[drive].current_entry();
    auto* image = entry ? entry->value.get() : nullptr;
    if (plus_) {
      plus_->disks.set_image(drive, image, now());
    } else {
      disk_.mount(drive, image);
    }
  }

  void mount_tape() {
    if (const auto* entry = tapes_.current_entry())
      deck_.load(entry->value.playable());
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
    if (slot < drive_count()) {
      if (!disk_installed_ && !plus_)
        throw std::runtime_error("Apple II disk controller is disabled or its boot PROM is missing");
      const auto medium =
          slot < PlusDisks::kDrives525 ? devices::apple_disk::Medium::Inch525 : devices::apple_disk::Medium::Inch35;
      auto disk =
          std::make_unique<devices::apple_disk::Image>(devices::apple_disk::Image::load(image, extension, medium));
      const auto index = disks_[slot].add(std::move(name), hash, std::move(disk));
      if (!disks_[slot].current())
        select(slot, index);
      return index;
    }
    if (slot == tape_slot_) {
      auto blocks = extension == "csw" ? devices::read_csw(image) : devices::read_apple2_wav(image);
      const auto index = tapes_.add(std::move(name), hash, Cassette(std::move(blocks)));
      if (!tapes_.current())
        select(slot, index);
      return index;
    }
    if (is_hard(slot)) {
      auto disk = std::make_unique<devices::AppleBlockDisk>(devices::AppleBlockDisk::load(std::move(image), extension));
      auto& queue = hard_disks_[slot - *hard_slot_];
      const auto index = queue.add(std::move(name), hash, std::move(disk));
      if (!queue.current())
        select(slot, index);
      return index;
    }
    throw std::runtime_error("Invalid Apple II media slot");
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot < drive_count()) {
      disks_[slot].set_current(index);
      mount_disk(static_cast<unsigned>(slot));
    } else if (slot == tape_slot_ && tapes_.current() != index) {
      stop_recording();
      tapes_.set_current(index);
      mount_tape();
    } else if (is_hard(slot)) {
      hard_disks_[slot - *hard_slot_].set_current(index);
      mount_hard_disks();
    }
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (current(slot) == index)
      select(slot, std::nullopt);
    if (slot < drive_count())
      disks_[slot].remove(index);
    else if (slot == tape_slot_)
      tapes_.remove(index);
    else if (is_hard(slot))
      hard_disks_[slot - *hard_slot_].remove(index);
  }

  std::vector<std::string> queue(std::size_t slot) const override {
    if (slot < drive_count())
      return disks_[slot].names();
    if (is_hard(slot))
      return hard_disks_[slot - *hard_slot_].names();
    return slot == tape_slot_ ? tapes_.names() : std::vector<std::string>{};
  }
  std::optional<std::size_t> current(std::size_t slot) const override {
    if (slot < drive_count())
      return disks_[slot].current();
    if (is_hard(slot))
      return hard_disks_[slot - *hard_slot_].current();
    return slot == tape_slot_ ? tapes_.current() : std::nullopt;
  }
  std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot < drive_count() && index < disks_[slot].size()) {
      const auto& image = *disks_[slot].entries()[index].value;
      if (auto data = image.export_image())
        return Written{std::move(*data), image.extension()};
    }
    if (slot == tape_slot_ && index < tapes_.size()) {
      const auto& tape = tapes_.entries()[index].value;
      if (!tape.periods.empty())
        return Written{tape.export_csw(), "csw"};
    }
    if (is_hard(slot) && index < hard_disks_[slot - *hard_slot_].size()) {
      const auto& disk = *hard_disks_[slot - *hard_slot_].entries()[index].value;
      if (auto data = disk.written())
        return Written{std::move(*data), disk.extension()};
    }
    return std::nullopt;
  }
  std::optional<bool> write_protected(std::size_t slot) const override {
    if (is_hard(slot)) {
      const auto* disk = hard_disks_[slot - *hard_slot_].current_entry();
      return disk ? std::optional<bool>(disk->value->write_protected()) : std::nullopt;
    }
    const auto* entry = slot < drive_count() ? disks_[slot].current_entry() : nullptr;
    return entry ? std::optional<bool>(entry->value->write_protected()) : std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool protect) override {
    if (is_hard(slot)) {
      auto* disk = hard_disks_[slot - *hard_slot_].current_entry();
      if (disk)
        disk->value->set_write_protected(protect);
      return disk != nullptr;
    }
    auto* entry = slot < drive_count() ? disks_[slot].current_entry() : nullptr;
    if (!entry)
      return false;
    entry->value->set_write_protected(protect);
    return true;
  }

  [[nodiscard]] bool turning(unsigned drive) const { return plus_ ? plus_->disks.turning(drive) : disk_.motor(drive); }
  bool light_on() const override {
    for (unsigned drive = 0; drive < drive_count(); ++drive) {
      if (turning(drive))
        return true;
    }
    return hard_light_ > 0;
  }
  std::string light_label() const override { return "Disk"; }
  std::vector<DriveActivity::Drive> drives() const override {
    if (plus_) {
      std::vector<DriveActivity::Drive> list;
      for (unsigned drive = 0; drive < PlusDisks::kDrives; ++drive) {
        const bool small = drive >= PlusDisks::kDrives525;
        list.push_back({small ? "3.5inch" : "5.25inch", turning(drive), disks_[drive].current().has_value(),
                        plus_->disks.steps(drive), small ? 12 : 6, 0});
      }
      return list;
    }
    if (!disk_installed_)
      return {};
    const auto report = [&](unsigned index) -> DriveActivity::Drive {
      const auto& d = disk_.drive(index);
      return {"5.25inch", disk_.motor(index), d.image != nullptr, d.steps, 6, d.bumps};
    };
    return {report(0), report(1)};
  }

  int disk_drives() const override { return plus_ || disk_installed_ ? static_cast<int>(drive_count()) : 0; }
  std::string drive_slot_id(int drive) const override {
    return drive >= 0 && drive < disk_drives() ? media_slots_[drive].id : std::string{};
  }
  DiskInfo::Live disk_live(int drive) const override {
    if (drive < 0 || drive >= disk_drives())
      return {};
    const auto index = static_cast<unsigned>(drive);
    if (plus_)
      return {static_cast<int>(plus_->disks.cylinder(index)), turning(index)};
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
    report.sides = static_cast<int>(entry->value->sides());
    report.layout = extension == "woz"                                 ? "WOZ bitstream"
                    : extension == "a2r"                               ? "A2R flux"
                    : extension == "nib"                               ? "Raw nibbles"
                    : drive >= static_cast<int>(PlusDisks::kDrives525) ? "512-byte sectors, 12 to 8 a track"
                                                                       : "16 sectors of 256 bytes";
    return report;
  }

  // ---- the hard disks ----
  [[nodiscard]] bool is_hard(std::size_t slot) const {
    return hard_slot_ && slot >= *hard_slot_ && slot < *hard_slot_ + devices::BlockCard::kDisks;
  }
  void mount_hard_disks() {
    for (std::size_t index = 0; index < hard_disks_.size(); ++index) {
      auto* entry = hard_disks_[index].current_entry();
      block_card_->set_disk(index, entry ? entry->value.get() : nullptr);
    }
  }
  void light_hard_disks() {
    constexpr int kFrames = 4;
    const auto now = block_card_->accesses(0) + block_card_->accesses(1);
    hard_light_ = now != hard_accesses_ ? kFrames : std::max(0, hard_light_ - 1);
    hard_accesses_ = now;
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
    mount_tape();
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
    if (!clone_keys_.empty()) {
      return clone_keyboard_rows(model_);
    }
    if (is_late_ace(model_)) {
      return franklin_keyboard_rows();
    }
    if (laser_) {
      return keyboard_rows(later_, true);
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
    return {model_ == Model::Pravetz82      ? "pravetz82"
            : model_ == Model::Pravetz8M    ? "pravetz8m"
            : laser_                        ? "laser128"
            : clone_keys_.empty() && later_ ? "apple2e"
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
  bool iic_; // or so near one that it has the IIc's switches
  Firmware firmware_;
  std::size_t ram_bytes_;
  std::array<std::uint8_t, 0x10000> main_{}, aux_{};
  Switches switches_;
  Bus bus_;
  devices::M6502<Bus> cpu_;
  Video video_;
  devices::StereoSynth synth_;
  std::optional<devices::Mockingboard> mockingboard_;
  std::optional<devices::ParallelCard> parallel_card_;
  std::optional<devices::MouseCard> mouse_card_;
  unsigned mouse_slot_ = 0;
  std::optional<devices::SoftCard<Bus>> softcard_;
  std::optional<devices::Videoterm> videoterm_;
  std::optional<devices::ClockCard> clock_card_;
  std::optional<devices::BlockCard> block_card_;
  std::array<MediaQueue<std::unique_ptr<devices::AppleBlockDisk>>, devices::BlockCard::kDisks> hard_disks_;
  std::optional<std::size_t> hard_slot_; // the first one's media slot
  int hard_light_ = 0;                   // the frames it stays on
  std::uint32_t hard_accesses_ = 0;
  bool compact_;
  Ports ports_;
  std::optional<LaserBoard> laser_;
  std::optional<Plus> plus_;
  std::optional<LaserKeyboard> laser_keyboard_;
  std::optional<CloneBoard> board_;
  std::span<const CloneKey> clone_keys_;
  std::variant<std::monostate, UnitronKeyboard, Tk3000Keyboard, IvelKeyboard, Mpf3Keyboard> clone_keyboard_;
  KeyMatrix clone_matrix_;
  std::uint8_t annunciators_ = 0; // the game port's outputs, which two keyboards see
  std::optional<devices::Ay3891x> sound_chip_; // the MPF-III's
  std::array<std::size_t, 12> function_keys_{};
  std::uint16_t function_held_ = 0;
  bool all_codes_ = pravetz_ || model_ == Model::Unitron || model_ == Model::IvelUltra || is_early_ace(model_);
  // the kKeys index of each key of the matrix
  std::array<std::array<unsigned, kLaserColumns>, kLaserMatrix.size()> laser_matrix_ = [] {
    std::array<std::array<unsigned, kLaserColumns>, kLaserMatrix.size()> matrix{};
    for (std::size_t row = 0; row < matrix.size(); ++row) {
      for (std::size_t column = 0; column < kLaserColumns; ++column) {
        const auto* name = kLaserMatrix[row][column];
        unsigned key = 0;
        while (key < std::size(kKeys) && (name == nullptr || std::string_view(kKeys[key].name) != name)) {
          ++key;
        }
        matrix[row][column] = key < std::size(kKeys) ? key : kNoKey;
      }
    }
    return matrix;
  }();
  unsigned fast_clocks_ = 0;
  unsigned into_cycle_ = 0; // of the video's, when the processor is faster (always 0 between them)
  std::vector<std::uint8_t> printed_;
  std::size_t mouse_x_ = 0, mouse_y_ = 0, mouse_button_ = 0;
  bool disk_installed_;
  devices::Disk2 disk_;
  std::array<MediaQueue<std::unique_ptr<devices::apple_disk::Image>>, PlusDisks::kDrives> disks_;
  std::vector<MediaSlot> media_slots_{{"disk1", "Drive 1", {"dsk", "do", "po", "nib", "woz", "a2r"}},
                                      {"disk2", "Drive 2", {"dsk", "do", "po", "nib", "woz", "a2r"}}};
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
  bool accelerate_ = false;
  std::uint64_t tape_read_ = 0; // the cycle in which a program last looked at the tape
  unsigned line_ = kLines, cycle_ = 0, flash_count_ = 0;
  std::uint8_t floating_ = 0, key_ = 0;
  bool speaker_ = false, cassette_out_ = false, polled_ = false, power_held_ = false, reset_held_ = false;
  bool caps_lock_ = true, caps_held_ = false, key_down_ = false, column_switch_ = false, column_held_ = false;
  std::array<bool, kKeyRoom> key_held_{};
  unsigned repeat_key_ = kNoKey, repeat_delay_ = 0;
  ControllerDefinition controller_{"Apple II Keyboard"};
  std::array<std::size_t, kKeyRoom> keys_ = [] {
    std::array<std::size_t, kKeyRoom> none{};
    none.fill(kNoButton);
    return none;
  }();
  std::size_t shift_ = kNoButton, ctrl_ = kNoButton, caps_ = kNoButton, repeat_ = kNoButton;
  std::size_t alt_ = kNoButton, open_ = kNoButton, closed_ = kNoButton, columns_ = kNoButton, power_ = 0, reset_ = 0;
  std::array<std::size_t, 4> paddles_{};
  std::array<std::array<std::size_t, 4>, 2> directions_{};
  std::array<std::size_t, 3> buttons_{};
  std::array<std::uint8_t, 4> paddle_values_{};
  std::array<std::uint64_t, 4> paddle_expiry_{};
  std::array<bool, 3> push_buttons_{};
  BusDomain bus_domain_;
  ByteSpanDomain main_domain_{"Main RAM", {}}, aux_domain_{"Aux RAM", {}};
  ByteSpanDomain rom_domain_{"System ROM", {}, false}, char_domain_{"Character ROM", {}, false};
  ByteSpanDomain disk_domain_{"Disk II ROM", {}, false}, expansion_domain_{"Expansion RAM", {}},
      videoterm_domain_{"80-column card RAM", {}};
  ByteSpanDomain chinese_domain_{"Chinese characters", {}, false};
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
        "Apple II, II+, IIe, enhanced IIe and IIc home computers, the Bulgarian Pravetz 82 and 8M, VTech's Laser "
        "128, and compatibles from Franklin, Unitron, Ivasim, Microdigital and China.",
        "Apple",
        1977};
    return info;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "MOS 6502, 1.02 MHz", "discrete logic", "beeper", "64K", "5.25-inch disk (Disk II), cassette"},
        {"II", "", "", "", "48K", ""},
        {"II+|Pravetz82|Pravetz8M", "", "", "", "64K", ""},
        {"Ace100|Ace1000", "", "", "", "", "5.25-inch disk (Disk II)"},
        {"IvelUltra", "MOS 6502, 1.02 MHz; Motorola 6802 for the keyboard", "", "", "", "5.25-inch disk (Disk II)"},
        {"IIe", "", "Apple IOU and MMU", "", "128K", ""},
        {"MPF3", "MOS 6502, 1.02 MHz; Intel 8035 for the keyboard", "Multitech gate arrays", "beeper, AY-3-8912",
         "128K", ""},
        {"CEC1|CECE|CECG|CECM|CEC2000", "", "gate arrays, Chinese character ROM", "", "64K", ""},
        {"CECM", "", "", "", "", "cassette"},
        {"TK3000", "65C02 (a CMOS 6502), 1.02 MHz; Zilog Z80 for the keyboard", "Microdigital's gate arrays", "",
         "128K", ""},
        {"Ace2200|Ace500", "65C02 (a CMOS 6502), 1.02 MHz", "Franklin's gate arrays", "", "128K", "5.25-inch disk"},
        {"Enhanced IIe|IIc", "65C02 (a CMOS 6502), 1.02 MHz", "Apple IOU and MMU", "", "128K", ""},
        {"IIc", "", "", "", "", "5.25-inch disk (IWM)"},
        {"IIc Plus", "65C02 (a CMOS 6502), 4 MHz or 1.02 MHz", "Apple IOU and MMU", "", "128K",
         "3.5-inch and 5.25-inch disk (IWM)"},
        {"Laser128|Laser128EX|Laser128EX2", "65C02 (a CMOS 6502), 1.02 MHz", "VTech gate arrays", "", "128K",
         "5.25-inch disk"},
        {"Laser128EX|Laser128EX2", "65C02 (a CMOS 6502), 1.02, 2.39 or 3.58 MHz", "", "", "", ""},
    };
    return kParts;
  }
  [[nodiscard]] std::vector<std::string> check(const SettingsValues& sync) const override {
    if (!devices::parse_start_time(sync.get_string("rtc_start"))) {
      return {kBadClockStart};
    }
    return {};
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
      for (const auto& laser : kLaser) {
        add(std::span(&laser.rom, 1));
      }
      add(std::span(&kLaserCharacter, 1));
      add(std::span(&kLaserKeyboard, 1));
      for (const auto& part : kCloneSystem) {
        const bool repeated =
            std::ranges::any_of(entries, [&](const auto& entry) { return entry.id == firmware_id(part.rom); });
        if (!repeated) {
          add(std::span(&part.rom, 1));
        }
      }
      for (const auto& chips : kCecCharacters) {
        add(chips);
      }
      for (const auto* rom :
           {&kAceCharacter, &kUnitronCharacter, &kCecCharacter, &kTk3000Character, &kFranklinCharacter, &kIvelCharacter,
            &kUnitronKeyboard, &kIvelKeyboard, &kTk3000KeyboardRom, &kMpf3Character, &kMpf3KeyboardRom}) {
        add(std::span(rom, 1));
      }
      add(kCharacter);
      add(kKeyboard);
      add(std::span(&kAid, 1));
      add(std::span(&kDisk, 1));
      add(std::span(&kSequencer, 1));
      add(std::span(&kParallelCard, 1));
      add(kMouseCard);
      add(kVideotermProgram);
      add(std::span(&kVideotermCharacters, 1));
      return entries;
    }();
    return requirements;
  }
  std::vector<std::string> per_model_sync_keys() const override {
    return {"ram",       "iic_rom",          "programmers_aid", "disk_card",     "laser_rom",
            "expansion", "unitron_language", "cec_rom",         "ace_characters"};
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
    for (const auto& known : kModelKeys) {
      for (const auto& key : clone_keys(known.model)) {
        if (*key.binding != '\0') {
          bindings.try_emplace(key_name(key.name), key.binding);
        }
      }
    }
    bindings["Key F11"] = "F11";
    bindings["Key F12"] = "F12";
    bindings["Key Shift Lock"] = "CapsLock";
    bindings["Key TTY Lock"] = "CapsLock";
    bindings["Key Alt"] = "Application";
    bindings["Key Shift"] = "Left Shift, Right Shift";
    bindings["Key Ctrl"] = "Left Ctrl, Right Ctrl";
    bindings["Key Caps Lock"] = "CapsLock";
    bindings["Key Open Apple"] = "Left Alt";
    bindings["Key Closed Apple"] = "Right Alt";
    bindings["Key Repeat"] = "Right Alt";
    bindings["Key 80/40"] = "Insert";
    bindings["Reset"] = "Ctrl+Pause";
    bindings["P1 Mouse Left"] = "Mouse Left";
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
