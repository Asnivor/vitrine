// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Oric (see docs/oric.md). The machine is in machine.h; this is the core around it: settings, the
// controller, the firmware, the media slots and the services.

#include "cores/oric/oric.h"

#include "common/hash.h"
#include "cores/oric/keyboard.h"
#include "cores/oric/machine.h"
#include "devices/cpu/m6502/m6502_disassembler.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/formats/oric/oric_formats.h"
#include "devices/storage/tape/formats/oric_tap/oric_tap.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/storage/tape/formats/wavpack/wavpack_format.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using oric::Model;

constexpr int kCpuHz = oric::Machine::kCpuHz;
constexpr int kNominalFrame = oric::Ula::kCyclesPerLine * oric::Ula::kLines50; // 19,968: 50.08 Hz

// the clean picture: the 40 columns and 224 lines with a black border round them
constexpr int kCleanBorderX = 24, kCleanBorderY = 16;
constexpr int kCleanWidth = 240 + 2 * kCleanBorderX;
constexpr int kCleanHeight = 224 + 2 * kCleanBorderY;

constexpr std::array<const char*, 9> kTapeControls = {"Play Tape",       "Stop Tape",        "RTZ Tape",
                                                      "Record Tape",     "Insert Next Tape", "Insert Previous Tape",
                                                      "Next Tape Block", "Prev Tape Block",  "Get Tape Status"};

constexpr std::array<std::uint32_t, 9> kPalette = {0xFF000000, 0xFFFF0000, 0xFF00FF00, 0xFFFFFF00, 0xFF0000FF,
                                                   0xFFFF00FF, 0xFF00FFFF, 0xFFFFFFFF, 0xFF000000};

// ---- settings ----

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("machine", "Model",
               "The Oric to emulate. The Atmos (1984, BASIC 1.1) is the default: most software runs on it, and it "
               "fixed the Oric-1's tape and BASIC bugs. The Oric-1 (1983, BASIC 1.0) came with 48K or 16K; some "
               "early software needs it. The Pravetz 8D (1985) is Bulgaria's Atmos, with its own BASIC (Latin and "
               "Cyrillic) and keyboard; its Apple II style disks aren't emulated. The Telestrat (1986) is Oric's last machine, "
               "made for France's Minitel: an Atmos with its disk drive's controller, two joystick ports, a serial port and "
               "two cartridge ports built in; it starts from a disk (Stratsed, or a game's own).",
               "Atmos",
               {{"Atmos", "Oric Atmos (48K)"},
                {"Oric1", "Oric-1 (48K)"},
                {"Oric1_16K", "Oric-1 (16K)"},
                {"Pravetz8D", "Pravetz 8D"},
                {"Telestrat", "Oric Telestrat"}});
    s.add_enum("disk_interface", "Disk interface",
               "A disk interface on the expansion port, with its EPROM: Oric's own Microdisc (Oric DOS, Sedoric: most "
               "Oric disks are for it), the Jasmin (its own TDOS), or none (tape only). The Microdisc boots its disk "
               "at power-on; the Jasmin boots with its BOOT button. Without the Microdisc's EPROM the machine starts "
               "with no disk interface, and says so.",
               "Microdisc", {{"None", "None"}, {"Microdisc", "Microdisc"}, {"Jasmin", "Jasmin"}});
    s.for_models({"Atmos", "Oric1", "Oric1_16K", "Pravetz8D"});
    s.add_enum("joystick", "Joystick interface",
               "A joystick interface: the IJK (on the printer port: most games that take a joystick read it) or "
               "the PASE (on port A), each with two sticks; or none.",
               "None", {{"None", "None"}, {"Ijk", "IJK"}, {"Pase", "PASE / Altai"}});
    s.for_models({"Atmos", "Oric1", "Oric1_16K", "Pravetz8D"});
    s.add_bool("cartridges", "Cartridges",
               "The cartridges the Telestrat was sold with, in its two ports: Hyper-Basic with the assembler Teleass, and "
               "Telematic (the Minitel); Stratsed lets you choose between them.",
               true);
    s.for_models({"Telestrat"});
    s.add_bool(
        "autostart", "Start media when inserted",
        "A tape put in while BASIC waits for a command loads itself: CLOAD\"\" is typed (CLOAD\"\",S for a recording "
        "in the slow format), and the program runs "
        "as it loads (most do); a disk put in drive A of a Jasmin boots, its BOOT button pressed once BASIC is "
        "up. With the Microdisc and drive A empty, the machine starts BASIC (not \"insert system disc\"), and a disk "
        "put in "
        "drive A then powers it on again to boot. The machine still loads it; only the typing and the button are "
        "done for you.",
        true);
    s.add_bool("auto_tape", "Auto start/stop tape",
               "Start the tape when the machine closes the cassette motor relay, and stop it when it opens it, as "
               "a recorder plugged into the motor socket does.",
               true);
    s.add_bool("accelerate_loaders", "Accelerate loaders",
               "Cut short the ROM loader's wait for each edge on the tape: the loop that watches the tape is "
               "recognised and the tape moves on to the next edge at once, the VIA's timers stepped as if it had "
               "waited. The loader still measures every pulse at its true length, so tapes load as ever, much sooner.",
               true);
    s.add_bool("printer", "Printer",
               "A printer on the printer port, printing to a file (LPRINT, LLIST): it takes each byte on the strobe "
               "and acknowledges it. Without it, printing waits for a printer that never answers.",
               false);
    s.add_bool("vsync_cable", "VSync cable",
               "The ULA's vertical sync wired to the tape input (CB1), as demos and some games ask for (the \"VSync "
               "hack\"): their code then runs in step with the picture. The tape can't load with it.",
               false);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_int("volume", "Volume", "The AY-3-8912's volume.", 75, 0, 100);
    s.add_enum("display", "TV or monitor",
               "What the Oric is plugged into: a TV through its RF modulator (the usual way), an RGB monitor (the "
               "Atmos's RGB socket, or a French SCART TV), or the clean picture (each pixel exact, a black border).",
               "TV", {{"TV", "TV"}, {"Monitor", "RGB monitor"}, {"Clean", "Clean"}});
    return s;
  }();
  return schema;
}

