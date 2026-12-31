// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont, O. Galibert
// Derived from: MAME @ db241df3f0
//               src/mame/apple/mac128.cpp (the wiring, the memory maps, the mouse and the drives' speed),
//               BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/mac/mac.h"

#include "Moira.h"
#include "common/least.h"
#include "cores/mac/colour_mac.h"
#include "cores/mac/colour_roms.h"
#include "cores/mac/keyboard.h"
#include "cores/mac/lc_mac.h"
#include "cores/mac/portable_mac.h"
#include "cores/mac/quadra_mac.h"
#include "cores/mac/sound.h"
#include "cores/mac/storage.h"
#include "devices/io/adb/adb_transceiver.h"
#include "devices/io/via6522/via6522.h"
#include "devices/io/z8530/z8530.h"
#include "devices/rtc/macrtc/macrtc.h"

#include <algorithm>
#include <format>
#include <stdexcept>

namespace vitrine::cores {
namespace mac {
using namespace emu;

// The clocks: a 15.6672 MHz crystal gives the pixels, half of it the processor's; the SCC has its own 3.672 MHz.
constexpr int kClock = 7833600;
constexpr int kSccClock = 3672000;

// The raster (Guide to the Macintosh Family Hardware, "Video"): 512 pixels of picture and 192 of blanking a line, two
// a CPU clock; 28 lines of blanking, then 342 of picture.
constexpr int kLineClocks = 352;
constexpr int kVisibleClocks = 256;
constexpr int kLines = 370;
constexpr int kBlankLines = 28;
constexpr int kWidth = 512;
constexpr int kHeight = 342;
constexpr int kSoundFetch = kLineClocks - 4;  // the last four clocks take the line's sound word
constexpr int kWordClocks = 8;                // the picture takes four of every eight

// The buffers, down from the end of memory.
constexpr std::uint32_t kMainScreen = 0x5900;
constexpr std::uint32_t kOtherScreen = 0xd900;
constexpr std::uint32_t kMainSound = 0x300;
constexpr std::uint32_t kOtherSound = 0x5f00;

// The memory map's regions, by the address's top bits.
constexpr std::uint32_t kRomStart = 0x400000;
constexpr std::uint32_t kRomEnd = 0x500000;
constexpr std::uint32_t kScsiStart = 0x580000;
constexpr std::uint32_t kHighRam = 0x600000;
constexpr std::uint32_t kSccRead = 0x800000;
constexpr std::uint32_t kSccWrite = 0xa00000;
constexpr std::uint32_t kIwm = 0xc00000;
constexpr std::uint32_t kViaGap = 0xe00000;
constexpr std::uint32_t kVia = 0xe80000;
constexpr std::uint32_t kEnd = 0xf00000;
// Where the SE has them (the rest as before).
constexpr std::uint32_t kSeSccRead = 0x900000;
constexpr std::uint32_t kSeSccWrite = 0xb00000;
constexpr std::uint32_t kSeIwm = 0xd00000;
constexpr std::uint32_t kMegabyte = 0x100000;

// Port A of the VIA.
constexpr int kVolumeMask = 0x07;
constexpr int kMainSoundBit = 0x08;
constexpr int kOverlayBit = 0x10;
constexpr int kHeadBit = 0x20;
constexpr int kMainScreenBit = 0x40;
constexpr int kSccRequestBit = 0x80;
// Port B.
constexpr int kRtcDataBit = 0x01;
constexpr int kRtcClockBit = 0x02;
constexpr int kRtcEnableBit = 0x04;
constexpr int kMouseButtonBit = 0x08;
constexpr int kMouseXBit = 0x10;
constexpr int kMouseYBit = 0x20;
constexpr int kBlankBit = 0x40;
constexpr int kSoundOffBit = 0x80;
// The SE's own use of the ports: the drives outside its case, the Desktop Bus and the SCSI chip's interrupt.
constexpr int kOutsideBit = 0x10;
constexpr int kAdbInterruptBit = 0x08;
constexpr int kAdbStateShift = 4;
constexpr int kScsiMaskBit = 0x40;
constexpr int kClassicBit = 0x08; // of port A: low on the Classic, by which its ROM knows it

// The VIA runs from the 68000's E clock: six CPU clocks low, four high.
constexpr int kEClock = 10;
constexpr int kERise = 6;
constexpr int kEAccess = 9;
constexpr int kEShortestWait = 6;

constexpr int kMouseLines = 10;  // a step each way at most every ten lines
constexpr int kMouseLimit = 512;

constexpr std::uint16_t kResetInstruction = 0x4e70;
constexpr std::uint16_t kSupervisor = 0x2000;

struct RomSet {
  std::string_view name;   // of the `rom` setting; empty where a model has only the one
  const char* high_file;
  const char* high_hash;
  const char* low_file;
  const char* low_hash;
  std::size_t half;
};
constexpr std::size_t kSmallHalf = 32 * 1024;
constexpr std::size_t kLargeHalf = 64 * 1024;
constexpr RomSet kRom128{"", "342-0220-a.u6d", "2590ff4af5ac0361babdf0dc5da18e2eecad454a",
                         "342-0221-a.u8d", "8507932a854bd28196a17785c8b1851cb53eaf64", kSmallHalf};
constexpr RomSet kRom512{"", "342-0220-b.u6d", "101ca6570f5a273e400d1a8bc63e15ee0e94153e",
                         "342-0221-b.u8d", "575586109e876cffa4a4d472cb38771aa21b70cb", kSmallHalf};
constexpr RomSet kRomPlus[] = {
    {"v3", "342-0341-c.u6d", "41317614ac71eb94941e9952f6ea37407e21ffff", "342-0342-b.u8d",
     "72f658c02bae265e8845899582575fb7c784ee87", kLargeHalf},
    {"v2", "342-0341-b.u6d", "bf43fa4f5a3dcbbac20f1fe1deedee0895454379", "342-0342-a.u8d",
     "679f529fbfc05f9cc98924c53457d2996dfcb1a7", kLargeHalf},
    {"v1", "342-0341-a.u6d", "be780580033d914b5035d60b5ebbd66bd1d28a9b", "342-0342-a.u8d",
     "679f529fbfc05f9cc98924c53457d2996dfcb1a7", kLargeHalf},
};
struct SeRom {
  const char* file;
  const char* hash;
  std::size_t size;
  const char* description;
};
constexpr SeRom kSeRoms[] = {
    {"macse.rom", "58532b7d0d49659fd5228ac334a1b094f0241968", 256 * 1024, "Macintosh SE ROM"},
    {"be06e171.rom", "d3670a90273d12e53d86d1228c068cb660b8c9d1", 256 * 1024, "Macintosh SE FDHD ROM"},
    // Its second half is a disk with System 6.0.3, which Command, Option, X and O start.
    {"341-0813__=c=1983-90_apple__japan__910d_d.27c4096_be.ue1", "ccd10904ddc0fb6a1d216b2e9effd5ec6cf5a83d", 512 * 1024,
     "Macintosh Classic ROM"},
};
constexpr const char* kM0110Hash = "32a3b58afb445a8675b12a4de3aec2fa00c99222";
constexpr const char* kM0110AHash = "a80404a122d74721cda13b285c412057c2c78bd7";

enum class Model : std::uint8_t { k128K, k512K, k512Ke, kPlus, kSe, kSeFdhd, kClassic };

// The SE's board, with the Desktop Bus: the SE itself, with SuperDrives or without, and the Classic.
constexpr bool has_se_board(Model model) { return model >= Model::kSe; }

Model model_of(const SettingsValues& sync) {
  const auto name = sync.get_string("model");
  return name == "128k"      ? Model::k128K
         : name == "512k"    ? Model::k512K
         : name == "512ke"   ? Model::k512Ke
         : name == "se"      ? Model::kSe
         : name == "sefdhd"  ? Model::kSeFdhd
         : name == "classic" ? Model::kClassic
                             : Model::kPlus;
}

std::size_t ram_size(Model model, const SettingsValues& sync) {
  constexpr std::size_t kKilobyte = 1024;
  if (model == Model::k128K) {
    return 128 * kKilobyte;
  }
  if (model >= Model::kPlus) {
    return static_cast<std::size_t>(std::stoi(sync.get_string("ram"))) * kKilobyte;
  }
  return 512 * kKilobyte;
}

const RomSet& rom_set(Model model, const SettingsValues& sync) {
  if (model == Model::k128K) {
    return kRom128;
  }
  if (model == Model::k512K) {
    return kRom512;
  }
  const auto name = sync.get_string("rom");
  for (const RomSet& set : kRomPlus) {
    if (set.name == name) {
      return set;
    }
  }
  return kRomPlus[0];
}

Keyboard::Model keyboard_model(Model model, const SettingsValues& sync) {
  if (has_se_board(model)) {
    return Keyboard::Model::kM0116;
  }
  return sync.get_string("keyboard") == "m0110a" ? Keyboard::Model::kM0110A : Keyboard::Model::kM0110;
}

class Machine;
class Processor final : public Moira {
public:
  explicit Processor(Machine& machine) : machine_(machine) {}
  using Moira::sync;
  void execute_instruction() {
    try {
      execute();
    } catch (const BusError&) {
      // A second fault while the first is taken stops a 68000 (MC68000 User's Manual, "Double Bus Fault").
      flags |= State::HALTED;
      setPC(getPC0());
    }
  }
  Machine& machine_;
};

struct CpuArchive {
  StateArchive& archive;
  template <class T>
  CpuArchive& operator<<(T& value) {
    archive.sync("CPU", value);
    return *this;
  }
};

// The Macintosh's logic board. The 68000 is Moira, and its clock is the time everything else counts by: Moira calls
// advance() as each bus cycle's halves pass, and advance() runs the events that have come due, the VIA's E clock
// and the raster's. The memory is shared: while the picture is being shown the processor has four clocks of every
// eight, so an access to RAM waits for its turn, and one to the ROM does not. See docs/mac.md.
class Machine final : public emu::Core,
                      public MemoryDomains,
                      public Debuggable,
                      public Disassembler,
                      public Tracer,
                      public ExecHooks,
                      public SaveRam {
public:
  explicit Machine(const CoreCreateParams& params)
      : model_(model_of(params.sync_settings)), model_name_(params.sync_settings.get_string("model")),
        ram_(ram_size(model_, params.sync_settings)),
        keyboard_(keyboard_model(model_, params.sync_settings), controller_, params),
        storage_(kClock, {.drives = model_ < Model::k512Ke    ? devices::Sony35Drive::Model::k400K
                                    : model_ < Model::kSeFdhd ? devices::Sony35Drive::Model::k800K
                                                              : devices::Sony35Drive::Model::kSuperDrive,
                          .second_drive = params.sync_settings.get_bool("external_drive"),
                          .scsi = model_ >= Model::kPlus,
                          .both_inside = model_ == Model::kSe || model_ == Model::kSeFdhd,
                          .iwm_scale = has_se_board(model_) ? 2 : 1}),
        rtc_(model_ >= Model::kPlus ? devices::MacRtc::Model::k3430042 : devices::MacRtc::Model::k3430040),
        rtc_start_(params.sync_settings.get_string("rtc_start")) {
    const auto load = [&](const char* file, std::size_t size) {
      auto bytes = params.firmware ? params.firmware(std::string("mac.") + file) : std::nullopt;
      if (!bytes || bytes->size() != size) {
        throw std::runtime_error(std::format("This Macintosh needs its system ROM, {}.", file));
      }
      return std::move(*bytes);
    };
    if (has_se_board(model_)) {
      const auto& rom = kSeRoms[static_cast<std::size_t>(model_) - static_cast<std::size_t>(Model::kSe)];
      rom_ = load(rom.file, rom.size);
      adb_.connect(0, &adb_keyboard_);
      adb_.connect(1, &adb_mouse_);
    } else {
      const RomSet& set = rom_set(model_, params.sync_settings);
      const auto high = load(set.high_file, set.half);
      const auto low = load(set.low_file, set.half);
      rom_.resize(2 * set.half);
      for (std::size_t i = 0; i < set.half; ++i) {
        rom_[2 * i] = high[i];
        rom_[2 * i + 1] = low[i];
      }
    }
    if (!rtc_.start(rtc_start_)) {
      throw std::runtime_error("The clock's start must be a date and time from 1904 on, such as 1984-01-24 10:00:00.");
    }
    via_.set_shift_register(true);
    via_.set_external_shift_clock(true);
    screen_.fill(kBlack);
    power_on();
  }

  void power_on() {
    std::ranges::fill(ram_, std::uint8_t{0});
    if (has_se_board(model_)) {
      adb_keyboard_.reset();
      adb_mouse_.reset();
    } else {
      keyboard_.power_on();
    }
    restart();
  }

  // The reset line: the switch, or power coming on.
  void restart() {
    reset_devices();
    cpu_.reset();
  }

  // The processor's RESET instruction pulls the same line.
  void reset_devices() {
    const std::uint64_t now = time();
    via_.reset();
    storage_.reset(now);
    sound_.reset();
    speed_total_ = 0;
    speed_count_ = 0;
    speed_index_ = {-1, -1};
    if (has_se_board(model_)) {
      overlay_ = true;
      adb_.reset();
    }
    apply_ports(now);
    update_interrupts();
  }

  [[nodiscard]] std::uint64_t time() const { return static_cast<std::uint64_t>(cpu_.getClock()); }

  // ---- memory ----

  // Two pairs of SIMMs: 2.5 MB is a pair of 1 MB ones and a pair of 256 KB ones after it. Every bank repeats.
  [[nodiscard]] std::uint32_t physical(std::uint32_t address) const {
    constexpr std::uint32_t kTwoMegabytes = 0x200000;
    constexpr std::uint32_t kSmallBank = 0x80000;
    if (ram_.size() == kTwoMegabytes + kSmallBank && (address & kTwoMegabytes) != 0) {
      return kTwoMegabytes + (address & (kSmallBank - 1));
    }
    if (ram_.size() == kTwoMegabytes + kSmallBank) {
      return address & (kTwoMegabytes - 1);
    }
    return address & static_cast<std::uint32_t>(ram_.size() - 1);
  }
  [[nodiscard]] bool in_ram(std::uint32_t address) const {
    if (address < kRomStart) {
      return !overlay_;
    }
    return !has_se_board(model_) && address >= kHighRam && address < kSccRead;
  }
  // The ROM also shows at 0 while the overlay is on. On the Plus, A17 high turns it off, by which the ROM's own
  // program tells a board with SCSI.
  [[nodiscard]] bool in_rom(std::uint32_t address) const {
    if (address >= kRomEnd || (address < kRomStart && !overlay_)) {
      return false;
    }
    return model_ != Model::kPlus || (address & 0x20000) == 0;
  }
  [[nodiscard]] std::uint8_t rom_byte(std::uint32_t address) const { return rom_[address & (rom_.size() - 1)]; }

  // The SE's overlay ends at the first access to the ROM's own addresses, or a write to the RAM's.
  void end_overlay() {
    if (has_se_board(model_)) {
      overlay_ = false;
    }
  }

  // Waits until the processor may start a bus cycle to RAM. Moira calls in the middle of the four clocks.
  void wait_for_ram() {
    constexpr int kIntoCycle = 2;
    const auto position = static_cast<int>(time() - line_start_) - kIntoCycle;
    int wait = 0;
    if (position < 0) {
      return;  // (it began before the line did)
    }
    if (position < kVisibleClocks && line_ >= kBlankLines) {
      if (has_se_board(model_)) {
        // its memory gives the picture two words at a time, in one of every four cycles
        constexpr int kLongClocks = 16;
        constexpr int kCycle = 4;
        wait = -position & (kCycle - 1);
        if (((position + wait) & (kLongClocks - 1)) == kLongClocks - kCycle) {
          wait += kCycle;
        }
      } else {
        wait = -position & (kWordClocks - 1);
      }
    } else if (position > kSoundFetch - 4 && position < kLineClocks) {
      wait = kLineClocks - position;
    }
    if (wait != 0) {
      cpu_.sync(wait);
    }
  }
  // A cycle to the VIA is timed by the E clock, as every 6800 peripheral's.
  void wait_for_via() {
    const int phase = static_cast<int>((time() + kEShortestWait) % kEClock);
    cpu_.sync(kEShortestWait + (kEAccess - phase + kEClock) % kEClock);
  }

  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    address &= 0xffffff;
    if (in_ram(address)) {
      return ram_[physical(address)];
    }
    if (in_rom(address)) {
      return rom_byte(address);
    }
    if (address >= kVia && address < kEnd) {
      return via_.peek(static_cast<int>(address >> 9) & 15);
    }
    if (in_iwm(address)) {
      return storage_.iwm_peek(static_cast<int>(address >> 9) & 15);
    }
    return 0xff;
  }

