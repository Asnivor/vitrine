// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Angelo Salese, Curt Coder, Olivier Galibert
// Derived from: MAME @ db241df3f0
//               src/mame/sharp/mz2500.cpp and mz2500.h (memory banking, I/O map, video and keyboard)
// Derived from: MAME @ db241df3f0 src/devices/machine/rp5c15.cpp (the clock model behind src/devices/io/rp5c15)
// Derived from: MAME @ db241df3f0 src/devices/machine/wd_fdc.cpp (the MB8876's inverted bus)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/mz2500/mz2500.h"

#include "common/hash.h"
#include "cores/mz/cassette.h"
#include "cores/mz2500/keyboard.h"
#include "cores/mz2500/video.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/io/rp5c15/rp5c15.h"
#include "devices/io/z80pio/z80pio.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/sound/ymopn/ymopn.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/controllers/wd1772/wd1793_states.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/formats/d88/d88.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <bit>
#include <stdexcept>

namespace vitrine::cores {
namespace {
using namespace vitrine::emu;
using mz2500::Keyboard;
using mz2500::Video;

// MAME mz2500.cpp: a Z80B on the 24 MHz crystal / 4, a screen of 748 dots by 480 lines at 42.954545 / 2 MHz,
// a YM2203 on the crystal / 12 (2 MHz) and an MB8876 on the 8 MHz VFO / 8.
constexpr int kClock = 6'000'000;
constexpr int kSoundClock = 2'000'000;
constexpr int kPixelClock = 21'477'272; // 42.954545 MHz / 2 (integer)
constexpr int kDots = 748;
constexpr int kLines = 480;
constexpr int kPitEdgeCycles = kClock / 31'250; // the 8253's counter 0 clock: 24 MHz / 768
constexpr int kFdcSlice = 32;
constexpr int kIplResetDelay = kClock / 100; // MAME's ipl reset timer: 100 Hz
constexpr int kCgramBase = 0x40000;          // the work RAM ends there
constexpr int kRmwBase = 0x60000;
constexpr int kIplBase = 0x68000;
constexpr int kTvramBase = 0x70000;
constexpr int kKanjiPcgBase = 0x72000;
constexpr int kDictBase = 0x74000;
constexpr int kPhoneBase = 0x78000;
constexpr int kTapeSlot = 2;
// The MZ-2000/80B-compatible PPI port B tape lines (mz80b core and MAME mz2000.cpp).
constexpr int kTapeEnd = 0x08;
constexpr int kNoRecord = 0x10;
constexpr int kNoTape = 0x20;
constexpr int kReadData = 0x40;
constexpr int kBreakRow = 0x13;
constexpr int kBreak = 0x80;
// PPI port A transport bits, pulsed on rising edges.
constexpr int kStop = 0x08;
constexpr int kPlay = 0x04;
constexpr int kForward = 0x02;
constexpr int kRewind = 0x01;
constexpr int kTapeWriteData = 0x80; // of port C, as on the MZ-80B

constexpr std::uint8_t kIplBanks[8] = {0x34, 0x35, 0x36, 0x37, 0x04, 0x05, 0x06, 0x07};
constexpr std::uint8_t kWramBanks[8] = {0, 1, 2, 3, 4, 5, 6, 7};

enum Port {
  kSioA = 0xA0,
  kPalette4096 = 0xAE,
  kBankAddr = 0xB4,
  kBankData,
  kBankMode = 0xB7,
  kKanji0 = 0xB8,
  kKanji1,
  kBPlane = 0xBC,
  kRPlane,
  kGPlane,
  kIPlane,
  kIrqSelect = 0xC6,
  kIrqVector,
  kYm = 0xC8,
  kYmData,
  kExtension = 0xCA,
  kRtc = 0xCC,
  kSioSetup = 0xCD,
  kDictBank = 0xCE,
  kKanjiBank = 0xCF,
  kFdc = 0xD8,
  kFloppySelect = 0xDC,
  kFloppySide = 0xDD,
  kFloppyDden = 0xDE,
  kPpi = 0xE0,
  kPit = 0xE4,
  kPio = 0xE8,
  kJoy = 0xEF,
  kPitGate = 0xF0,
  kCrtc = 0xF4
};

class Mz2500;
struct Link {
  Mz2500* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t address);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

// The Sharp MZ-2500 (Super MZ): the Z80B's eight 8 KiB banks paging through the 512 KiB window (256 KiB work
// RAM, 128 KiB graphic RAM, the RMW window, the IPL, TVRAM/PCG, dictionary and phone ROMs), the text, PCG,
// kanji and graphic display, the YM2203 and 1-bit beeper, the MB8876 with two 3.5" drives, the RP5C15 clock
// and the PIO-scanned keyboard. The core advances one raster line at a time (748 dots, 480 lines), ticking the
// 8253 counter 0 every 192 T-states and the FDC in short slices; video is drawn once per frame from the
// registers as they stand then, as MAME's screen_update does.
class Mz2500 final : public Core,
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
                     private ExecHooks {
  friend struct Link;
  friend class devices::Ppi8255<Mz2500>;

public:
  explicit Mz2500(const CoreCreateParams& params);
  const ControllerDefinition& controller() const override { return controller_; }
  std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  KeyboardStyle keyboard_style() const override { return {"mz2500"}; }
  Rational refresh_rate() const override { return Rational{kPixelClock, kDots * kLines}; }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  AudioView audio() const override { return {audio_}; }
  VideoView video() const override { return video_.view(); }
  void put_settings(const SettingsValues&) override {}
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override;
  void sync_state(StateArchive& archive) override;

private:
  std::int64_t now() const { return cpu_.TotalExecutedCycles; }
  void reset(bool power);
  void soft_reset();
  void reset_banks(const std::uint8_t (&values)[8]);
  std::uint8_t peek_bus(std::uint16_t address) const;
  void write_bus(std::uint16_t address, std::uint8_t value);
  void vblank_event();
  std::uint8_t acknowledge();
  void irq_select_write(std::uint8_t value);
  void irq_vector_write(std::uint8_t value);
  void clock_pit();
  void pit_gate_pulse();
  int ppi_port_a_input() const;
  void ppi_port_a_output(int value);
  int ppi_port_b_input();
  void ppi_port_b_output(int value);
  int ppi_port_c_pins() const;
  void ppi_port_c_output(int value, bool lower, bool upper);
  void set_beeper(bool level);
  void pio_porta_write(std::uint8_t value);
  void opn_porta_write(std::uint8_t value);
  void flush_fdc();
  void update_fdc_system();
  void floppy_select_write(std::uint8_t value);
  void floppy_side_write(std::uint8_t value);
  void floppy_dden_write(std::uint8_t value);
  void sample_joysticks(const InputFrame& input);
  void joystick_write(std::uint8_t value);
  std::uint8_t joystick_read();
  void bank_data_write(std::uint8_t value);
  std::uint8_t kanji_read(int offset);
  void kanji_write(int offset, std::uint8_t value);
  void flush_sound();
  std::uint8_t in(int port);
  void out(int port, std::uint8_t value);
  void* query_service(ServiceId id) override;
  int drive_of(std::size_t slot) const;
  void load_drive(int drive);
  std::span<const MediaSlot> slots() const override;
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override;
  void select(std::size_t slot, std::optional<std::size_t> index) override;
  void remove(std::size_t slot, std::size_t index) override;
  std::vector<std::string> queue(std::size_t slot) const override;
  std::optional<std::size_t> current(std::size_t slot) const override;
  std::optional<bool> write_protected(std::size_t slot) const override;
  bool set_write_protected(std::size_t slot, bool on) override;
  // A flux dump's files, one for each track, make a disk together.
  std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                       std::span<const NamedFile> files) const override {
    return drive_of(slot) >= 0 ? devices::merge_flux_streams(files) : std::nullopt;
  }
  std::optional<Written> written(std::size_t slot, std::size_t index) const override;
  bool seek(std::size_t slot, std::size_t position) override;
  std::optional<std::size_t> position(std::size_t slot) const override;
  bool floppy_active() const;
  bool light_on() const override;
  std::string light_label() const override;
  std::vector<DriveActivity::Drive> drives() const override;
  int disk_drives() const override;
  DiskInfo::Live disk_live(int drive) const override;
  std::optional<DiskInfo::Report> disk_report(int drive) const override;
  std::vector<RegisterValue> registers() const override;
  bool set_register(std::string_view name, std::uint64_t value) override;
  std::uint64_t total_cycles() const override;
  std::string cpu_name() const override;
  std::string pc_register() const override;
  Disassembly disassemble(std::uint64_t address) const override;
  std::string trace_header() const override;
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override;
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override;
  bool set_step_hook(std::function<void(const Step&)> hook) override;
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override;
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override;
  void hook_cpu();
  std::function<std::uint8_t(std::uint16_t)> peek() const;
  void tape_button(int button);
  void load_tape();
  bool tape_recording() const override { return deck_.recording(); }
  std::optional<BlankTape> blank_tape() const override { return BlankTape{devices::write_csw({}), "csw"}; }
  std::size_t media_slot() const override;
  bool loaded() const override;
  bool playing() const override;
  int current_block() const override;
  std::vector<std::string> blocks() const override;
  std::vector<TapeDeckStatus::Block> block_details() const override;
  double position_seconds() const override;
  double length_seconds() const override;
  Controls controls() const override;
  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &ram_domain_; }