Model model_of(const std::string& v) {
  if (v == "Oric1")
    return Model::Oric1;
  if (v == "Oric1_16K")
    return Model::Oric1_16K;
  if (v == "Pravetz8D")
    return Model::Pravetz8D;
  if (v == "Telestrat")
    return Model::Telestrat;
  return Model::Atmos;
}

std::string hex(std::uint64_t v, int digits) {
  char buf[24];
  std::snprintf(buf, sizeof buf, "%0*llX", digits, static_cast<unsigned long long>(v));
  return buf;
}

// The TV or monitor's view of the ULA's signal: 6 MHz pixels, 384 a line, the picture 96 pixels after the line
// sync begins; 224 lines from 54 after the field sync.
devices::CrtMonitor::Profile::Signal ula_signal() {
  devices::CrtMonitor::Profile::Signal sig;
  sig.pixel_hz = 6'000'000;
  sig.line_pixels = oric::Ula::kLinePixels;
  sig.field_lines = oric::Ula::kLines50;
  sig.sync_pixels = 5 * oric::Ula::kPixelsPerCycle;
  sig.pal = true;
  sig.active_start = (oric::Ula::kCyclesPerLine + 1 - 49) * oric::Ula::kPixelsPerCycle;
  sig.active_width = 240;
  sig.active_first_line = oric::Ula::kLines50 - oric::Ula::kVsync50;
  sig.active_lines = oric::Ula::kPictureLines;
  return sig;
}

class Oric final : public Core,
                   private MemoryDomains,
                   private MediaBay,
                   private TapeDeckStatus,
                   private DriveLight,
                   private DriveActivity,
                   private DiskInfo,
                   private OnScreenKeyboard,
                   private Debuggable,
                   private Disassembler,
                   private Tracer,
                   private ExecHooks,
                   private SoundChipLog,
                   private emu::Printer {
public:
  explicit Oric(const CoreCreateParams& params) : controller_def_("Oric Controller") {
    const auto& sync = params.sync_settings;
    message_ = params.message;
    oric::Config config;
    config.model = model_of(sync.get_string("machine"));
    model_ = config.model;
    const auto firmware = [&](std::string_view id, const char* what) {
      auto rom = params.firmware ? params.firmware(id) : std::nullopt;
      if (!rom) {
        throw std::runtime_error(std::string("The ") + what + " is missing (" + std::string(id) +
                                 "): see the firmware manager.");
      }
      return std::move(*rom);
    };
    config.rom = config.model == Model::Atmos       ? firmware("oric.basic11", "Atmos BASIC 1.1 ROM")
                 : config.model == Model::Pravetz8D ? firmware("oric.pravetz8d", "Pravetz 8D ROM")
                 : config.model == Model::Telestrat ? firmware("oric.telemon", "Telestrat's Telemon ROM")
                                                    : firmware("oric.basic10", "Oric-1 BASIC 1.0 ROM");
    const auto& di = sync.get_string("disk_interface");
    if (config.model == Model::Telestrat) {
      config.disk = oric::DiskInterface::BuiltIn;
      if (sync.get_bool("cartridges")) {
        // (the banks they come in, as MAME has them)
        constexpr std::array<std::pair<const char*, int>, 3> kCartridges{
            {{"oric.telematic", 4}, {"oric.teleass", 5}, {"oric.hyperbasic", 6}}};
        for (const auto& [id, bank] : kCartridges) {
          if (auto rom = params.firmware ? params.firmware(id) : std::nullopt) {
            config.cartridge_banks[static_cast<std::size_t>(bank)] = std::move(*rom);
          } else if (params.message) {
            params.message(std::string("A Telestrat cartridge's ROM (") + id +
                           ") is missing: the machine starts without it. See the firmware manager.");
          }
        }
      }
    } else if (di == "Microdisc") {
      // (the default: without its EPROM, tape only rather than no machine)
      if (auto rom = params.firmware ? params.firmware("oric.microdisc") : std::nullopt) {
        config.disk = oric::DiskInterface::Microdisc;
        config.disk_rom = std::move(*rom);
      } else if (params.message) {
        params.message(
            "The Microdisc's EPROM (oric.microdisc) is missing: no disk interface. See the firmware manager.");
      }
    } else if (di == "Jasmin") {
      config.disk = oric::DiskInterface::Jasmin;
      config.disk_rom = firmware("oric.jasmin", "Jasmin ROM");
    }
    const auto& joy = sync.get_string("joystick");
    config.joystick = joy == "Ijk" ? oric::Joystick::Ijk : joy == "Pase" ? oric::Joystick::Pase : oric::Joystick::None;
    config.auto_tape = sync.get_bool("auto_tape");
    autostart_ = sync.get_bool("autostart");
    config.accelerate_loaders = sync.get_bool("accelerate_loaders");
    config.basic_without_disk = sync.get_bool("autostart");
    config.printer = sync.get_bool("printer");
    config.vsync_cable = sync.get_bool("vsync_cable");
    machine_ = std::make_unique<oric::Machine>(std::move(config));
    machine_->printed.reserve(oric::Machine::kPrintedRoom);
    clean_.assign(static_cast<std::size_t>(kCleanWidth) * kCleanHeight, 0xFF000000);
    build_controller();
    if (machine_->has_disk_interface()) {
      for (int d = 0; d < 2; ++d) {
        drive_slot_[static_cast<std::size_t>(d)] = media_slots_.size();
        media_slots_.push_back({d == 0 ? "drive_0" : "drive_1",
                                d == 0 ? "Drive A" : "Drive B",
                                {"dsk", "hfe", "scp", "mfi", "ipf", "td0", "hxcstream", "raw"}});
      }
    }
    tape_slot_ = media_slots_.size();
    // (TOSEC's multipart games keep their later parts as .ta1-.ta9, and a few as .bas, .bin, .l or a number: all
    // Oric TAP; WavPack-compressed recordings as .wv)
    media_slots_.push_back(
        {"tape", "Tape", {"tap", "ta1", "ta2", "ta3", "ta4", "ta5", "ta6", "ta7", "ta8", "ta9", "wav", "csw", "wv"}});
    put_settings(params.settings);
  }

  // ---- Core ----

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    poll_input(input);
    auto& m = *machine_;
    type_next();
    m.input_read = false;
    m.basic_waiting = false;
    m.execute_frame(flags.render_video);
    if (typing_.phase == kAwaitJasmin && m.basic_waiting) {
      m.jasmin_boot(); // (BASIC has set its character set up: FT-DOS keeps it)
      typing_ = {};
    } else if (typing_.phase == kAwaitBasic && m.basic_waiting) {
      typing_.text = slow_tape_ ? "CLOAD\"\",S\r" : "CLOAD\"\"\r";
      typing_.pos = 0;
      typing_.tick = 0;
      typing_.phase = kTyping;
    } else if (typing_.phase == kAwaitLoaded) {
      constexpr std::uint32_t kLoading = 50; // frames without BASIC waiting: the tape is being read
      if (!m.basic_waiting) {
        ++typing_.tick;
      } else if (typing_.tick < kLoading) {
        typing_.tick = 0;
      } else {
        typing_ = {.phase = kTyping, .text = "RUN\r"};
      }
    }
    if (flags.render_video && clean_mode_) {
      render_clean();
    }
    audio_ = m.end_audio_frame();
    if (!flags.render_audio) {
      audio_ = {};
    }
    ++counters_.frame;
    counters_.is_lag = !m.input_read;
    if (counters_.is_lag) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, static_cast<std::uint64_t>(m.last_frame_cycles())};
  }

  [[nodiscard]] VideoView video() const override {
    if (clean_mode_) {
      // the ULA's 6 MHz pixels on a PAL line: 14.75 / 6 square pixels wide, each line two rows of 576
      return {clean_.data(), kCleanWidth, kCleanHeight, kCleanWidth, kCleanWidth * 59 / 48, kCleanHeight, 1};
    }
    const auto& mon = *machine_->monitor;
    return {mon.picture().data(), mon.width(), mon.height(), mon.width(), mon.width(), mon.virtual_height(), 2};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override { return Rational{kCpuHz, kNominalFrame}; }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    auto& m = *machine_;
    m.set_volume(static_cast<int>(s.get_int("volume")));
    const auto& display = s.get_string("display");
    clean_mode_ = display == "Clean";
    m.monitor_on = !clean_mode_;
    const std::string kind = display == "Monitor" ? "Monitor" : "TV";
    if (kind != monitor_kind_ || !m.monitor) {
      using Profile = devices::CrtMonitor::Profile;
      m.monitor = std::make_unique<devices::CrtMonitor>(kind == "Monitor" ? Profile::c1084s(ula_signal())
                                                                          : Profile::tv(ula_signal()));
      monitor_kind_ = kind;
    }
  }

  void sync_state(StateArchive& ar) override {
    ar.section("oric", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.sync_array("held", std::span(held_));
      ar.section("typing", 1, [&] {
        ar.sync("phase", typing_.phase);
        ar.sync("text", typing_.text);
        ar.sync("pos", typing_.pos);
        ar.sync("tick", typing_.tick);
      });
      // the media are not in the state; which were queued and which were in is
      ar.section("media", 1, [&] {
        tapes_.sync_state(ar, "oric/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
        for (std::size_t d = 0; d < disks_.size(); ++d) {
          disks_[d].sync_state(ar, "oric/disk" + std::to_string(d));
          if (ar.is_reading() && disks_[d].current() != in_drive_[d]) {
            load_drive(d);
          }
        }
      });
      machine_->sync_state(ar);
      for (auto& q : disks_) {
        for (auto& e : q.entries()) {
          e.value->sync_writes(ar);
        }
      }
    });
  }

