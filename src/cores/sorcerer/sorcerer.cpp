// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Kevin Thacker, Robbbert
// Derived from: MAME @ db241df3f0
//               src/mame/exidy/sorcerer.cpp, sorcerer.h and sorcerer_m.cpp (the memory map, the ports, the
// keyboard matrix, the cassette UART and motor control, the snapshot format), and src/lib/formats/sorc_cas.cpp
// (BSD-3-Clause, copyright-holder Robbbert; the Kansas City cassette encoding).
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Exidy Sorcerer and Sorcerer II, Vitrine's own. The memory map, the ports, the keyboard matrix, the cassette
// UART and motor control, the snapshot format and the disk system's wiring follow MAME's sorcerer driver
// (GPL-2.0-or-later, Kevin Thacker and Robbbert), ported here under the GPL; the cassette encoding is MAME's
// sorc_cas.cpp (BSD-3-Clause), the Micropolis controller is micropolis.cpp (BSD-3-Clause) and the disk layout is
// the shared formats/sorcerer (BSD-3-Clause). The machine itself was checked against Exidy's Sorcerer Technical
// Manual (1979): the 64 x 30 display at &F080 with its character generator in ROM at &F800 and the user-defined
// characters in RAM at &FC00, the monitor at &E000, the ROM-PAC at &C000, and the monitor's command set (DUMP,
// ENTER, LOAD, SAVE, PP...). See docs/sorcerer.md.
//
// The machine: a Z80 at 2.106 MHz (the 12.638 MHz video clock / 6); RAM from &0000 (16K, 32K or 48K); the 8K
// ROM-PAC at &C000; the monitor ROM at &E000; the 2K video RAM at &F000 (the screen's 64 x 30 characters from
// &F080); the 1K character ROM at &F800; the 1K of user-defined characters at &FC00. Ports &FC-&FF: the UART's
// data and status, the keyboard's line select and read (with the vertical-blank bit), the cassette motors and
// baud rate, and the parallel port that programs drove speakers and DACs from. The frame is 261 lines of 806 dots
// at 12.638 MHz, 60 Hz, with 512 x 240 dots visible.

#include "cores/sorcerer/sorcerer.h"

#include "common/hash.h"
#include "cores/sorcerer/keyboard.h"
#include "cores/sorcerer/micropolis.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/sound/dac/dac8.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/formats/sorcerer/sorcerer_formats.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "devices/storage/snapshot/sorcerer/sorcerer_snapshot.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/sorcerer_tape/sorcerer_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/crt_monitor/crt_monitor.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;

// ---- clocks and video timing ----
constexpr std::int64_t kVideoHz = 12'638'000; // the crystal
constexpr std::int64_t kCpuDivisor = 6;       // the Z80's clock
constexpr std::int64_t kCpuHz = kVideoHz / kCpuDivisor;
constexpr int kLineDots = 806;   // one scanline at the video clock
constexpr int kFrameLines = 261; // 12.638 MHz / (806 x 261) = 60.08 Hz
constexpr int kVisibleDots = 512;
constexpr int kVisibleLines = 240;
constexpr std::int64_t kFrameCycles = static_cast<std::int64_t>(kLineDots) * kFrameLines / kCpuDivisor;

// The cassette decoder samples at four times the UART's 300-baud clock (MAME's cassette timer): about 19.1 kHz,
// which is 16 samples a bit at 1200 baud and 64 at 300 (four rcp clocks a bit at 300).
constexpr std::int64_t kCassTickCycles = 110; // 2,106,333 / 19,148 = 110 CPU cycles, MAME's cassette timer

// The cassette decoder recovers the bit clock as the hardware does with its phase-locked loop (schematic sheet 51,
// "Manchester Encoder" and "Manchester Decoder"): the encoder takes its waveform from free-running clock taps, so
// at 1200 baud a 1 bit toggles a quarter and three quarters of the way through its 16-tick cell and a 0 bit halfway
// through, and a 300-baud bit is the same pattern over 8 or 4 cycles of its 64-tick cell (8 and 16 transitions for
// a 1, 8 for a 0). Each cell's transitions sit symmetrically about its centre, so the mean of their times tracks
// the bit clock; a cell with 1 transition is a 0 bit and one with 2 (or, at 300 baud, 8 or 16) is a 1 bit. Times
// are fixed point so the state and the decode are deterministic.
constexpr int kPllShift = 16;
constexpr std::int64_t kPllPhaseDiv = 4;     // fraction of the cell-mean error added to the next cell start
constexpr std::int64_t kPllPeriodDiv = 4096; // period trim from the same error
constexpr std::int64_t kCell1200 = 16;       // cass ticks in a 1200-baud bit cell (1200 Hz clock / 16)
constexpr std::int64_t kCell300 = 64;        // cass ticks in a 300-baud bit cell

constexpr std::size_t kScreenBase = 0xF080; // the upper-left character
constexpr std::size_t kVideoRamBase = 0xF000;
constexpr std::size_t kCharRomBase = 0xF800;
constexpr std::size_t kPcgBase = 0xFC00;
constexpr std::size_t kPacBase = 0xC000;
constexpr std::size_t kMonitorBase = 0xE000;
constexpr std::size_t kDiskRomBase = 0xBC00; // the disk system's 1K boot ROM

constexpr std::uint32_t kBlack = 0xFF000000u;
constexpr std::uint32_t kInk = 0xFFD8E8D0u; // a P1 green-white phosphor

enum class Model : int { Sorcerer, Sorcerer2 };

// What a model's firmware is called (the monitor's two halves and the character ROM).
struct ModelFirmware {
  const char* monitor_low;
  const char* monitor_high;
  const char* chars;
};

constexpr std::array<ModelFirmware, 2> kModelFirmware = {{
    {"sorcerer.exmo1_1", "sorcerer.exmo1_2", "sorcerer.exchr1"},
    {"sorcerer.exm011_1", "sorcerer.exm011_2", "sorcerer.exchr1"},
}};

// MAME's Exidy Sorcerer BIOS choices (sorcerer.cpp): each two 2K halves.
struct MonitorFirmware {
  const char* first;
  const char* second;
};

[[nodiscard]] MonitorFirmware monitor_firmware(std::string_view monitor, Model model) {
  if (monitor == "EXMON 1.1") {
    return model == Model::Sorcerer ? MonitorFirmware{"sorcerer.exmo1_1", "sorcerer.exmo1_2"}
                                    : MonitorFirmware{"sorcerer.exm011_1", "sorcerer.exm011_2"};
  }
  if (monitor == "EXMON 1.2") {
    return {"sorcerer.exmon12_1", "sorcerer.exmon12_2"};
  }
  if (monitor == "DWMON 2.2A") {
    return {"sorcerer.dwmon22a_1", "sorcerer.dwmon22a_2"};
  }
  if (monitor == "DWMON 2.2C") {
    return {"sorcerer.dwmon22c_1", "sorcerer.dwmon22c_2"};
  }
  if (monitor == "DDMON 1.3") {
    return {"sorcerer.ddmon13_1", "sorcerer.ddmon13_2"};
  }
  if (monitor == "ADSMON") {
    return {"sorcerer.adsmon_1", "sorcerer.adsmon_2"};
  }
  if (monitor == "TVI-MON C V1.5") {
    return {"sorcerer.tvimonc15_1", "sorcerer.tvimonc15_2"};
  }
  if (monitor == "ESAG 1.3/B") {
    return {"sorcerer.esag13b_right", "sorcerer.esag13b_left"};
  }
  return {"sorcerer.smn65813c_1", "sorcerer.smn65813c_2"}; // Standard Monitor 658 ver 1.3/C
}

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The machine. The Sorcerer (1979) and the Sorcerer II, which differs only in its monitor ROM.",
               "Sorcerer", {{"Sorcerer", "Sorcerer"}, {"SorcererII", "Sorcerer II"}});
    s.add_enum("monitor", "Monitor", "The monitor ROM. EXMON 1.1 is the matching standard ROM for the selected model.",
               "EXMON 1.1",
               {{"EXMON 1.1", "EXMON 1.1"},
                {"EXMON 1.2", "EXMON 1.2"},
                {"DWMON 2.2A", "DWMON 2.2A"},
                {"DWMON 2.2C", "DWMON 2.2C"},
                {"DDMON 1.3", "DDMON 1.3"},
                {"ADSMON", "ADSMON"},
                {"TVI-MON C V1.5", "TVI-MON C V1.5"},
                {"ESAG 1.3/B", "ESAG 1.3/B"},
                {"Standard Monitor 658 ver 1.3/C", "Standard Monitor 658 ver 1.3/C"}});
    s.add_enum("ram", "Memory", "The RAM fitted: 16K, 32K or 48K.", "48",
               {{"16", "16K"}, {"32", "32K"}, {"48", "48K"}});
    s.add_bool("auto_tape", "Auto-play tape",
               "The tape plays and stops as the monitor turns the cassette's motor on and off (port &FE's bits 4 "
               "and 5).",
               true);
    s.add_bool("accelerate_loaders", "Accelerate loaders",
               "While the monitor waits for the UART's next byte the tape is moved on to just before it: every bit "
               "is still read from the signal, in a fraction of the time. Off, it loads in real time.",
               true);
    s.add_bool("printer", "Printer",
               "A Centronics printer on the parallel port, printing to a file (the GUI keeps each print job in "
               "userdata/printer). Without it the port reads as not busy.",
               false);
    s.add_enum("disk", "Disk system",
               "The disk interface: the Micropolis controller at &BE00-&BE03 with its boot ROM at &BC00-&BFFF "
               "(RAM to &BBFF), and its 332,640-byte CP/M disks. Off: no disk unit.",
               "None", {{"None", "None"}, {"Micropolis", "Micropolis"}});
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("display", "Display", "The Exidy monitor's tube, with its scan and its phosphor, or the clean picture.",
               "Monitor", {{"Monitor", "Monitor (CRT)"}, {"Clean", "Clean"}});
    s.add_enum("phosphor", "Phosphor", "The monitor's phosphor: P1 green-white (as Exidy's), or white.", "Green",
               {{"Green", "Green-white"}, {"White", "White"}});
    s.add_int("volume", "Volume", "The speaker driven from the parallel port.", 70, 0, 100);
    return s;
  }();
  return schema;
}

Model model_of(const std::string& value) { return value == "SorcererII" ? Model::Sorcerer2 : Model::Sorcerer; }