  struct Bus final : MemoryDomain {
    Mz2500* machine_ = nullptr;
    std::string_view name() const override { return "System Bus"; }
    std::uint64_t size() const override { return 65536; }
    std::uint8_t peek(std::uint64_t address) const override {
      return machine_->peek_bus(static_cast<std::uint16_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_->write_bus(static_cast<std::uint16_t>(address), value);
    }
  };

  std::string model_;
  bool mz2520_ = false;
  std::string rtc_start_;
  Cpu cpu_{Link{this}};
  devices::Ppi8255<Mz2500> ppi_{*this};
  devices::Z80Pio pio_;
  devices::I8253 timer_;
  devices::Rp5c15 rtc_;
  devices::YmOpn sound_{1};
  devices::OneBitBeeper beeper_{"MZ-2500"};
  devices::StereoSynth synth_;
  devices::Wd1772 fdc_; // as a WD1793
  std::array<devices::FloppyDrive, 2> floppy_drives_{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy35),
                                                     devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy35)};
  struct TapeLink final : devices::TapeHost {
    Mz2500* machine_ = nullptr;
    std::int64_t total_cycles() const override { return machine_->now(); }
  };
  ControllerDefinition controller_{"Sharp MZ-2500"};
  Keyboard keyboard_;
  TapeLink tape_link_;
  devices::TapeDeck deck_;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::vector<std::size_t> tape_buttons_;
  std::array<std::uint8_t, 6> tape_held_{};
  int transport_ = 0xFF;
  bool armed_ = false, end_ = false, record_armed_ = false;
  bool tape_output_ = false;
  int port_b_output_ = 0;
  std::array<std::array<std::size_t, 6>, 2> stick_buttons_{};
  int stick_count_ = 0;
  FrameCounters counters_{};
  std::span<const std::int16_t> audio_;
  std::array<std::uint8_t, 0x40000> wram_{};
  std::array<std::uint8_t, 0x8000> ipl_{};
  std::array<std::uint8_t, 0x40000> kanji_{};
  std::array<std::uint8_t, 0x20000> kanji2_{};
  std::array<std::uint8_t, 0x40000> dict_{};
  std::array<std::uint8_t, 0x8000> phone_{};
  Video video_;
  std::array<std::uint8_t, 8> bank_val_{};
  std::uint8_t bank_addr_ = 0, bank_mode_ = 0, kanji_bank_ = 0, dic_bank_ = 0;
  std::uint16_t kanji_index_ = 0;
  bool sio_access_bit_ = false;
  std::uint8_t ym_porta_ = 0;
  int fdc_reverse_ = 0;
  std::array<std::uint8_t, 4> irq_vector_{};
  std::array<bool, 4> irq_mask_{}, irq_pending_{};
  std::uint8_t irq_sel_ = 0;
  bool irq_line_ = false;
  std::uint8_t old_portc_ = 0;
  bool screen_enabled_ = true;
  std::uint8_t key_mux_ = 0, prev_col_ = 0;
  std::uint8_t joy_mode_ = 0x3F;
  std::array<std::uint8_t, 2> joy_{0xFF, 0xFF};
  int ipl_reset_delay_ = 0;
  bool wram_reset_pending_ = false;
  std::int64_t line_fraction_ = 0;
  std::int64_t start_ = 0;
  int fdc_pending_ = 0;
  int sound_fraction_ = 0;
  int sound_cycle_ = 0;
  int sound_event_ = 0x3FFFFFFF;
  bool beeper_output_ = false;
  bool vblank_ = false, hblank_ = false, vblank_triggered_ = false;
  int selected_drive_ = 0, side_ = 0;
  bool dden_ = true;
  std::array<bool, 2> motor_{false, false};
  bool polled_ = false;
  std::size_t reset_button_ = 0, power_button_ = 0;
  bool reset_held_ = false, power_held_ = false;
  std::vector<MediaSlot> slots_{{"drive_0", "Drive 0", devices::with_flux_extensions({"d88", "dsk"})},
                                {"drive_1", "Drive 1", devices::with_flux_extensions({"d88", "dsk"})},
                                {"tape", "Cassette", {"mzt", "mtw", "mzf", "wav", "csw"}}};
  std::array<MediaQueue<std::shared_ptr<devices::FluxDisk>>, 2> disks_;
  std::array<std::optional<std::size_t>, 2> in_drive_{};
  mutable std::array<const devices::FluxDisk*, 2> report_disk_{};
  mutable std::array<std::uint64_t, 2> report_changes_{};
  mutable std::array<std::optional<DiskInfo::Report>, 2> report_{};
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;
  Bus bus_;
  ByteSpanDomain ram_domain_{"RAM", wram_};
  ByteSpanDomain tvram_domain_{"TVRAM", video_.tvram()};
  ByteSpanDomain cgram_domain_{"CGRAM", video_.cgram()};
  ByteSpanDomain pcg_domain_{"PCG", video_.pcg()};
  ByteSpanDomain ipl_domain_{"IPL ROM", ipl_, false};
  ByteSpanDomain kanji_domain_{"Kanji ROM", kanji_, false};
  ByteSpanDomain kanji2_domain_{"Kanji 2 ROM", kanji2_, false};
  ByteSpanDomain dict_domain_{"Dictionary ROM", dict_, false};
  ByteSpanDomain phone_domain_{"Phone ROM", phone_, false};
  std::array<MemoryDomain*, 10> domains_{&ram_domain_, &bus_,          &tvram_domain_,  &cgram_domain_, &pcg_domain_,
                                         &ipl_domain_, &kanji_domain_, &kanji2_domain_, &dict_domain_,  &phone_domain_};
};

