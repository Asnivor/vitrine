// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Robbbert, Nigel Barnes
// Derived from: MAME @ db241df3f0 src/mame/camputers/camplynx.cpp (the banking tables, the ports, the video layout)
//               and src/lib/formats/camplynx_cas.cpp, camplynx_dsk.cpp (the tape and disk formats)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Camputers Lynx: a Z80A at 4 MHz (6 MHz on the 128K), a Motorola 6845 CRT controller, and a bitmap made of
// three colour planes plus an alternative green one. Written from the machine's documentation (Granada's "Lynx
// Computing", the DOS manual, PCW's March 1983 review) and from MAME's camplynx driver (BSD-3-Clause, Robert
// and Nigel Barnes), which is followed for the banking, the video and the ports; the .tap and .ldf formats are
// MAME's too (camplynx_cas.cpp, camplynx_dsk.cpp). See docs/lynx.md.
//
// The machine: the 6845 is clocked from the video dot clock divided by 8 (750 kHz on the 48K/96K, whose pixels
// come at 6 MHz; 1.5 MHz on the 128K, whose 512-pixel line comes at 12 MHz), scanning 32 characters of a 48
// character line (64 of 96 on the 128K) into a 256 x 256 (512 x 256) picture of three colour planes. The ROM
// draws its text into the bitmap itself, so there is no character generator: the 6845 only walks the planes.
// The 6845's VSYNC drives the Z80's /INT (MAME notes the machine was meant to use the CURS pin, which does not
// work; CP/M needs the interrupt VSYNC gives). The keyboard is ten lines read at ports &80, &180 ... &980; the
// cassette is a bit at &80 (48K) or &82 (128K) and its output at &84; the speaker is a 6-bit DAC at &84 too.
// The 96K and 128K add an FD1793 at &50-&57 and its control latch at &58, with the DOS ROM at &E000.

#include "cores/lynx/lynx.h"

#include "common/hash.h"
#include "cores/lynx/disk.h"
#include "cores/lynx/keyboard.h"
#include "cores/lynx/tap.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/sound/dac/dac8.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/crtc6845/crtc6845.h"
#include "devices/video/tv_decoder/rgb_television.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <initializer_list>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;

enum class Model { Lynx48, Lynx96, Lynx128 };

// The three machines, worked out before the chips are made.
struct Setup {
  Model model = Model::Lynx48;
  std::vector<std::uint8_t> rom;  // 64K: the BASIC ROMs at &0000-&5FFF, the DOS ROM at &E000
  bool is_128k = false;
  int cpu_hz = 4'000'000;
  int crtc_step_num = 16, crtc_step_den = 3;  // CPU cycles a character takes (16/3 = 4 MHz / 750 kHz)
  bool has_disk = false;
};

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The machine. The 48K and the 96K are one design (4 MHz, a 256 x 248 picture, the 96K with a "
               "4K extension ROM and the disk interface). The 128K is a different machine inside: a 6 MHz Z80, "
               "a 512 x 248 picture and tapes at twice the speed.",
               "48K", {{"48K", "Lynx 48K"}, {"96K", "Lynx 96K"}, {"128K", "Lynx 128K"}});
    s.add_enum("rom_set", "48K ROM set",
               "The two BASIC ROMs the 48K shipped with. Set 2 is a later pair (Lynx 48.11/48.12).", "Set1",
               {{"Set1", "Set 1"}, {"Set2", "Set 2 (48.11/48.12)"}});
    s.add_enum("rom", "96K extension ROM",
               "The ROM in the 96K's third socket: Camputers' original 4K, the Scorpion extensions (its extra "
               "commands: XOR, SON/SOFF, MCOPY, ZERODIM and the rest) or the Danish extensions.",
               "Original", {{"Original", "Original"}, {"Scorpion", "Scorpion"}, {"Danish", "Danish"}});
    s.add_bool("accelerate_loaders", "Accelerate loaders",
               "While the ROM's tape loader polls the cassette input waiting for the next edge, the tape is "
               "moved on to just before it, with the loader's own counters stepped as they would have been: "
               "every bit is still timed from the signal, in a fraction of the time. Off, it loads in real time.",
               true);
    s.add_enum("tap_speed", "Speed of .tap files",
               "A .tap has no speed of its own. The 128K's tapes are twice as fast as the other models'. For a 48K tape "
               "on the 128K, loaded after TAPE 0, choose the 48K's.",
               "Model", {{"Model", "The model's own"}, {"48K", "The 48K's and 96K's"}, {"128K", "The 128K's"}});
    s.add_bool("auto_tape", "Auto-play tape",
               "The tape runs and stops as the ROM switches the cassette motor on and off.", true);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_int("volume", "Volume", "The speaker's volume.", 75, 0, 100);
    s.add_enum("display", "Display", "What is connected: a colour monitor, a green-screen one, or a colour television.",
               "Colour", {{"Colour", "Colour monitor"}, {"Green", "Green screen"}, {"Television", "Television"}});
    return s;
  }();
  return schema;
}

std::vector<std::uint8_t> require_firmware(const CoreCreateParams& params, const char* id, std::size_t size) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != size) {
    throw std::runtime_error(std::string("The Lynx needs its firmware ") + id +
                             " (see the firmware manager; docs/lynx.md lists the files).");
  }
  return std::move(*data);
}

// The ROMs the chosen machine needs, placed as MAME's camplynx driver places them (a 64K region: the BASIC ROMs
// at the bottom, the DOS ROM at &E000).
Setup make_setup(const CoreCreateParams& params) {
  const auto& sync = params.sync_settings;
  Setup s;
  s.rom.assign(0x10000, 0xFF);
  const auto& model = sync.get_string("model");
  if (model == "128K") {
    s.model = Model::Lynx128;
    s.is_128k = true;
    s.cpu_hz = 6'000'000;
    s.crtc_step_num = 4;
    s.crtc_step_den = 1;
    s.has_disk = true;
    const auto r1 = require_firmware(params, "lynx.lynx128_1", 0x2000);
    const auto r2 = require_firmware(params, "lynx.lynx128_2", 0x2000);
    const auto r3 = require_firmware(params, "lynx.lynx128_3", 0x2000);
    std::copy(r1.begin(), r1.end(), s.rom.begin() + 0x0000);
    std::copy(r2.begin(), r2.end(), s.rom.begin() + 0x2000);
    std::copy(r3.begin(), r3.end(), s.rom.begin() + 0x4000);
  } else {
    s.model = model == "96K" ? Model::Lynx96 : Model::Lynx48;
    const bool set2 = sync.get_string("rom_set") == "Set2";
    const auto r1 = require_firmware(params, set2 ? "lynx.lynx48_1b" : "lynx.lynx48_1", 0x2000);
    const auto r2 = require_firmware(params, set2 ? "lynx.lynx48_2b" : "lynx.lynx48_2", 0x2000);
    std::copy(r1.begin(), r1.end(), s.rom.begin() + 0x0000);
    std::copy(r2.begin(), r2.end(), s.rom.begin() + 0x2000);
    if (s.model == Model::Lynx96) {
      s.has_disk = true;
      const auto& rom = sync.get_string("rom");
      const char* id = rom == "Scorpion" ? "lynx.lynx96_scorpion"
                       : rom == "Danish" ? "lynx.lynx96_danish"
                                         : "lynx.lynx96_3";
      const std::size_t size = rom == "Original" ? 0x1000 : 0x2000;
      const auto ext = require_firmware(params, id, size);
      std::copy(ext.begin(), ext.end(), s.rom.begin() + 0x4000);
    }
  }
  if (s.has_disk) {
    const auto dos = require_firmware(params, "lynx.dosrom", 0x2000);
    std::copy(dos.begin(), dos.end(), s.rom.begin() + 0xE000);
  }
  return s;
}