  [[nodiscard]] bool in_iwm(std::uint32_t address) const {
    return address >= (has_se_board(model_) ? kSeIwm : kIwm) && address < kViaGap;
  }
  [[nodiscard]] bool in_scc_read(std::uint32_t address) const {
    const std::uint32_t start = has_se_board(model_) ? kSeSccRead : kSccRead;
    return address >= start && address < start + (has_se_board(model_) ? kMegabyte : 2 * kMegabyte);
  }
  [[nodiscard]] bool in_scc_write(std::uint32_t address) const {
    const std::uint32_t start = has_se_board(model_) ? kSeSccWrite : kSccWrite;
    return address >= start && address < start + (has_se_board(model_) ? kMegabyte : 2 * kMegabyte);
  }
  [[nodiscard]] bool in_scsi(std::uint32_t address) const {
    return model_ >= Model::kPlus && address >= kScsiStart && address < kHighRam;
  }
  // An access by the SE's pseudo-DMA addresses is held up until the 5380 has or wants a byte. If it is held too long,
  // a bus error ends it.
  void wait_for_scsi(std::uint32_t address) {
    constexpr int kStep = 4;
    constexpr int kLongest = kClock / 4;
    for (int waited = 0; !storage_.scsi().data_request(); waited += kStep) {
      if (waited > kLongest) {
        throw BusError(address);
      }
      cpu_.sync(kStep);
      storage_.scsi().advance(time());
    }
  }