Mz2500::Mz2500(const CoreCreateParams& params)
    : model_(params.sync_settings.get_string("model")), mz2520_(model_ == "mz2520"),
      rtc_start_(params.sync_settings.get_string("rtc_start")), keyboard_(controller_),
      deck_(tape_link_, kClock / 3'500'000.0) {
  if (!rtc_.start(rtc_start_)) {
    throw std::runtime_error("The MZ-2500 clock setting must be a date and time: YYYY-MM-DD HH:MM:SS.");
  }
  ipl_.fill(0xFF);
  kanji_.fill(0xFF);
  kanji2_.fill(0xFF);
  dict_.fill(0xFF);
  phone_.fill(0xFF);
  const auto load = [&](std::string_view id, std::span<std::uint8_t> target, bool required) {
    const auto image = params.firmware ? params.firmware(id) : std::nullopt;
    if (image && image->size() == target.size()) {
      std::copy(image->begin(), image->end(), target.begin());
      return true;
    }
    if (required) {
      throw std::runtime_error("Missing Sharp MZ-2500 firmware: " + std::string(id));
    }
    return false;
  };
  load(mz2520_ ? "mz2520.ipl" : "mz2500.ipl", ipl_, true);
  load("mz2500.kanji", kanji_, false);
  load("mz2500.kanji2", kanji2_, false);
  load("mz2500.dict", dict_, false);
  if (const auto image = params.firmware ? params.firmware("mz2500.phone") : std::nullopt;
      image && image->size() == 0x4000) {
    std::copy(image->begin(), image->end(), phone_.begin());
  }
  fdc_.set_1793(true);
  fdc_.set_drive_ready(true);
  fdc_.set_type1_commit_us(32);
  fdc_.set_external_motor(true);
  fdc_.drives = {&floppy_drives_[0], &floppy_drives_[1]};
  fdc_.configure_timing(kClock);
  pio_.in_pa = [this] {
    polled_ = true;
    return keyboard_.read(key_mux_);
  };
  pio_.in_pb = [this] {
    polled_ = true;
    return keyboard_.read(key_mux_);
  };
  pio_.out_pa = [this](std::uint8_t value) { pio_porta_write(value); };
  sound_.set_external_io([this](int address) -> std::uint8_t { return address == 0 ? ym_porta_ : 0xFF; },
                         [this](int address, std::uint8_t value) {
                           if (address == 0) {
                             opn_porta_write(value);
                           }
                         });
  for (const char* name : {"Up", "Down", "Left", "Right", "Fire 1", "Fire 2"}) {
    stick_buttons_[0][static_cast<std::size_t>(stick_count_)] = controller_.add_button(std::string("P1 ") + name, "P1");
    stick_buttons_[1][static_cast<std::size_t>(stick_count_)] = controller_.add_button(std::string("P2 ") + name, "P2");
    ++stick_count_;
  }
  reset_button_ = controller_.add_button("Reset", "Power");
  power_button_ = controller_.add_button("Power", "Power");
  bus_.machine_ = this;
  tape_link_.machine_ = this;
  for (const char* label :
       {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
    tape_buttons_.push_back(controller_.add_button(label, "Tape"));
  }
  synth_.set_rates(kSoundClock, kAudioSampleRate);
  beeper_.set_volume(50);
  reset(true);
}

FrameResult Mz2500::run_frame(const InputFrame& input, RunFlags flags) {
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
    tape_held_[index] = down ? 1 : 0;
  }
  sample_joysticks(input);
  polled_ = false;
  const auto start = now();
  start_ = start;
  sound_cycle_ = 0;
  vblank_triggered_ = false;
  for (int line = 0; line < kLines; ++line) {
    const int height = video_.height();
    vblank_ = line >= height;
    if (!vblank_triggered_ && line >= height) {
      vblank_triggered_ = true;
      vblank_event();
    }
    const int width = video_.width();
    line_fraction_ += static_cast<std::int64_t>(kClock) * kDots;
    const int cycles = static_cast<int>(line_fraction_ / kPixelClock);
    line_fraction_ %= kPixelClock;
    for (int cycle = 0; cycle < cycles; ++cycle) {
      const int dot = cycle * kDots / cycles;
      hblank_ = dot >= width;
      if (wram_reset_pending_) {
        wram_reset_pending_ = false;
        reset_banks(kWramBanks);
        cpu_.ResetLine();
      }
      if (ipl_reset_delay_ > 0 && --ipl_reset_delay_ == 0) {
        soft_reset();
      }
      if ((now() % kPitEdgeCycles) == 0) {
        clock_pit();
      }
      sound_fraction_ += kSoundClock;
      if (sound_fraction_ >= kClock) {
        sound_fraction_ -= kClock;
        ++sound_cycle_;
      }
      if (sound_cycle_ >= sound_event_) {
        flush_sound();
      }
      cpu_.FlagI = irq_line_;
      if (reset_held_) {
        ++cpu_.TotalExecutedCycles;
      } else {
        cpu_.ExecuteOne();
      }
      if (++fdc_pending_ >= kFdcSlice) {
        flush_fdc();
      }
    }
  }
  flush_fdc();
  if (deck_.playing()) {
    deck_.ear_bit(now());
    end_ = !deck_.playing();
  }
  flush_sound();
  sound_.end_frame();
  sound_event_ = sound_.next_event();
  const auto cycles = static_cast<std::uint32_t>(now() - start);
  if (flags.render_video) {
    video_.render(kanji_, screen_enabled_);
  }
  audio_ = synth_.end_frame(static_cast<std::uint32_t>(sound_cycle_));
  if (!flags.render_audio) {
    audio_ = {};
  }
  rtc_.advance(static_cast<std::int64_t>(cycles), kClock);
  ++counters_.frame;
  counters_.is_lag = !polled_;
  if (!polled_) {
    ++counters_.lag_count;
  }
  return {counters_.is_lag, cycles};
}

void Mz2500::reset(bool power) {
  if (power) {
    wram_.fill(0);
    video_.reset();
    rtc_.start(rtc_start_);
    synth_.clear();
    sound_fraction_ = 0;
    line_fraction_ = 0;
    beeper_ = devices::OneBitBeeper{"MZ-2500"};
    beeper_.set_volume(50);
  }
  beeper_output_ = false;
  cpu_.ResetLine();
  reset_banks(kWramBanks);
  reset_banks(kIplBanks);
  bank_addr_ = 0;
  bank_mode_ = 0;
  kanji_bank_ = 0;
  dic_bank_ = 0;
  kanji_index_ = 0;
  sio_access_bit_ = false;
  ym_porta_ = 0;
  fdc_reverse_ = 0;
  ppi_.reset();
  pio_.reset();
  timer_.reset();
  timer_.gate(0, true);
  timer_.gate(1, true);
  timer_.gate(2, true);
  fdc_.reset();
  old_portc_ = 0;
  screen_enabled_ = true;
  key_mux_ = 0;
  prev_col_ = 0;
  video_.set_text_columns(false);
  irq_sel_ = 0;
  irq_vector_.fill(0);
  irq_mask_.fill(false);
  irq_pending_.fill(false);
  irq_line_ = false;
  ipl_reset_delay_ = 0;
  wram_reset_pending_ = false;
  fdc_pending_ = 0;
  selected_drive_ = 0;
  side_ = 0;
  dden_ = true;
  motor_.fill(false);
  for (auto& drive : floppy_drives_) {
    drive.motor_on = false;
  }
  joy_mode_ = 0x3F;
  joy_.fill(0xFF);
  transport_ = 0xFF;
  record_armed_ = false;
  tape_output_ = false;
  end_ = false;
  sound_.reset();
  sound_event_ = sound_.next_event();
  sound_cycle_ = 0;
  vblank_ = false;
  hblank_ = false;
  vblank_triggered_ = false;
  video_.set_palette_select(false);
}