// ---- a WAV recording, sliced into pulses ----
//
// The shared WAV reader's hysteresis is a tenth of the recent peak, which keeps a clean digitisation's pulses but
// also slices a noisy cassette recording's hiss into extra pulses: the local Fastgammon recording then loads with
// bit errors (its characters come out as "HO$E"). The Sorcerer's own reader subtracts the recording's DC drift,
// follows the peak over 50 ms and switches a third of the recent peak either side of zero, which the same
// recording needs (its signal rides on a DC offset and carries bursts of hiss). Pulses are in 3.5 MHz T-states.
std::vector<devices::TapeBlock> read_wav_tape(std::span<const std::uint8_t> data) {
  const auto need = [&](std::size_t at, std::size_t bytes) { return at + bytes <= data.size(); };
  const auto word_at = [&](std::size_t at) { return static_cast<std::uint16_t>(data[at] | (data[at + 1] << 8)); };
  const auto dword_at = [&](std::size_t at) {
    return static_cast<std::uint32_t>(data[at]) | (static_cast<std::uint32_t>(data[at + 1]) << 8) |
           (static_cast<std::uint32_t>(data[at + 2]) << 16) | (static_cast<std::uint32_t>(data[at + 3]) << 24);
  };
  if (data.size() < 12 || std::memcmp(data.data(), "RIFF", 4) != 0 || std::memcmp(data.data() + 8, "WAVE", 4) != 0) {
    throw std::runtime_error("not a WAV recording");
  }
  int format = 0, channels = 0, bits = 0, sample_rate = 0;
  std::size_t data_start = 0, data_length = 0;
  bool have_data = false;
  for (std::size_t pos = 12; need(pos, 8);) {
    const std::string_view id(reinterpret_cast<const char*>(data.data() + pos), 4);
    const auto size = static_cast<std::int32_t>(dword_at(pos + 4));
    const std::size_t body = pos + 8;
    if (size < 0 || body > data.size()) {
      break;
    }
    if (id == "fmt " && need(body, 16)) {
      format = word_at(body);
      channels = word_at(body + 2);
      sample_rate = static_cast<int>(dword_at(body + 4));
      bits = word_at(body + 14);
      if (format == 0xFFFE && size >= 26 && need(body, 26)) {
        format = word_at(body + 24); // WAVE_FORMAT_EXTENSIBLE: the real format leads the sub-format GUID
      }
    } else if (id == "data") {
      data_start = body;
      data_length = std::min(static_cast<std::size_t>(size), data.size() - body);
      have_data = true;
      break;
    }
    pos = body + static_cast<std::size_t>(size) + static_cast<std::size_t>(size & 1);
  }
  const bool is_float = format == 3;
  if (!have_data || channels <= 0 || sample_rate <= 0 || (!is_float && format != 1) ||
      (is_float ? bits != 32 : (bits != 8 && bits != 16 && bits != 24 && bits != 32))) {
    throw std::runtime_error("the WAV recording's format is not supported");
  }
  const auto sample_bytes = static_cast<std::size_t>(bits / 8);
  const auto frame_bytes = sample_bytes * static_cast<std::size_t>(channels);
  const std::size_t frames = data_length / frame_bytes;
  const auto sample_at = [&](std::size_t frame) -> double {
    double sum = 0;
    for (int channel = 0; channel < channels; ++channel) {
      const auto at = data_start + frame * frame_bytes + static_cast<std::size_t>(channel) * sample_bytes;
      if (is_float) {
        const std::uint32_t raw = dword_at(at);
        float value = 0;
        std::memcpy(&value, &raw, sizeof value);
        sum += value;
      } else if (bits == 8) {
        sum += (static_cast<int>(data[at]) - 128) / 128.0;
      } else if (bits == 16) {
        sum += word_at(at) / 32768.0;
      } else if (bits == 24) {
        const auto raw = static_cast<std::int32_t>(static_cast<std::uint32_t>(data[at]) << 8 |
                                                   static_cast<std::uint32_t>(data[at + 1]) << 16 |
                                                   static_cast<std::uint32_t>(data[at + 2]) << 24);
        sum += raw / 2147483648.0;
      } else {
        sum += static_cast<std::int32_t>(dword_at(at)) / 2147483648.0;
      }
    }
    return sum / channels;
  };

  // The DC tracker (20 ms), the peak's decay (50 ms) and the recording's overall level (so a long quiet leader
  // cannot shrink the hysteresis into the hiss).
  const double tstates_per_sample = 3'500'000.0 / sample_rate;
  const double dc_alpha = 1.0 / (sample_rate * 0.02);
  const double peak_decay = std::exp(-1.0 / (sample_rate * 0.05));
  double dc = frames > 0 ? sample_at(0) : 0.0;
  double overall = 0;
  for (std::size_t f = 0; f < frames; ++f) {
    const double value = sample_at(f);
    dc += (value - dc) * dc_alpha;
    overall = std::max(overall, std::abs(value - dc));
  }
  const double floor = overall * 0.15;

  devices::TapeBlock block;
  block.type = devices::TapeBlockType::WavRecording;
  block.set_block_id(0);
  dc = frames > 0 ? sample_at(0) : 0.0;
  double peak = 0, since = 0;
  bool level = false;
  for (std::size_t f = 0; f < frames; ++f) {
    const double value = sample_at(f);
    dc += (value - dc) * dc_alpha;
    const double centred = value - dc;
    const double magnitude = std::abs(centred);
    peak = magnitude > peak ? magnitude : peak * peak_decay;
    since += tstates_per_sample;
    const double band = std::max(peak * 0.5, floor);
    const bool flip = level ? centred < -band : centred > band;
    if (flip && peak > 1e-4) {
      block.add_period(std::max(1, static_cast<int>(std::lround(since))), level);
      level = !level;
      since = 0;
    }
  }
  block.add_period(std::max(1, static_cast<int>(std::lround(since + 350000))), level);
  if (block.periods.size() < 2) {
    throw std::runtime_error("the WAV recording has no pulses");
  }
  block.add_info(devices::TapeInfo::Title, "WAV recording");
  std::vector<devices::TapeBlock> blocks;
  blocks.push_back(std::move(block));
  return blocks;
}

class SorcererCore;

struct Link {
  SorcererCore* m;
  std::uint8_t FetchMemory(std::uint16_t a);
  std::uint8_t ReadMemory(std::uint16_t a);
  void WriteMemory(std::uint16_t a, std::uint8_t v);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t v);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t a);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