protected:
  [[nodiscard]] void* query_service(ServiceId id) override {
    const bool disks = machine_->has_disk_interface();
    switch (id) {
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(this);
    case ServiceId::TapeDeck:
      return static_cast<TapeDeckStatus*>(this);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(this);
    case ServiceId::DriveActivity:
      return disks ? static_cast<DriveActivity*>(this) : nullptr;
    case ServiceId::DiskInfo:
      return disks ? static_cast<DiskInfo*>(this) : nullptr;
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
    case ServiceId::SoundChipLog:
      return static_cast<SoundChipLog*>(this);
    case ServiceId::Printer:
      return machine_->config().printer ? static_cast<emu::Printer*>(this) : nullptr;
    default:
      return nullptr;
    }
  }

  // ---- SoundChipLog: the AY-3-8912 at 1 MHz ----
  [[nodiscard]] std::vector<SoundChipLog::Chip> sound_chips() const override {
    SoundChipLog::Chip c;
    c.kind = SoundChipLog::Kind::Ay;
    c.clock = 1'000'000;
    c.ay_type = 1;
    return {c};
  }
  [[nodiscard]] std::uint32_t log_hz() const override { return kCpuHz; }
  void set_chip_logging(bool on) override {
    machine_->chip_logging = on;
    machine_->chip_log.clear();
    if (on) {
      machine_->chip_log.reserve(1 << 14);
    }
  }
  [[nodiscard]] std::span<const SoundChipLog::Write> chip_writes() const override { return machine_->chip_log; }
  [[nodiscard]] std::uint32_t logged_frame_cycles() const override {
    return static_cast<std::uint32_t>(machine_->last_frame_cycles());
  }
  [[nodiscard]] std::vector<std::uint8_t> chip_registers(SoundChipLog::Kind chip) const override {
    if (chip != SoundChipLog::Kind::Ay) {
      return {};
    }
    std::vector<std::uint8_t> r;
    for (const int v : machine_->ay.registers()) {
      r.push_back(static_cast<std::uint8_t>(v));
    }
    return r;
  }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return machine_->printed; }