  // One bus cycle: `lanes` has a bit for each byte strobed (2 the even, high one; 1 the odd).
  std::uint16_t bus_read(std::uint32_t address, int lanes) {
    address &= 0xffffff;
    if (in_ram(address)) {
      wait_for_ram();
      note_ram_access(address, false);
      const std::uint32_t at = physical(address & ~1u);
      return static_cast<std::uint16_t>((ram_[at] << 8) | ram_[at + 1]);
    }
    if (in_rom(address)) {
      if (address >= kRomStart) {
        end_overlay();
      }
      return static_cast<std::uint16_t>((rom_byte(address & ~1u) << 8) | rom_byte(address | 1));
    }
    if (address >= kVia && address < kEnd) {
      wait_for_via();
      const int reg = static_cast<int>(address >> 9) & 15;
      if (reg == 0) {
        refresh_port_b();
        polled_ = true;
      }
      const std::uint8_t value = via_.read(reg);
      update_interrupts();
      return both(value);
    }
    if (in_iwm(address)) {
      return both(storage_.iwm_read(static_cast<int>(address >> 9) & 15, time()));
    }
    if (in_scc_read(address)) {
      if ((lanes & 2) == 0) {
        return 0xffff;
      }
      const int channel = (address & 2) != 0 ? devices::Z8530::kChannelA : devices::Z8530::kChannelB;
      const std::uint8_t value =
          (address & 4) != 0 ? scc_.read_data(channel, time()) : scc_.read_control(channel, time());
      update_interrupts();
      return both(value);
    }
    if (in_scsi(address)) {
      const int reg = static_cast<int>(address >> 4) & 7;
      storage_.scsi().advance(time());
      if (has_se_board(model_) && (address & 0x200) != 0) {
        wait_for_scsi(address);
      }
      const std::uint64_t now = time();
      const bool transfer = (address & 0x200) != 0 && storage_.scsi().data_request();
      const std::uint8_t value = transfer ? storage_.scsi().dma_read(now) : storage_.scsi().read(reg, now);
      update_interrupts();
      return both(value);
    }
    return 0xffff;
  }

  void bus_write(std::uint32_t address, std::uint16_t value, int lanes) {
    address &= 0xffffff;
    if (address < kRomStart) {
      end_overlay();
    }
    if (in_ram(address)) {
      wait_for_ram();
      note_ram_access(address, true);
      const std::uint32_t at = physical(address & ~1u);
      if ((lanes & 2) != 0) {
        ram_[at] = static_cast<std::uint8_t>(value >> 8);
      }
      if ((lanes & 1) != 0) {
        ram_[at + 1] = static_cast<std::uint8_t>(value);
      }
      return;
    }
    if (address >= kVia && address < kEnd) {
      wait_for_via();
      const int reg = static_cast<int>(address >> 9) & 15;
      via_.write(reg, static_cast<std::uint8_t>(value >> 8));
      apply_ports(time());
      update_interrupts();
      return;
    }
    if (in_iwm(address)) {
      storage_.iwm_write(static_cast<int>(address >> 9) & 15, static_cast<std::uint8_t>(value), time());
      return;
    }
    if (in_scc_write(address)) {
      if ((lanes & 1) == 0) {
        return;
      }
      const int channel = (address & 2) != 0 ? devices::Z8530::kChannelA : devices::Z8530::kChannelB;
      if ((address & 4) != 0) {
        scc_.write_data(channel, static_cast<std::uint8_t>(value), time());
      } else {
        scc_.write_control(channel, static_cast<std::uint8_t>(value), time());
      }
      update_interrupts();
      return;
    }
    if (in_scsi(address)) {
      const int reg = static_cast<int>(address >> 4) & 7;
      storage_.scsi().advance(time());
      if (has_se_board(model_) && (address & 0x200) != 0) {
        wait_for_scsi(address);
      }
      const std::uint64_t now = time();
      if ((address & 0x200) != 0 && storage_.scsi().data_request()) {
        storage_.scsi().dma_write(static_cast<std::uint8_t>(value), now);
      } else {
        storage_.scsi().write(reg, static_cast<std::uint8_t>(value), now);
      }
      update_interrupts();
    }
  }