void Mz2500::soft_reset() { reset(false); }

void Mz2500::reset_banks(const std::uint8_t (&values)[8]) {
  for (int i = 0; i < 8; ++i) {
    bank_val_[static_cast<std::size_t>(i)] = values[i];
  }
}

std::uint8_t Mz2500::peek_bus(std::uint16_t address) const {
  const int slot = address >> 13;
  const int offset = (static_cast<int>(bank_val_[static_cast<std::size_t>(slot)]) << 13) | (address & 0x1FFF);
  if (offset < kCgramBase) {
    return wram_[static_cast<std::size_t>(offset)];
  }
  if (offset < kRmwBase) {
    return video_.cgram_read(offset - kCgramBase);
  }
  if (offset < kIplBase) {
    return video_.rmw_read(offset - kRmwBase);
  }
  if (offset < kTvramBase) {
    return ipl_[static_cast<std::size_t>(offset - kIplBase)];
  }
  if (offset < kKanjiPcgBase) {
    return video_.tvram_read(offset - kTvramBase);
  }
  if (offset < kDictBase) {
    const int within = offset - kKanjiPcgBase;
    if ((kanji_bank_ & 0x80) != 0) {
      return kanji_[static_cast<std::size_t>((within & 0x7FF) + ((kanji_bank_ & 0x7F) * 0x800))];
    }
    return video_.pcg_read(within);
  }
  if (offset < kPhoneBase) {
    const int within = offset - kDictBase;
    return dict_[static_cast<std::size_t>((within & 0x1FFF) + ((dic_bank_ & 0x1F) * 0x2000))];
  }
  return phone_[static_cast<std::size_t>(offset - kPhoneBase)];
}

void Mz2500::write_bus(std::uint16_t address, std::uint8_t value) {
  const int slot = address >> 13;
  const int offset = (static_cast<int>(bank_val_[static_cast<std::size_t>(slot)]) << 13) | (address & 0x1FFF);
  if (offset < kCgramBase) {
    wram_[static_cast<std::size_t>(offset)] = value;
  } else if (offset < kRmwBase) {
    video_.cgram_write(offset - kCgramBase, value);
  } else if (offset < kIplBase) {
    video_.rmw_write(offset - kRmwBase, value);
  } else if (offset < kTvramBase) {
    // IPL ROM ignores writes.
  } else if (offset < kKanjiPcgBase) {
    video_.tvram_write(offset - kTvramBase, value);
  } else if (offset < kDictBase) {
    if ((kanji_bank_ & 0x80) == 0) {
      video_.pcg_write(offset - kKanjiPcgBase, value);
    }
  }
  // Dictionary, unmapped and phone ROM areas ignore writes.
}

void Mz2500::vblank_event() {
  if (irq_mask_[0]) {
    irq_pending_[0] = true;
    irq_line_ = true;
  }
  video_.clear_cg_clear_flag();
}

std::uint8_t Mz2500::acknowledge() {
  for (int i = 0; i < 4; ++i) {
    if (irq_mask_[static_cast<std::size_t>(i)] && irq_pending_[static_cast<std::size_t>(i)]) {
      irq_pending_[static_cast<std::size_t>(i)] = false;
      irq_line_ = false;
      return irq_vector_[static_cast<std::size_t>(i)];
    }
  }
  return 0;
}

void Mz2500::irq_select_write(std::uint8_t value) {
  irq_sel_ = value;
  irq_mask_[0] = (value & 0x08) != 0; // CRTC
  irq_mask_[1] = (value & 0x04) != 0; // i8253
  irq_mask_[2] = (value & 0x02) != 0; // printer
  irq_mask_[3] = (value & 0x01) != 0; // RP5C15
}

void Mz2500::irq_vector_write(std::uint8_t value) {
  if ((irq_sel_ & 0x80) != 0) {
    irq_vector_[0] = value;
  }
  if ((irq_sel_ & 0x40) != 0) {
    irq_vector_[1] = value;
  }
  if ((irq_sel_ & 0x20) != 0) {
    irq_vector_[2] = value;
  }
  if ((irq_sel_ & 0x10) != 0) {
    irq_vector_[3] = value;
  }
}

void Mz2500::clock_pit() {
  const bool before = timer_.output(0);
  const int falling0 = timer_.clock(0);
  const bool after = timer_.output(0);
  if (!before && after && irq_mask_[1]) {
    irq_pending_[1] = true;
    irq_line_ = true;
  }
  if (falling0 != 0) {
    const int falling1 = timer_.clock(1, falling0);
    if (falling1 != 0) {
      timer_.clock(2, falling1);
    }
  }
}

void Mz2500::pit_gate_pulse() {
  // MAME's timer_w: gate 0 and 1 high, low, then high again.
  timer_.gate(0, true);
  timer_.gate(1, true);
  timer_.gate(0, false);
  timer_.gate(1, false);
  timer_.gate(0, true);
  timer_.gate(1, true);
}

int Mz2500::ppi_port_a_input() const { return 0xFF; }

void Mz2500::ppi_port_a_output(int value) {
  // The MZ-2000/80B-inherited transport latch: each control acts on a rising edge (mz80b core,
  // MAME mz2000.cpp).
  const int rising = value & ~transport_ & 0xFF;
  transport_ = value & 0xFF;
  if ((rising & kStop) != 0) {
    deck_.stop(false);
  }
  if ((rising & kRewind) != 0) {
    deck_.rewind();
    end_ = false;
  }
  if ((rising & kForward) != 0 && (rising & (kPlay | kRewind | kStop)) == 0) {
    deck_.skip_block(true);
  }
  if ((rising & kPlay) != 0 && (rising & kStop) == 0) {
    // The Record key stays down through the STOP that software sends first.
    if (!record_armed_) {
      deck_.play();
    } else if (!deck_.recording()) {
      deck_.record();
    }
  }
}

int Mz2500::ppi_port_b_input() {
  // Port B bit 0 is vertical blanking (MZ-2500 mode); bits 3-6 are the MZ-2000/80B tape lines that
  // the IPL's cassette loader reads: no cassette, the tape signal, and whether the deck runs.
  int pins = (keyboard_.read(kBreakRow) & kBreak) | (vblank_ ? 0 : 1);
  if (!record_armed_) {
    pins |= kNoRecord;
  }
  if (!deck_.loaded()) {
    pins |= kNoTape;
  }
  if (deck_.playing()) {
    if (deck_.ear_bit(now())) {
      pins |= kReadData;
    }
  } else {
    pins |= kTapeEnd;
  }
  return pins;
}

void Mz2500::ppi_port_b_output(int value) { port_b_output_ = value; }