class Lynx;

// The 6845's pins: the machine watches HSYNC and VSYNC and takes the interrupt from the latter.
struct CrtcListener {
  Lynx* lynx = nullptr;
  void crtc_hsync_on();
  void crtc_hsync_off() {}
  void crtc_vsync_on();
  void crtc_vsync_off();
  void crtc_hsync_final_character() {}
  int crtc_split_address(int, int) { return -1; }
  [[nodiscard]] bool crtc_has_split() const { return false; }
};
using Crtc = devices::Crtc6845<CrtcListener>;

struct Link {
  Lynx* m = nullptr;
  std::uint8_t FetchMemory(std::uint16_t a);
  std::uint8_t ReadMemory(std::uint16_t a);
  void WriteMemory(std::uint16_t a, std::uint8_t v);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t v);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t a);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};
using Cpu = devices::Z80<Link>;

// The video: one raster of the machine's own line and field, drawn a character at a time as the 6845 walks the
// planes. A field is 48 x 314 characters on the 48K/96K (384 x 314 pixels at 6 MHz) and 96 x 312 on the 128K
// (768 x 312 at 12 MHz), each line 64 us: about 50 Hz on both.
constexpr int kMaxRasterWidth = 96 * 8;
constexpr int kMaxRasterHeight = 400;
constexpr int kTopLine = 22;        // the first line a television shows after VSYNC
constexpr int kVisibleLines = 288;  // and how many

// One of the ROM's tape-polling loops, found in its bytes: where it starts, how long a pass takes and what it
// does. `counts`: the loop counts its passes in D (the loader's pulse measurement); `while_high`: it goes round
// while the cassette input is high.
struct TapeLoop {
  int address = -1;
  int period = 0;
  int m1s = 0;
  bool counts = false;
  bool while_high = false;
};

class Lynx final : public Core,
                   private MemoryDomains,
                   private MediaBay,
                   private OnScreenKeyboard,
                   private DriveLight,
                   private TapeDeckStatus,
                   private DriveActivity,
                   private DiskInfo,
                   private Debuggable,
                   private Disassembler,
                   private Tracer,
                   private ExecHooks {
  friend struct Link;
  friend struct CrtcListener;

public:
  explicit Lynx(const CoreCreateParams& params)
      : setup_(make_setup(params)), cpu_(Link{this}),
        deck_(tape_link_, static_cast<double>(setup_.cpu_hz) / 3'500'000.0),
        controller_def_("Camputers Lynx Controller") {
    const auto& sync = params.sync_settings;
    ram_.assign(setup_.is_128k ? 320u * 1024u : 256u * 1024u, 0);
    auto_tape_ = sync.get_bool("auto_tape");
    const auto& speed = sync.get_string("tap_speed");
    fast_taps_ = speed == "Model" ? setup_.is_128k : speed == "128K";
    accelerate_ = sync.get_bool("accelerate_loaders");
    media_slots_.assign({{"tape", "Tape", {"tap", "wav", "csw", "tzx"}}});
    if (setup_.has_disk) {
      disk_ = std::make_unique<lynx::Disk>(setup_.cpu_hz);
      disk_->set_drive_count(2);
      media_slots_.push_back({"disk1", "Disk drive 1", devices::with_flux_extensions({"ldf"})});
      media_slots_.push_back({"disk2", "Disk drive 2", devices::with_flux_extensions({"ldf"})});
    }
    for (const auto& key : lynx::kMatrix) {
      controller_def_.add_button(key.control, "Keyboard");
    }
    for (const auto& key : lynx::kMatrixLine9) {
      controller_def_.add_button(key.control, "Keyboard");
    }
    shift_lock_index_ = static_cast<int>(controller_def_.add_button("Key Shift Lock", "Keyboard"));
    for (const char* t : {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
      tape_buttons_.push_back(controller_def_.add_button(t, "Tape"));
    }
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    btn_power_ = controller_def_.add_button("Power", "Power");
    fill_key_index();

    synth_.set_rates(static_cast<double>(setup_.cpu_hz), kAudioSampleRate);
    nominal_cycles_ = setup_.is_128k ? 119'808 : 80'384;
    crtc_listener_.lynx = this;
    find_tape_loops();
    load_banking();
    put_settings(params.settings);
    power_on();
  }

  // ---- Core ----

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    render_ = flags.render_video;
    const bool power = input.pressed(btn_power_);
    const bool reset = input.pressed(btn_reset_);
    if (power && !power_held_) {
      power_on();
    } else if (!reset && reset_held_) {
      reset_machine();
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
    frame_done_ = false;
    frame_start_ = now();

    while (!frame_done_ && now() - frame_start_ < nominal_cycles_ * 2) {
      const auto t = now();
      if (t >= crtc_due()) {
        crtc_tick();
        continue;
      }
      if (reset_held_) {
        // the reset button held: the CPU waits while the rest of the machine runs on
        cpu_.TotalExecutedCycles += std::max<std::int64_t>(1, crtc_due() - t);
        continue;
      }
      cpu_.ExecuteOne();
    }
    const auto frame_cycles = now() - frame_start_;
    if (disk_) {
      disk_->catch_up(now());
    }
    const auto cycles = static_cast<std::uint32_t>(frame_cycles);
    audio_ = synth_.end_frame(cycles);
    if (!flags.render_audio) {
      audio_ = {};
    }
    cpu_.TotalExecutedCycles -= frame_cycles;
    frame_base_ += frame_cycles;
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, static_cast<std::uint64_t>(frame_cycles)};
  }

  [[nodiscard]] VideoView video() const override {
    // What a television shows of the raster, at 4:3: 52 us of the 64 us line, from 10.5 us after the start of
    // HSYNC (where the raster's left edge is), and 288 lines from the 22nd after VSYNC. The 256 (512) pixel
    // picture and the border round it sit inside that window on both line rates.
    const int raster = raster_width();
    const int lines = raster_height();
    const int left = raster * 21 / 128;
    const int width = raster * 13 / 16;
    const int top = lines > kTopLine + kVisibleLines / 2 ? kTopLine : 0;
    const int height = std::min(kVisibleLines, lines - top);
    const auto* shown = on_television_ != nullptr ? on_television_ : display_.data();
    const auto* pixels = shown + static_cast<std::ptrdiff_t>(top) * kMaxRasterWidth + left;
    return {pixels, width, height, kMaxRasterWidth, width, width * 3 / 4};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(setup_.cpu_hz), static_cast<std::uint64_t>(nominal_cycles_)};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    volume_ = static_cast<int>(s.get_int("volume"));
    dac_.set_volume(volume_);
    green_screen_ = s.get_string("display") == "Green";
    on_television_wanted_ = s.get_string("display") == "Television";
    show_on_television();
    if (green_screen_) {
      // a green phosphor: the planes' mix as brightness, in green
      for (int i = 0; i < 8; ++i) {
        const int level = ((i & 1) != 0 ? 106 : 0) + (((i >> 1) & 1) != 0 ? 150 : 0) + (((i >> 2) & 1) != 0 ? 106 : 0);
        const int green = std::min(255, level * 255 / 362);
        palette_[std::size_t(i)] = 0xFF000000u | (static_cast<std::uint32_t>(green / 4) << 8) |
                                   static_cast<std::uint32_t>(green);
      }
    } else {
      for (int i = 0; i < 8; ++i) {
        const auto r = (i & 1) != 0 ? 0xE0u : 0x00u;
        const auto g = (i & 2) != 0 ? 0xE0u : 0x00u;
        const auto b = (i & 4) != 0 ? 0xE0u : 0x00u;
        palette_[std::size_t(i)] = 0xFF000000u | (r << 16) | (g << 8) | b;
      }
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
    case ServiceId::DriveActivity:
      return disk_ ? static_cast<DriveActivity*>(this) : nullptr;
    case ServiceId::DiskInfo:
      return disk_ ? static_cast<DiskInfo*>(this) : nullptr;
    default:
      return nullptr;
    }
  }