  // ---- the VIA's lines ----

  // What the machine drives on port B's inputs.
  [[nodiscard]] std::uint8_t port_b_inputs() const {
    int pins = 0xff;
    pins &= rtc_.sending() && !rtc_.data_out() ? ~kRtcDataBit : 0xff;
    if (has_se_board(model_)) {
      pins &= adb_.interrupt() ? ~kAdbInterruptBit : 0xff;
      return static_cast<std::uint8_t>(pins);
    }
    pins &= mouse_button_ ? ~kMouseButtonBit : 0xff;
    pins &= mouse_quadrature_[0] ? 0xff : ~kMouseXBit;
    pins &= mouse_quadrature_[1] ? 0xff : ~kMouseYBit;
    const auto position = static_cast<int>(time() - line_start_);
    const bool showing = line_ >= kBlankLines && position < kVisibleClocks;
    pins &= showing ? ~kBlankBit : 0xff;
    return static_cast<std::uint8_t>(pins);
  }
  void refresh_port_b() {
    const auto outputs = static_cast<std::uint8_t>(~via_.b.ddr | (via_.b.or_ & via_.b.ddr));
    via_.b.p = static_cast<std::uint8_t>(outputs & (port_b_inputs() | via_.b.ddr));
  }

  // The outputs' effects, after a write to the VIA or when T1 turns PB7 over.
  void apply_ports(std::uint64_t now) {
    const auto port_a = static_cast<std::uint8_t>(~via_.a.ddr | (via_.a.or_ & via_.a.ddr));
    if (has_se_board(model_)) {
      if (model_ != Model::kClassic) { // its ROM leaves the line alone: one drive is inside and the other outside
        storage_.set_inside((port_a & kOutsideBit) == 0, now);
      }
    } else {
      overlay_ = (port_a & kOverlayBit) != 0;
      main_sound_ = (port_a & kMainSoundBit) != 0;
    }
    main_screen_ = (port_a & kMainScreenBit) != 0;
    const bool head = (port_a & kHeadBit) != 0;
    if (head != head_select_) {
      head_select_ = head;
      storage_.set_head_select(head, now);
    }
    sound_.set_volume(port_a & kVolumeMask, now);
    const auto port_b = static_cast<std::uint8_t>(~via_.b.ddr | (via_.b.or_ & via_.b.ddr));
    rtc_.set_lines((port_b & kRtcEnableBit) != 0, (port_b & kRtcClockBit) != 0, (port_b & kRtcDataBit) != 0);
    if (has_se_board(model_)) {
      adb_.set_state(static_cast<std::uint8_t>((port_b >> kAdbStateShift) & 3));
      scsi_masked_ = (port_b & kScsiMaskBit) != 0;
    }
    apply_sound_gate(now);
  }
  void apply_sound_gate(std::uint64_t now) {
    const auto port_b = static_cast<std::uint8_t>(~via_.b.ddr | (via_.b.or_ & via_.b.ddr));
    const bool off = (via_.acr() & 0x80) != 0 ? via_.pb7() : (port_b & kSoundOffBit) != 0;
    sound_.set_enabled(!off, now);
  }

  // The E clock's two edges.
  void via_edge() {
    if (via_rising_) {
      via_.phi2_leading();
      if ((via_.acr() & 0x80) != 0) {
        apply_sound_gate(via_time_);
      }
      via_time_ += kEClock - kERise;
      refresh_via_inputs();
    } else {
      refresh_via_inputs();
      via_.phi2_trailing();
      if (has_se_board(model_)) {
        adb_.advance(kEClock, kClock, via_.b.c2 != 0);
      } else {
        keyboard_.advance(kEClock, kClock, via_.b.c2 != 0);
      }
      via_time_ += kERise;
    }
    via_rising_ = !via_rising_;
    update_interrupts();
  }
  void refresh_via_inputs() {
    via_.a.c1 = line_ < kBlankLines ? 0 : 1;
    if (second_high_) {
      via_.a.c2 = 1;
    } else {
      via_.a.c2 = 0;
    }
    const bool bus = has_se_board(model_);
    via_.b.c1 = (bus ? adb_.clock_line() : keyboard_.clock_line()) ? 1 : 0;
    if (!(bus ? adb_.data_line() : keyboard_.data_line())) {
      via_.b.c2 = 0;
    }
    if (scc_.request()) {
      via_.a.p = static_cast<std::uint8_t>(via_.a.p & (~kSccRequestBit | via_.a.ddr));
    }
    if (model_ == Model::kClassic) {
      via_.a.p = static_cast<std::uint8_t>(via_.a.p & (~kClassicBit | via_.a.ddr));
    }
    refresh_port_b();
  }

  void update_interrupts() {
    int level = 0;
    if (nmi_) {
      level = 4;
    } else if (scc_.irq()) {
      level = 2;
    } else if (via_.irq() || (has_se_board(model_) && !scsi_masked_ && storage_.scsi().interrupt())) {
      level = 1;
    }
    if (level != level_) {
      level_ = level;
      cpu_.setIPL(static_cast<std::uint8_t>(level));
    }
  }

  // ---- time ----

  void advance() {
    const std::uint64_t now = time();
    while (now >= next_event_) {
      if (via_time_ == next_event_) {
        via_edge();
      } else if (raster_time_ == next_event_) {
        raster_event();
      } else {
        scc_.advance(next_event_);
        update_interrupts();
      }
      schedule();
    }
  }
  void schedule() { next_event_ = least(via_time_, raster_time_, scc_.next_event()); }

  // A line's three events: its picture has been fetched, its sound word is, and the next line starts.
  void raster_event() {
    switch (raster_step_) {
    case 0:
      draw_line();
      raster_step_ = 1;
      raster_time_ = line_start_ + kSoundFetch;
      break;
    case 1:
      fetch_sound();
      raster_step_ = 2;
      raster_time_ = line_start_ + kLineClocks;
      break;
    default:
      raster_step_ = 0;
      next_line();
      raster_time_ = line_start_ + kVisibleClocks;
      break;
    }
  }

  void draw_line() {
    if (line_ < kBlankLines) {
      return;
    }
    const auto row = static_cast<std::uint32_t>(line_ - kBlankLines);
    constexpr std::uint32_t kRowBytes = kWidth / 8;
    const auto top = static_cast<std::uint32_t>(ram_.size());
    const std::uint32_t source = top - (main_screen_ ? kMainScreen : kOtherScreen) + row * kRowBytes;
    std::uint32_t* pixel = screen_.data() + static_cast<std::size_t>(row) * kWidth;
    for (std::uint32_t i = 0; i < kRowBytes; ++i) {
      const std::uint8_t byte = ram_[source + i];
      for (int bit = 7; bit >= 0; --bit) {
        *pixel++ = ((byte >> bit) & 1) != 0 ? kBlack : kWhite;
      }
    }
  }

  void fetch_sound() {
    const auto top = static_cast<std::uint32_t>(ram_.size());
    const std::uint32_t at =
        top - (main_sound_ ? kMainSound : kOtherSound) + static_cast<std::uint32_t>(line_) * 2;
    sound_.load(ram_[at], line_start_ + kLineClocks);
    speed_sample(ram_[at + 1]);
  }