int Mz2500::ppi_port_c_pins() const { return 0xFF; }

void Mz2500::ppi_port_c_output(int value, bool, bool) {
  if (((old_portc_ >> 3) & 1) != ((value >> 3) & 1)) {
    ipl_reset_delay_ = ((value & 0x08) == 0) ? kIplResetDelay : 0;
  }
  if ((old_portc_ & 0x02) == 0 && (value & 0x02) != 0) {
    // Work RAM reset: banks 0-7 point at the first 64 KiB and the CPU pulses /RESET.
    reset_banks(kWramBanks);
    wram_reset_pending_ = true;
  }
  const bool tape_output = (value & kTapeWriteData) != 0;
  if (tape_output_ != tape_output) {
    tape_output_ = tape_output;
    if (deck_.recording()) {
      deck_.record_level(tape_output, now());
    }
  }
  old_portc_ = static_cast<std::uint8_t>(value);
  set_beeper((value & 0x04) != 0);
  screen_enabled_ = (value & 0x01) == 0;
}

void Mz2500::set_beeper(bool level) {
  if (beeper_output_ == level) {
    return;
  }
  beeper_output_ = level;
  beeper_.set_level(synth_, static_cast<std::uint32_t>(sound_cycle_), level);
}

void Mz2500::pio_porta_write(std::uint8_t value) {
  const int columns = (value & 0x20) >> 5;
  if (prev_col_ != columns) {
    prev_col_ = static_cast<std::uint8_t>(columns);
    video_.set_text_columns(columns != 0);
  }
  key_mux_ = value & 0x1F;
}

void Mz2500::opn_porta_write(std::uint8_t value) {
  fdc_reverse_ = value & 2;
  video_.set_palette_select((value & 4) != 0);
  ym_porta_ = value;
}

void Mz2500::flush_fdc() {
  if (fdc_pending_ <= 0) {
    return;
  }
  const int cycles = fdc_pending_;
  fdc_pending_ = 0;
  fdc_.clock(cycles);
}

void Mz2500::update_fdc_system() {
  flush_fdc();
  fdc_.select(selected_drive_, side_, dden_);
  for (std::size_t i = 0; i < floppy_drives_.size(); ++i) {
    floppy_drives_[i].motor_on = motor_[i];
  }
}

void Mz2500::floppy_select_write(std::uint8_t value) {
  selected_drive_ = (value & 0x03) ^ fdc_reverse_;
  if (selected_drive_ < 2) {
    motor_[static_cast<std::size_t>(selected_drive_)] = (value & 0x80) != 0;
  }
  update_fdc_system();
}

void Mz2500::floppy_side_write(std::uint8_t value) {
  side_ = value & 1;
  update_fdc_system();
}

void Mz2500::floppy_dden_write(std::uint8_t value) {
  dden_ = (value & 1) == 0; // (the chip's DDEN* line)
  update_fdc_system();
}

void Mz2500::sample_joysticks(const InputFrame& input) {
  for (std::size_t player = 0; player < 2; ++player) {
    std::uint8_t pins = 0xFF;
    for (int bit = 0; bit < 6; ++bit) {
      if (input.pressed(stick_buttons_[player][static_cast<std::size_t>(bit)])) {
        pins &= static_cast<std::uint8_t>(~(1 << bit));
      }
    }
    joy_[player] = pins;
  }
}

void Mz2500::joystick_write(std::uint8_t value) { joy_mode_ = value; }

std::uint8_t Mz2500::joystick_read() {
  polled_ = true;
  std::uint8_t result = 0xFF;
  const int selected = (joy_mode_ & 0x40) != 0 ? 1 : 0;
  const std::uint8_t in_r = static_cast<std::uint8_t>(~joy_[static_cast<std::size_t>(selected)]);
  bool direction_enable = false;
  if ((joy_mode_ & 0x40) != 0) {
    if ((joy_mode_ & 0x04) == 0) {
      result &= static_cast<std::uint8_t>(~0x20);
    }
    if ((joy_mode_ & 0x08) == 0) {
      result &= static_cast<std::uint8_t>(~0x10);
    }
    direction_enable = (joy_mode_ & 0x20) == 0;
  } else {
    if ((joy_mode_ & 0x01) == 0) {
      result &= static_cast<std::uint8_t>(~0x20);
    }
    if ((joy_mode_ & 0x02) == 0) {
      result &= static_cast<std::uint8_t>(~0x10);
    }
    direction_enable = (joy_mode_ & 0x10) == 0;
  }
  if (direction_enable) {
    result &= static_cast<std::uint8_t>(~(in_r & 0x0F));
  }
  result &= static_cast<std::uint8_t>(~(in_r & 0x30));
  return result;
}

void Mz2500::bank_data_write(std::uint8_t value) {
  bank_val_[bank_addr_] = value & 0x3F;
  bank_addr_ = (bank_addr_ + 1) & 7;
}

std::uint8_t Mz2500::kanji_read(int offset) {
  return kanji2_[static_cast<std::size_t>(((kanji_index_ << 1) | (offset & 1)) & 0x1FFFF)];
}

void Mz2500::kanji_write(int offset, std::uint8_t value) {
  if ((offset & 1) != 0) {
    kanji_index_ = static_cast<std::uint16_t>((value << 8) | (kanji_index_ & 0x00FF));
  } else {
    kanji_index_ = static_cast<std::uint16_t>((kanji_index_ & 0xFF00) | value);
  }
}

void Mz2500::flush_sound() {
  sound_.run_to(sound_cycle_, synth_);
  sound_event_ = sound_.next_event();
}

std::uint8_t Mz2500::in(int port) {
  const int low = port & 0xFF;
  const int high = (port >> 8) & 0xFF;
  if ((low >= kSioA && low <= kSioA + 3) || (low >= 0xB0 && low <= 0xB3)) {
    return 0xFF; // the Z80 SIO (serial ports and the mouse) is not modelled
  }
  if (low >= kFdc && low <= kFdc + 3) {
    flush_fdc();
    std::uint8_t value = 0xFF;
    switch (low - kFdc) {
    case 0:
      value = fdc_.read(0);
      break;
    case 1:
      value = fdc_.read(1);
      break;
    case 2:
      value = fdc_.read(2);
      break;
    default:
      value = fdc_.read(3);
      break;
    }
    return static_cast<std::uint8_t>(~value); // MB8876: the data bus is inverted
  }
  switch (low) {
  case kBankAddr:
    return bank_addr_;
  case kBankData: {
    const std::uint8_t result = bank_val_[bank_addr_];
    bank_addr_ = (bank_addr_ + 1) & 7;
    return result;
  }
  case kKanji0:
    return kanji_read(0);
  case kKanji1:
    return kanji_read(1);
  case kBPlane:
    return video_.cg_latch_read(0, vblank_);
  case kRPlane:
    return video_.cg_latch_read(1, vblank_);
  case kGPlane:
    return video_.cg_latch_read(2, vblank_);
  case kIPlane:
    return video_.cg_latch_read(3, vblank_);
  case kYm:
    flush_sound();
    return sound_.read(0);
  case kYmData:
    flush_sound();
    return sound_.read(1);
  case kExtension:
    return 0x30;
  case kRtc:
    return rtc_.read(high);
  case kJoy:
    return joystick_read();
  case kCrtc:
  case kCrtc + 1:
  case kCrtc + 2:
  case kCrtc + 3: {
    const std::uint8_t vblank_bit = vblank_ ? 0 : 1;
    const std::uint8_t hblank_bit = hblank_ ? 0 : 2;
    return static_cast<std::uint8_t>(vblank_bit | hblank_bit);
  }
  default:
    break;
  }
  if (low >= kPpi && low < kPpi + 4) {
    return static_cast<std::uint8_t>(ppi_.read(low - kPpi));
  }
  if (low >= kPit && low < kPit + 4) {
    return timer_.read(low - kPit);
  }
  if (low >= kPio && low < kPio + 4) {
    return pio_.read_alt(low - kPio);
  }
  return 0xFF;
}