class SorcererCore final : public Core,
                           private MemoryDomains,
                           private MediaBay,
                           private OnScreenKeyboard,
                           private DriveLight,
                           private DriveActivity,
                           private DiskInfo,
                           private TapeDeckStatus,
                           private Debuggable,
                           private Disassembler,
                           private Tracer,
                           private ExecHooks,
                           private emu::Printer,
                           private devices::FdcHost {
  friend struct Link;

public:
  explicit SorcererCore(const CoreCreateParams& params)
      : cpu_(Link{this}), controller_def_("Sorcerer Controller"), monitor_(monitor_profile()), dac_("parallel") {
    const auto& sync = params.sync_settings;
    model_ = model_of(sync.get_string("model"));
    const int ram_kb = std::stoi(sync.get_string("ram"));
    ram_.assign(static_cast<std::size_t>(ram_kb) * 1024, 0);
    video_ram_.assign(0x800, 0);
    pcg_.assign(0x400, 0);

    const auto need = [&](const char* id, const char* what, std::size_t size) {
      auto rom = params.firmware ? params.firmware(id) : std::nullopt;
      if (!rom || rom->size() != size) {
        throw std::runtime_error(std::string("The Sorcerer needs its ") + what + " (" + id +
                                 "): see the firmware manager.");
      }
      return std::move(*rom);
    };
    const std::string monitor = sync.get_string("monitor");
    const MonitorFirmware fw = monitor_firmware(monitor, model_);
    const std::size_t chip =
        monitor == "ESAG 1.3/B" ? 0x1000 : 0x800; // its chips are 4K, and the machine sees the first half
    monitor_rom_ = need(fw.first, ("monitor ROM " + monitor + ", first half").c_str(), chip);
    monitor_rom_.resize(0x800);
    const auto high = need(fw.second, ("monitor ROM " + monitor + ", second half").c_str(), chip);
    monitor_rom_.insert(monitor_rom_.end(), high.begin(), high.begin() + 0x800);
    const auto& model_fw = kModelFirmware[static_cast<std::size_t>(model_)];
    char_rom_ = need(model_fw.chars, "character ROM", 0x400);

    disk_fitted_ = sync.get_string("disk") == "Micropolis";
    if (disk_fitted_) {
      const auto disk_boot = need("sorcerer.diskboot", "Micropolis boot ROM", 0x100);
      const auto video_boot = need("sorcerer.videodisk", "video/disk unit boot ROM", 0x100);
      boot_rom_.fill(0xFF);
      std::copy(disk_boot.begin(), disk_boot.end(), boot_rom_.begin());
      std::copy(video_boot.begin(), video_boot.end(), boot_rom_.begin() + 0x300);
      disk_slot_ = media_slots_.size();
      media_slots_.push_back({"drive_a", "Drive A", {"dsk"}});
      media_slots_.push_back({"drive_b", "Drive B", {"dsk"}});
      // The video/disk unit's FD1793 at ports &28-&2B, controlled by port &2C (MAME's sorcererd).
      fdc2_.set_1793(true);
      fdc2_.host = this;
      for (auto& d : video_drives_) {
        d.set_profile(devices::FloppyDriveProfile{77, 1, 300, 500, 6, 15});
      }
      fdc2_.drives = {&video_drives_[0], &video_drives_[1]};
      fdc2_.configure_timing(1'000'000);  // the unit's 8 MHz crystal / 8
      fdc2_.reset();
      video_slot_ = media_slots_.size();
      media_slots_.push_back({"video_a", "Video/disk unit drive A",
                              devices::with_flux_extensions({"dsk", "img", "td0", "trd", "scl", "ssd", "dsd"})});
      media_slots_.push_back({"video_b", "Video/disk unit drive B",
                              devices::with_flux_extensions({"dsk", "img", "td0", "trd", "scl", "ssd", "dsd"})});
    }

    auto_tape_ = sync.get_bool("auto_tape");
    accelerate_ = sync.get_bool("accelerate_loaders");
    printer_fitted_ = sync.get_bool("printer");

    for (std::size_t line = 0; line < sorcerer::kMatrix.size(); ++line) {
      for (std::size_t bit = 0; bit < sorcerer::kMatrix[line].size(); ++bit) {
        if (sorcerer::kMatrix[line][bit] != nullptr) {
          key_index_[line][bit] =
              static_cast<int>(controller_def_.add_button(sorcerer::kMatrix[line][bit], "Keyboard"));
        }
      }
    }
    for (const char* name :
         {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
      tape_buttons_.push_back(controller_def_.add_button(name, "Tape"));
    }
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    btn_power_ = controller_def_.add_button("Power", "Power");

    printed_.reserve(kPrintedRoom);
    synth_.set_rates(static_cast<double>(kCpuHz), kAudioSampleRate);
    synth_.end_frame(static_cast<std::uint32_t>(kFrameCycles)); // room for the longest frame
    synth_.clear();
    put_settings(params.settings);
    power_on();
  }

  // ---- Core ----

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    printed_.clear();
    const bool power = input.pressed(btn_power_), reset = input.pressed(btn_reset_);
    if (power && !power_held_) {
      power_on();
    } else if (!reset && reset_held_) {
      reset_machine(); // the machine comes out of reset as the key is let go
    }
    power_held_ = power;
    reset_held_ = reset;
    for (std::size_t b = 0; b < tape_buttons_.size(); ++b) {
      const bool down = input.pressed(tape_buttons_[b]);
      if (down && !tape_held_[b]) {
        tape_button(static_cast<int>(b));
      }
      tape_held_[b] = down;
    }
    read_controls(input);
    polled_ = false;
    render_video_ = flags.render_video;

    const auto frame_end = kFrameCycles;
    while (cpu_.TotalExecutedCycles < frame_end) {
      sync_timers();
      if (reset_held_) {
        cpu_.TotalExecutedCycles = frame_end; // the CPU waits; the video runs on
        break;
      }
      cpu_.ExecuteOne();
      if (disk_fitted_) {
        // The video/disk unit's FD1793 runs on 1 MHz while the Z80 runs at 2.106 MHz: one chip clock per
        // 2.106 CPU T-states.
        video_fdc_phase_ += 1'000'000;
        while (video_fdc_phase_ >= kCpuHz) {
          video_fdc_phase_ -= kCpuHz;
          fdc2_.clock(1);
        }
      }
    }
    sync_timers();
    while (render_line_ < kFrameLines) {
      emit_line(render_line_);
      ++render_line_;
    }
    render_line_ = 0;
    if (display_ == Display::Monitor) {
      monitor_.end_frame();
    }
    const auto cycles = static_cast<std::uint32_t>(frame_end);
    audio_ = synth_.end_frame(cycles);
    if (!flags.render_audio) {
      audio_ = {};
    }
    cpu_.TotalExecutedCycles -= frame_end;
    frame_base_ += frame_end;
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, static_cast<std::uint64_t>(cycles)};
  }

  [[nodiscard]] VideoView video() const override {
    if (display_ == Display::Monitor) {
      return {monitor_.picture().data(),
              monitor_.width(),
              monitor_.height(),
              monitor_.width(),
              monitor_.width(),
              monitor_.virtual_height(),
              2};
    }
    return {picture_.data(), kVisibleDots, kVisibleLines, kVisibleDots, kVisibleDots, kVisibleDots * 3 / 4};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(kVideoHz),
                    static_cast<std::uint64_t>(static_cast<std::int64_t>(kLineDots) * kFrameLines)};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    display_ = s.get_string("display") == "Clean" ? Display::Clean : Display::Monitor;
    ink_ = s.get_string("phosphor") == "White" ? 0xFFF4F4F4u : kInk;
    monitor_.set_tube(devices::CrtMonitor::Tube::Green);
    dac_.set_volume(static_cast<int>(s.get_int("volume")));
  }

  void sync_state(StateArchive& ar) override {
    ar.section("sorcerer", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.section("machine", 3, [&] {
        ar.sync("frame_base", frame_base_);
        ar.sync("next_cass_tick", next_cass_tick_);
        ar.sync("render_line", render_line_);
        ar.sync("shadow", shadow_);
        ar.sync("portfe", portfe_);
        ar.sync("baud1200", baud_1200_);
        ar.sync("rs232", rs232_);
        ar.sync("cass_level", cass_level_);
        if (ar.section_version() < 3) {
          std::int32_t legacy_cass_length = 0; // the old fixed interval threshold's counter
          ar.sync("cass_length", legacy_cass_length);
        }
        ar.sync("rx_line", rx_line_);
        ar.sync("rx_state", rx_state_);
        ar.sync("rx_clock", rx_clock_);
        ar.sync("rx_bit", rx_bit_);
        ar.sync("rx_data", rx_data_);
        ar.sync("rx_byte", rx_byte_);
        ar.sync("rx_rda", rx_rda_);
        ar.sync("rx_overrun", rx_overrun_);
        ar.sync("rx_framing", rx_framing_);
        ar.sync("rcp_count", rcp_count_);
        if (ar.section_version() >= 2) {
          ar.sync("uart_format", uart_format_);
          ar.sync("tx_holding", tx_holding_);
          ar.sync("tx_shift", tx_shift_);
          ar.sync("tx_line", tx_line_);
          ar.sync("tx_tbmt", tx_tbmt_);
          ar.sync("tx_state", tx_state_);
          ar.sync("tx_clock", tx_clock_);
          ar.sync("tx_bit", tx_bit_);
          ar.sync("tx_rcp_count", tx_rcp_count_);
          ar.sync("tx_fsk_on", tx_fsk_on_);
          ar.sync("tx_fsk_level", tx_fsk_level_);
          if (ar.section_version() < 3) {
            std::int32_t legacy_half_ticks = 0; // the old encoder's half-cycle counter
            ar.sync("tx_half_left", legacy_half_ticks);
          }
        } else if (ar.is_reading()) {
          reset_uart_transmitter();
        }
        if (ar.section_version() >= 3) {
          ar.sync("tx_cell_tick", tx_cell_tick_);
          ar.sync("cass_playing", cass_playing_);
          ar.sync("cass_tick_index", cass_tick_index_);
          ar.sync("pll_locked", pll_locked_);
          ar.sync("pll_grid", pll_grid_);
          ar.sync("pll_period", pll_period_);
          ar.sync("pll_count", pll_count_);
          ar.sync("pll_sum", pll_sum_);
        } else if (ar.is_reading()) {
          tx_cell_tick_ = 0;
          reset_cass_pll();
        }
        ar.sync("power_held", power_held_);
        ar.sync("reset_held", reset_held_);
        ar.sync("shift_lock", shift_lock_);
        ar.sync("parallel_data", parallel_data_);
        ar.sync_array("keys", std::span(key_state_));
        // (five transport buttons before version 2, which added Record Tape)
        ar.sync_array("tape_held", ar.section_version() >= 2 ? std::span(tape_held_) : std::span(tape_held_).first(5));
        ar.sync_array("ram", std::span(ram_));
        ar.sync_array("video_ram", std::span(video_ram_));
        ar.sync_array("pcg", std::span(pcg_));
        std::uint64_t pac_hash = rom_pac_.empty() ? 0 : fnv1a64(std::as_bytes(std::span(rom_pac_)));
        const auto mine = pac_hash;
        ar.sync("rom_pac", pac_hash);
        if (ar.is_reading() && pac_hash != mine) {
          throw StateError("this state has a different ROM-PAC");
        }
      });
      ar.section("tape", 1, [&] {
        tapes_.sync_state(ar, "sorcerer/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
        deck_.sync_state(ar);
      });
      if (disk_fitted_) {
        ar.section("disk_media", 1, [&] {
          for (std::size_t d = 0; d < kDiskCount; ++d) {
            disks_[d].sync_state(ar, "sorcerer/disk" + std::to_string(d));
            if (ar.is_reading() && disks_[d].current() != in_drive_[d]) {
              load_drive(static_cast<int>(d));
            }
          }
          for (std::size_t d = 0; d < kVideoCount; ++d) {
            video_disks_[d].sync_state(ar, "sorcerer/video" + std::to_string(d));
            if (ar.is_reading() && video_disks_[d].current() != in_video_[d]) {
              load_video_drive(static_cast<int>(d));
            }
          }
          micropolis_.sync_state(ar);
          fdc2_.sync_state(ar);
          for (auto& d : video_drives_) {
            d.sync_state(ar);
          }
          ar.sync("video_port2c", video_port2c_);
          ar.sync("video_wait", video_wait_);
          ar.sync("video_drq_off", video_drq_off_);
          ar.sync("video_intrq_off", video_intrq_off_);
          ar.sync("video_fdc_phase", video_fdc_phase_);
        });
      }
      cpu_.sync_state(ar);
      dac_.sync_state(ar);
      synth_.sync_state(ar);
      monitor_.sync_state(ar);
      if (disk_fitted_) {
        for (std::size_t d = 0; d < kDiskCount; ++d) {
          for (auto& e : disks_[d].entries()) {
            e.value->sync_writes(ar);
          }
        }
        for (std::size_t d = 0; d < kVideoCount; ++d) {
          for (auto& e : video_disks_[d].entries()) {
            e.value->sync_writes(ar);
          }
        }
        if (ar.is_reading()) {
          micropolis_.invalidate_caches();
        }
      }
    });
    if (ar.is_reading()) {
      audio_ = {};
    }
  }

  // ---- the bus ----

  [[nodiscard]] std::uint8_t read(std::uint16_t a) {
    if (a < 0x1000 && shadow_) {
      return monitor_rom_[a];
    }
    if (disk_fitted_ && a >= kDiskRomBase && a < 0xC000) {
      if (a >= 0xBE00 && a < 0xBE04) {
        return micropolis_.read(a - 0xBE00);
      }
      return boot_rom_[a - kDiskRomBase];
    }
    if (a < ram_.size()) {
      return ram_[a];
    }
    if (a < kPacBase) {
      return 0xFF;
    }
    if (a < kMonitorBase) {
      return rom_pac_.empty() ? 0xFF : rom_pac_[a - kPacBase];
    }
    if (a < kVideoRamBase) {
      shadow_ = false; // the monitor mapped over &0000 goes away at its first read of &E000
      return monitor_rom_[a - kMonitorBase];
    }
    if (a < kCharRomBase) {
      return video_ram_[a - kVideoRamBase];
    }
    if (a < kPcgBase) {
      return char_rom_[a - kCharRomBase];
    }
    return pcg_[a - kPcgBase];
  }

  // The debugger's view: the shadow is left alone.
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t a) const {
    if (a < 0x1000 && shadow_) {
      return monitor_rom_[a];
    }
    if (disk_fitted_ && a >= kDiskRomBase && a < 0xC000) {
      if (a >= 0xBE00 && a < 0xBE04) {
        return micropolis_.peek(a - 0xBE00);
      }
      return boot_rom_[a - kDiskRomBase];
    }
    if (a < ram_.size()) {
      return ram_[a];
    }
    if (a < kPacBase) {
      return 0xFF;
    }
    if (a < kMonitorBase) {
      return rom_pac_.empty() ? 0xFF : rom_pac_[a - kPacBase];
    }
    if (a < kVideoRamBase) {
      return monitor_rom_[a - kMonitorBase];
    }
    if (a < kCharRomBase) {
      return video_ram_[a - kVideoRamBase];
    }
    if (a < kPcgBase) {
      return char_rom_[a - kCharRomBase];
    }
    return pcg_[a - kPcgBase];
  }

  void write(std::uint16_t a, std::uint8_t v) {
    if (a < 0x1000 && shadow_) {
      return; // the monitor ROM's shadow is read-only
    }
    if (disk_fitted_ && a >= kDiskRomBase && a < 0xC000) {
      if (a >= 0xBE00 && a < 0xBE04) {
        micropolis_.write(a - 0xBE00, v);
      }
      return; // the boot ROM and the controller's registers
    }
    if (a < ram_.size()) {
      ram_[a] = v;
      return;
    }
    if (a >= kVideoRamBase && a < kCharRomBase) {
      video_ram_[a - kVideoRamBase] = v;
      return;
    }
    if (a >= kPcgBase) {
      pcg_[a - kPcgBase] = v;
    }
  }

  // Only the low half of a port's address is decoded: IN A,(n) has A on the other.
  std::uint8_t in(std::uint16_t address) {
    const int port = address & 0xFF;
    switch (port) {
    case 0xFC: { // the UART's data: the received byte, and the data-available flag drops
      const auto v = rx_byte_;
      rx_rda_ = false;
      return v;
    }
    case 0xFD: { // the UART's status
      if (accelerate_) {
        accelerate_tape();
      }
      std::uint8_t v = 0xE0; // unused bits read high
      if (tx_tbmt_) {
        v |= 0x01; // TBMT: the holding register is empty
      }
      if (rx_rda_) {
        v |= 0x02;
      }
      if (rx_overrun_) {
        v |= 0x04;
      }
      if (rx_framing_) {
        v |= 0x08;
      }
      rx_overrun_ = false;
      rx_framing_ = false;
      return v;
    }
    case 0xFE: { // the keyboard's line, the vertical-blank bit and the parallel handshakes
      polled_ = true;
      std::uint8_t v = 0xC0; // the parallel port's handshakes are tied high
      const int line = static_cast<int>((cpu_.TotalExecutedCycles * kCpuDivisor) / kLineDots);
      if (line < 0 || line >= kVisibleLines) {
        v |= 0x00; // in vertical blank bit 5 is low
      } else {
        v |= 0x20;
      }
      v |= key_state_[portfe_ & 0x0F];
      return v;
    }
    case 0xFF: // the parallel port's status: tied high (no busy line)
      return 0xFF;
    default:
      if (disk_fitted_ && port >= 0x28 && port <= 0x2B) {
        return fdc2_.read(port - 0x28);
      }
      return 0xFF;
    }
  }

  void out(std::uint16_t address, std::uint8_t v) {
    if (port_write_hook_) [[unlikely]] {
      port_write_hook_(address, v);
    }
    const int port = address & 0xFF;
    switch (port) {
    case 0xFC: // the UART's transmit data: into the holding register, sent from the next transmit clock
      tx_holding_ = v;
      tx_tbmt_ = false;
      return;
    case 0xFD: // the UART's format (bits, stop bits, parity): the cassette uses 8 data bits, 2 stop
      uart_format_ = v;
      return;
    case 0xFE: {
      const std::uint8_t changed = static_cast<std::uint8_t>((portfe_ ^ v) & 0xF0);
      portfe_ = v;
      const bool rs232 = (v & 0x80) != 0;
      if (rs232 != rs232_) {
        rs232_ = rs232;
        reset_decoder();
      }
      if ((changed & 0x40) != 0) {
        baud_1200_ = (v & 0x40) != 0;
        reset_decoder();
      }
      if (!rs232_ && (changed & 0x30) != 0 && auto_tape_ && deck_.loaded()) {
        // the cassette motors: either one plays the deck; both off let the transport run down
        if ((v & 0x30) != 0) {
          if (!deck_.playing() && !deck_.recording()) {
            deck_.play();
            next_cass_tick_ = now();
          }
        } else if (deck_.playing()) {
          deck_.stop(false);
        }
      }
      return;
    }
    case 0xFF: { // the parallel port: a printer and/or a DAC (a speaker) on its lines
      parallel_data_ = v;
      const auto at = static_cast<std::uint32_t>(std::max<std::int64_t>(cpu_.TotalExecutedCycles, 0));
      dac_.set_both(synth_, at, v);
      if (printer_fitted_ && printed_.size() < kPrintedRoom) {
        printed_.push_back(v);
      }
      return;
    }
    default:
      if (disk_fitted_) {
        if (port >= 0x28 && port <= 0x2B) {
          fdc2_.write(port - 0x28, v);
          return;
        }
        if (port >= 0x2C && port <= 0x2F) {
          video_port2c_write(v);
          return;
        }
      }
      return;
    }
  }