private:
  void say(const std::string& text) const {
    if (message_) {
      message_(text);
    }
  }

  // the clean picture from the ULA's raw signal: the 40 columns (H 1-40) and 224 lines, a border round them
  void render_clean() {
    const auto& raw = machine_->raw_picture;
    std::fill(clean_.begin(), clean_.end(), 0xFF000000u);
    for (int y = 0; y < oric::Ula::kPictureLines; ++y) {
      const auto* src = raw.data() + static_cast<std::size_t>(y) * oric::Ula::kLinePixels + oric::Ula::kPixelsPerCycle;
      auto* dst = clean_.data() + static_cast<std::size_t>(y + kCleanBorderY) * kCleanWidth + kCleanBorderX;
      for (int x = 0; x < 240; ++x) {
        dst[x] = kPalette[src[x]];
      }
    }
  }

  // ---- the controller ----

  void build_controller() {
    for (const auto& k : oric::keys()) {
      if ((k.only == oric::Key::Only::Atmos && model_ != Model::Atmos && model_ != Model::Telestrat) ||
          (k.only == oric::Key::Only::Pravetz && model_ != Model::Pravetz8D)) {
        continue;
      }
      key_buttons_.push_back({controller_def_.add_button(k.control, "Keyboard"), k.code});
    }
    btn_reset_ = controller_def_.add_button("Reset Button", "Power");
    btn_power_ = controller_def_.add_button("Power", "Power");
    if (machine_->config().disk == oric::DiskInterface::Jasmin) {
      btn_boot_ = static_cast<int>(controller_def_.add_button("Jasmin Boot", "Power"));
    }
    if (machine_->config().joystick != oric::Joystick::None || model_ == Model::Telestrat) {
      for (int p = 0; p < 2; ++p) {
        const std::string n = "P" + std::to_string(p + 1) + " ";
        const std::string cat = "Joystick " + std::to_string(p + 1);
        for (const char* d : {"Up", "Down", "Left", "Right", "Fire"}) {
          joy_buttons_[static_cast<std::size_t>(p)].push_back(controller_def_.add_button(n + d, cat));
        }
      }
    }
    for (const char* t : kTapeControls) {
      tape_buttons_.push_back(controller_def_.add_button(t, "Cassette"));
    }
  }

  void poll_input(const InputFrame& input) {
    auto& m = *machine_;
    const bool power = input.pressed(btn_power_);
    if (power && !held_[0]) {
      m.power_on();
    }
    held_[0] = power;
    m.set_nmi_button(input.pressed(btn_reset_));
    if (btn_boot_ >= 0) {
      const bool boot = input.pressed(static_cast<std::size_t>(btn_boot_));
      if (boot && !held_[10]) {
        m.jasmin_boot();
      }
      held_[10] = boot;
    }
    for (std::size_t t = 0; t < tape_buttons_.size(); ++t) {
      const bool down = input.pressed(tape_buttons_[t]);
      const bool fresh = down && !held_[1 + t];
      held_[1 + t] = down;
      if (!fresh) {
        continue;
      }
      switch (t) {
      case 0:
        m.deck.play();
        break;
      case 1:
        m.deck.stop();
        break;
      case 2:
        m.deck.rewind();
        break;
      case 3:
        m.deck.record();
        break;
      case 4:
      case 5:
        if (const auto n = tapes_.neighbour(t == 4)) {
          select(tape_slot_, *n);
        }
        break;
      case 6:
        m.deck.skip_block(true);
        break;
      case 7:
        m.deck.skip_block(false);
        break;
      default:
        break;
      }
    }
    m.clear_keys();
    for (const auto& [index, code] : key_buttons_) {
      if (input.pressed(index)) {
        m.set_key(code, true);
      }
    }
    for (std::size_t p = 0; p < 2; ++p) {
      std::uint8_t bits = 0;
      const auto& b = joy_buttons_[p];
      for (std::size_t i = 0; i < b.size(); ++i) {
        if (input.pressed(b[i])) {
          bits = static_cast<std::uint8_t>(bits | (1 << i));
        }
      }
      m.joystick[p] = bits;
    }
  }

  // ---- typing a command in (autostart): each key held three frames and let go for three, on the matrix ----

  static constexpr int kIdle = 0, kAwaitBasic = 1, kTyping = 2, kAwaitJasmin = 3, kAwaitLoaded = 4;
  struct Typing {
    int phase = kIdle;
    std::string text;
    std::uint32_t pos = 0, tick = 0;
  } typing_;

  static int key_code(std::string_view control) {
    for (const auto& k : oric::keys()) {
      if (control == k.control) {
        return k.code;
      }
    }
    return -1;
  }
  void type_next() {
    if (typing_.phase != kTyping) {
      return;
    }
    if (typing_.pos >= typing_.text.size()) {
      typing_ = {.phase = needs_run_ && typing_.text.starts_with("CLOAD") ? kAwaitLoaded : kIdle};
      return;
    }
    if (typing_.tick < 3) {
      const char c = typing_.text[typing_.pos];
      auto& m = *machine_;
      if (c == '\r') {
        m.set_key(key_code("Key RETURN"), true);
      } else if (c == '"') {
        m.set_key(key_code("Key Left SHIFT"), true);
        m.set_key(key_code("Key Quote"), true);
      } else if (c == ' ') {
        m.set_key(key_code("Key SPACE"), true);
      } else if (c == ',') {
        m.set_key(key_code("Key Comma"), true);
      } else {
        m.set_key(key_code(std::string("Key ") + c), true);
      }
    }
    if (++typing_.tick == 6) {
      typing_.tick = 0;
      ++typing_.pos;
    }
  }

  // ---- MediaBay ----

  void load_tape() {
    in_deck_ = tapes_.current();
    if (const auto* e = tapes_.current_entry()) {
      machine_->deck.load(e->value);
    } else {
      machine_->deck.eject();
    }
  }

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  // Files that make one medium only together: a flux dump's per-track files (an HxC stream or KryoFlux set) make a
  // disk; a multipart game's tape files (TOSEC's .tap, then .ta1-.ta9 and the like) one tape, in their order.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    if (slot == tape_slot_) {
      return merge_tapes(files);
    }
    if (slot != drive_slot_[0] && slot != drive_slot_[1]) {
      return std::nullopt;
    }
    return devices::merge_flux_streams(files);
  }

  // A multipart game's parts as one tape: every file Oric TAP (two at least), the plain .tap first, then .ta1-.ta9,
  // then the rest by name. An Oric TAP is its blocks one after another, so the parts simply follow each other.
  [[nodiscard]] static std::optional<std::vector<std::uint8_t>> merge_tapes(std::span<const NamedFile> files) {
    if (files.size() < 2) {
      return std::nullopt;
    }
    std::vector<const NamedFile*> parts;
    for (const auto& f : files) {
      if (!devices::is_oric_tap(f.data)) {
        return std::nullopt; // (not a multipart set: the files go in one by one)
      }
      parts.push_back(&f);
    }
    const auto rank = [](const std::string& name) {
      std::string ext;
      if (const auto dot = name.rfind('.'); dot != std::string::npos) {
        ext = name.substr(dot + 1);
      }
      std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      if (ext == "tap") {
        return 0;
      }
      if (ext.size() == 3 && ext[0] == 't' && ext[1] == 'a' && ext[2] >= '0' && ext[2] <= '9') {
        return 1 + (ext[2] - '0');
      }
      return 20;
    };
    std::ranges::stable_sort(parts, [&](const NamedFile* a, const NamedFile* b) {
      const auto ra = rank(a->name), rb = rank(b->name);
      return ra != rb ? ra < rb : a->name < b->name;
    });
    std::vector<std::uint8_t> tape;
    for (const auto* p : parts) {
      tape.insert(tape.end(), p->data.begin(), p->data.end());
    }
    return tape;
  }

  // A recording (WAV, CSW, WavPack) in the Oric's slow format, which CLOAD reads only with ",S". The slow format
  // writes a 0 as four cycles of 1200 Hz, eight half-cycles of about 417 us in a row; the fast format never has
  // more than two long half-cycles together, however coarsely it is sampled. So: many runs of six or more.
  [[nodiscard]] static bool is_slow_recording(const std::vector<devices::TapeBlock>& blocks) {
    int run = 0;
    std::size_t runs = 0, seen = 0;
    for (const auto& b : blocks) {
      for (const int p : b.periods) { // (3.5 MHz T-states: 417 us is about 1460)
        if (p >= 1092 && p < 2100) {
          if (++run == 6) {
            ++runs;
          }
        } else {
          run = 0;
        }
        if (++seen >= 400000) {
          return runs >= 50;
        }
      }
    }
    return runs >= 50;
  }

  [[nodiscard]] int drive_of(std::size_t slot) const {
    for (int d = 0; d < 2; ++d) {
      if (drive_slot_[static_cast<std::size_t>(d)] == slot) {
        return d;
      }
    }
    return -1;
  }

  void load_drive(std::size_t d) {
    in_drive_[d] = disks_[d].current();
    const auto* e = disks_[d].current_entry();
    machine_->insert_disk(static_cast<int>(d), e != nullptr ? e->value : nullptr);
  }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    if (const int d = drive_of(slot); d >= 0) {
      std::shared_ptr<devices::FluxDisk> disk;
      try {
        if (devices::is_oric_disk(image)) {
          disk = std::make_shared<devices::FluxDisk>(devices::load_oric_disk(image));
        } else if (devices::is_known_disk_image(image)) {
          disk = std::make_shared<devices::FluxDisk>(devices::load_disk_image(image));
        } else {
          throw std::runtime_error(name + " is not a disk image the Oric reads");
        }
      } catch (const devices::DiskFormatError& e) {
        throw std::runtime_error(e.what());
      }
      auto& queue = disks_[static_cast<std::size_t>(d)];
      const auto index = queue.add(std::move(name), hash, std::move(disk));
      if (!queue.current()) {
        select(slot, index);
        // the Jasmin boots its disk with its BOOT button (Clock Signal presses it too); the Microdisc boots
        // by itself, or as soon as a disk is in
        if (autostart_ && d == 0 && machine_->config().disk == oric::DiskInterface::Jasmin && typing_.phase == kIdle) {
          typing_.phase = kAwaitJasmin;
        }
        // the Microdisc started BASIC for want of a disk: on again with it in, to boot it
        if (d == 0 && machine_->booted_basic_without_disk()) {
          machine_->power_on();
          typing_ = {};
        }
      }
      return index;
    }
    if (slot != tape_slot_) {
      throw std::out_of_range("no such media slot");
    }
    std::vector<devices::TapeBlock> blocks;
    try {
      if (devices::is_oric_tap(image)) {
        blocks = devices::read_oric_tap(image);
      } else if (devices::is_wav(image) || devices::is_csw(image) || devices::is_tzx(image) ||
                 devices::is_wavpack(image)) {
        blocks = devices::read_tape(image);
      } else {
        throw std::runtime_error(name + " is not an Oric tape");
      }
    } catch (const devices::TapeFormatError& e) {
      throw std::runtime_error(e.what());
    }
    if (blocks.empty() && devices::is_oric_tap(image)) {
      throw std::runtime_error(name + " has no Oric files on it"); // (a blank CSW or WAV is a tape to record on)
    }
    const bool slow = !devices::is_oric_tap(image) && is_slow_recording(blocks);
    const auto index = tapes_.add(std::move(name), hash, std::move(blocks));
    if (!tapes_.current()) {
      select(slot, index);
      slow_tape_ = slow;
      const auto files = devices::parse_oric_tap(image); // (none in a recording)
      needs_run_ = !files.empty() && files.front().type == 0 && files.front().autorun == 0;
      if (autostart_ && typing_.phase == kIdle) {
        typing_.phase = kAwaitBasic; // CLOAD"" once BASIC waits for a command
      }
    }
    return index;
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == tape_slot_) {
      tapes_.set_current(index);
      load_tape();
      return;
    }
    if (const int d = drive_of(slot); d >= 0) {
      disks_[static_cast<std::size_t>(d)].set_current(index);
      load_drive(static_cast<std::size_t>(d));
    }
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (const int d = drive_of(slot); d >= 0) {
      auto& q = disks_[static_cast<std::size_t>(d)];
      if (q.current() == index) {
        select(slot, std::nullopt);
      }
      q.remove(index);
      in_drive_[static_cast<std::size_t>(d)] = q.current();
      return;
    }
    if (slot != tape_slot_) {
      return;
    }
    if (tapes_.current() == index) {
      select(slot, std::nullopt);
    }
    tapes_.remove(index);
    in_deck_ = tapes_.current();
  }

  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    if (const int d = drive_of(slot); d >= 0) {
      return disks_[static_cast<std::size_t>(d)].names();
    }
    return slot == tape_slot_ ? tapes_.names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (const int d = drive_of(slot); d >= 0) {
      return disks_[static_cast<std::size_t>(d)].current();
    }
    return slot == tape_slot_ ? tapes_.current() : std::nullopt;
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const int d = drive_of(slot);
    const auto* e = d >= 0 ? disks_[static_cast<std::size_t>(d)].current_entry() : nullptr;
    return e != nullptr ? std::optional<bool>(e->value->write_protected) : std::nullopt;
  }
  // A disk the machine wrote to, back as a file (decision 20): an MFM_DISK, which holds whatever was written.
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot == tape_slot_) {
      if (tapes_.current() != index || !machine_->deck.has_recordings()) {
        return std::nullopt;
      }
      return Written{devices::write_csw(machine_->deck.blocks()), "csw"};
    }
    const int d = drive_of(slot);
    const auto* q = d >= 0 ? &disks_[static_cast<std::size_t>(d)] : nullptr;
    if (q == nullptr || index >= q->entries().size()) {
      return std::nullopt;
    }
    const auto& e = q->entries()[index];
    if (!e.value || !e.value->has_writes()) {
      return std::nullopt;
    }
    return Written{devices::oric_mfm_disk_from_flux(*e.value), "dsk"};
  }

  bool set_write_protected(std::size_t slot, bool on) override {
    const int d = drive_of(slot);
    const auto* e = d >= 0 ? disks_[static_cast<std::size_t>(d)].current_entry() : nullptr;
    if (e == nullptr) {
      return false;
    }
    e->value->write_protected = on;
    return true;
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != tape_slot_ || position >= machine_->deck.blocks().size()) {
      return false;
    }
    machine_->deck.set_current_block(static_cast<int>(position));
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == tape_slot_ && machine_->deck.loaded()
               ? std::optional<std::size_t>(static_cast<std::size_t>(machine_->deck.current_block()))
               : std::nullopt;
  }

  // ---- TapeDeckStatus ----

  [[nodiscard]] std::size_t media_slot() const override { return tape_slot_; }
  [[nodiscard]] bool loaded() const override { return machine_->deck.loaded(); }
  [[nodiscard]] bool playing() const override { return machine_->deck.playing(); }
  [[nodiscard]] int current_block() const override { return machine_->deck.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    for (const auto& b : machine_->deck.blocks()) {
      std::string name = devices::tape_block_type_name(b.type);
      for (const auto& [kind, value] : b.info) {
        if (kind == devices::TapeInfo::Program || kind == devices::TapeInfo::Type) {
          name += ": " + value;
        }
      }
      out.push_back(std::move(name));
    }
    return out;
  }
  [[nodiscard]] double position_seconds() const override {
    return static_cast<double>(machine_->deck.elapsed_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] double length_seconds() const override {
    return static_cast<double>(machine_->deck.length_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] Controls controls() const override {
    return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }
  [[nodiscard]] bool tape_recording() const override { return machine_->deck.recording(); }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};
  }

  // ---- DriveLight ----

  [[nodiscard]] bool light_on() const override { return machine_->tape_motor() || machine_->fdc_active(); }
  [[nodiscard]] std::string light_label() const override {
    return machine_->fdc_active() || (machine_->has_disk_interface() && !machine_->tape_motor()) ? "Disk" : "Tape";
  }

  // ---- DriveActivity and DiskInfo: the 3" drives ----

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    for (int d = 0; d < 2; ++d) {
      const auto& drive = machine_->drive(d);
      DriveActivity::Drive a;
      a.kind = "3inch";
      a.motor = drive.motor_on;
      a.disk = drive.disk != nullptr;
      a.steps = drive.steps_taken;
      a.step_ms = 6;
      out.push_back(a);
    }
    return out;
  }

  [[nodiscard]] int disk_drives() const override { return 2; }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    const auto& d = machine_->drive(drive);
    return DiskInfo::Live{d.current_cylinder(), d.motor_on};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    const auto d = static_cast<std::size_t>(drive & 1);
    const devices::FluxDisk* disk = machine_->drive(drive).disk.get();
    if (disk == nullptr) {
      return std::nullopt;
    }
    if (disk != report_disk_[d] || disk->changes() != report_changes_[d]) {
      report_disk_[d] = disk;
      report_changes_[d] = disk->changes();
      std::string name;
      if (const auto c = disks_[d].current(); c && *c < disks_[d].entries().size()) {
        name = disks_[d].entries()[*c].name;
      }
      report_[d] = devices::disk_info_report(devices::analyse_disk(*disk), std::move(name));
    }
    return report_[d];
  }

  // ---- OnScreenKeyboard ----

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override {
    return oric::keyboard_rows(keyboard_style().shape);
  }
  [[nodiscard]] KeyboardStyle keyboard_style() const override {
    return {model_ == Model::Atmos || model_ == Model::Telestrat ? "atmos" : model_ == Model::Pravetz8D ? "pravetz" : "oric1"};
  }

  // ---- Debuggable, Disassembler, Tracer and ExecHooks ----

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& c = machine_->cpu;
    return {{"A", c.A, 8}, {"X", c.X, 8}, {"Y", c.Y, 8}, {"S", c.S, 8}, {"P", c.P, 8}, {"PC", c.PC, 16}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& c = machine_->cpu;
    const auto v8 = static_cast<std::uint8_t>(value);
    if (name == "A") {
      c.A = v8;
      return true;
    }
    if (name == "X") {
      c.X = v8;
      return true;
    }
    if (name == "Y") {
      c.Y = v8;
      return true;
    }
    if (name == "S") {
      c.S = v8;
      return true;
    }
    if (name == "P") {
      c.P = v8;
      return true;
    }
    if (name == "PC") {
      c.PC = static_cast<std::uint16_t>(value);
      return true;
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return machine_->cycles(); }

  [[nodiscard]] std::string cpu_name() const override { return "6502"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    auto d = devices::disassemble_m6502(static_cast<std::uint16_t>(address), peek(), devices::M6502Variant::Nmos6502);
    return {std::move(d.text), d.length};
  }
  [[nodiscard]] std::string trace_header() const override {
    return "6502: PC, opcode, registers (A, X, Y, S, P), cycles";
  }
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
    if (!hook) {
      machine_->io_write_hook = nullptr;
      return true;
    }
    machine_->io_write_hook = [h = std::move(hook)](std::uint16_t a, std::uint8_t v) { h(a, v); };
    return true;
  }
  // The CPU's data reads and writes (not its opcode fetches): the debugger's Read and Write watchpoints.
  bool set_ram_access_hook(std::function<void(std::uint64_t address, bool write)> hook) override {
    machine_->mem_access_hook = std::move(hook);
    return true;
  }
  void hook_cpu() {
    auto& m = *machine_;
    if (!trace_sink_ && !exec_hook_ && !step_hook_) {
      m.step_hook = nullptr;
      return;
    }
    m.step_hook = [this](std::uint16_t pc, bool interrupt) {
      if (trace_sink_) {
        if (interrupt) {
          trace_sink_({"====IRQ====", {}});
        }
        const auto& c = machine_->cpu;
        const auto d = devices::disassemble_m6502(pc, peek(), devices::M6502Variant::Nmos6502);
        std::string flags = "nv-bdizc";
        for (int i = 0; i < 8; ++i) {
          if ((c.P & (0x80 >> i)) != 0) {
            flags[static_cast<std::size_t>(i)] = static_cast<char>(flags[static_cast<std::size_t>(i)] - 32);
          }
        }
        trace_sink_({"$" + hex(pc, 4) + "  " + d.text, "A:" + hex(c.A, 2) + " X:" + hex(c.X, 2) + " Y:" + hex(c.Y, 2) +
                                                           " S:" + hex(c.S, 2) + " P:" + flags +
                                                           " Cy:" + std::to_string(machine_->cycles())});
      }
      if (exec_hook_) {
        exec_hook_(pc);
      }
      if (step_hook_) {
        step_hook_({pc, 0x100u + machine_->cpu.S, interrupt});
      }
    };
  }
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek() const {
    return [m = machine_.get()](std::uint16_t a) { return m->peek(a); };
  }

  // ---- MemoryDomains ----

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      const bool small = model_ == Model::Oric1_16K;
      ram_domain_.rebind(std::span(machine_->ram).first(small ? 0x4000 : 0xC000));
      domain_ptrs_ = {&ram_domain_, &bus_domain_};
      if (!small) {
        overlay_domain_.rebind(std::span(machine_->ram).subspan(0xC000, 0x4000));
        domain_ptrs_.push_back(&overlay_domain_);
      }
      rom_domain_.rebind(std::span(const_cast<std::vector<std::uint8_t>&>(machine_->config().rom)));
      domain_ptrs_.push_back(&rom_domain_);
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  std::unique_ptr<oric::Machine> machine_;
  Model model_ = Model::Atmos;
  MessageSink message_;
  FrameCounters counters_;
  std::span<const std::int16_t> audio_;
  bool clean_mode_ = false;
  bool autostart_ = true;
  std::string monitor_kind_;
  std::vector<std::uint32_t> clean_;

  ControllerDefinition controller_def_;
  std::vector<std::pair<std::size_t, int>> key_buttons_;
  std::size_t btn_reset_ = 0, btn_power_ = 0;
  int btn_boot_ = -1;
  std::array<std::vector<std::size_t>, 2> joy_buttons_;
  std::array<bool, 11> held_{}; // power, 9 tape, Jasmin boot

  std::vector<std::size_t> tape_buttons_;
  std::vector<MediaSlot> media_slots_;
  bool needs_run_ = false; // the tape's first program is BASIC's and doesn't start itself
  bool slow_tape_ = false; // the tape is in the slow format: CLOAD"",S (is_slow_recording)
  std::size_t tape_slot_ = 0;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::optional<std::size_t> in_deck_;
  std::array<std::size_t, 2> drive_slot_{~std::size_t{0}, ~std::size_t{0}};
  std::array<MediaQueue<std::shared_ptr<devices::FluxDisk>>, 2> disks_;
  std::array<std::optional<std::size_t>, 2> in_drive_;
  mutable std::array<const devices::FluxDisk*, 2> report_disk_{};
  mutable std::array<std::uint64_t, 2> report_changes_{};
  mutable std::array<std::optional<DiskInfo::Report>, 2> report_{};

  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain overlay_domain_{"Overlay RAM", {}};
  ByteSpanDomain rom_domain_{"ROM", {}};
  // The 6502's view: RAM, page 3's registers and C000-FFFF as paged, read without side effects; writes go to
  // RAM (the overlay RAM when the ROM is paged out).
  class BusDomain final : public MemoryDomain {
  public:
    explicit BusDomain(const std::unique_ptr<oric::Machine>& m) : m_(m) {}
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return m_->peek(static_cast<std::uint16_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      const auto a = static_cast<std::uint16_t>(address);
      if ((a & 0xFF00) != 0x0300 && (a < 0xC000 || !m_->rom_enabled())) {
        m_->ram[a & m_->ram_mask()] = value;
      }
    }

  private:
    const std::unique_ptr<oric::Machine>& m_;
  };
  BusDomain bus_domain_{machine_};
  std::vector<MemoryDomain*> domain_ptrs_;
};