void Mz2500::out(int port, std::uint8_t value) {
  const int low = port & 0xFF;
  const int high = (port >> 8) & 0xFF;
  if (low >= kFdc && low <= kFdc + 3) {
    flush_fdc();
    switch (low - kFdc) {
    case 0:
      fdc_.write(0, static_cast<std::uint8_t>(~value));
      break;
    case 1:
      fdc_.write(1, static_cast<std::uint8_t>(~value));
      break;
    case 2:
      fdc_.write(2, static_cast<std::uint8_t>(~value));
      break;
    default:
      fdc_.write(3, static_cast<std::uint8_t>(~value));
      break;
    }
    return;
  }
  switch (low) {
  case kPalette4096:
    video_.palette_4096_write(high, value);
    return;
  case kBankAddr:
    bank_addr_ = value & 7;
    return;
  case kBankData:
    bank_data_write(value);
    return;
  case kBankMode:
    bank_mode_ = value;
    return;
  case kKanji0:
    kanji_write(0, value);
    return;
  case kKanji1:
    kanji_write(1, value);
    return;
  case kBPlane:
    video_.cg_addr_write(value);
    return;
  case kRPlane:
    video_.cg_data_write(value);
    return;
  case kGPlane:
  case kIPlane:
    return;
  case kIrqSelect:
    irq_select_write(value);
    return;
  case kIrqVector:
    irq_vector_write(value);
    return;
  case kYm:
  case kYmData:
    flush_sound();
    sound_.write(low - kYm, value);
    flush_sound();
    return;
  case kRtc:
    rtc_.write(high, value);
    return;
  case kSioSetup:
    sio_access_bit_ = (value & 0x80) != 0;
    return;
  case kDictBank:
    dic_bank_ = value;
    return;
  case kKanjiBank:
    kanji_bank_ = value;
    return;
  case kFloppySelect:
    floppy_select_write(value);
    return;
  case kFloppySide:
    floppy_side_write(value);
    return;
  case kFloppyDden:
    floppy_dden_write(value);
    return;
  case kJoy:
    joystick_write(value);
    return;
  default:
    break;
  }
  if (low >= kPpi && low < kPpi + 4) {
    ppi_.write(low - kPpi, value);
  } else if (low >= kPit && low < kPit + 4) {
    timer_.write(low - kPit, value);
  } else if (low >= kPio && low < kPio + 4) {
    pio_.write_alt(low - kPio, value);
  } else if (low >= kPitGate && low < kPitGate + 4) {
    pit_gate_pulse();
  } else if (low >= kCrtc && low < kCrtc + 4) {
    video_.text_crtc_write(low - kCrtc, value);
  }
}

void Mz2500::sync_state(StateArchive& archive) {
  archive.section("mz2500", 3, [&] {
    const bool current = archive.section_version() >= 2; // (1: another model of the disk controller)
    const bool recording_state = archive.section_version() >= 3; // (2: cassette recording)
    archive.sync_array("ram", std::span(wram_));
    archive.sync_array("bank_val", std::span(bank_val_));
    archive.sync("bank_addr", bank_addr_);
    archive.sync("bank_mode", bank_mode_);
    archive.sync("kanji_bank", kanji_bank_);
    archive.sync("dic_bank", dic_bank_);
    archive.sync("kanji_index", kanji_index_);
    archive.sync("sio_access_bit", sio_access_bit_);
    archive.sync("ym_porta", ym_porta_);
    archive.sync("fdc_reverse", fdc_reverse_);
    archive.sync_array("irq_vector", std::span(irq_vector_));
    archive.sync_array("irq_mask", std::span(irq_mask_));
    archive.sync_array("irq_pending", std::span(irq_pending_));
    archive.sync("irq_sel", irq_sel_);
    archive.sync("irq_line", irq_line_);
    archive.sync("old_portc", old_portc_);
    archive.sync("screen_enabled", screen_enabled_);
    archive.sync("key_mux", key_mux_);
    archive.sync("prev_col", prev_col_);
    archive.sync("joy_mode", joy_mode_);
    archive.sync_array("joy", std::span(joy_));
    archive.sync("ipl_reset_delay", ipl_reset_delay_);
    archive.sync("wram_reset_pending", wram_reset_pending_);
    archive.sync("line_fraction", line_fraction_);
    archive.sync("fdc_pending", fdc_pending_);
    archive.sync("sound_fraction", sound_fraction_);
    archive.sync("sound_cycle", sound_cycle_);
    archive.sync("beeper_output", beeper_output_);
    archive.sync("vblank", vblank_);
    archive.sync("hblank", hblank_);
    archive.sync("vblank_triggered", vblank_triggered_);
    archive.sync("selected_drive", selected_drive_);
    archive.sync("side", side_);
    archive.sync("dden", dden_);
    archive.sync_array("motor", std::span(motor_));
    archive.sync("frame", counters_.frame);
    archive.sync("lag_count", counters_.lag_count);
    archive.sync("is_lag", counters_.is_lag);
    archive.sync("reset_held", reset_held_);
    archive.sync("power_held", power_held_);
    cpu_.sync_state(archive);
    video_.sync_state(archive);
    keyboard_.sync_state(archive);
    ppi_.sync_state(archive);
    pio_.sync_state(archive);
    timer_.sync_state(archive);
    rtc_.sync_state(archive);
    sound_.sync_state(archive);
    synth_.sync_state(archive);
    beeper_.sync_state(archive);
    devices::sync_1793_state(fdc_, archive, current);
    if (!current) {
      dden_ = !dden_; // (it was held the other way round)
      fdc_.select(selected_drive_, side_, dden_);
    }
    for (auto& drive : floppy_drives_) {
      drive.sync_state(archive);
    }
    archive.sync_array("tape_held", std::span(tape_held_));
    archive.sync("armed", armed_);
    archive.sync("end", end_);
    archive.sync("transport", transport_);
    archive.sync("port_b_output", port_b_output_);
    archive.sync("record_armed", record_armed_);
    if (recording_state) {
      archive.sync("tape_output", tape_output_);
    }
    {
      const auto previous = tapes_.current();
      tapes_.sync_state(archive, "mz2500/tape");
      if (archive.is_reading() && previous != tapes_.current()) {
        load_tape();
      }
      deck_.sync_state(archive);
    }
    for (std::size_t d = 0; d < disks_.size(); ++d) {
      disks_[d].sync_state(archive, "mz2500/disk" + std::to_string(d));
      if (archive.is_reading() && disks_[d].current() != in_drive_[d]) {
        load_drive(static_cast<int>(d));
      }
    }
    for (auto& queue : disks_) {
      for (auto& entry : queue.entries()) {
        entry.value->sync_writes(archive);
      }
    }
    if (archive.is_reading()) {
      sound_event_ = sound_.next_event();
    }
  });
}