public:
  void sync_state(StateArchive& ar) override {
    ar.section("lynx", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.section("machine", 2, [&] {
        ar.sync("frame_base", frame_base_);
        ar.sync("crtc_base", crtc_base_);
        ar.sync("crtc_index", crtc_index_);
        ar.sync("raster_line", raster_line_);
        ar.sync("bank_data", bank_data_);
        ar.sync("port80", port80_);
        ar.sync("wbyte", wbyte_);
        ar.sync("port58", port58_);
        ar.sync_array("bank_entry", std::span(bank_entry_));
        ar.sync("shift_lock", shift_lock_);
        // whether Shift Lock's key was down last frame, which its toggle is measured against (version 2): without it a
        // restored state took the next press differently
        if (ar.section_version() >= 2) {
          ar.sync("shift_lock_held", shift_lock_held_);
        }
        ar.sync("motor", motor_);
        ar.sync("tape_out", tape_out_);
        ar.sync("power_held", power_held_);
        ar.sync("reset_held", reset_held_);
        ar.sync_array("tape_held", std::span(tape_held_));
        ar.sync_array("matrix", std::span(matrix_));
        ar.sync_vector("ram", ram_);
      });
      crtc_.sync_state(ar);
      cpu_.sync_state(ar);
      dac_.sync_state(ar);
      synth_.sync_state(ar);
      ar.section("tape", 1, [&] {
        tapes_.sync_state(ar, "lynx/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
        deck_.sync_state(ar);
      });
      if (disk_) {
        ar.section("disks", 1, [&] {
          disk_->sync_state(ar);
          for (std::size_t d = 0; d < 2; ++d) {
            disks_[d].sync_state(ar, "lynx/disk" + std::to_string(d + 1));
            if (ar.is_reading() && disks_[d].current() != in_drive_[d]) {
              load_drive(d);
            }
          }
          for (auto& q : disks_) {
            for (auto& e : q.entries()) {
              e.value->sync_writes(ar);
            }
          }
        });
      }
      if (ar.is_reading()) {
        load_banking();
        // the picture buffers are not state: begin the next field from a blank one
        std::fill(picture_.begin(), picture_.end(), 0xFF000000u);
        std::fill(display_.begin(), display_.end(), 0xFF000000u);
        show_on_television();
      }
    });
  }

  // ---- the bus ----

  [[nodiscard]] std::uint8_t read(std::uint16_t a) const {
    const auto page = static_cast<std::size_t>(a >> 13);
    const auto entry = static_cast<std::size_t>(bank_entry_[page]);
    if (entry < 8) {
      return setup_.rom[entry * 0x2000 + (a & 0x1FFF)];
    }
    return ram_[entry * 0x2000 + (a & 0x1FFF)];
  }

  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t a) const { return read(a); }

  void write(std::uint16_t a, std::uint8_t v) {
    if (ram_access_hook_) [[unlikely]] {
      ram_access_hook_(a, true);
    }
    if (setup_.is_128k) {
      bank1_write(a, v);
    } else {
      bank6_write(a, v);
    }
  }

  // 48K/96K: a write lands in the user RAM and, while the video banks' CPU access is open, in four copies
  // across the video banks at once (MAME's bank6_w).
  void bank6_write(std::uint16_t a, std::uint8_t v) {
    if ((wbyte_ & 0x01) != 0) {
      ram_[0x10000u + a] = v;
    }
    const auto off = static_cast<std::uint16_t>(a & 0x5FFF);
    if ((wbyte_ & 0x22) == 0x02) {
      ram_[0x20000u | off] = v;
      ram_[0x22000u | off] = v;
      ram_[0x28000u | off] = v;
      ram_[0x2A000u | off] = v;
    }
    if ((wbyte_ & 0x44) == 0x04) {
      ram_[0x30000u | off] = v;
      ram_[0x32000u | off] = v;
      ram_[0x38000u | off] = v;
      ram_[0x3A000u | off] = v;
    }
  }

  // 128K: the same, with the reversed bit order (MAME's bank1_w).
  void bank1_write(std::uint16_t a, std::uint8_t v) {
    if ((wbyte_ & 0x01) != 0) {
      ram_[0x10000u + a] = v;
    }
    if ((wbyte_ & 0x22) == 0x02) {
      ram_[0x20000u + a] = v;
    }
    if ((wbyte_ & 0x44) == 0x04) {
      ram_[0x30000u + a] = v;
    }
    if ((wbyte_ & 0x08) != 0) {
      ram_[0x40000u + a] = v;
    }
  }

  // The banking port: the read banks are chosen by the port's read-enable lines; the write mask by its write
  // lines (and, on the 48K/96K, by the two video-access bits of port &80). After MAME's port7f_w.
  void port7f_write(std::uint8_t data) {
    bank_data_ = data;
    const auto active = static_cast<std::uint8_t>(data ^ 0x31);  // the lines made active high
    wbyte_ = static_cast<std::uint8_t>((active & 0x0F) | ((port80_ & 0x0C) << 3));
    const auto rbyte = static_cast<std::uint8_t>((active & 0x70) | (port80_ & 0x0C));
    switch (rbyte & 0x7C) {
    case 0x00:  // bank 0: the ROMs at the bottom and the DOS ROM at &E000
      set_banks({0, 1, 2, 3, 0, 1, 2, 7});
      break;
    case 0x20:  // bank 1: the user RAM
      set_banks({8, 9, 10, 11, 12, 13, 14, (port58_ & 0x10) != 0 ? 15 : 7});
      break;
    case 0x30:  // bank 0's low pages and the user RAM above
      set_banks({0, 1, 2, 11, 12, 13, 14, (port58_ & 0x10) != 0 ? 15 : 7});
      break;
    case 0x40:  // bank 2: the video planes
      set_banks({16, 17, 18, 19, 20, 21, 22, 23});
      break;
    case 0x44:  // bank 2 and the video expansion
      set_banks({24, 25, 26, 27, 28, 29, 30, 31});
      break;
    case 0x50:
      set_banks({0, 1, 2, 19, 20, 21, 22, 23});
      break;
    case 0x54:
      set_banks({0, 1, 2, 27, 28, 29, 30, 31});
      break;
    default:
      break;  // (not a combination the machine decodes: the banks stay as they were)
    }
  }

  // The 128K's banking port (MAME's port82_w): the bit order is reversed, and an inverter sits on two of the
  // read lines. The read code is the four read-enable lines, bank 4 highest.
  void port82_write(std::uint8_t data) {
    bank_data_ = data;
    const auto active = static_cast<std::uint8_t>(data ^ 0x8C);
    wbyte_ = static_cast<std::uint8_t>(((active >> 7) & 1) | ((active >> 5) & 2) | ((active >> 3) & 4) |
                                       ((active >> 1) & 8));
    auto rbyte = static_cast<std::uint8_t>(((active & 1) << 3) | ((active & 2) << 1) | ((active >> 1) & 2) |
                                           ((active >> 3) & 1));
    if ((rbyte & 0x02) != 0) {
      rbyte &= 0x07;  // an AND gate in IC82 drops the bank-4 read when bank 1 is selected
    }
    switch (rbyte) {
    case 0x00:
    case 0x01:
      set_banks({0, 1, 2, 3, 4, 5, 6, 7});
      break;
    case 0x02:
    case 0x0A:
      set_banks({8, 9, 10, 11, 12, 13, 14, 15});
      break;
    case 0x03:
    case 0x07:
    case 0x0B:
    case 0x0F:
      set_banks({0, 1, 2, 11, 12, 13, 14, (port58_ & 0x10) != 0 ? 15 : 7});
      break;
    case 0x04:
    case 0x06:
    case 0x0C:
    case 0x0E:
      set_banks({16, 17, 18, 19, 20, 21, 22, 23});
      break;
    case 0x05:
    case 0x0D:
      set_banks({0, 1, 2, 19, 20, 21, 22, 23});
      break;
    case 0x08:
      set_banks({32, 33, 34, 35, 36, 37, 38, 39});
      break;
    case 0x09:
      set_banks({0, 1, 2, 35, 36, 37, 38, 39});
      break;
    default:
      break;
    }
  }

  void set_banks(const std::array<int, 8>& entries) { bank_entry_ = entries; }
  void load_banking() {
    if (setup_.is_128k) {
      port82_write(bank_data_);
    } else {
      port7f_write(bank_data_);
    }
  }

  std::uint8_t port80_read() {
    std::uint8_t data = keyboard_line(0);
    if ((port80_ & 0x02) != 0) {
      // the cassette's input takes bit 0: high while the signal is low
      data = static_cast<std::uint8_t>((data & 0xFE) | (deck_playing_level() ? 0 : 1));
    }
    return data;
  }

  void port80_write(std::uint8_t data) {
    port80_ = data;
    const bool motor = (data & (setup_.is_128k ? 0x08 : 0x02)) != 0;
    if (motor != motor_) {
      motor_ = motor;
      if (auto_tape_ && deck_.loaded()) {
        if (motor && !deck_.playing() && !deck_.recording()) {
          deck_.play();
        } else if (!motor && deck_.playing()) {
          deck_.stop(false);
        }
      }
    }
    if (!setup_.is_128k) {
      port7f_write(bank_data_);
    }
  }

  std::uint8_t port82_read() {
    polled_ = true;
    // bit 2: the cassette's input, high while the signal is high; the rest floats high
    return static_cast<std::uint8_t>(0xFB | (deck_playing_level() ? 0x04 : 0x00));
  }

  // The speaker's DAC and the cassette's output share port &84: with the cassette enabled the byte's bit 5 is
  // the tape's square wave (MAME's port84_w), otherwise the six-bit DAC moves the speaker.
  void port84_write(std::uint8_t data) {
    if ((port80_ & (setup_.is_128k ? 0x08 : 0x02)) != 0) {
      const bool level = (data & 0x20) != 0;
      tape_out_ = level;
      deck_.record_level(level, now());
      return;
    }
    dac_.set_both(synth_, static_cast<std::uint32_t>(std::max<std::int64_t>(cpu_.TotalExecutedCycles, 0)),
                  static_cast<std::uint8_t>(data << 2));
  }

  void port58_write(std::uint8_t data) {
    // d4 selects which memory reads at &E000 (the DOS ROM or RAM): the banking is recomputed when it changes
    const bool eprom = (data & 0x10) != 0;
    const bool changed = eprom != ((port58_ & 0x10) != 0);
    port58_ = data;
    if (changed) {
      load_banking();
    }
    if (disk_) {
      disk_->control(data, now());
    }
  }

  // The keyboard lines: each key's bit reads low while it is down; SHIFT LOCK holds SHIFT down.
  [[nodiscard]] std::uint8_t keyboard_line(int line) {
    polled_ = true;
    if (line < 0 || line > 9) {
      return 0xFF;
    }
    auto value = matrix_[static_cast<std::size_t>(line)];
    if (line == 0 && shift_lock_) {
      value = static_cast<std::uint8_t>(value & ~0x80u);
    }
    return value;
  }

  std::uint8_t in(std::uint16_t port) {
    const auto low = static_cast<std::uint8_t>(port & 0xFF);
    // the keyboard lines: any port whose low byte is &80, bits 8-11 choosing the line
    if (low == 0x80) {
      const int line = (port >> 8) & 0x0F;
      if (line == 0 && !setup_.is_128k) {
        return port80_read();
      }
      return keyboard_line(line);
    }
    if (setup_.is_128k && low == 0x82) {
      return port82_read();
    }
    if (low == 0x86) {
      int value = 0xFF;
      crtc_.read_port(0x0200, value);
      return static_cast<std::uint8_t>(value);
    }
    if (low == 0x87) {
      int value = 0xFF;
      crtc_.read_port(0x0300, value);
      return static_cast<std::uint8_t>(value);
    }
    if (disk_ && (port & 0x7F) >= 0x50 && (port & 0x7F) <= 0x53) {
      std::uint8_t value = 0xFF;
      disk_->read(static_cast<int>(port & 3), now(), value);
      return value;
    }
    return 0xFF;
  }

  void out(std::uint16_t port, std::uint8_t v) {
    if (port_write_hook_) [[unlikely]] {
      port_write_hook_(port, v);
    }
    const auto low = static_cast<std::uint8_t>(port & 0xFF);
    if ((port & 0x7F) == 0x7F) {
      port7f_write(v);
      return;
    }
    switch (low) {
    case 0x80:
      port80_write(v);
      return;
    case 0x82:
      if (setup_.is_128k) {
        port82_write(v);
      }
      return;
    case 0x84:
      port84_write(v);
      return;
    case 0x86:
      crtc_.write_port(0x0000, v);
      return;
    case 0x87:
      crtc_.write_port(0x0100, v);
      return;
    default:
      break;
    }
    if ((port & 0x7F) == 0x58) {
      port58_write(v);
      return;
    }
    if (disk_ && (port & 0x7F) >= 0x50 && (port & 0x7F) <= 0x57) {
      disk_->write(static_cast<int>(port & 3), v, now());
    }
  }

  // ---- the video ----

  [[nodiscard]] std::int64_t crtc_due() const {
    return crtc_base_ + (crtc_index_ * setup_.crtc_step_num) / setup_.crtc_step_den;
  }

  void crtc_tick() {
    // (the device's pins and video pointer describe the character about to be clocked)
    if (crtc_.disptmg()) {
      draw_character(crtc_.c0(), crtc_.vma(), crtc_.ra());
    }
    crtc_.clock();
    if (crtc_.c0() == 0) {
      ++raster_line_;
      if (raster_line_ >= kMaxRasterHeight) {
        raster_line_ = 0;
      }
    }
    ++crtc_index_;
  }

  // One character's eight pixels: the three planes' bytes at the 6845's address for this character and scanline.
  void draw_character(int c0, int ma, int ra) {
    if (!render_) {
      return;
    }
    const int total = crtc_.reg(0) + 1;
    const int r2 = crtc_.reg(2);
    int x_char = (c0 - r2) % total;
    if (x_char < 0) {
      x_char += total;
    }
    const int x = x_char * 8;
    const int y = raster_line_;
    if (x + 8 > kMaxRasterWidth || y >= kMaxRasterHeight) {
      return;
    }
    // The plane's byte for this character: the row's start pointer (the 6845's MA at C0 = 0 of the line),
    // its raster line within the character row, and the character's place in the line. A character row is
    // 128 bytes on the 48K and 96K (32 characters of 4 lines) and 256 on the 128K (64 of 4): the plane is
    // 256 lines of 32 bytes, or 256 of 64.
    const int row_ma = ma - c0;
    std::size_t mem;
    std::size_t red_off, blue_off, green_off;
    if (setup_.is_128k) {
      mem = static_cast<std::size_t>(((row_ma << 2) + (ra << 6) + c0) & 0x3FFF);
      red_off = 0x20000;
      blue_off = 0x24000;
      green_off = (port80_ & 0x10) != 0 ? 0x2C000 : 0x28000;
    } else {
      mem = static_cast<std::size_t>(((row_ma << 2) + (ra << 5) + c0) & 0x1FFF);
      red_off = 0x2C000;
      blue_off = 0x28000;
      green_off = (port80_ & 0x10) != 0 ? 0x38000 : 0x3C000;
    }
    const std::uint8_t red = ram_[red_off + mem];
    const std::uint8_t blue = ram_[blue_off + mem];
    const std::uint8_t green = ram_[green_off + mem];
    auto* line = picture_.data() + static_cast<std::size_t>(y) * kMaxRasterWidth + static_cast<std::size_t>(x);
    for (int bit = 7; bit >= 0; --bit) {
      const int index = (((blue >> bit) & 1) << 2) | (((green >> bit) & 1) << 1) | ((red >> bit) & 1);
      line[7 - bit] = palette_[std::size_t(index)];
    }
  }

  [[nodiscard]] int raster_width() const { return std::clamp((crtc_.reg(0) + 1) * 8, 8, kMaxRasterWidth); }
  [[nodiscard]] int raster_height() const {
    const int lines = (crtc_.reg(4) + 1) * (crtc_.reg(9) + 1) + crtc_.reg(5);
    return std::clamp(lines, 1, kMaxRasterHeight);
  }

  void show_on_television() {
    if (!on_television_wanted_) {
      on_television_ = nullptr;
      return;
    }
    // a line of 64 us, of 384 or 768 dots, has 283.75 cycles of PAL's carrier, as a broadcast one
    const int dots = raster_width() > 384 ? 768 : 384;
    const devices::RgbTelevision::Signal signal{.pal = true, .carrier = 1135, .dots = dots * 4, .line = 0.75};
    on_television_ = television_.show(display_.data(), kMaxRasterWidth, kMaxRasterHeight, kMaxRasterWidth, signal);
  }

  void on_vsync() {
    // The field is complete: show it and begin the next (swapped in, so nothing is allocated).
    if (render_) {
      std::swap(picture_, display_);
      show_on_television();
      const auto width = static_cast<std::size_t>(raster_width());
      const auto height = static_cast<std::size_t>(raster_height());
      for (std::size_t y = 0; y < height && y < static_cast<std::size_t>(kMaxRasterHeight); ++y) {
        std::fill_n(picture_.data() + y * kMaxRasterWidth, width, 0xFF000000u);
      }
    }
    raster_line_ = 0;
    // The interrupt: one per VSYNC, held until the CPU acknowledges it (the machine's /INT follows the 6845's
    // VSYNC, which is three lines long; a latch keeps the ROM's handler from re-entering itself).
    irq_latched_ = true;
    cpu_.FlagI = true;
    if (now() - frame_start_ >= nominal_cycles_ / 2) {
      frame_done_ = true;
    }
  }
  void on_vsync_end() {}
  void on_hsync() {}

  // ---- loader acceleration ----

  // The ROM's polling loops, found by their bytes: the 48K/96K loader waits for the signal to go high at
  // &0CD9 (a 32-cycle pass) and counts the high time at &0CE3 (36 cycles, in D); the 128K's outer loop at
  // &0D7C also reads the keyboard between polls (61 cycles) and counts the low time at &0D89 (35 cycles).
  void find_tape_loops() {
    loops_.clear();
    const auto& rom = setup_.rom;
    const auto find = [&](std::initializer_list<std::uint8_t> pattern) {
      for (std::size_t i = 0; i + pattern.size() <= 0x8000; ++i) {
        if (std::equal(pattern.begin(), pattern.end(), rom.begin() + static_cast<std::ptrdiff_t>(i))) {
          return static_cast<int>(i);
        }
      }
      return -1;
    };
    if (setup_.is_128k) {
      if (const int wait = find({0xDB, 0x82, 0xCB, 0x57, 0x20, 0xF3}); wait >= 7) {
        loops_.push_back({wait - 7, 61, 9, false, true});
        if (const int count = find({0xDB, 0x82, 0x14, 0xCB, 0x57, 0x28}); count >= 0) {
          loops_.push_back({count, 35, 5, true, false});
        }
      }
      return;
    }
    if (const int wait = find({0xED, 0x58, 0xCB, 0x3B, 0x38, 0xFA}); wait >= 0) {
      loops_.push_back({wait, 32, 5, false, false});
    }
    if (const int count = find({0xED, 0x58, 0x14, 0xCB, 0x3B, 0x30}); count >= 0) {
      loops_.push_back({count, 36, 6, true, true});
    }
  }

  [[nodiscard]] bool deck_playing_level() { return deck_.playing() && deck_.ear_bit(now()); }

  // Skip the passes a polling loop would make while its level holds: the tape moves on to just before the next
  // edge and the loop's counter (D) and R step as they would have, so the loader measures the same pulse it
  // would have in real time and the same bytes are loaded.
  void accelerate(const TapeLoop& loop) {
    if (!accelerate_ || !deck_.playing()) {
      return;
    }
    const bool high = deck_.ear_bit(now());
    if (high != loop.while_high) {
      return;  // the loop would leave at once
    }
    const auto to_edge = deck_.cycles_to_next_edge(now());
    if (to_edge < 0) {
      return;
    }
    constexpr int kMarginPasses = 2;
    const auto passes = to_edge / loop.period - kMarginPasses;
    if (passes <= 0) {
      return;
    }
    const auto cycles = passes * loop.period;
    if (loop.counts) {
      cpu_.Regs[Cpu::D] = static_cast<std::uint16_t>((cpu_.Regs[Cpu::D] + passes) & 0xFF);
    }
    auto& r = cpu_.Regs[Cpu::R];
    r = static_cast<std::uint16_t>((r & 0x80) | ((r + passes * loop.m1s) & 0x7F));
    // The tape moves on at once, without spending the emulated time: the loader reads the same bits, in a
    // fraction of the load's length.
    deck_.advance(now(), cycles);
    ++accelerated_;
  }

  // ---- the tape ----

  struct TapeLink final : devices::TapeHost {
    Lynx* m = nullptr;
    [[nodiscard]] std::int64_t total_cycles() const override { return m->now(); }
  };

  void tape_button(int b) {
    switch (b) {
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
    in_deck_ = tapes_.current();
    const auto* e = tapes_.current_entry();
    deck_.eject();
    if (e != nullptr) {
      deck_.load(e->value);
    }
  }

  // ---- MediaBay: the tape, then the two disk drives ----

  static constexpr std::size_t kTapeSlot = 0, kDiskSlot1 = 1, kDiskSlot2 = 2;

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  [[nodiscard]] bool disk_slot(std::size_t slot) const { return disk_ && slot >= kDiskSlot1 && slot <= kDiskSlot2; }

  void load_drive(std::size_t d) {
    in_drive_[d] = disks_[d].current();
    const auto* e = disks_[d].current_entry();
    disk_->drive(static_cast<int>(d)).disk = e != nullptr ? e->value : nullptr;
  }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (disk_slot(slot)) {
      devices::FluxDisk flux;
      try {
        flux = lynx::load_ldf(image);
      } catch (const devices::DiskFormatError& e) {
        throw std::runtime_error(e.what());
      }
      const auto d = slot - kDiskSlot1;
      const auto hash = fnv1a64(std::as_bytes(std::span(image)));
      const auto at = disks_[d].add(std::move(name), hash, std::make_shared<devices::FluxDisk>(std::move(flux)));
      if (!disks_[d].current()) {
        select(slot, at);
      }
      return at;
    }
    if (slot != kTapeSlot) {
      throw std::out_of_range("no such slot on this Lynx");
    }
    std::vector<devices::TapeBlock> blocks;
    // the .tap has no signature: a name ending in .tap is the Lynx's; WAV, CSW and TZX are read by their own
    std::string extension;
    if (const auto dot = name.find_last_of('.'); dot != std::string::npos) {
      extension = name.substr(dot + 1);
      std::transform(extension.begin(), extension.end(), extension.begin(),
                     [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    }
    try {
      blocks = extension == "tap" ? lynx::read_lynx_tap(image, fast_taps_ ? 8000 : 4000)
                                  : devices::read_tape(image);
    } catch (const devices::TapeFormatError& e) {
      throw std::runtime_error(e.what());
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const auto at = tapes_.add(std::move(name), hash, std::move(blocks));
    if (!tapes_.current()) {
      select(slot, at);
    }
    return at;
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (disk_slot(slot)) {
      disk_->catch_up(now());
      disks_[slot - kDiskSlot1].set_current(index);
      load_drive(slot - kDiskSlot1);
      return;
    }
    if (slot != kTapeSlot) {
      return;
    }
    tapes_.set_current(index);
    load_tape();
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (disk_slot(slot)) {
      auto& q = disks_[slot - kDiskSlot1];
      if (q.current() == index) {
        select(slot, std::nullopt);
      }
      q.remove(index);
      in_drive_[slot - kDiskSlot1] = q.current();
      return;
    }
    if (slot != kTapeSlot) {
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
      return disks_[slot - kDiskSlot1].names();
    }
    return slot == kTapeSlot ? tapes_.names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (disk_slot(slot)) {
      return disks_[slot - kDiskSlot1].current();
    }
    return slot == kTapeSlot ? tapes_.current() : std::nullopt;
  }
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
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const auto* e = disk_slot(slot) ? disks_[slot - kDiskSlot1].current_entry() : nullptr;
    return e != nullptr ? std::optional<bool>(e->value->write_protected) : std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    const auto* e = disk_slot(slot) ? disks_[slot - kDiskSlot1].current_entry() : nullptr;
    if (e == nullptr) {
      return false;
    }
    e->value->write_protected = on;
    return true;
  }
  // A flux dump's files, one for each track, make a disk together.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    return disk_slot(slot) ? devices::merge_flux_streams(files) : std::nullopt;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (disk_slot(slot)) {
      const auto& q = disks_[slot - kDiskSlot1];
      if (index >= q.entries().size() || !q.entries()[index].value->has_writes()) {
        return std::nullopt;
      }
      if (auto captured = devices::written_capture(*q.entries()[index].value, q.entries()[index].name)) {
        return captured;
      }
      return lynx::written_ldf(*q.entries()[index].value);
    }
    if (slot != kTapeSlot || tapes_.current() != index || !deck_.has_recordings()) {
      return std::nullopt;
    }
    return Written{devices::write_csw(deck_.blocks()), "csw"};
  }

  // ---- TapeDeckStatus and DriveLight ----

  [[nodiscard]] std::size_t media_slot() const override { return kTapeSlot; }
  [[nodiscard]] bool loaded() const override { return deck_.loaded(); }
  [[nodiscard]] bool playing() const override { return deck_.playing(); }
  [[nodiscard]] int current_block() const override { return deck_.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    for (const auto& b : deck_.blocks()) {
      std::string title;
      for (const auto& [kind, value] : b.info) {
        if (kind == devices::TapeInfo::Title) {
          title = value;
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
  [[nodiscard]] bool light_on() const override { return deck_.playing() || (disk_ && disk_->busy()); }
  [[nodiscard]] std::string light_label() const override { return disk_ && disk_->busy() ? "Disk" : "Tape"; }

  // ---- DriveActivity and DiskInfo ----

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    for (int d = 0; d < disk_->drive_count(); ++d) {
      const auto& drive = disk_->drive(d);
      DriveActivity::Drive a;
      a.kind = "5.25inch";
      a.motor = drive.motor_on;
      a.disk = drive.disk != nullptr;
      a.steps = drive.steps_taken;
      a.step_ms = 6;
      out.push_back(a);
    }
    return out;
  }
  [[nodiscard]] int disk_drives() const override { return disk_ ? disk_->drive_count() : 0; }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    const auto& d = disk_->drive(drive);
    return {d.current_cylinder(), d.motor_on};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    if (!disk_) {
      return std::nullopt;
    }
    const auto d = static_cast<std::size_t>(drive & 1);
    const devices::FluxDisk* disk = disk_->drive(drive).disk.get();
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
  [[nodiscard]] std::string drive_slot_id(int drive) const override { return drive == 0 ? "disk1" : "disk2"; }

  // ---- OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return lynx::keyboard_rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"lynx"}; }

  // ---- Debuggable, Disassembler, Tracer and ExecHooks ----

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& c = cpu_;
    const auto r16 = [&](std::uint16_t lo, std::uint16_t hi) -> std::uint64_t { return c.reg16(lo, hi); };
    return {{"A", c.Regs[Cpu::A], 8},
            {"F", c.Regs[Cpu::F], 8},
            {"AF", r16(Cpu::F, Cpu::A), 16},
            {"BC", r16(Cpu::C, Cpu::B), 16},
            {"DE", r16(Cpu::E, Cpu::D), 16},
            {"HL", r16(Cpu::L, Cpu::H), 16},
            {"IX", r16(Cpu::Ixl, Cpu::Ixh), 16},
            {"IY", r16(Cpu::Iyl, Cpu::Iyh), 16},
            {"SP", r16(Cpu::SPl, Cpu::SPh), 16},
            {"PC", r16(Cpu::PCl, Cpu::PCh), 16},
            {"I", c.Regs[Cpu::I], 8},
            {"R", c.Regs[Cpu::R], 8},
            {"Shadow AF", r16(Cpu::F_s, Cpu::A_s), 16},
            {"Shadow BC", r16(Cpu::C_s, Cpu::B_s), 16},
            {"Shadow DE", r16(Cpu::E_s, Cpu::D_s), 16},
            {"Shadow HL", r16(Cpu::L_s, Cpu::H_s), 16},
            {"IM", static_cast<std::uint64_t>(c.InterruptMode()), 8},
            {"IFF1", c.IFF1() ? 1u : 0u, 1},
            {"IFF2", c.IFF2() ? 1u : 0u, 1}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& c = cpu_;
    const auto v16 = static_cast<std::uint16_t>(value);
    const auto v8 = static_cast<std::uint16_t>(value & 0xFF);
    struct Pair {
      std::string_view name;
      std::uint16_t lo, hi;
    };
    static constexpr Pair kPairs[] = {{"AF", Cpu::F, Cpu::A},     {"BC", Cpu::C, Cpu::B},     {"DE", Cpu::E, Cpu::D},
                                      {"HL", Cpu::L, Cpu::H},     {"IX", Cpu::Ixl, Cpu::Ixh}, {"IY", Cpu::Iyl, Cpu::Iyh},
                                      {"SP", Cpu::SPl, Cpu::SPh}, {"PC", Cpu::PCl, Cpu::PCh}};
    for (const auto& p : kPairs) {
      if (name == p.name) {
        c.set_reg16(p.lo, p.hi, v16);
        return true;
      }
    }
    struct Single {
      std::string_view name;
      std::uint16_t r;
    };
    static constexpr Single kSingles[] = {{"A", Cpu::A}, {"F", Cpu::F}, {"I", Cpu::I}, {"R", Cpu::R}};
    for (const auto& s : kSingles) {
      if (name == s.name) {
        c.Regs[s.r] = v8;
        return true;
      }
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(now()); }

  [[nodiscard]] std::string cpu_name() const override { return "Z80"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    auto d = devices::disassemble_z80(static_cast<std::uint16_t>(address), peek());
    return {std::move(d.text), d.length};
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
    return [this](std::uint16_t a) { return peek_bus(a); };
  }

  // ---- MemoryDomains: the RAM, the CPU's view, the ROMs, the 6845's registers ----

  struct SystemBusDomain final : MemoryDomain {
    Lynx* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return m->peek_bus(static_cast<std::uint16_t>(a));
    }
    void poke(std::uint64_t a, std::uint8_t v) override { m->write(static_cast<std::uint16_t>(a), v); }
  };
  struct CrtcDomain final : MemoryDomain {
    const Lynx* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "6845 Registers"; }
    [[nodiscard]] std::uint64_t size() const override { return 18; }
    [[nodiscard]] bool writable() const override { return false; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return a < 18 ? m->crtc_.reg(static_cast<int>(a)) : 0;
    }
    void poke(std::uint64_t, std::uint8_t) override {}
  };

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      ram_domain_.rebind(ram_);
      rom_domain_.rebind(setup_.rom);
      bus_domain_.m = this;
      crtc_domain_.m = this;
      domain_ptrs_ = {&ram_domain_, &bus_domain_, &rom_domain_, &crtc_domain_};
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  // ---- power and reset ----

  void power_on() {
    // RAM at power-on: a fixed pattern, so a run repeats
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0x00});
    const auto cycles = cpu_.TotalExecutedCycles;
    cpu_.Reset();
    cpu_.TotalExecutedCycles = cycles;
    reset_machine();
  }

  void reset_machine() {
    cpu_.ResetLine();
    crtc_.hard_reset();
    port58_ = 0;
    port80_ = 0;
    bank_data_ = 0;
    motor_ = false;
    tape_out_ = false;
    matrix_.fill(0xFF);
    if (disk_) {
      disk_->reset(now());
    }
    crtc_base_ = now();
    crtc_index_ = 0;
    raster_line_ = 0;
    load_banking();
    std::fill(display_.begin(), display_.end(), 0xFF000000u);
    show_on_television();
    std::fill(picture_.begin(), picture_.end(), 0xFF000000u);
    cpu_.FlagI = false;
  }

  // ---- the controls ----

  void fill_key_index() {
    for (auto& line : key_index_) {
      line.fill(-1);
    }
    const auto index_of = [this](std::string_view control) {
      const auto index = controller_def_.find_button(control);
      return index ? static_cast<int>(*index) : -1;
    };
    for (const auto& key : lynx::kMatrix) {
      key_index_[std::size_t(key.line)][std::size_t(key.bit)] = index_of(key.control);
    }
    for (const auto& key : lynx::kMatrixLine9) {
      key_index_[std::size_t(key.line)][std::size_t(key.bit)] = index_of(key.control);
    }
  }

  void read_controls(const InputFrame& input) {
    matrix_.fill(0xFF);
    for (std::size_t line = 0; line < 10; ++line) {
      for (std::size_t bit = 0; bit < 8; ++bit) {
        const int index = key_index_[line][bit];
        if (index >= 0 && input.pressed(static_cast<std::size_t>(index))) {
          matrix_[line] = static_cast<std::uint8_t>(matrix_[line] & ~(1u << bit));
        }
      }
    }
    if (input.pressed(static_cast<std::size_t>(shift_lock_index_)) && !shift_lock_held_) {
      shift_lock_ = !shift_lock_;
    }
    shift_lock_held_ = input.pressed(static_cast<std::size_t>(shift_lock_index_));
    // SHIFT LOCK holds SHIFT down, as the machine's keyboard does
    if (shift_lock_) {
      matrix_[0] = static_cast<std::uint8_t>(matrix_[0] & ~0x80u);
    }
  }

  [[nodiscard]] std::int64_t now() const { return frame_base_ + cpu_.TotalExecutedCycles; }

  // ---- the machine ----
  Setup setup_;
  Cpu cpu_;
  CrtcListener crtc_listener_;
  Crtc crtc_{Crtc::Type::Type2, crtc_listener_};
  std::vector<std::uint8_t> ram_;
  std::array<int, 8> bank_entry_{};
  std::uint8_t bank_data_ = 0, port80_ = 0, wbyte_ = 0, port58_ = 0;
  std::unique_ptr<lynx::Disk> disk_;

  // video
  std::vector<std::uint32_t> picture_ = std::vector<std::uint32_t>(std::size_t(kMaxRasterWidth) * kMaxRasterHeight);
  devices::RgbTelevision television_;
  const std::uint32_t* on_television_ = nullptr; // the picture there, or none
  bool on_television_wanted_ = false;
  std::vector<std::uint32_t> display_ = std::vector<std::uint32_t>(std::size_t(kMaxRasterWidth) * kMaxRasterHeight);
  std::array<std::uint32_t, 8> palette_{};
  bool green_screen_ = false;
  bool render_ = true;

  // timing
  std::int64_t frame_base_ = 0;
  std::int64_t frame_start_ = 0;
  std::int64_t crtc_base_ = 0;
  std::int64_t crtc_index_ = 0;
  std::int64_t nominal_cycles_ = 80'384;
  int raster_line_ = 0;
  bool frame_done_ = false;

  // sound
  devices::Dac8 dac_{"lynx"};
  devices::StereoSynth synth_;
  int volume_ = 75;
  std::span<const std::int16_t> audio_;

  // the tape
  TapeLink tape_link_ = [this] {
    TapeLink link;
    link.m = this;
    return link;
  }();
  devices::TapeDeck deck_;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::optional<std::size_t> in_deck_;
  bool fast_taps_ = false; // .tap files at the 128K's speed
  bool auto_tape_ = true, accelerate_ = true, motor_ = false, tape_out_ = false;
  std::vector<TapeLoop> loops_;
  std::uint64_t accelerated_ = 0;
  std::vector<std::size_t> tape_buttons_;
  std::array<bool, 6> tape_held_{};

  // the disks
  std::array<MediaQueue<std::shared_ptr<devices::FluxDisk>>, 2> disks_;
  std::array<std::optional<std::size_t>, 2> in_drive_;
  mutable std::array<const devices::FluxDisk*, 2> report_disk_{};
  mutable std::array<std::uint64_t, 2> report_changes_{};
  mutable std::array<std::optional<DiskInfo::Report>, 2> report_{};

  // the keys
  ControllerDefinition controller_def_;
  std::array<std::array<int, 8>, 10> key_index_{};
  std::array<std::uint8_t, 10> matrix_{};
  int shift_lock_index_ = -1;
  bool shift_lock_ = false, shift_lock_held_ = false;
  std::size_t btn_reset_ = 0, btn_power_ = 0;
  bool power_held_ = false, reset_held_ = false;
  bool polled_ = false;
  FrameCounters counters_;
  std::vector<MediaSlot> media_slots_;

  // the debug hooks (not state)
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;
  bool irq_latched_ = false;

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain rom_domain_{"ROM", {}, false};
  SystemBusDomain bus_domain_;
  CrtcDomain crtc_domain_;
  std::vector<MemoryDomain*> domain_ptrs_;
};