protected:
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
    case ServiceId::DriveActivity:
      return disk_fitted_ ? static_cast<DriveActivity*>(this) : nullptr;
    case ServiceId::DiskInfo:
      return disk_fitted_ ? static_cast<DiskInfo*>(this) : nullptr;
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
    case ServiceId::Printer:
      return printer_fitted_ ? static_cast<emu::Printer*>(this) : nullptr;
    default:
      return nullptr;
    }
  }

private:
  enum class Display { Monitor, Clean };
  enum RxState : int { kRxIdle, kRxStart, kRxData, kRxStop };
  enum TxState : int { kTxIdle, kTxStart, kTxData, kTxStop };

  [[nodiscard]] std::int64_t now() const { return frame_base_ + cpu_.TotalExecutedCycles; }

  static devices::CrtMonitor::Profile monitor_profile() {
    // The Exidy monitor's signal: 806 dots a line, 261 lines a field, a short line sync at the start of the line
    // and the field sync just after the 240 visible lines; the picture sits 64 dots after the line sync.
    return devices::CrtMonitor::Profile::c1702(
        {static_cast<int>(kVideoHz), kLineDots, kFrameLines, 48, false, 64, kVisibleDots, 0, kVisibleLines});
  }

  // ---- timers: the video's scanlines and the cassette decoder ----
  void sync_timers() {
    while (next_cass_tick_ <= now()) {
      cass_tick(next_cass_tick_);
      next_cass_tick_ += kCassTickCycles;
    }
    const int line = static_cast<int>((cpu_.TotalExecutedCycles * kCpuDivisor) / kLineDots);
    while (render_line_ < line && render_line_ < kFrameLines) {
      emit_line(render_line_);
      ++render_line_;
    }
  }

  // One scanline: 512 dots of characters then the blanking, fed to the monitor a dot at a time when it is shown.
  void emit_line(int line) {
    constexpr int kLeft = 64, kSync = 48;
    std::array<std::uint32_t, kLineDots> signal; // the picture's dots with what is round them
    signal.fill(kBlack);
    std::uint32_t* const colours = signal.data() + kLeft;
    if (line < kVisibleLines) {
      const std::size_t row = static_cast<std::size_t>(line) / 8 * 64;
      const int raster = line & 7;
      for (int column = 0; column < 64; ++column) {
        const std::uint8_t code = video_ram_[(kScreenBase - kVideoRamBase) + row + static_cast<std::size_t>(column)];
        const std::uint8_t pattern =
            code < 128 ? char_rom_[static_cast<std::size_t>(code) * 8 + static_cast<std::size_t>(raster)]
                       : pcg_[(static_cast<std::size_t>(code) - 128) * 8 + static_cast<std::size_t>(raster)];
        for (int bit = 0; bit < 8; ++bit) {
          colours[column * 8 + bit] =
              (pattern & (0x80 >> bit)) != 0 ? ink_ : kBlack;
        }
      }
    }
    if (display_ == Display::Clean) {
      if (line < kVisibleLines && render_video_) {
        std::memcpy(&picture_[static_cast<std::size_t>(line) * kVisibleDots], colours,
                    kVisibleDots * sizeof(std::uint32_t));
      }
      return;
    }
    const bool v_sync = line >= kVisibleLines && line < kVisibleLines + 3;
    monitor_.video_line(signal.data(), kLineDots, 0, kSync, v_sync, render_video_);
  }

  // ---- the cassette decoder ----
  void reset_uart_transmitter() {
    tx_holding_ = 0;
    tx_shift_ = 0;
    tx_line_ = true;
    tx_tbmt_ = true;
    tx_state_ = kTxIdle;
    tx_clock_ = 0;
    tx_bit_ = 0;
    tx_rcp_count_ = 0;
    tx_fsk_on_ = false;
    tx_fsk_level_ = true;
    tx_cell_tick_ = 0;
  }

  void reset_cass_pll() {
    cass_playing_ = false;
    cass_tick_index_ = 0;
    pll_locked_ = false;
    pll_grid_ = 0;
    pll_period_ = (baud_1200_ ? kCell1200 : kCell300) << kPllShift;
    pll_count_ = 0;
    pll_sum_ = 0;
  }

  void reset_decoder() {
    rx_state_ = kRxIdle;
    rx_clock_ = 0;
    rx_bit_ = 0;
    rx_data_ = 0;
    rx_line_ = true;
    cass_level_ = false;
    rcp_count_ = 0;
    next_cass_tick_ = now();
    reset_cass_pll();
  }

  // One bit cell of the recovered clock is complete: its transition count says whether the bit is a 1, and the
  // mean of the transition times is the cell's centre, which steers the clock towards the tape's speed.
  void finish_cass_cell() {
    const std::int64_t nominal = (baud_1200_ ? kCell1200 : kCell300) << kPllShift;
    std::int64_t error = 0;
    bool bit = true; // no transitions is the idle mark
    if (pll_count_ > 0) {
      const std::int64_t mean = pll_sum_ / pll_count_;
      error = mean - (pll_grid_ + pll_period_ / 2);
      bit = baud_1200_ ? pll_count_ >= 2 : pll_count_ >= 12;
    }
    rx_line_ = bit;
    const std::int64_t limit = (pll_period_ * 3) / 10;
    error = std::clamp(error, -limit, limit);
    // Round to nearest on both signs (integer division truncates towards zero).
    const std::int64_t half_phase = kPllPhaseDiv / 2;
    const std::int64_t phase_step =
        (error + (error >= 0 ? half_phase : -half_phase)) / kPllPhaseDiv;
    const std::int64_t half_period = kPllPeriodDiv / 2;
    const std::int64_t period_step =
        (error + (error >= 0 ? half_period : -half_period)) / kPllPeriodDiv;
    pll_grid_ += pll_period_ + phase_step;
    pll_period_ = std::clamp(pll_period_ + period_step, nominal * 3 / 4, nominal * 5 / 4);
    pll_count_ = 0;
    pll_sum_ = 0;
  }

  // One sample tick: the cassette's edges drive a cell-mean PLL whose bits feed the UART's NRZ input, then the
  // UART's receive clock samples it.
  void cass_tick(std::int64_t t) {
    if (deck_.playing()) {
      const bool level = deck_.ear_bit(t);
      if (!cass_playing_) {
        reset_cass_pll();
        cass_playing_ = true;
        cass_level_ = level;
      }
      const std::int64_t tick = cass_tick_index_++;
      const std::int64_t q = tick << kPllShift;
      while (pll_locked_ && q >= pll_grid_ + pll_period_) {
        finish_cass_cell();
      }
      if (level != cass_level_) {
        if (!pll_locked_) {
          pll_locked_ = true;
          pll_grid_ = q - pll_period_ / 2;
          pll_count_ = 0;
          pll_sum_ = 0;
        }
        if (q >= pll_grid_) {
          ++pll_count_;
          pll_sum_ += q;
        }
        cass_level_ = level;
      }
    } else {
      cass_playing_ = false;
    }
    if (--rcp_count_ <= 0) {
      rcp_count_ = baud_1200_ ? 1 : 4; // 16 receive clocks a bit: one a tick at 1200, one in four at 300
      uart_receive_sample();
    }
    if (--tx_rcp_count_ <= 0) {
      tx_rcp_count_ = baud_1200_ ? 1 : 4; // the transmit clock, as the receive clock
      uart_transmit_sample();
    }
    fsk_tick(t);
  }

  // The cassette's FSK, on the same 19.1 kHz tick as the decoder. The tape interface's encoder (schematic sheet 51)
  // switches the output between free-running clocks: at 1200 baud a 1 bit is one cycle of 1200 Hz, with changes a
  // quarter and three quarters of the way through its 16-tick cell, and a 0 bit is half a cycle of 600 Hz, changing
  // halfway through; at 300 baud a bit is 8 cycles of 2400 Hz or 4 cycles of 1200 Hz over its 64-tick cell. Between
  // bytes the UART line idles at 1 and the 1 bit's tone runs on: the leader. It runs while a motor is on and the
  // deck records.
  void fsk_tick(std::int64_t t) {
    const bool on = (portfe_ & 0x30) != 0 && deck_.recording();
    if (!on) {
      tx_fsk_on_ = false;
      return;
    }
    if (!tx_fsk_on_) {
      tx_fsk_on_ = true;
      tx_cell_tick_ = 0;
    }
    bool change = false;
    if (baud_1200_) {
      if (tx_line_) {
        change = tx_cell_tick_ == 4 || tx_cell_tick_ == 12;
      } else {
        change = tx_cell_tick_ == 8;
      }
    } else if (tx_line_) {
      change = tx_cell_tick_ >= 2 && tx_cell_tick_ < kCell300 && (tx_cell_tick_ - 2) % 4 == 0;
    } else {
      change = tx_cell_tick_ >= 4 && tx_cell_tick_ < kCell300 && (tx_cell_tick_ - 4) % 8 == 0;
    }
    if (change) {
      tx_fsk_level_ = !tx_fsk_level_;
      deck_.record_level(tx_fsk_level_, t);
    }
    if (++tx_cell_tick_ >= (baud_1200_ ? kCell1200 : kCell300)) {
      tx_cell_tick_ = 0; // the tone's bit clock keeps running while the UART line holds its level
    }
  }

  // A bit starts: the UART's line takes its level and the encoder's bit cell starts now.
  void tx_bit_start(bool line) {
    tx_line_ = line;
    tx_cell_tick_ = 0;
  }

  // The UART's transmitter (an AY-3-1015's): a byte written to &FC waits in the holding register (TBMT low) until
  // the shift register is free, then goes out at 16 transmit clocks a bit: a low start bit, 8 data bits least
  // significant first, and two high stop bits, the line idling high.
  void uart_transmit_sample() {
    switch (tx_state_) {
    case kTxIdle:
      if (!tx_tbmt_) {
        tx_shift_ = tx_holding_;
        tx_tbmt_ = true;
        tx_state_ = kTxStart;
        tx_clock_ = 0;
        tx_bit_start(false);
      }
      break;
    case kTxStart:
      if (++tx_clock_ >= 16) {
        tx_state_ = kTxData;
        tx_clock_ = 0;
        tx_bit_ = 0;
        tx_bit_start((tx_shift_ & 1u) != 0);
      }
      break;
    case kTxData:
      if (++tx_clock_ >= 16) {
        tx_clock_ = 0;
        if (++tx_bit_ >= 8) {
          tx_state_ = kTxStop;
          tx_bit_start(true);
        } else {
          tx_bit_start((tx_shift_ & (1u << tx_bit_)) != 0);
        }
      }
      break;
    default: // kTxStop: two stop bits, then the next byte at once if one is waiting
      if (++tx_clock_ == 16) {
        tx_bit_start(true);
      } else if (tx_clock_ >= 32) {
        tx_state_ = kTxIdle;
        tx_clock_ = 0;
        if (!tx_tbmt_) {
          uart_transmit_sample();
        } else {
          tx_bit_start(true);
        }
      }
      break;
    }
  }

  // The UART's receiver, 16 clocks to a bit: a low start bit, 8 data bits least significant first, and the stop
  // bit(s). A false start (the line high again at the start bit's middle) is ignored.
  void uart_receive_sample() {
    switch (rx_state_) {
    case kRxIdle:
      if (!rx_line_) {
        rx_state_ = kRxStart;
        rx_clock_ = 0;
      }
      break;
    case kRxStart:
      if (++rx_clock_ >= 8) {
        if (!rx_line_) {
          rx_state_ = kRxData;
          rx_bit_ = 0;
          rx_data_ = 0;
        } else {
          rx_state_ = kRxIdle;
        }
        rx_clock_ = 0;
      }
      break;
    case kRxData:
      if (++rx_clock_ >= 16) {
        if (rx_line_) {
          rx_data_ = static_cast<std::uint8_t>(rx_data_ | (1u << rx_bit_));
        }
        rx_clock_ = 0;
        if (++rx_bit_ >= 8) {
          rx_state_ = kRxStop;
        }
      }
      break;
    default: // kRxStop
      if (++rx_clock_ >= 16) {
        if (!rx_line_) {
          rx_framing_ = true;
        }
        if (rx_rda_) {
          rx_overrun_ = true;
        }
        rx_byte_ = rx_data_;
        rx_rda_ = true;
        rx_state_ = kRxIdle;
        rx_clock_ = 0;
      }
      break;
    }
  }

  // Loader acceleration: the monitor polls the UART's status in a tight loop; while it waits, move the tape on to
  // the next received byte. Every bit is still decoded from the signal; only the waiting is skipped.
  void accelerate_tape() {
    if (!accelerate_ || rx_rda_ || !deck_.playing()) {
      return;
    }
    std::int64_t t = next_cass_tick_;
    for (int guard = 0; guard < 4'000'000 && !rx_rda_ && deck_.playing(); ++guard) {
      cass_tick(t);
      t += kCassTickCycles;
    }
    next_cass_tick_ = t;
  }

  // ---- input ----

  void read_controls(const InputFrame& input) {
    for (std::size_t line = 0; line < sorcerer::kMatrix.size(); ++line) {
      std::uint8_t bits = 0x1F;
      for (std::size_t bit = 0; bit < sorcerer::kMatrix[line].size(); ++bit) {
        if (sorcerer::kMatrix[line][bit] == nullptr) {
          continue;
        }
        const int index = key_index_[line][bit];
        const bool down = input.pressed(static_cast<std::size_t>(index));
        // kMatrix lists a line's keys left to right, bit 4 first; the port reads bit 4 as its leftmost key.
        const auto mask = static_cast<std::uint8_t>(1u << (4 - bit));
        if (sorcerer::kMatrix[line][bit] == std::string_view("Key Shift Lock")) {
          if (down && !shift_lock_held_) {
            shift_lock_ = !shift_lock_;
          }
          shift_lock_held_ = down;
          bits = shift_lock_ ? static_cast<std::uint8_t>(bits & ~mask) : static_cast<std::uint8_t>(bits | mask);
          continue;
        }
        if (down) {
          bits = static_cast<std::uint8_t>(bits & ~mask);
        }
      }
      key_state_[line] = bits;
    }
  }

  // ---- the tape ----

  struct TapeLink final : devices::TapeHost {
    SorcererCore* m = nullptr;
    [[nodiscard]] std::int64_t total_cycles() const override { return m->now(); }
  };

  [[nodiscard]] bool tape_loaded() const { return deck_.loaded(); }
  [[nodiscard]] bool tape_playing() const { return deck_.playing(); }
  void tape_button(int b) {
    switch (b) {
    case 0:
      deck_.play();
      break;
    case 1:
      deck_.stop(false);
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
    next_cass_tick_ = now();
  }

  void load_tape() {
    in_deck_ = tapes_.current();
    deck_.eject();
    if (const auto* e = tapes_.current_entry()) {
      deck_.load(e->value);
    }
    reset_decoder();
  }

  // ---- power and reset ----

  void power_on() {
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = (i & 0x100) == 0 ? 0x00 : 0xFF;
    }
    std::fill(video_ram_.begin(), video_ram_.end(), std::uint8_t{0});
    std::fill(pcg_.begin(), pcg_.end(), std::uint8_t{0});
    const auto cycles = cpu_.TotalExecutedCycles;
    cpu_.Reset();
    cpu_.TotalExecutedCycles = cycles;
    reset_machine();
  }

  void reset_machine() {
    cpu_.ResetLine();
    shadow_ = true;
    portfe_ = 0;
    rs232_ = false;
    baud_1200_ = false;
    parallel_data_ = 0;
    shift_lock_ = false;
    shift_lock_held_ = false;
    std::fill(std::begin(key_state_), std::end(key_state_), std::uint8_t{0x1F});
    reset_decoder();
    reset_uart_transmitter();
    next_cass_tick_ = now();
    cpu_.FlagW = false;
    if (disk_fitted_) {
      micropolis_.reset();
      fdc2_.reset();
      video_port2c_ = 0;
      video_wait_ = false;
      video_drq_off_ = true;
      video_intrq_off_ = true;
      video_fdc_phase_ = 0;
      for (auto& d : video_drives_) {
        d.motor_on = false;
      }
    }
  }

  // ---- the video/disk unit's FD1793 (ports &28-&2B, control &2C) ----

  // MAME's sorcererd driver guesses the control byte's signals: bit 0 enables its wait generator, bit 2
  // selects drive 0 and bit 3 drive 1; the chip is single density (dden_w(0)). When bit 0 is set the CPU
  // is held on /WAIT between bytes until the FDC's DRQ or INTRQ comes.
  void video_port2c_write(std::uint8_t value) {
    video_port2c_ = value;
    if ((value & 0x01) != 0) {
      if (!video_wait_ && video_drq_off_ && video_intrq_off_) {
        cpu_.FlagW = true;
        video_wait_ = true;
      }
    }
    int drive = -1;
    if ((value & 0x04) != 0) {
      drive = 0;
    }
    if ((value & 0x08) != 0) {
      drive = 1;
    }
    fdc2_.select(drive, 0, false);
    if (drive >= 0) {
      video_drives_[static_cast<std::size_t>(drive)].motor_on = true;
    }
  }
  void video_intrq(bool on) {
    video_intrq_off_ = !on;
    if (on) {
      if (video_wait_) {
        cpu_.FlagW = false;
        video_wait_ = false;
      }
    } else if ((video_port2c_ & 0x01) != 0 && video_drq_off_ && !video_wait_) {
      cpu_.FlagW = true;
      video_wait_ = true;
    }
  }
  void video_drq(bool on) {
    video_drq_off_ = !on;
    if (on) {
      if (video_wait_) {
        cpu_.FlagW = false;
        video_wait_ = false;
      }
    } else if ((video_port2c_ & 0x01) != 0 && video_intrq_off_ && !video_wait_) {
      cpu_.FlagW = true;
      video_wait_ = true;
    }
  }
  void on_fdc_interrupt(bool on) override {
    if (disk_fitted_) {
      video_intrq(on);
    }
  }
  void on_fdc_data_request(bool on) override {
    if (disk_fitted_) {
      video_drq(on);
    }
  }

  // ---- MediaBay ----

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  [[nodiscard]] bool disk_slot(std::size_t slot) const {
    return disk_fitted_ && slot >= disk_slot_ && slot < disk_slot_ + kDiskCount;
  }
  void load_drive(int drive) {
    const auto d = static_cast<std::size_t>(drive);
    in_drive_[d] = disks_[d].current();
    const auto* e = disks_[d].current_entry();
    micropolis_.set_disk(drive, e != nullptr ? e->value : nullptr);
  }
  [[nodiscard]] bool video_slot(std::size_t slot) const {
    return disk_fitted_ && slot >= video_slot_ && slot < video_slot_ + kVideoCount;
  }
  void load_video_drive(int drive) {
    const auto d = static_cast<std::size_t>(drive);
    in_video_[d] = video_disks_[d].current();
    const auto* e = video_disks_[d].current_entry();
    video_drives_[d].disk = e != nullptr ? e->value : nullptr;
    // make the FDC re-read the track under the head
    const int selected = fdc2_.selected_drive();
    fdc2_.select(selected, 0, true);
    fdc2_.select(selected, 0, false);
  }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (disk_slot(slot)) {
      std::shared_ptr<devices::FluxDisk> disk;
      try {
        disk = std::make_shared<devices::FluxDisk>(devices::flux_from_sorcerer_disk(image));
      } catch (const devices::DiskFormatError& e) {
        throw std::runtime_error(e.what());
      }
      const auto hash = fnv1a64(std::as_bytes(std::span(image)));
      const auto d = slot - disk_slot_;
      const auto index = disks_[d].add(std::move(name), hash, std::move(disk));
      if (!disks_[d].current()) {
        select(slot, index);
      }
      return index;
    }
    if (video_slot(slot)) {
      std::shared_ptr<devices::FluxDisk> disk;
      try {
        disk = std::make_shared<devices::FluxDisk>(devices::load_disk_image(image));
      } catch (const devices::DiskFormatError& e) {
        throw std::runtime_error(e.what());
      }
      const auto hash = fnv1a64(std::as_bytes(std::span(image)));
      const auto d = slot - video_slot_;
      const auto index = video_disks_[d].add(std::move(name), hash, std::move(disk));
      if (!video_disks_[d].current()) {
        select(slot, index);
      }
      return index;
    }
    if (slot == rom_slot_) {
      if (image.size() != 0x2000) {
        throw std::runtime_error("Not a Sorcerer ROM-PAC: an 8K image of &C000-&DFFF is needed");
      }
      rom_pac_ = std::move(image);
      rom_name_ = std::move(name);
      return 0;
    }
    if (slot == snapshot_slot_) {
      load_snapshot(image, name);
      snapshot_name_ = std::move(name);
      return 0;
    }
    if (slot != tape_slot_) {
      throw std::out_of_range("no such slot on this Sorcerer");
    }
    std::vector<devices::TapeBlock> blocks;
    try {
      const bool wav = image.size() >= 12 && std::memcmp(image.data(), "RIFF", 4) == 0 &&
                       std::memcmp(image.data() + 8, "WAVE", 4) == 0;
      blocks = wav                                ? read_wav_tape(image)
               : devices::is_sorcerer_tape(image) ? devices::read_sorcerer_tape(image)
                                                  : devices::read_tape(image);
    } catch (const devices::TapeFormatError& e) {
      throw std::runtime_error(e.what());
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const auto index = tapes_.add(std::move(name), hash, std::move(blocks));
    if (!tapes_.current()) {
      select(slot, index);
    }
    return index;
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (disk_slot(slot)) {
      const auto d = slot - disk_slot_;
      disks_[d].set_current(index);
      load_drive(static_cast<int>(d));
      return;
    }
    if (video_slot(slot)) {
      const auto d = slot - video_slot_;
      video_disks_[d].set_current(index);
      load_video_drive(static_cast<int>(d));
      return;
    }
    if (slot == rom_slot_) {
      if (!index) {
        rom_pac_.clear();
        rom_name_.clear();
      }
      return;
    }
    if (slot == snapshot_slot_) {
      if (!index) {
        snapshot_name_.clear();
      }
      return;
    }
    if (slot != tape_slot_) {
      return;
    }
    tapes_.set_current(index);
    load_tape();
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (disk_slot(slot)) {
      const auto d = slot - disk_slot_;
      if (disks_[d].current() == index) {
        select(slot, std::nullopt);
      }
      disks_[d].remove(index);
      in_drive_[d] = disks_[d].current();
      return;
    }
    if (video_slot(slot)) {
      const auto d = slot - video_slot_;
      if (video_disks_[d].current() == index) {
        select(slot, std::nullopt);
      }
      video_disks_[d].remove(index);
      in_video_[d] = video_disks_[d].current();
      return;
    }
    if (slot == rom_slot_) {
      rom_pac_.clear();
      rom_name_.clear();
      return;
    }
    if (slot == snapshot_slot_) {
      snapshot_name_.clear();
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
    if (disk_slot(slot)) {
      return disks_[slot - disk_slot_].names();
    }
    if (video_slot(slot)) {
      return video_disks_[slot - video_slot_].names();
    }
    if (slot == rom_slot_) {
      return rom_name_.empty() ? std::vector<std::string>{} : std::vector<std::string>{rom_name_};
    }
    if (slot == snapshot_slot_) {
      return snapshot_name_.empty() ? std::vector<std::string>{} : std::vector<std::string>{snapshot_name_};
    }
    return slot == tape_slot_ ? tapes_.names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (disk_slot(slot)) {
      return disks_[slot - disk_slot_].current();
    }
    if (video_slot(slot)) {
      return video_disks_[slot - video_slot_].current();
    }
    if (slot == rom_slot_) {
      return rom_name_.empty() ? std::nullopt : std::optional<std::size_t>(0);
    }
    if (slot == snapshot_slot_) {
      return snapshot_name_.empty() ? std::nullopt : std::optional<std::size_t>(0);
    }
    return slot == tape_slot_ ? tapes_.current() : std::nullopt;
  }
  // A flux dump's files, one for each track, make a disk together.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    return video_slot(slot) ? devices::merge_flux_streams(files) : std::nullopt;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot == tape_slot_ && tapes_.current() == index && deck_.has_recordings()) {
      return Written{devices::write_csw(deck_.blocks()), "csw"};
    }
    if (disk_slot(slot)) {
      const auto& q = disks_[slot - disk_slot_];
      if (index >= q.entries().size() || !q.entries()[index].value->has_writes()) {
        return std::nullopt;
      }
      return Written{devices::sorcerer_disk_from_flux(*q.entries()[index].value), "dsk"};
    }
    if (video_slot(slot)) {
      const auto& q = video_disks_[slot - video_slot_];
      if (index >= q.entries().size() || !q.entries()[index].value->has_writes()) {
        return std::nullopt;
      }
      return devices::write_disk_image(*q.entries()[index].value, q.entries()[index].name, "dsk");
    }
    return std::nullopt;
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    if (!disk_slot(slot) && !video_slot(slot)) {
      return std::nullopt;
    }
    const auto* e = disk_slot(slot) ? disks_[slot - disk_slot_].current_entry()
                                    : video_disks_[slot - video_slot_].current_entry();
    return e != nullptr ? std::optional<bool>(e->value->write_protected) : std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    if (!disk_slot(slot) && !video_slot(slot)) {
      return false;
    }
    auto* e = disk_slot(slot) ? disks_[slot - disk_slot_].current_entry()
                              : video_disks_[slot - video_slot_].current_entry();
    if (e == nullptr) {
      return false;
    }
    e->value->write_protected = on;
    return true;
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != tape_slot_ || position >= deck_.blocks().size()) {
      return false;
    }
    deck_.set_current_block(static_cast<int>(position));
    next_cass_tick_ = now();
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == tape_slot_ && deck_.loaded()
               ? std::optional<std::size_t>(static_cast<std::size_t>(deck_.current_block()))
               : std::nullopt;
  }

  // ---- the snapshot (.snp): MAME's quickload format ----
  void load_snapshot(const std::vector<std::uint8_t>& image, const std::string& name) {
    if (!devices::is_sorcerer_snapshot(image)) {
      throw std::runtime_error("Not a Sorcerer snapshot: " + name + " is not 65,564 bytes");
    }
    const auto s = devices::read_sorcerer_snapshot(image);
    // RAM &0000-&DFFF, a gap over the monitor and ROM-PAC, the rest of the video RAM, a gap over the character
    // ROM, then the user-defined characters (MAME's quickload).
    for (std::size_t a = 0; a < 0xE000; ++a) {
      write(static_cast<std::uint16_t>(a), s.memory[a]);
    }
    for (std::size_t a = 0xF000; a < 0xF800; ++a) {
      write(static_cast<std::uint16_t>(a), s.memory[a]);
    }
    for (std::size_t a = 0xFC00; a < 0x10000; ++a) {
      write(static_cast<std::uint16_t>(a), s.memory[a]);
    }
    const auto& r = s.registers;
    using C = Cpu;
    cpu_.Regs[C::I] = r.i;
    cpu_.set_reg16(C::L_s, C::H_s, r.hl2);
    cpu_.set_reg16(C::E_s, C::D_s, r.de2);
    cpu_.set_reg16(C::C_s, C::B_s, r.bc2);
    cpu_.set_reg16(C::F_s, C::A_s, r.af2);
    cpu_.set_reg16(C::L, C::H, r.hl);
    cpu_.set_reg16(C::E, C::D, r.de);
    cpu_.set_reg16(C::C, C::B, r.bc);
    cpu_.set_reg16(C::Iyl, C::Iyh, r.iy);
    cpu_.set_reg16(C::Ixl, C::Ixh, r.ix);
    cpu_.SetIFF1(r.iff1);
    cpu_.SetIFF2(r.iff2);
    cpu_.Regs[C::R] = r.r;
    cpu_.set_reg16(C::F, C::A, r.af);
    cpu_.set_reg16(C::SPl, C::SPh, r.sp);
    cpu_.SetInterruptMode(r.im);
    cpu_.set_reg16(C::PCl, C::PCh, r.pc);
    shadow_ = false;
    reset_decoder();
  }

  // ---- TapeDeckStatus ----
  [[nodiscard]] std::size_t media_slot() const override { return tape_slot_; }
  [[nodiscard]] bool loaded() const override { return tape_loaded(); }
  [[nodiscard]] bool playing() const override { return tape_playing(); }
  [[nodiscard]] int current_block() const override { return deck_.loaded() ? deck_.current_block() : -1; }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    for (const auto& b : deck_.blocks()) {
      std::string title;
      for (const auto& [k, v] : b.info) {
        if (k == devices::TapeInfo::Title) {
          title = v;
        }
      }
      out.push_back(title.empty() ? devices::tape_block_type_name(b.type) : title);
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
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};
  }

  // ---- DriveLight, DriveActivity and DiskInfo ----
  [[nodiscard]] bool disk_active() const {
    if (!disk_fitted_) {
      return false;
    }
    for (const auto& d : video_drives_) {
      if (d.motor_on) {
        return true;
      }
    }
    return micropolis_.motor_on();
  }
  [[nodiscard]] bool light_on() const override { return tape_playing() || disk_active(); }
  [[nodiscard]] std::string light_label() const override { return disk_active() ? "Disk" : "Tape"; }
  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    if (!disk_fitted_) {
      return out;
    }
    for (std::size_t d = 0; d < kDiskCount; ++d) {
      const auto& mechanism = micropolis_.drive(static_cast<int>(d)).mechanism;
      DriveActivity::Drive a;
      a.kind = "5.25inch";
      a.motor = mechanism.motor_on;
      a.disk = mechanism.disk != nullptr;
      a.steps = mechanism.steps_taken;
      a.step_ms = 20;
      out.push_back(a);
    }
    for (const auto& mechanism : video_drives_) {
      DriveActivity::Drive a;
      a.kind = "5.25inch";
      a.motor = mechanism.motor_on;
      a.disk = mechanism.disk != nullptr;
      a.steps = mechanism.steps_taken;
      a.step_ms = 6;
      out.push_back(a);
    }
    return out;
  }
  [[nodiscard]] int disk_drives() const override {
    return disk_fitted_ ? static_cast<int>(kDiskCount + kVideoCount) : 0;
  }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    if (!disk_fitted_ || drive < 0 ||
        static_cast<std::size_t>(drive) >= kDiskCount + kVideoCount) {
      return {};
    }
    if (static_cast<std::size_t>(drive) < kDiskCount) {
      const auto& mechanism = micropolis_.drive(drive).mechanism;
      return {mechanism.current_cylinder(), mechanism.motor_on};
    }
    const auto& mechanism = video_drives_[static_cast<std::size_t>(drive) - kDiskCount];
    return {mechanism.current_cylinder(), mechanism.motor_on};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    if (!disk_fitted_ || drive < 0 ||
        static_cast<std::size_t>(drive) >= kDiskCount + kVideoCount) {
      return std::nullopt;
    }
    if (static_cast<std::size_t>(drive) < kDiskCount) {
      const auto d = static_cast<std::size_t>(drive);
      const devices::FluxDisk* disk = micropolis_.drive(drive).mechanism.disk.get();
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
    const auto v = static_cast<std::size_t>(drive) - kDiskCount;
    const devices::FluxDisk* disk = video_drives_[v].disk.get();
    if (disk == nullptr) {
      return std::nullopt;
    }
    if (disk != video_report_disk_[v] || disk->changes() != video_report_changes_[v]) {
      video_report_disk_[v] = disk;
      video_report_changes_[v] = disk->changes();
      std::string name;
      if (const auto c = video_disks_[v].current(); c && *c < video_disks_[v].entries().size()) {
        name = video_disks_[v].entries()[*c].name;
      }
      video_report_[v] = devices::disk_info_report(devices::analyse_disk(*disk), std::move(name));
    }
    return video_report_[v];
  }

  // ---- OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return sorcerer::keyboard_rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"sorcerer"}; }

  // ---- Debuggable, Disassembler, Tracer and ExecHooks ----
  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& c = cpu_;
    using C = Cpu;
    const auto r16 = [&](std::uint16_t lo, std::uint16_t hi) -> std::uint64_t { return c.reg16(lo, hi); };
    return {{"A", c.Regs[C::A], 8},
            {"F", c.Regs[C::F], 8},
            {"AF", r16(C::F, C::A), 16},
            {"BC", r16(C::C, C::B), 16},
            {"DE", r16(C::E, C::D), 16},
            {"HL", r16(C::L, C::H), 16},
            {"IX", r16(C::Ixl, C::Ixh), 16},
            {"IY", r16(C::Iyl, C::Iyh), 16},
            {"SP", r16(C::SPl, C::SPh), 16},
            {"PC", r16(C::PCl, C::PCh), 16},
            {"I", c.Regs[C::I], 8},
            {"R", c.Regs[C::R], 8},
            {"Shadow AF", r16(C::F_s, C::A_s), 16},
            {"Shadow BC", r16(C::C_s, C::B_s), 16},
            {"Shadow DE", r16(C::E_s, C::D_s), 16},
            {"Shadow HL", r16(C::L_s, C::H_s), 16},
            {"IM", static_cast<std::uint64_t>(c.InterruptMode()), 8},
            {"IFF1", c.IFF1() ? 1u : 0u, 1},
            {"IFF2", c.IFF2() ? 1u : 0u, 1},
            {"PORTFE", portfe_, 8}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& c = cpu_;
    using C = Cpu;
    const auto v16 = static_cast<std::uint16_t>(value);
    const auto v8 = static_cast<std::uint16_t>(value & 0xFF);
    const std::array<std::pair<std::string_view, std::uint16_t>, 4> regs = {
        {{"A", C::A}, {"F", C::F}, {"I", C::I}, {"R", C::R}}};
    for (const auto& [n, r] : regs) {
      if (name == n) {
        c.Regs[r] = v8;
        return true;
      }
    }
    const std::array<std::pair<std::string_view, std::pair<std::uint16_t, std::uint16_t>>, 8> pairs = {
        {{"AF", {C::F, C::A}},
         {"BC", {C::C, C::B}},
         {"DE", {C::E, C::D}},
         {"HL", {C::L, C::H}},
         {"IX", {C::Ixl, C::Ixh}},
         {"IY", {C::Iyl, C::Iyh}},
         {"SP", {C::SPl, C::SPh}},
         {"PC", {C::PCl, C::PCh}}}};
    for (const auto& [n, pair] : pairs) {
      if (name == n) {
        c.set_reg16(pair.first, pair.second, v16);
        return true;
      }
    }
    if (name == "PORTFE") {
      portfe_ = static_cast<std::uint8_t>(v8);
      return true;
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(now()); }

  [[nodiscard]] std::string cpu_name() const override { return "Z80"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    auto d =
        devices::disassemble_z80(static_cast<std::uint16_t>(address), [this](std::uint16_t a) { return peek_bus(a); });
    return {std::move(d.text), d.length};
  }
  [[nodiscard]] std::string trace_header() const override { return devices::kZ80TraceHeader; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override { trace_sink_ = std::move(sink); }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override { exec_hook_ = std::move(hook); }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_hook_ = std::move(hook);
    return true;
  }
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override {
    port_write_hook_ = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_hook_ = std::move(hook);
    return true;
  }

  // ---- Printer ----
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }

  // ---- MemoryDomains ----
  struct SystemBusDomain final : MemoryDomain {
    SorcererCore* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return m->peek_bus(static_cast<std::uint16_t>(a));
    }
    void poke(std::uint64_t a, std::uint8_t v) override { m->write(static_cast<std::uint16_t>(a), v); }
  };

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      ram_domain_.rebind(ram_);
      video_domain_.rebind(video_ram_);
      pcg_domain_.rebind(pcg_);
      rom_domain_.rebind(monitor_rom_);
      char_domain_.rebind(char_rom_);
      bus_domain_.m = this;
      domain_ptrs_ = {&ram_domain_, &bus_domain_, &video_domain_, &pcg_domain_, &rom_domain_, &char_domain_};
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  // ---- the machine ----
  Cpu cpu_;
  ControllerDefinition controller_def_;
  devices::CrtMonitor monitor_;
  devices::StereoSynth synth_;
  devices::Dac8 dac_;
  Model model_ = Model::Sorcerer;
  std::vector<std::uint8_t> ram_, video_ram_, pcg_, monitor_rom_, char_rom_, rom_pac_;
  std::array<std::uint8_t, 0x400> boot_rom_{};
  std::array<std::uint32_t, static_cast<std::size_t>(kVisibleDots) * kVisibleLines> picture_{};
  std::string rom_name_, snapshot_name_;
  bool disk_fitted_ = false;

  std::uint8_t portfe_ = 0, uart_format_ = 0, parallel_data_ = 0;
  bool shadow_ = true, rs232_ = false, baud_1200_ = false;
  bool auto_tape_ = true, accelerate_ = true, printer_fitted_ = false;
  bool power_held_ = false, reset_held_ = false, shift_lock_ = false, shift_lock_held_ = false;
  int render_line_ = 0;
  Display display_ = Display::Monitor;
  std::uint32_t ink_ = kInk;
  bool render_video_ = true;
  bool polled_ = false;
  std::int64_t frame_base_ = 0;

  std::array<std::uint8_t, 16> key_state_{};
  std::array<std::array<int, 5>, 16> key_index_{};
  std::array<bool, 6> tape_held_{};
  std::vector<std::size_t> tape_buttons_;
  std::size_t btn_reset_ = 0, btn_power_ = 0;

  // UART and cassette
  bool rx_line_ = true;
  int rx_state_ = kRxIdle, rx_clock_ = 0, rx_bit_ = 0, rcp_count_ = 0;
  std::uint8_t rx_data_ = 0, rx_byte_ = 0;
  bool rx_rda_ = false, rx_overrun_ = false, rx_framing_ = false;
  bool cass_level_ = false;
  bool cass_playing_ = false;
  std::int64_t cass_tick_index_ = 0;
  bool pll_locked_ = false;
  std::int64_t pll_grid_ = 0, pll_period_ = 0, pll_count_ = 0, pll_sum_ = 0;
  std::int64_t next_cass_tick_ = 0;
  std::uint8_t tx_holding_ = 0, tx_shift_ = 0;
  bool tx_line_ = true, tx_tbmt_ = true, tx_fsk_on_ = false, tx_fsk_level_ = true;
  int tx_state_ = kTxIdle, tx_clock_ = 0, tx_bit_ = 0, tx_rcp_count_ = 0, tx_cell_tick_ = 0;

  // tape
  TapeLink tape_link_ = [this] {
    TapeLink l;
    l.m = this;
    return l;
  }();
  devices::TapeDeck deck_{tape_link_, static_cast<double>(kCpuHz) / 3'500'000.0};
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::optional<std::size_t> in_deck_;

  // disks
  static constexpr std::size_t kDiskCount = static_cast<std::size_t>(sorcerer::MicropolisController::kDrives);
  sorcerer::MicropolisController micropolis_;
  std::array<MediaQueue<std::shared_ptr<devices::FluxDisk>>, kDiskCount> disks_;
  std::array<std::optional<std::size_t>, kDiskCount> in_drive_;
  mutable std::array<const devices::FluxDisk*, kDiskCount> report_disk_{};
  mutable std::array<std::uint64_t, kDiskCount> report_changes_{};
  mutable std::array<std::optional<DiskInfo::Report>, kDiskCount> report_;
  static constexpr std::size_t kVideoCount = 2;
  devices::Wd1772 fdc2_;
  std::array<devices::FloppyDrive, kVideoCount> video_drives_;
  std::array<MediaQueue<std::shared_ptr<devices::FluxDisk>>, kVideoCount> video_disks_;
  std::array<std::optional<std::size_t>, kVideoCount> in_video_;
  mutable std::array<const devices::FluxDisk*, kVideoCount> video_report_disk_{};
  mutable std::array<std::uint64_t, kVideoCount> video_report_changes_{};
  mutable std::array<std::optional<DiskInfo::Report>, kVideoCount> video_report_;
  std::uint8_t video_port2c_ = 0;
  bool video_wait_ = false, video_drq_off_ = true, video_intrq_off_ = true;
  std::int64_t video_fdc_phase_ = 0;

  // media
  std::vector<MediaSlot> media_slots_{{"tape", "Tape", {"wav", "csw", "tzx", "tap", "tape"}},
                                      {"rom", "ROM-PAC (&C000-&DFFF)", {"bin", "rom"}},
                                      {"snapshot", "Snapshot (.snp)", {"snp"}, false}};
  const std::size_t tape_slot_ = 0, rom_slot_ = 1, snapshot_slot_ = 2;
  std::size_t disk_slot_ = 3;
  std::size_t video_slot_ = 5;

  // output
  std::span<const std::int16_t> audio_;
  static constexpr std::size_t kPrintedRoom = 4096;
  std::vector<std::uint8_t> printed_;
  FrameCounters counters_;

  // the debugger's hooks
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_hook_;

  // memory domains
  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain video_domain_{"Video RAM", {}};
  ByteSpanDomain pcg_domain_{"Character RAM", {}};
  ByteSpanDomain rom_domain_{"Monitor ROM", {}, false};
  ByteSpanDomain char_domain_{"Character ROM", {}, false};
  SystemBusDomain bus_domain_;
  std::vector<MemoryDomain*> domain_ptrs_;
};