  // The word's second byte is a pulse that sets the speed of a 400K drive: a 6-bit shift counter's start value. The
  // system's program spreads a speed over ten of them, so a hundred give it exactly.
  void speed_sample(std::uint8_t value) {
    static constexpr std::uint8_t kLength[64] = {
        0,  1,  59, 2,  60, 40, 54, 3,  61, 32, 49, 41, 55, 19, 35, 4,  62, 52, 30, 33, 50, 12,
        14, 42, 56, 16, 27, 20, 36, 23, 44, 5,  63, 58, 39, 53, 31, 48, 18, 34, 51, 29, 11, 13,
        15, 26, 22, 43, 57, 38, 47, 17, 28, 10, 25, 21, 37, 46, 9,  24, 45, 8,  7,  6};
    constexpr int kSamples = 100;
    constexpr int kShortest = 11;
    constexpr int kLastIndex = 399;
    speed_total_ += kLength[value & 0x3f];
    if (++speed_count_ < kSamples) {
      return;
    }
    const int index = std::clamp(speed_total_ / (kSamples / 10) - kShortest, 0, kLastIndex);
    speed_total_ = 0;
    speed_count_ = 0;
    // a new speed counts once it has been seen twice, not while it changes
    if (index == speed_index_[1] && speed_index_[1] != speed_index_[0]) {
      storage_.set_speed(drive_speed(index), time());
    }
    speed_index_[0] = speed_index_[1];
    speed_index_[1] = index;
  }
  // Sony's drive: 342.5 rpm at a duty of 9.4%, 702.5 at 91%, a straight line between; in thousandths.
  [[nodiscard]] static std::uint32_t drive_speed(int index) {
    constexpr std::int64_t kSlots = 419;
    // (index / 419 - 0.094) * 360000 / 0.816 + 342500
    return static_cast<std::uint32_t>((index * std::int64_t{360000000} - 94 * std::int64_t{360000} * kSlots) /
                                          (816 * kSlots) +
                                      342500);
  }

  void next_line() {
    line_start_ += kLineClocks;
    if (++line_ == kLines) {
      line_ = 0;
      ++fields_;
    }
    storage_.tick(line_start_);
    if (has_se_board(model_)) {
      update_interrupts();
      return tick_clock();
    }
    if (line_ % kMouseLines == 0) {
      move_mouse();
    }
    tick_clock();
  }
  void tick_clock() {
    clock_phase_ += kLineClocks;
    second_high_ = clock_phase_ < kClock / 2;
    if (clock_phase_ >= kClock) {
      clock_phase_ -= kClock;
      second_high_ = true;
      rtc_.tick_second();
    }
  }

  // The mouse's two pairs of wheels: one line of each pair interrupts by the SCC's DCD, the other is read then, and
  // says which way.
  void move_mouse() {
    for (int axis = 0; axis < 2; ++axis) {
      int& count = mouse_count_[static_cast<std::size_t>(axis)];
      if (count == 0) {
        continue;
      }
      const bool forward = count > 0;
      count += forward ? -1 : 1;
      auto last = mouse_edge_[static_cast<std::size_t>(axis)] != 0;
      // up the screen is the wheel's forward turn
      const bool same = axis == 0 ? forward : !forward;
      mouse_quadrature_[static_cast<std::size_t>(axis)] = (last == same) ? 1 : 0;
      scc_.set_dcd(axis == 0 ? devices::Z8530::kChannelA : devices::Z8530::kChannelB, !last, line_start_);
      mouse_edge_[static_cast<std::size_t>(axis)] = last ? 0 : 1;
    }
    update_interrupts();
  }

  // ---- Core ----

  FrameResult run_frame(const InputFrame& input, RunFlags) override {
    if (input.pressed(power_)) {
      power_on();
    } else if (input.pressed(reset_)) {
      restart();
    }
    nmi_ = input.pressed(interrupt_);
    update_interrupts();
    keyboard_.update(input);
    mouse_button_ = input.pressed(mouse_left_);
    if (has_se_board(model_)) {
      adb_keyboard_.set_keys(keyboard_.bus_keys());
      adb_mouse_.set_button(mouse_button_);
      adb_mouse_.move(input.axis(mouse_x_), input.axis(mouse_y_));
    }
    mouse_count_[0] = std::clamp(mouse_count_[0] + input.axis(mouse_x_), -kMouseLimit, kMouseLimit);
    mouse_count_[1] = std::clamp(mouse_count_[1] + input.axis(mouse_y_), -kMouseLimit, kMouseLimit);
    polled_ = false;
    const std::uint64_t start = time();
    const std::uint32_t field = fields_;
    while (field == fields_) {
      if (exec_) {
        exec_(cpu_.getPC() & kAddressMask);
      }
      if (step_) {
        step_({cpu_.getPC() & kAddressMask, cpu_.getA(7), false});
      }
      if (trace_) {
        trace_line();
      }
      const std::uint32_t before = cpu_.getPC();
      const bool resets = cpu_.getIRD() == kResetInstruction && (cpu_.getSR() & kSupervisor) != 0;
      cpu_.execute_instruction();
      if (resets && cpu_.getPC() == before + 2) {
        reset_devices();
      }
    }
    const std::uint64_t end = time();
    storage_.set_time(end);
    audio_ = storage_.end_frame(sound_.end_frame(start, end), end - start);
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {!polled_, end - start};
  }

  const ControllerDefinition& controller() const override { return controller_; }
  VideoView video() const override { return {screen_.data(), kWidth, kHeight, kWidth, kWidth, kHeight, 1}; }
  AudioView audio() const override { return audio_; }
  Rational refresh_rate() const override { return {kClock, kLineClocks * kLines}; }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues&) override {}

  void sync_state(StateArchive& archive) override {
    archive.section("Macintosh", 1, [&] {
      CpuArchive adapter{archive};
      cpu_.serialize(adapter);
      archive.sync("Frame", counters_.frame);
      archive.sync("Lag", counters_.lag_count);
      archive.sync("IsLag", counters_.is_lag);
      archive.sync_array("RAM", std::span(ram_));
      archive.sync_array("Screen", std::span(screen_));
      archive.sync("Fields", fields_);
      archive.sync("Line", line_);
      archive.sync("LineStart", line_start_);
      archive.sync("RasterTime", raster_time_);
      archive.sync("RasterStep", raster_step_);
      archive.sync("ViaTime", via_time_);
      archive.sync("ViaRising", via_rising_);
      archive.sync("NextEvent", next_event_);
      archive.sync("Overlay", overlay_);
      archive.sync("MainSound", main_sound_);
      archive.sync("MainScreen", main_screen_);
      archive.sync("HeadSelect", head_select_);
      archive.sync("Level", level_);
      archive.sync("Interrupt", nmi_);
      archive.sync("ClockPhase", clock_phase_);
      archive.sync("SecondHigh", second_high_);
      archive.sync("MouseButton", mouse_button_);
      archive.sync_array("MouseCount", std::span(mouse_count_));
      archive.sync_array("MouseEdge", std::span(mouse_edge_));
      archive.sync_array("MouseQuadrature", std::span(mouse_quadrature_));
      archive.sync("SpeedTotal", speed_total_);
      archive.sync("SpeedCount", speed_count_);
      archive.sync_array("SpeedIndex", std::span(speed_index_));
      via_.sync_state(archive);
      scc_.sync_state(archive);
      rtc_.sync_state(archive);
      if (has_se_board(model_)) {
        archive.sync("ScsiMasked", scsi_masked_);
        adb_.sync_state(archive);
      } else {
        keyboard_.sync_state(archive);
      }
      storage_.sync_state(archive);
      sound_.sync_state(archive);
    });
  }

  // ---- SaveRam: the parameter RAM ----