void CrtcListener::crtc_hsync_on() { lynx->on_hsync(); }
void CrtcListener::crtc_vsync_on() { lynx->on_vsync(); }
void CrtcListener::crtc_vsync_off() { lynx->on_vsync_end(); }

std::uint8_t Link::FetchMemory(std::uint16_t a) { return m->read(a); }
std::uint8_t Link::ReadMemory(std::uint16_t a) {
  if (m->ram_access_hook_) [[unlikely]] {
    m->ram_access_hook_(a, false);
  }
  return m->read(a);
}
void Link::WriteMemory(std::uint16_t a, std::uint8_t v) { m->write(a, v); }
std::uint8_t Link::ReadHardware(std::uint16_t port) { return m->in(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t v) { m->out(port, v); }
std::uint8_t Link::FetchDB() { return 0xFF; }
void Link::IRQACKCallback() {
  m->irq_latched_ = false;
  m->cpu_.FlagI = false;
}
void Link::OnExecFetch(std::uint16_t a) {
  for (const auto& loop : m->loops_) {
    if (loop.address == static_cast<int>(a)) {
      m->accelerate(loop);
      return;
    }
  }
}

class LynxFactory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "Camputers ");
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"lynx",
                                "Camputers Lynx",
                                "Camputers Lynx",
                                "Camputers Lynx",
                                "Vitrine contributors",
                                "Camputers' Lynx home computers: the 48K and 96K (a 4 MHz Z80, 256 x 248 "
                                "graphics, cassette) and the 128K (6 MHz, 512 x 248, cassette and 5.25 inch disks).",
                                "Camputers", 1983};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 4 MHz", "Motorola 6845 CRTC", "6-bit DAC", "48K", "cassette, 5.25-inch disk (WD1793)"},
        {"96K", "", "", "", "96K", ""},
        {"128K", "Zilog Z80B, 6 MHz", "", "", "128K", ""},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"lynx.lynx48_1", "Lynx 48K BASIC ROM 1 (IC46, 8K)", false,
         {{"7ded5184561168e159a30fa8e9d3fde5e52aa91a", 8192, "lynx48-1.ic46 (set 1)", KnownDump::Status::Ideal}}},
        {"lynx.lynx48_2", "Lynx 48K BASIC ROM 2 (IC45, 8K)", false,
         {{"c08a78ecb4eb05baa4c52488fce3648cd2688744", 8192, "lynx48-2.ic45 (set 1)", KnownDump::Status::Ideal}}},
        {"lynx.lynx48_1b", "Lynx 48K BASIC ROM 1, second set (IC46, 8K)", false,
         {{"c7b30a28d99b38dbe63a1314c78e3e614287143b", 8192, "lynx4811.ic46 (set 2)", KnownDump::Status::Ideal}}},
        {"lynx.lynx48_2b", "Lynx 48K BASIC ROM 2, second set (IC45, 8K)", false,
         {{"259d124f05367a96f891790f9418cc9c7798e2f8", 8192, "lynx4812.ic45 (set 2)", KnownDump::Status::Ideal}}},
        {"lynx.lynx96_1", "Lynx 96K BASIC ROM 1 (IC46, 8K)", false,
         {{"77a4af7557382003d697d08f364839e2dc28f063", 8192, "lynx9646.ic46", KnownDump::Status::Ideal}}},
        {"lynx.lynx96_2", "Lynx 96K BASIC ROM 2 (IC45, 8K)", false,
         {{"3fca46bd68422d34c6cd801dd904507e52bd8846", 8192, "lynx9645.ic45", KnownDump::Status::Ideal}}},
        {"lynx.lynx96_3", "Lynx 96K extension ROM (IC44, 4K)", false,
         {{"c372a8d26399b9b45e615b674d61ccda76491b8b", 4096, "lynx9644.ic44", KnownDump::Status::Ideal}}},
        {"lynx.lynx96_scorpion", "Lynx 96K Scorpion extension ROM (IC44, 8K)", false,
         {{"c707bdcecef79774c2a8a23d1f3e9ba382cb9304", 8192, "skorprom.ic44 (Scorpion v2.1)",
           KnownDump::Status::Ideal}}},
        {"lynx.lynx96_danish", "Lynx 96K Danish extension ROM (IC44, 8K)", false,
         {{"0a57394cd986c5b338b38d514e894bace7f6e47b", 8192, "danish96k3.ic44", KnownDump::Status::Ideal}}},
        {"lynx.lynx128_1", "Lynx 128K ROM 1 (IC1, 8K)", false,
         {{"36567c2fbd9cf72f758e8cb80c21cb4d82040752", 8192, "lynx128-1.ic1", KnownDump::Status::Ideal}}},
        {"lynx.lynx128_2", "Lynx 128K ROM 2 (IC2, 8K)", false,
         {{"e12a7ebea3fae5eb375c03e848dbb81070d9d189", 8192, "lynx128-2.ic2", KnownDump::Status::Ideal}}},
        {"lynx.lynx128_3", "Lynx 128K ROM 3 (IC3, 8K)", false,
         {{"1092367b2af51c72ce9be367179240d692aeb131", 8192, "lynx128-3.ic3", KnownDump::Status::Ideal}}},
        {"lynx.dosrom", "Lynx DOS ROM (the 96K's and 128K's disk system, 8K)", false,
         {{"e77f0ca99790551a7122945f3194516b2390fb69", 8192, "dosrom.rom", KnownDump::Status::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Lynx>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> b{
        {"Key Break", "Escape"},
        {"Key Control", "Left Ctrl, Right Ctrl"},
        {"Key Shift", "Left Shift, Right Shift"},
        {"Key Shift Lock", "CapsLock"},
        {"Key Return", "Return"},
        {"Key Delete", "Backspace"},
        {"Key Space", "Space"},
        {"Key End", "End"},
        {"Key Up", "Up"},
        {"Key Down", "Down"},
        {"Key Left", "Left"},
        {"Key Right", "Right"},
        {"Key Minus", "-"},
        {"Key At", "="},
        {"Key Bracket Left", "["},
        {"Key Bracket Right", "]"},
        {"Key Semicolon", ";"},
        {"Key Colon", "'"},
        {"Key Comma", ","},
        {"Key Period", "."},
        {"Key Slash", "/"},
    };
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

const emu::CoreFactory& lynx_factory() {
  static const LynxFactory factory;
  return factory;
}

} // namespace vitrine::cores