std::uint8_t Link::FetchMemory(std::uint16_t a) { return m->read(a); }

std::uint8_t Link::ReadMemory(std::uint16_t a) {
  if (m->ram_hook_) [[unlikely]] {
    m->ram_hook_(a, false); // the debugger's Read watchpoints (data reads, not opcode fetches)
  }
  return m->read(a);
}

void Link::WriteMemory(std::uint16_t a, std::uint8_t v) {
  if (m->ram_hook_) [[unlikely]] {
    m->ram_hook_(a, true); // the debugger's Write watchpoints
  }
  m->write(a, v);
}

std::uint8_t Link::ReadHardware(std::uint16_t port) { return m->in(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t v) { m->out(port, v); }

// Before the first byte of each instruction: the debugger's hooks and the tracer.
void Link::OnExecFetch(std::uint16_t a) {
  if (!m->exec_hook_ && !m->step_hook_ && !m->trace_sink_) {
    return;
  }
  const auto pc = static_cast<std::uint16_t>(m->cpu_.reg16(Cpu::PCl, Cpu::PCh));
  if (m->trace_sink_) {
    char registers[96];
    std::snprintf(registers, sizeof registers, "A:%02X F:%02X BC:%04X DE:%04X HL:%04X SP:%04X Cy:%llu",
                  m->cpu_.Regs[Cpu::A], m->cpu_.Regs[Cpu::F], m->cpu_.reg16(Cpu::C, Cpu::B),
                  m->cpu_.reg16(Cpu::E, Cpu::D), m->cpu_.reg16(Cpu::L, Cpu::H), m->cpu_.reg16(Cpu::SPl, Cpu::SPh),
                  static_cast<unsigned long long>(m->now()));
    char at[8];
    std::snprintf(at, sizeof at, "$%04X", a);
    m->trace_sink_({std::string(at) + "  " + m->disassemble(a).text, registers});
  }
  if (m->exec_hook_) {
    m->exec_hook_(a);
  }
  if (m->step_hook_) {
    m->step_hook_({pc, static_cast<std::uint64_t>(m->cpu_.reg16(Cpu::SPl, Cpu::SPh)), false});
  }
}

class SorcererFactory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "Exidy ");
    presets.push_back({"sorcerer-micropolis",
                       "Exidy Sorcerer with Micropolis drives",
                       "The Sorcerer with the Micropolis disk system.",
                       {{"model", emu::SettingValue(std::string("Sorcerer"))},
                        {"disk", emu::SettingValue(std::string("Micropolis"))}}});
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"sorcerer",
                                "",
                                "Exidy Sorcerer",
                                "Exidy Sorcerer",
                                "Vitrine contributors",
                                "The Exidy Sorcerer and Sorcerer II: a Z80 home computer with a 64 x 30 character "
                                "display, user-defined graphics, ROM-PAC cartridges, a cassette interface, and "
                                "the Micropolis disk system for CP/M (with the video/disk unit's FD1793).",
                                "Exidy", 1978};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80, 2.1 MHz", "discrete logic, characters the program can draw", "", "48K",
         "cassette, cartridge, disk"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"sorcerer.exmo1_1",
         "Sorcerer monitor ROM, first half (&E000-&E7FF)",
         true,
         {{"72fcad6dd1ed5ec0527f967604401284d0e4b6a1", 2048, "EXMO1 1.1e (exmo1-1.1e)", KnownDump::Status::Ideal}}},
        {"sorcerer.exmo1_2",
         "Sorcerer monitor ROM, second half (&E800-&EFFF)",
         true,
         {{"c68bed7344091bca135e427b4793cc7d49ca01be", 2048, "EXMO1 2.2e (exmo1-2.2e)", KnownDump::Status::Ideal}}},
        {"sorcerer.exchr1",
         "Sorcerer character ROM (128 characters, &F800-&FBFF)",
         true,
         {{"2bf07a59c506b6e0c01ec721fb7b747b20f5dced", 1024, "EXCHR-1.20d", KnownDump::Status::Ideal}}},
        {"sorcerer.exm011_1",
         "Sorcerer II monitor ROM, first half (&E000-&E7FF)",
         false,
         {{"d7e0ada64d72d33e0790690be86a36020b41fd0d", 2048, "EXM011 1.1e (exm011-1.1e)", KnownDump::Status::Ideal}}},
        {"sorcerer.exm011_2",
         "Sorcerer II monitor ROM, second half (&E800-&EFFF)",
         false,
         {{"b94127bfe99e5dc1cf5dbbb7d1b099b0ca036cd0", 2048, "EXM011 2.2e (exm011-2.2e)", KnownDump::Status::Ideal}}},
        {"sorcerer.exmon12_1",
         "EXMON 1.2 monitor ROM, first half (&E000-&E7FF)",
         false,
         {{"9b8cd779019bd736595af888dc86b1ec0e7066c2", 2048, "EXMON 1.2 ex1-2.1e (CRC 7f915d7b)",
           KnownDump::Status::Ideal}}},
        {"sorcerer.exmon12_2",
         "EXMON 1.2 monitor ROM, second half (&E800-&EFFF)",
         false,
         {{"c3130a34365a1a7c5ef63188ade90a17780d7b0a", 2048, "EXMON 1.2 ex1-2.2e (CRC dc859453)",
           KnownDump::Status::Ideal}}},
        {"sorcerer.dwmon22a_1",
         "DWMON 2.2A monitor ROM, first half (&E000-&E7FF)",
         false,
         {{"6b999738c160557452fc25cbbe9339cfe651768b", 2048, "DWMON 2.2A dwmon22a.1e (CRC 82f78769)",
           KnownDump::Status::Ideal}}},
        {"sorcerer.dwmon22a_2",
         "DWMON 2.2A monitor ROM, second half (&E800-&EFFF)",
         false,
         {{"e687bc9669c310a3d2debb87f79d168017f35f34", 2048, "DWMON 2.2A dwmon22a.2e (CRC 6239871b)",
           KnownDump::Status::Ideal}}},
        {"sorcerer.dwmon22c_1",
         "DWMON 2.2C monitor ROM, first half (&E000-&E7FF)",
         false,
         {{"ebedbce7454007f5a02fafe449fd09169173d7b3", 2048, "DWMON 2.2C dwmon22c.1e (CRC a22db498)",
           KnownDump::Status::Ideal}}},
        {"sorcerer.dwmon22c_2",
         "DWMON 2.2C monitor ROM, second half (&E800-&EFFF)",
         false,
         {{"7f23dd308f34b6d795d6df06f2387dfd17f69edd", 2048, "DWMON 2.2C dwmon22c.2e (CRC 7b22b65a)",
           KnownDump::Status::Ideal}}},
        {"sorcerer.ddmon13_1",
         "DDMON 1.3 monitor ROM, first half (&E000-&E7FF)",
         false,
         {{"c927762b29a281b7c13d59bb17ea56494c64569b", 2048, "DDMON 1.3 ddmon.1e (CRC 6ce481da)",
           KnownDump::Status::Ideal}}},
        {"sorcerer.ddmon13_2",
         "DDMON 1.3 monitor ROM, second half (&E800-&EFFF)",
         false,
         {{"0808018830fac15cceaed8ff2b19900f77447470", 2048, "DDMON 1.3 ddmon.2e (CRC 50069b13)",
           KnownDump::Status::Ideal}}},
        {"sorcerer.adsmon_1",
         "ADSMON monitor ROM, first half (&E000-&E7FF)",
         false,
         {{"bdae1d87b9e8ae2cae11663acd349b9ed2387094", 2048, "ADSMON adsmon.1e (CRC 460f981a)",
           KnownDump::Status::Ideal}}},
        {"sorcerer.adsmon_2",
         "ADSMON monitor ROM, second half (&E800-&EFFF)",
         false,
         {{"3fc14306e83d73b9b9afd9b543566e52ba3e008f", 2048, "ADSMON adsmon.2e (CRC cb3f1dda)",
           KnownDump::Status::Ideal}}},
        {"sorcerer.tvimonc15_1",
         "TVI-MON C V1.5 monitor ROM, first half (&E000-&E7FF)",
         false,
         {{"3dee821270a0d83453b18baed88a024dfd0d7a6c", 2048, "TVI-MON C V1.5 tvc-1.1e (CRC efc15a18)",
           KnownDump::Status::Ideal}}},
        {"sorcerer.tvimonc15_2",
         "TVI-MON C V1.5 monitor ROM, second half (&E800-&EFFF)",
         false,
         {{"dcfd916558e3e3be22091c5558ea633c332cf6c7", 2048, "TVI-MON C V1.5 tvc-2.2e (CRC bc194487)",
           KnownDump::Status::Ideal}}},
        {"sorcerer.esag13b_right",
         "ESAG 1.3/B monitor ROM, first half (&E000-&E7FF)",
         false,
         {{"9263b0c5f059b70799e0704aa18437b04487e1b0", 4096, "ESAG 1.3/B right.1e (CRC 95586fea)",
           KnownDump::Status::Ideal}}},
        {"sorcerer.esag13b_left",
         "ESAG 1.3/B monitor ROM, second half (&E800-&EFFF)",
         false,
         {{"e9421e8eeaa5945d0e1e5135058bfe9796db8458", 4096, "ESAG 1.3/B left.2e (CRC 153d1628)",
           KnownDump::Status::Ideal}}},
        {"sorcerer.smn65813c_1",
         "Standard Monitor 658 ver 1.3/C, first half (&E000-&E7FF)",
         false,
         {{"6b88f9911b897825b10f8184ddf27af5d8cbdc4d", 2048, "SM658 13c.1e (CRC c3c56505)", KnownDump::Status::Ideal}}},
        {"sorcerer.smn65813c_2",
         "Standard Monitor 658 ver 1.3/C, second half (&E800-&EFFF)",
         false,
         {{"302096c500cc87f0441f000a01b5ddfa3c102662", 2048, "SM658 13c.2e (CRC e1ac92a8)", KnownDump::Status::Ideal}}},
        {"sorcerer.diskboot",
         "Sorcerer Micropolis disk boot ROM (&BC00-&BCFF)",
         false,
         {{"cd1ef5fb0312cd1640e0853d2442d7d858bc3e3b", 256, "DiskBoot (1979)(Exidy Inc.)", KnownDump::Status::Ideal}}},
        {"sorcerer.videodisk",
         "Sorcerer video/disk unit boot ROM (&BF00-&BFFF)",
         false,
         {{"99678e3cc4f315a0cf7d52aae511e405dc314190", 256, "boot.bin (video/disk unit)", KnownDump::Status::Ideal}}},
        {"sorcerer.basic",
         "Standard BASIC ROM-PAC (8K), put in for a BASIC tape that is started",
         false,
         {{"d9e6d50b97b6777720ca32c31760ed3d62dbe3fd", 8192, "exidy standard basic v1.rom", KnownDump::Status::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<SorcererCore>(params);
  }
  [[nodiscard]] std::vector<std::string> per_model_sync_keys() const override { return {"ram", "monitor"}; }
  [[nodiscard]] std::map<std::string, SettingValue> model_sync_defaults(std::string_view /*model*/) const override {
    return {{"ram", std::string("48")}, {"monitor", std::string("EXMON 1.1")}};
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> b{
        {"Key Shift", "Left Shift, Right Shift"},
        {"Key Shift Lock", "CapsLock"},
        {"Key Control", "Left Ctrl, Right Ctrl"},
        {"Key Graphic", "Left Alt"},
        {"Key Stop", "Escape"},
        {"Key Select", "F2"},
        {"Key Skip", "Tab"},
        {"Key Repeat", "F4"},
        {"Key Clear", "F5"},
        {"Key Space", "Space"},
        {"Key Line Feed", "F6"},
        {"Key Return", "Return, Keypad Enter"},
        {"Key Underscore", "Backspace"},
        {"Key Minus", "-"},
        {"Key Caret", "="},
        {"Key Semicolon", ";"},
        {"Key Colon", "'"},
        {"Key Comma", ","},
        {"Key Period", "."},
        {"Key Slash", "/"},
        {"Key Left Bracket", "["},
        {"Key Right Bracket", "]"},
        {"Key At", "`"},
        {"Key Backslash", "\\"},
        {"Key Pad Minus", "Keypad -"},
        {"Key Pad Slash", "Keypad /"},
        {"Key Pad Star", "Keypad *"},
        {"Key Pad Plus", "Keypad +"},
        {"Key Pad Period", "Keypad ."},
        {"Key Pad Equals", "NumLock"},
    };
    for (char c = '0'; c <= '9'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
      b[std::string("Key Pad ") + c] = std::string("Keypad ") + c;
    }
    for (char c = 'A'; c <= 'Z'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    return b;
  }
};

} // namespace

const emu::CoreFactory& sorcerer_factory() {
  static const SorcererFactory factory;
  return factory;
}

} // namespace vitrine::cores