  std::string save_ram_name() const override { return "Macintosh-" + model_name_ + "-pram"; }
  std::vector<std::uint8_t> save_ram() const override {
    const auto bytes = std::as_const(rtc_).parameter_ram();
    return {bytes.begin(), bytes.end()};
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    const auto bytes = rtc_.parameter_ram();
    if (data.size() == bytes.size()) {
      std::ranges::copy(data, bytes.begin());
    } else {
      std::ranges::fill(bytes, std::uint8_t{0});
    }
  }

  // ---- debugging ----

  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &ram_domain_; }
  std::string cpu_name() const override { return "68000"; }
  std::string pc_register() const override { return "PC"; }
  std::uint64_t total_cycles() const override { return time(); }
  std::vector<RegisterValue> registers() const override {
    std::vector<RegisterValue> values;
    for (int i = 0; i < 8; ++i) {
      values.push_back({std::format("D{}", i), cpu_.getD(i), 32});
      values.push_back({std::format("A{}", i), cpu_.getA(i), 32});
    }
    values.push_back({"PC", cpu_.getPC() & kAddressMask, 24});
    values.push_back({"SR", cpu_.getSR(), 16});
    return values;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    if (name == "PC") {
      cpu_.jump(static_cast<std::uint32_t>(value));
      return true;
    }
    for (int i = 0; i < 8; ++i) {
      if (name == std::format("D{}", i)) {
        cpu_.setD(i, static_cast<std::uint32_t>(value));
        return true;
      }
      if (name == std::format("A{}", i)) {
        cpu_.setA(i, static_cast<std::uint32_t>(value));
        return true;
      }
    }
    return false;
  }
  Disassembly disassemble(std::uint64_t address) const override {
    int length = 0;
    auto text = cpu_.disassemble("%i", static_cast<std::uint32_t>(address), &length);
    return {text, length};
  }
  std::string trace_header() const override { return "PC      Instruction    SR D0-D7 A0-A7"; }
  void trace_line() const {
    std::string values = std::format("SR={:04X} D=", cpu_.getSR());
    for (int i = 0; i < 8; ++i) {
      values += std::format("{:08X} ", cpu_.getD(i));
    }
    values += "A=";
    for (int i = 0; i < 8; ++i) {
      values += std::format("{:08X} ", cpu_.getA(i));
    }
    trace_({std::format("{:06X}  {}", cpu_.getPC() & kAddressMask, disassemble(cpu_.getPC()).text), values});
  }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override { trace_ = std::move(sink); }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override { exec_ = std::move(hook); }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_ = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_hook_ = std::move(hook);
    return true;
  }

private:
public:
  // Whether TAS may write its byte back: only the SE's board has the read-modify-write cycle that it needs.
  [[nodiscard]] bool writes_after_test() const { return has_se_board(model_); }

private:
  static constexpr std::uint32_t kAddressMask = 0xffffff;  // the 68000 puts out 24 bits; programs use the rest
  static constexpr std::uint32_t kBlack = 0xff000000;
  static constexpr std::uint32_t kWhite = 0xffffffff;

  static std::uint16_t both(std::uint8_t value) { return static_cast<std::uint16_t>((value << 8) | value); }
  void note_ram_access(std::uint32_t address, bool write) {
    if (ram_hook_ && (cpu_.getFC() & 3) == 1) {
      ram_hook_(address, write);
    }
  }

  void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::OnScreenKeyboard: return static_cast<OnScreenKeyboard*>(&keyboard_);
    case ServiceId::MediaBay: return static_cast<MediaBay*>(&storage_);
    case ServiceId::DriveActivity: return static_cast<DriveActivity*>(&storage_);
    case ServiceId::DriveLight: return static_cast<DriveLight*>(&storage_);
    case ServiceId::SaveRam: return static_cast<SaveRam*>(this);
    case ServiceId::MemoryDomains: return static_cast<MemoryDomains*>(this);
    case ServiceId::Debuggable: return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler: return static_cast<Disassembler*>(this);
    case ServiceId::Tracer: return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks: return static_cast<ExecHooks*>(this);
    default: return nullptr;
    }
  }

  class BusDomain final : public MemoryDomain {
  public:
    explicit BusDomain(Machine& machine) : machine_(machine) {}
    std::string_view name() const override { return "System Bus"; }
    std::uint64_t size() const override { return 1u << 24; }
    int word_size() const override { return 2; }
    std::uint8_t peek(std::uint64_t address) const override {
      return machine_.peek(static_cast<std::uint32_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      const auto at = static_cast<std::uint32_t>(address);
      if (machine_.in_ram(at)) {
        machine_.ram_[machine_.physical(at)] = value;
      }
    }

  private:
    Machine& machine_;
  };

  Model model_;
  std::string model_name_;
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> rom_;
  std::array<std::uint32_t, kWidth * kHeight> screen_{};
  ControllerDefinition controller_{"Macintosh"};
  Keyboard keyboard_;
  std::size_t mouse_left_ = controller_.add_button("Mouse Left", "Mouse");
  std::size_t mouse_x_ = controller_.add_axis("Mouse X", {-127, 127, 0}, "Mouse");
  std::size_t mouse_y_ = controller_.add_axis("Mouse Y", {-127, 127, 0}, "Mouse");
  std::size_t reset_ = controller_.add_button("Reset", "Power");
  std::size_t interrupt_ = controller_.add_button("Interrupt", "Power");
  std::size_t power_ = controller_.add_button("Power", "Power");

  Processor cpu_{*this};
  devices::Via6522 via_;
  devices::AdbKeyboard adb_keyboard_;  // these three the SE's
  devices::AdbMouse adb_mouse_;
  devices::AdbTransceiver adb_;
  bool scsi_masked_ = true;
  devices::Z8530 scc_{{kClock, 1, kSccClock, kSccClock}};
  Storage storage_;
  devices::MacRtc rtc_;
  std::string rtc_start_;
  Sound sound_{kClock};
  AudioView audio_{};
  FrameCounters counters_{};
  bool polled_ = false;

  std::uint32_t fields_ = 0;
  int line_ = 0;
  std::uint64_t line_start_ = 0;
  std::uint64_t raster_time_ = kVisibleClocks;
  std::uint8_t raster_step_ = 0;
  std::uint64_t via_time_ = kERise;
  bool via_rising_ = true;
  std::uint64_t next_event_ = kERise;

  bool overlay_ = true;
  bool main_sound_ = true;
  bool main_screen_ = true;
  bool head_select_ = false;
  int level_ = 0;
  bool nmi_ = false;
  int clock_phase_ = 0;
  bool second_high_ = true;

  bool mouse_button_ = false;
  std::array<int, 2> mouse_count_{};
  std::array<std::uint8_t, 2> mouse_edge_{};
  std::array<std::uint8_t, 2> mouse_quadrature_{};
  int speed_total_ = 0;
  int speed_count_ = 0;
  std::array<int, 2> speed_index_{-1, -1};

  BusDomain bus_{*this};
  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain rom_domain_{"ROM", rom_, false};
  std::array<MemoryDomain*, 3> domains_{&bus_, &ram_domain_, &rom_domain_};
  std::function<void(std::uint64_t)> exec_;
  std::function<void(const Step&)> step_;
  std::function<void(std::uint64_t, bool)> ram_hook_;
  std::function<void(const TraceLine&)> trace_;
};

// ---- Moira's bus ----

Machine& board(const Moira& cpu) { return static_cast<const Processor&>(cpu).machine_; }