void* Mz2500::query_service(ServiceId id) {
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
    return static_cast<DriveActivity*>(this);
  case ServiceId::DiskInfo:
    return static_cast<DiskInfo*>(this);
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

int Mz2500::drive_of(std::size_t slot) const { return slot < 2 ? static_cast<int>(slot) : -1; }

void Mz2500::load_drive(int drive) {
  const auto d = static_cast<std::size_t>(drive);
  report_disk_[d] = nullptr;
  in_drive_[d] = disks_[d].current();
  const auto* entry = disks_[d].current_entry();
  floppy_drives_[d].disk = entry != nullptr ? entry->value : nullptr;
}

std::span<const MediaSlot> Mz2500::slots() const { return slots_; }

std::size_t Mz2500::add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) {
  const auto hash = fnv1a64(std::as_bytes(std::span(image)));
  if (slot == kTapeSlot) {
    const auto index = tapes_.add(std::move(name), hash, mz::read_cassette(image, true));
    if (!tapes_.current()) {
      select(slot, index);
    }
    return index;
  }
  const int drive = drive_of(slot);
  if (drive < 0) {
    throw std::out_of_range("No such media slot");
  }
  devices::FluxDisk flux;
  if (devices::is_flux_image(image)) {
    flux = devices::load_disk_image(image);
  } else if (devices::is_d88(image)) {
    flux = devices::flux_from_d88(image);
  } else if (devices::is_cpc_dsk(image)) {
    flux = devices::flux_from_cpc_dsk(image);
  } else {
    throw devices::DiskFormatError("Unrecognised MZ-2500 disk image (expected D88 or DSK).");
  }
  auto disk = std::make_shared<devices::FluxDisk>(std::move(flux));
  auto& queue = disks_[static_cast<std::size_t>(drive)];
  const auto index = queue.add(std::move(name), hash, std::move(disk));
  if (!queue.current()) {
    select(slot, index);
  }
  return index;
}

void Mz2500::select(std::size_t slot, std::optional<std::size_t> index) {
  if (slot == kTapeSlot) {
    tapes_.set_current(index);
    load_tape();
    record_armed_ = false;
    armed_ = index.has_value();
    end_ = false;
    return;
  }
  const int drive = drive_of(slot);
  if (drive < 0) {
    return;
  }
  disks_[static_cast<std::size_t>(drive)].set_current(index);
  load_drive(drive);
}

void Mz2500::remove(std::size_t slot, std::size_t index) {
  if (slot == kTapeSlot) {
    if (tapes_.current() == index) {
      select(slot, std::nullopt);
    }
    tapes_.remove(index);
    return;
  }
  const int drive = drive_of(slot);
  if (drive < 0) {
    return;
  }
  auto& queue = disks_[static_cast<std::size_t>(drive)];
  if (queue.current() == index) {
    select(slot, std::nullopt);
  }
  queue.remove(index);
  in_drive_[static_cast<std::size_t>(drive)] = queue.current();
}

std::vector<std::string> Mz2500::queue(std::size_t slot) const {
  if (slot == kTapeSlot) {
    return tapes_.names();
  }
  const int drive = drive_of(slot);
  return drive >= 0 ? disks_[static_cast<std::size_t>(drive)].names() : std::vector<std::string>{};
}

std::optional<std::size_t> Mz2500::current(std::size_t slot) const {
  if (slot == kTapeSlot) {
    return tapes_.current();
  }
  const int drive = drive_of(slot);
  return drive >= 0 ? disks_[static_cast<std::size_t>(drive)].current() : std::nullopt;
}

std::optional<bool> Mz2500::write_protected(std::size_t slot) const {
  const int drive = drive_of(slot);
  if (drive < 0) {
    return std::nullopt;
  }
  const auto* entry = disks_[static_cast<std::size_t>(drive)].current_entry();
  return entry != nullptr ? std::optional<bool>(entry->value->write_protected) : std::nullopt;
}

bool Mz2500::set_write_protected(std::size_t slot, bool on) {
  const int drive = drive_of(slot);
  if (drive < 0) {
    return false;
  }
  auto* entry = disks_[static_cast<std::size_t>(drive)].current_entry();
  if (entry == nullptr) {
    return false;
  }
  entry->value->write_protected = on;
  return true;
}

std::optional<MediaBay::Written> Mz2500::written(std::size_t slot, std::size_t index) const {
  if (slot == kTapeSlot) {
    if (tapes_.current() != index || !deck_.has_recordings()) {
      return std::nullopt;
    }
    return Written{devices::write_csw(deck_.blocks()), "csw"};
  }
  const int drive = drive_of(slot);
  if (drive < 0) {
    return std::nullopt;
  }
  const auto& queue = disks_[static_cast<std::size_t>(drive)];
  if (index >= queue.entries().size()) {
    return std::nullopt;
  }
  const auto& entry = queue.entries()[index];
  if (!entry.value || !entry.value->has_writes()) {
    return std::nullopt;
  }
  return devices::write_disk_image(*entry.value, entry.name, "d88");
}

bool Mz2500::seek(std::size_t slot, std::size_t position) {
  if (slot != kTapeSlot || position >= deck_.blocks().size()) {
    return false;
  }
  deck_.set_current_block(static_cast<int>(position));
  return true;
}

std::optional<std::size_t> Mz2500::position(std::size_t slot) const {
  return slot == kTapeSlot && deck_.loaded()
             ? std::optional<std::size_t>(static_cast<std::size_t>(deck_.current_block()))
             : std::nullopt;
}

bool Mz2500::floppy_active() const { return fdc_.busy() || floppy_drives_[0].motor_on || floppy_drives_[1].motor_on; }
bool Mz2500::light_on() const { return deck_.playing() || deck_.recording() || floppy_active(); }
std::string Mz2500::light_label() const { return floppy_active() ? "Disk" : "Tape"; }

void Mz2500::tape_button(int button) {
  armed_ = false;
  end_ = false;
  switch (button) {
  case 0:
    record_armed_ = false;
    deck_.play();
    break;
  case 1:
    deck_.stop();
    record_armed_ = false;
    break;
  case 2:
    deck_.rewind();
    record_armed_ = false;
    break;
  case 3:
    deck_.skip_block(true);
    record_armed_ = false;
    break;
  case 4:
    deck_.skip_block(false);
    record_armed_ = false;
    break;
  case 5:
    if (deck_.loaded()) {
      record_armed_ = true; // and the machine starts the tape
    }
    break;
  default:
    break;
  }
}

void Mz2500::load_tape() {
  deck_.eject();
  if (const auto* entry = tapes_.current_entry()) {
    deck_.load(entry->value);
  }
}