class OricFactory final : public CoreFactory {
public:
  // The models, and the setups their owners commonly had (docs/machine-configuration.md §4).
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    const auto s = [](const char* v) { return SettingValue(std::string(v)); };
    return {
        {"atmos", "Oric Atmos with the Microdisc", "The Atmos with Oric's Microdisc drive.", {{"machine", s("Atmos")}}},
        {"atmos-tape",
         "Oric Atmos",
         "The Atmos on cassette alone.",
         {{"machine", s("Atmos")}, {"disk_interface", s("None")}}},
        {"oric1",
         "Oric-1 (48K)",
         "The Oric-1 with 48K, on cassette.",
         {{"machine", s("Oric1")}, {"disk_interface", s("None")}}},
        {"oric1-16k",
         "Oric-1 (16K)",
         "The 16K Oric-1, on cassette.",
         {{"machine", s("Oric1_16K")}, {"disk_interface", s("None")}}},
        {"pravetz", "Pravetz 8D", "The Bulgarian Pravetz 8D.", {{"machine", s("Pravetz8D")}}},
        {"telestrat",
         "Oric Telestrat",
         "Oric's last machine, with its disk drive and the Hyper-Basic and Telematic cartridges.",
         {{"machine", s("Telestrat")}}},
    };
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"oric",
                                "Oric",
                                "Oric",
                                "Oric",
                                "Vitrine contributors",
                                "The Oric-1 (16K and 48K), the Oric Atmos, the Pravetz 8D and the Telestrat, with "
                                "tapes and the Microdisc and Jasmin disk interfaces.",
                                "Tangerine", 1983};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "MOS 6502A, 1 MHz", "Oric HCS10017 ULA", "General Instrument AY-3-8912", "48K",
         "cassette, 3-inch disk (WD1793, Microdisc)"},
        {"Oric1_16K", "", "", "", "16K", "cassette"},
        {"Pravetz8D", "CM630 (a CMOS 6502), 1 MHz", "", "", "", "cassette, disk"},
        {"Telestrat", "", "", "", "64K", "3-inch disk (WD1793), cassette, cartridges"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    // required: the Atmos's (the default); the others are checked as the machine is built
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"oric.basic11",
         "Atmos BASIC 1.1",
         true,
         {{"9451a1a09d8f75944dbd6f91193fc360f1de80ac", 16384, "BASIC 1.1b", S::Ideal},
          {"589ff66fac8e06d65af3369491faa67a71f1322a", 16384, "BASIC 1.1 UK", S::Acceptable}}},
        {"oric.basic10",
         "Oric-1 BASIC 1.0",
         false,
         {{"333116e6884d85aaa4dfc7578a91cceeea66d016", 16384, "BASIC 1.0", S::Ideal},
          {"84759cc8faae53070f1c8ce8408982a0edcb0796", 16384, "BASIC 1.0 UK", S::Acceptable}}},
        {"oric.microdisc",
         "Microdisc EPROM",
         false,
         {{"0d2ef6e67322f48f4b7e08d8bbe68827e2074561", 8192, "Microdisc", S::Ideal}}},
        {"oric.jasmin", "Jasmin ROM", false, {{"70e59b8abd67092f050462abc6cb5271e4c15f01", 2048, "Jasmin", S::Ideal}}},
        {"oric.pravetz8d",
         "Pravetz 8D ROM",
         false,
         {{"7afc276cb118adff72e4f16698f94bf3b2c64146", 16384, "Pravetz 8D", S::Ideal}}},
        {"oric.telemon",
         "Telestrat Telemon 2.4",
         false,
         {{"86fc8dc0932f983efa199e31ae05a4424772f959", 16384, "Telemon 2.4", S::Ideal}}},
        {"oric.hyperbasic",
         "Telestrat Hyper-Basic cartridge",
         false,
         {{"f5f70a0eb59f8cd6c261e179ae78ef906f68ed63", 16384, "Hyper-Basic 2.0b", S::Ideal}}},
        {"oric.teleass",
         "Telestrat Teleass cartridge",
         false,
         {{"9e9af51dae3199cccf49ab3f0d47e2b9be4ba97d", 16384, "Teleass", S::Ideal}}},
        {"oric.telematic",
         "Telestrat Telematic cartridge",
         false,
         {{"35f92a0477a88f5cf564971125047ffcfa02ec10", 8192, "Telematic 2.0b", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Oric>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    // where the Oric's keys sit, on a UK PC keyboard
    std::map<std::string, std::string> b{
        {"Key ESC", "Escape"},
        {"Key Minus", "-"},
        {"Key Equals", "="},
        {"Key Backslash", "\\"},
        {"Key DEL", "Backspace"},
        {"Key CTRL", "Left Ctrl, Right Ctrl"},
        {"Key LeftBracket", "["},
        {"Key RightBracket", "]"},
        {"Key RETURN", "Return"},
        {"Key SemiColon", ";"},
        {"Key Quote", "'"},
        {"Key Left SHIFT", "Left Shift"},
        {"Key Right SHIFT", "Right Shift"},
        {"Key Comma", ","},
        {"Key Period", "."},
        {"Key Slash", "/"},
        {"Key SPACE", "Space"},
        {"Key Left", "Left"},
        {"Key Right", "Right"},
        {"Key Up", "Up"},
        {"Key Down", "Down"},
        {"Key FUNCT", "Left Alt"},
        {"Reset Button", "Insert"},
        {"Key C/L", "CapsLock"},
        {"Key Caret", "Right Alt"},
        {"P1 Fire", "Pad1 A"},
        {"P2 Fire", "Pad2 A"},
    };
    for (int p = 1; p <= 2; ++p) {
      const auto pad = "Pad" + std::to_string(p) + " ";
      const auto n = "P" + std::to_string(p) + " ";
      b[n + "Up"] = pad + "Up, " + pad + "LStickUp";
      b[n + "Down"] = pad + "Down, " + pad + "LStickDown";
      b[n + "Left"] = pad + "Left, " + pad + "LStickLeft";
      b[n + "Right"] = pad + "Right, " + pad + "LStickRight";
    }
    for (char c = '0'; c <= '9'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    for (char c = 'A'; c <= 'Z'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    return b;
  }
};

} // namespace

const emu::CoreFactory& oric_factory() {
  static const OricFactory factory;
  return factory;
}

} // namespace vitrine::cores