void Moira::sync(int cycles) {
  clock += cycles;
  board(*this).advance();
}
std::uint8_t Moira::read8(std::uint32_t address) const {
  const bool odd = (address & 1) != 0;
  const std::uint16_t word = board(*this).bus_read(address, odd ? 1 : 2);
  return static_cast<std::uint8_t>(odd ? word : word >> 8);
}
std::uint16_t Moira::read16(std::uint32_t address) const { return board(*this).bus_read(address, 3); }
std::uint32_t Moira::read32(std::uint32_t address) const {
  const std::uint32_t high = read16(address);
  return (high << 16) | read16(address + 2);
}
void Moira::write8(std::uint32_t address, std::uint8_t value) const {
  // a byte goes out on both halves of the bus
  board(*this).bus_write(address, static_cast<std::uint16_t>((value << 8) | value), (address & 1) != 0 ? 1 : 2);
}
void Moira::write16(std::uint32_t address, std::uint16_t value) const { board(*this).bus_write(address, value, 3); }
void Moira::write32(std::uint32_t address, std::uint32_t value) const {
  write16(address, static_cast<std::uint16_t>(value >> 16));
  write16(address + 2, static_cast<std::uint16_t>(value));
}
std::uint16_t Moira::read16Dasm(std::uint32_t address) const {
  return static_cast<std::uint16_t>((board(*this).peek(address) << 8) | board(*this).peek(address + 1));
}
bool Moira::acceptsTasWrite(std::uint32_t) const { return board(*this).writes_after_test(); }

#define VITRINE_MOIRA_HOST_SYNC
#define VITRINE_MOIRA_HOST_READ16_DASM
#define VITRINE_MOIRA_HOST_ACCEPTS_TAS_WRITE
#include "moira_hooks.h"

// ---- the factory ----

class Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"mac",
                                "Mac",
                                "Macintosh",
                                "Macintosh",
                                "Vitrine contributors",
                                "The early black and white Macintoshes, from the 128K to the SE and Classic, the "
                                "SE/30, the colour Macintosh II, IIx, IIcx, IIci, LC and LC II, the Macintosh Portable "
                                "and PowerBook 100, and the Quadra 700 with its 68040.",
                                "Apple",
                                1984};
    return kInfo;
  }
  [[nodiscard]] bool flat_screen(std::string_view model) const override {
    return model == "portable" || model == "pb100";
  }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view model) const override {
    return flat_screen(model) ? emu::LcdDots::Light : emu::LcdDots::None;
  }
  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "Motorola 68000, 7.8 MHz", "Black and white, 512 x 342, from RAM", "Sound buffer in RAM, 6522 VIA", "128K",
         "3.5-inch disk drive"},
        {"512k|512ke", "", "", "", "512K", ""},
        {"plus", "", "", "", "1 MB to 4 MB", "3.5-inch disk drive, SCSI hard disk (NCR 5380)"},
        {"se", "", "", "", "1 MB to 4 MB", "Two 3.5-inch disk drives, SCSI hard disk (NCR 5380)"},
        {"sefdhd", "", "", "", "1 MB to 4 MB", "Two 1.44 MB disk drives, SCSI hard disk (NCR 5380)"},
        {"classic", "", "", "", "1 MB to 4 MB", "1.44 MB disk drive, SCSI hard disk (NCR 5380)"},
        {"portable", "Motorola 68HC000, 15.7 MHz", "Black and white panel, 640 x 400, from its own memory",
         "Apple Sound Chip", "1 MB to 9 MB", "1.44 MB disk drive, SCSI hard disk (NCR 5380)"},
        {"pb100", "Motorola 68HC000, 15.7 MHz", "Black and white panel, 640 x 400, from its own memory",
         "Apple Sound Chip", "2 MB to 8 MB", "1.44 MB disk drive outside, SCSI hard disk (NCR 5380)"},
        {"ii", "Motorola 68020 with a 68881, 15.7 MHz", "Colour, 640 x 480, on a NuBus card", "Apple Sound Chip",
         "1 MB to 8 MB", "Two 3.5-inch disk drives, SCSI hard disk (NCR 5380)"},
        {"iix|iicx", "Motorola 68030 with a 68882, 15.7 MHz", "Colour, 640 x 480, on a NuBus card", "Apple Sound Chip",
         "1 MB to 128 MB", "Two 3.5-inch disk drives, SCSI hard disk (NCR 5380)"},
        {"se30", "Motorola 68030 with a 68882, 15.7 MHz", "Black and white, 512 x 342, from its own memory",
         "Apple Sound Chip", "1 MB to 128 MB", "Two 3.5-inch disk drives, SCSI hard disk (NCR 5380)"},
        {"iici", "Motorola 68030 with a 68882, 25 MHz", "Colour, 640 x 480 or 512 x 384, from RAM (Apple RBV)",
         "Apple Sound Chip", "1 MB to 128 MB", "Two 3.5-inch disk drives, SCSI hard disk (NCR 5380)"},
        {"lc", "Motorola 68020, 15.7 MHz", "Colour, 640 x 480 or 512 x 384 (Apple V8, Ariel)",
         "Apple Sound Chip, in the V8", "2 MB to 10 MB", "Two 3.5-inch disk drives, SCSI hard disk (NCR 5380)"},
        {"lc2", "Motorola 68030, 15.7 MHz", "Colour, 640 x 480 or 512 x 384 (Apple V8, Ariel)",
         "Apple Sound Chip, in the V8", "4 MB to 10 MB", "Two 3.5-inch disk drives, SCSI hard disk (NCR 5380)"},
        {"q700", "Motorola 68040, 25 MHz", "Colour, 640 x 480 to 1152 x 870 (Apple DAFB)", "Apple Enhanced Sound Chip",
         "4 MB to 68 MB", "Two 3.5-inch disk drives, SCSI hard disk (NCR 53C96)"},
    };
    return kParts;
  }
  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSchema = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "Choose the computer.", "plus",
                      {{"128k", "Macintosh 128K"},
                       {"512k", "Macintosh 512K"},
                       {"512ke", "Macintosh 512K enhanced"},
                       {"plus", "Macintosh Plus"},
                       {"se", "Macintosh SE"},
                       {"sefdhd", "Macintosh SE FDHD"},
                       {"classic", "Macintosh Classic"},
                       {"portable", "Macintosh Portable"},
                       {"pb100", "PowerBook 100"},
                       {"se30", "Macintosh SE/30"},
                       {"ii", "Macintosh II"},
                       {"iix", "Macintosh IIx"},
                       {"iicx", "Macintosh IIcx"},
                       {"iici", "Macintosh IIci"},
                       {"lc", "Macintosh LC"},
                       {"lc2", "Macintosh LC II"},
                       {"q700", "Macintosh Quadra 700"}});
      schema
          .add_enum("ram", "Memory", "Choose the memory fitted.", "1024",
                    {{"1024", "1 MB"}, {"2048", "2 MB"}, {"2560", "2.5 MB"}, {"4096", "4 MB"}})
          .for_models({"plus", "se", "sefdhd", "classic"});
      schema
          .add_enum("ram_portable", "Memory", "Choose the memory fitted.", "4",
                    {{"1", "1 MB"}, {"2", "2 MB"}, {"3", "3 MB"}, {"4", "4 MB"}, {"5", "5 MB"}, {"9", "9 MB"}})
          .for_models({"portable"});
      schema
          .add_enum("ram_pb100", "Memory", "Choose the memory fitted.", "4",
                    {{"2", "2 MB"}, {"4", "4 MB"}, {"6", "6 MB"}, {"8", "8 MB"}})
          .for_models({"pb100"});
      schema
          .add_enum("ram_ii", "Memory", "Choose the memory fitted.", "5",
                    {{"1", "1 MB"}, {"2", "2 MB"}, {"4", "4 MB"}, {"5", "5 MB"}, {"8", "8 MB"}})
          .for_models({"ii"});
      schema
          .add_enum("ram_030", "Memory", "Choose the memory fitted.", "8",
                    {{"1", "1 MB"},
                     {"2", "2 MB"},
                     {"4", "4 MB"},
                     {"5", "5 MB"},
                     {"8", "8 MB"},
                     {"16", "16 MB"},
                     {"17", "17 MB"},
                     {"20", "20 MB"},
                     {"32", "32 MB"},
                     {"64", "64 MB"},
                     {"65", "65 MB"},
                     {"68", "68 MB"},
                     {"80", "80 MB"},
                     {"128", "128 MB"}})
          .for_models({"iix", "iicx", "iici", "se30"});
      schema
          .add_enum("display_card", "Display card", "Choose the video card in the first NuBus slot.", "mdc824",
                    {{"mdc824", "Macintosh Display Card 8*24 (millions of colours)"},
                     {"toby", "Macintosh II Video Card (256 colours)"}})
          .for_models({"ii", "iix", "iicx"});
      schema
          .add_enum("monitor", "Monitor", "Choose the monitor on the 8*24 card. The first card has the 13-inch one.",
                    "rgb13",
                    {{"rgb13", "13-inch, 640 x 480"},
                     {"rgb12", "12-inch, 512 x 384"},
                     {"rgb16", "16-inch, 832 x 624"},
                     {"rgb21", "21-inch, 1152 x 870"},
                     {"portrait", "Portrait, 640 x 870"}})
          .for_models({"ii", "iix", "iicx"});
      schema
          .add_enum("ram_lc", "Memory", "Choose the memory fitted.", "10",
                    {{"2", "2 MB"}, {"4", "4 MB"}, {"6", "6 MB"}, {"10", "10 MB"}})
          .for_models({"lc"});
      schema
          .add_enum("ram_lc2", "Memory", "Choose the memory fitted.", "10",
                    {{"4", "4 MB"}, {"6", "6 MB"}, {"8", "8 MB"}, {"10", "10 MB"}})
          .for_models({"lc2"});
      schema
          .add_enum("monitor_lc", "Monitor", "Choose the monitor plugged in.", "rgb13",
                    {{"rgb13", "13-inch, 640 x 480"}, {"rgb12", "12-inch, 512 x 384"}})
          .for_models({"lc", "lc2", "iici"});
      schema
          .add_enum("ram_quadra", "Memory", "Choose the memory fitted.", "20",
                    {{"4", "4 MB"}, {"8", "8 MB"}, {"20", "20 MB"}, {"68", "68 MB"}})
          .for_models({"q700"});
      schema
          .add_enum("monitor_quadra", "Monitor", "Choose the monitor plugged in.", "rgb13",
                    {{"rgb13", "13-inch, 640 x 480"},
                     {"rgb16", "16-inch, 832 x 624"},
                     {"rgb21", "21-inch, 1152 x 870"},
                     {"portrait", "Portrait, 640 x 870"}})
          .for_models({"q700"});
      schema
          .add_enum("rom_ii", "System ROM", "Choose the revision of the ROM. The first supports fewer NuBus cards.",
                    "b", {{"b", "Second (1987)"}, {"a", "First (1987)"}})
          .for_models({"ii"});
      schema
          .add_enum("rom", "System ROM", "Choose the revision of the 128 KB ROM.", "v3",
                    {{"v3", "Third (1986)"}, {"v2", "Second (1986)"}, {"v1", "First (1986)"}})
          .for_models({"512ke", "plus"});
      schema
          .add_enum("keyboard", "Keyboard", "Choose the keyboard plugged in.", "m0110a",
                    {{"m0110", "M0110 (no keypad or arrows)"}, {"m0110a", "M0110A (keypad and arrows)"}})
          .for_models({"128k", "512k", "512ke", "plus"});
      schema.add_bool("external_drive", "Second drive", "Fit a second disk drive (inside the case of the SE, II and IIx).", true);
      schema.add_string("rtc_start", "Clock start", "The date and time when the power comes on (YYYY-MM-DD HH:MM:SS).",
                        "1986-01-16 10:00:00");
      return schema;
    }();
    return kSchema;
  }
  std::vector<std::string> per_model_sync_keys() const override { return {"keyboard"}; }
  std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    return {{"keyboard", SettingValue(std::string(model == "plus" ? "m0110a" : "m0110"))}};
  }
  std::vector<MachinePreset> presets() const override { return model_presets(sync_schema(), "model", ""); }
  std::vector<std::string> check(const SettingsValues& sync) const override {
    if (!devices::MacRtc::valid_date(sync.get_string("rtc_start"))) {
      return {"The clock's start must be a date and time from 1904 on, such as 1986-01-16 10:00:00."};
    }
    return {};
  }
  std::map<std::string, std::string> default_bindings() const override {
    auto result = Keyboard::bindings();
    result["Mouse Left"] = "Mouse Left";
    return result;
  }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings;
    return kSettings;
  }
  std::span<const FirmwareRequirement> firmware() const override {
    static const auto kFiles = [] {
      std::vector<FirmwareRequirement> files;
      const auto add = [&](const RomSet& set, const char* machine, bool required) {
        const auto add_half = [&](const char* file, const char* hash, const char* half) {
          const std::string id = std::string("mac.") + file;
          if (std::ranges::none_of(files, [&](const auto& known) { return known.id == id; })) {
            files.push_back({id, std::format("{} ROM, {} byte", machine, half), required, {{hash, set.half, file}}});
          }
        };
        add_half(set.high_file, set.high_hash, "high");
        add_half(set.low_file, set.low_hash, "low");
      };
      add(kRomPlus[0], "Macintosh Plus and 512Ke (third)", true);
      files.push_back({"mac.m0110a", "Macintosh Plus keyboard (M0110A)", true, {{kM0110AHash, 1024,
                       "341-0332-a.bin"}}});
      add(kRom128, "Macintosh 128K", false);
      add(kRom512, "Macintosh 512K", false);
      files.push_back({"mac.m0110", "Macintosh keyboard (M0110)", false, {{kM0110Hash, 1024, "ip8021h_2173.bin"}}});
      for (const auto& rom : kSeRoms) {
        files.push_back({std::string("mac.") + rom.file, rom.description, false, {{rom.hash, rom.size, rom.file}}});
      }
      add(kRomPlus[1], "Macintosh Plus and 512Ke (second)", false);
      add(kRomPlus[2], "Macintosh Plus and 512Ke (first)", false);
      for (const auto& rom : colour_rom_files()) {
        files.push_back({std::string("mac.") + rom.file, rom.description, false, {{rom.sha1, rom.size, rom.file}}});
      }
      return files;
    }();
    return kFiles;
  }
  std::unique_ptr<emu::Core> create(const CoreCreateParams& params) const override {
    if (mac2::has_model(params.sync_settings.get_string("model"))) {
      return mac2::create(params);
    }
    if (maclc::has_model(params.sync_settings.get_string("model"))) {
      return maclc::create(params);
    }
    if (macportable::has_model(params.sync_settings.get_string("model"))) {
      return macportable::create(params);
    }
    if (macquadra::has_model(params.sync_settings.get_string("model"))) {
      return macquadra::create(params);
    }
    return std::make_unique<Machine>(params);
  }
};

} // namespace mac

const emu::CoreFactory& mac_factory() {
  static const mac::Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