std::size_t Mz2500::media_slot() const { return kTapeSlot; }
bool Mz2500::loaded() const { return deck_.loaded(); }
bool Mz2500::playing() const { return deck_.playing(); }
int Mz2500::current_block() const { return deck_.current_block(); }
std::vector<std::string> Mz2500::blocks() const {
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
double Mz2500::position_seconds() const { return static_cast<double>(deck_.elapsed_tstates()) / 3'500'000.0; }
double Mz2500::length_seconds() const { return static_cast<double>(deck_.length_tstates()) / 3'500'000.0; }
std::vector<TapeDeckStatus::Block> Mz2500::block_details() const {
  std::vector<TapeDeckStatus::Block> out;
  const auto& tape = deck_.blocks();
  for (std::size_t index = 0; index < tape.size(); ++index) {
    const auto& block = tape[index];
    TapeDeckStatus::Block detail;
    detail.type = devices::tape_block_type_name(block.type);
    detail.title = detail.type;
    for (const auto& [kind, value] : block.info) {
      detail.fields.emplace_back(devices::tape_info_name(kind), value);
      if (kind == devices::TapeInfo::Title || kind == devices::TapeInfo::Program ||
          kind == devices::TapeInfo::TextDescription) {
        detail.title = value;
      }
    }
    if (block.recorded) {
      detail.fields.emplace_back("Recorded", "yes");
    }
    detail.start_seconds = static_cast<double>(deck_.block_start_tstates(static_cast<int>(index))) / 3'500'000.0;
    const int next = static_cast<int>(index + 1);
    detail.length_seconds =
        static_cast<double>(deck_.block_start_tstates(next) - deck_.block_start_tstates(static_cast<int>(index))) /
        3'500'000.0;
    out.push_back(std::move(detail));
  }
  return out;
}
TapeDeckStatus::Controls Mz2500::controls() const {
  return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
}

std::vector<DriveActivity::Drive> Mz2500::drives() const {
  std::vector<DriveActivity::Drive> out;
  for (const auto& drive : floppy_drives_) {
    DriveActivity::Drive activity;
    activity.kind = "3.5inch";
    activity.motor = drive.motor_on;
    activity.disk = drive.disk != nullptr;
    activity.steps = drive.steps_taken;
    activity.step_ms = drive.profile().track_to_track_ms;
    out.push_back(activity);
  }
  return out;
}

int Mz2500::disk_drives() const { return 2; }

DiskInfo::Live Mz2500::disk_live(int drive) const {
  const auto& d = floppy_drives_[static_cast<std::size_t>(drive & 1)];
  return DiskInfo::Live{d.current_cylinder(), d.motor_on};
}

std::optional<DiskInfo::Report> Mz2500::disk_report(int drive) const {
  const auto d = static_cast<std::size_t>(drive & 1);
  const devices::FluxDisk* disk = floppy_drives_[d].disk.get();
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

std::vector<RegisterValue> Mz2500::registers() const {
  const auto& cpu = cpu_;
  using C = Cpu;
  const auto r16 = [&](std::uint16_t lo, std::uint16_t hi) -> std::uint64_t { return cpu.reg16(lo, hi); };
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

bool Mz2500::set_register(std::string_view name, std::uint64_t value) {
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

std::uint64_t Mz2500::total_cycles() const { return static_cast<std::uint64_t>(now()); }
std::string Mz2500::cpu_name() const { return "Z80"; }
std::string Mz2500::pc_register() const { return "PC"; }

Disassembly Mz2500::disassemble(std::uint64_t address) const {
  auto instruction = devices::disassemble_z80(static_cast<std::uint16_t>(address), peek());
  return {std::move(instruction.text), instruction.length};
}

std::string Mz2500::trace_header() const { return devices::kZ80TraceHeader; }

void Mz2500::set_trace_sink(std::function<void(const TraceLine&)> sink) {
  trace_sink_ = std::move(sink);
  hook_cpu();
}

void Mz2500::set_exec_hook(std::function<void(std::uint64_t)> hook) {
  exec_hook_ = std::move(hook);
  hook_cpu();
}

bool Mz2500::set_step_hook(std::function<void(const Step&)> hook) {
  step_hook_ = std::move(hook);
  hook_cpu();
  return true;
}

bool Mz2500::set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) {
  port_write_hook_ = std::move(hook);
  return true;
}

bool Mz2500::set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) {
  ram_access_hook_ = std::move(hook);
  return true;
}

void Mz2500::hook_cpu() {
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

std::function<std::uint8_t(std::uint16_t)> Mz2500::peek() const {
  return [this](std::uint16_t address) { return peek_bus(address); };
}

void Link::OnExecFetch(std::uint16_t) {}
std::uint8_t Link::FetchDB() { return machine_->acknowledge(); }
std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->peek_bus(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (machine_->ram_access_hook_) {
    machine_->ram_access_hook_(address, false);
  }
  return machine_->peek_bus(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  if (machine_->ram_access_hook_) {
    machine_->ram_access_hook_(address, true);
  }
  machine_->write_bus(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->in(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  if (machine_->port_write_hook_) {
    machine_->port_write_hook_(port, value);
  }
  machine_->out(port, value);
}

class Mz2500Factory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "Sharp ");
    return presets;
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"mz2500",
                                "MZ-2500",
                                "Sharp MZ-2500 (Super MZ) / MZ-2520",
                                "MZ-2500",
                                "Vitrine contributors",
                                "Sharp MZ-2500 (Super MZ) and the cut-down MZ-2520: BASIC-M25 boots from the "
                                "3.5-inch disk drives, with text/PCG and graphics video, YM2203 sound.",
                                "Sharp", 1985};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80B, 6 MHz", "custom LSI", "Yamaha YM2203 (OPN)", "128K",
         "3.5-inch disk (Fujitsu MB8876A, a WD1791), cassette"},
        {"mz2520", "", "", "", "", "3.5-inch disk (Fujitsu MB8876A, a WD1791)"},
    };
    return kParts;
  }
  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "Choose the Sharp computer.", "mz2500",
                      {{"mz2500", "MZ-2500 (Super MZ)"}, {"mz2520", "MZ-2520"}});
      schema.add_string("rtc_start", "Clock start",
                        "The date and time the RP5C15 calendar starts at, as YYYY-MM-DD HH:MM:SS.",
                        "1985-01-01 00:00:00");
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
        {"mz2500.ipl",
         "MZ-2500 IPL ROM",
         false,
         {{"ccb3cfdf461feea9db8d8d3a8815f7e345d274f7", 0x8000, "mz2500_ipl.rom"}}},
        {"mz2520.ipl",
         "MZ-2520 IPL ROM",
         false,
         {{"faf71236b3ad82d30184adea951d43d10ced663d", 0x8000, "mz2520_ipl2520.rom"}}},
        {"mz2500.kanji",
         "MZ-2500 kanji ROM",
         false,
         {{"cc8fae0cd1736bc11c110e1c84d3f620c5e35b80", 0x40000, "mz2500_kanji.rom"}}},
        {"mz2500.kanji2",
         "MZ-2500 kanji 2 ROM",
         false,
         {{"771c4d559b5241390215edee798f3bce169d418c", 0x20000, "mz2500_kanji2.rom"}}},
        {"mz2500.dict",
         "MZ-2500 dictionary ROM",
         false,
         {{"19a5ba85055f048a84ed4e8d471aaff70fcf0374", 0x40000, "mz2500_dict.rom"}}},
        {"mz2500.phone",
         "MZ-2500 phone ROM",
         false,
         {{"2589f0c95028037a41ca32a8fd799c5f085dab51", 0x4000, "mz2500_phone.rom"}}},
    };
    return kFirmware;
  }
  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Mz2500>(params);
  }
  std::map<std::string, std::string> default_bindings() const override { return mz2500::Keyboard::bindings(); }
};
} // namespace

const emu::CoreFactory& mz2500_factory() {
  static const Mz2500Factory kFactory;
  return kFactory;
}
} // namespace vitrine::cores
