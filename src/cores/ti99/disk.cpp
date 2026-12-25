// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ti99/disk.h"

#include "common/hash.h"
#include "cores/ti99/console.h"
#include "devices/storage/floppy/media/fm_format.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <stdexcept>

namespace vitrine::cores::ti99 {
namespace {
using namespace devices;
constexpr int kSectorBytes = 256;
constexpr int kPc99Track = 3253; // FM track dump including gaps, ti99_dsk.cpp format notes
constexpr int kMotorCycles = Console::kCpuHz * 423 / 100;       // 74123 one-shot, 4.23 seconds
// The CorComp's connections of its TMS9901. The bus's address line for bit 4 is inverted, so that its ports come first.
constexpr int kCcFirstPort = 16;
constexpr int kCcCard = 0;
constexpr int kCcMotor = 1;
constexpr int kCcWait = 2;
constexpr int kCcSide = 7;
constexpr std::array<int, DiskCard::kDrives> kCcDrives{4, 5, 6, 8};
constexpr int kCcSingleDensity = 10;
constexpr int kCcBank = 11;
constexpr int kCcHeadLoaded = 10; // interrupts, of which these two are lines from the card
constexpr int kCcMotorStopped = 13;
constexpr std::array<int, 4> kCcStepSwitches{1, 6, 7, 8}; // closed for a step of 6 ms in every drive
// CorComp's 100K / 47uF one-shot; in 64 bits, as 3 MHz x 2115 overflows an int (it gave 0.68 s, not 2.1)
constexpr int kCcMotorCycles = static_cast<int>(std::int64_t{Console::kCpuHz} * 2115 / 1000);
constexpr int kMaxTracks = 80;
constexpr int kBankBytes = 0x2000;

// The Myarc's ROM of two halves, its RAM and its controller's registers, at the odd addresses of the last page but one.
constexpr int kMyarcBankBytes = 0x1000;
constexpr int kMyarcRam = 0x5000;
bool is_myarc_register(int address) { return (address & 0xff01) == 0x5f01; }

bool is_myarc_line(int line) { return line >= 0 && line < 0x80; } // from the card's own CRU base

bool is_cc_ram(int address) { return (address & 0xff80) == 0x4000; }
bool is_cc_register(int address) { return (address & 0xff80) == 0x5f80; }

int logical_track(int cylinder, int side, int tracks) {
  return side * tracks + (side == 0 ? cylinder : tracks - 1 - cylinder);
}

bool size_geometry(std::size_t bytes, int& tracks, int& sectors, int& sides, bool& mfm) {
  switch (bytes) {
  case 92160: tracks = 40; sectors = 9; sides = 1; mfm = false; return true;    // SSSD
  case 163840: tracks = 40; sectors = 16; sides = 1; mfm = true; return true;   // SSDD 16
  case 184320: tracks = 40; sectors = 9; sides = 2; mfm = false; return true;   // DSSD
  case 327680: tracks = 40; sectors = 16; sides = 2; mfm = true; return true;   // DSDD 16
  case 368640: tracks = 40; sectors = 18; sides = 2; mfm = true; return true;   // DSDD
  case 737280: tracks = 80; sectors = 18; sides = 2; mfm = true; return true;   // DSDD 80
  case 1474560: tracks = 80; sectors = 36; sides = 2; mfm = true; return true;  // DSQD
  default: return false;
  }
}
} // namespace

DiskMedium DiskCard::decode(std::span<const std::uint8_t> image) const {
  constexpr int kDefaultTracks = 40;
  DiskMedium medium;
  medium.disk = std::make_shared<FluxDisk>();

  if (image.size() == static_cast<std::size_t>(2 * kDefaultTracks * kPc99Track)) {
    // PC99 track dump: 40 tracks a side of FM track bytes, address marks as ordinary bytes.
    medium.tracks = kDefaultTracks;
    medium.sectors = 9;
    medium.sides = 2;
    medium.mfm = false;
    for (int side = 0; side < medium.sides; ++side) {
      for (int cylinder = 0; cylinder < medium.tracks; ++cylinder) {
        std::vector<TrackSector> sectors;
        const auto track = image.subspan(static_cast<std::size_t>((side * medium.tracks + cylinder) * kPc99Track),
                                         kPc99Track);
        for (std::size_t i = 0; i + 8 + kSectorBytes < track.size() && sectors.size() < 9; ++i) {
          if (track[i] != 0xfe || track[i + 1] != cylinder || track[i + 2] != side || track[i + 4] != 1) {
            continue;
          }
          for (auto mark = i + 7; mark < i + 50 && mark + 1 + kSectorBytes <= track.size(); ++mark) {
            if (track[mark] == 0xfb || track[mark] == 0xf8) {
              const auto data = track.subspan(mark + 1, kSectorBytes);
              sectors.push_back({track[i + 1], track[i + 2], track[i + 3], 1,
                                 {data.begin(), data.end()}, track[mark] == 0xf8});
              i = mark + kSectorBytes;
              break;
            }
          }
        }
        medium.disk->set_track(cylinder, side, fm_format::build_standard_track(sectors));
      }
    }
    medium.disk->declare_geometry(medium.tracks, medium.sides);
    return medium;
  }

  // Sector dump (V9T9) format: a header sector identifies the geometry; the image size is the fallback.
  int tracks = 0, sectors = 0, sides = 0;
  bool mfm = false;
  const bool have_size = size_geometry(image.size(), tracks, sectors, sides, mfm);
  bool have_vib = image.size() >= 256 && image[0x0d] == 'D' && image[0x0e] == 'S' && image[0x0f] == 'K';
  if (have_vib) {
    const int vib_sectors = image[0x0c], vib_tracks = image[0x11], vib_sides = image[0x12],
              vib_density = image[0x13];
    const bool plausible = vib_sectors >= 8 && vib_sectors <= 36 && vib_tracks >= 35 && vib_tracks <= kMaxTracks &&
                           (vib_sides == 1 || vib_sides == 2) && vib_density <= 3;
    if (plausible) {
      tracks = vib_tracks;
      sectors = vib_sectors;
      sides = vib_sides;
      mfm = vib_density >= 2;
      if (sectors == 16 && have_size && image.size() == 368640) {
        sectors = 18;  // MAME's ti99_dsk correction: a 16-sector VIB on a 368640-byte image is 18 sectors
      }
      if (sectors < 8 || sectors > 36) {
        have_vib = false;
      }
    } else {
      have_vib = false;
    }
  }
  if (!have_vib && !have_size) {
    throw std::runtime_error("The TI disk controller needs a TI sector dump or PC99 track image.");
  }
  const std::size_t needed = static_cast<std::size_t>(tracks) * sides * sectors * kSectorBytes;
  if (image.size() < needed) {
    throw std::runtime_error("The TI disk image is too short for its geometry.");
  }
  medium.tracks = tracks;
  medium.sectors = sectors;
  medium.sides = sides;
  medium.mfm = mfm;
  const int interleave = sectors == 18 ? 11 : sectors == 16 ? 9 : 7;
  const int skew = sectors < 10 ? 6 : 0;
  const int gap3 = sectors == 16 ? 50 : sectors == 18 ? 21 : 78;
  for (int side = 0; side < sides; ++side) {
    for (int cylinder = 0; cylinder < tracks; ++cylinder) {
      std::vector<TrackSector> list;
      list.reserve(static_cast<std::size_t>(sectors));
      const int logical = logical_track(cylinder, side, tracks);
      int sector = (cylinder * skew) % sectors;
      for (int position = 0; position < sectors; ++position) {
        const auto* data = image.data() + static_cast<std::size_t>(logical * sectors + sector) * kSectorBytes;
        list.push_back({static_cast<std::uint8_t>(cylinder), static_cast<std::uint8_t>(side),
                        static_cast<std::uint8_t>(sector), 1, {data, data + kSectorBytes}});
        sector = (sector + interleave) % sectors;
      }
      medium.disk->set_track(cylinder, side,
                             mfm ? mfm_format::build_standard_track(list, gap3)
                                 : fm_format::build_standard_track(list));
    }
  }
  medium.disk->declare_geometry(tracks, sides);
  return medium;
}

DiskCard::DiskCard(const emu::CoreCreateParams& params) {
  const auto card = params.sync_settings.get_string("disk_card");
  kind_ = card == "BwG"       ? Kind::Bwg
          : card == "CorComp" ? Kind::CorComp
          : card == "Myarc"   ? Kind::Myarc
                              : Kind::Ti;
  const auto load = [&](const char* id, std::size_t size) {
    const auto bytes = params.firmware ? params.firmware(id) : std::nullopt;
    if (!bytes || bytes->size() != size) {
      throw std::runtime_error(std::string("The selected TI disk controller needs its DSR ROM (") + id + ").");
    }
    return *bytes;
  };
  if (kind_ == Kind::Ti) {
    const auto low = load("ti99.disk1", 4096);
    const auto high = load("ti99.disk2", 4096);
    std::copy(low.begin(), low.end(), dsr_.begin());
    std::copy(high.begin(), high.end(), dsr_.begin() + 4096);
    controller_.set_1793(true);
  } else if (kind_ == Kind::Bwg) {
    const auto rom = load("ti99.bwg", 0x8000);
    std::copy(rom.begin(), rom.end(), dsr_.begin());
    controller_.set_1770(true);  // the WD1773's step rates
    controller_.set_external_motor(true);
  } else if (kind_ == Kind::CorComp) {
    const auto low = load("ti99.corcomp1", kBankBytes);
    const auto high = load("ti99.corcomp2", kBankBytes);
    std::copy(low.begin(), low.end(), dsr_.begin());
    std::copy(high.begin(), high.end(), dsr_.begin() + kBankBytes);
    controller_.set_1770(true);
    controller_.set_external_motor(true);
  } else {
    const auto rom = load("ti99.myarc", kBankBytes);
    std::copy(rom.begin(), rom.end(), dsr_.begin());
    controller_.set_1770(true);
  }
  for (auto& drive : drives_) {
    drive.set_profile(FloppyDriveProfile::kFloppy525);
    drive.configure_timing(Console::kCpuHz);
  }
  controller_.configure_timing(Console::kCpuHz);
  reset(0);
}

void DiskCard::reset(std::int64_t cycle) {
  control_ = 0;
  clock_ = cycle;
  motor_end_ = cycle;
  bwg_latch0_ = bwg_latch8_ = 0;
  bwg_ram_.fill(0);
  bwg_rtc_.fill(0);
  bwg_rtc_[0] = 0x00;
  bwg_rtc_[1] = 0x01;  // day of week (Sunday)
  bwg_rtc_[2] = 0x12;  // month
  bwg_rtc_[3] = 0x26;  // year
  bwg_rtc_[4] = 0x12;  // hour
  bwg_rtc_[5] = 0x00;  // minute
  bwg_rtc_[6] = 0x00;  // second
  bwg_rtc_next_ = cycle + Console::kCpuHz;
  bwg_drive_ = 0;
  bwg_side_ = 0;
  bwg_double_ = true;
  cc_lines_.reset(cycle);
  for (const int line : kCcStepSwitches) {
    cc_lines_.set_interrupt_pin(line, false);
  }
  cc_ram_.fill(0);
  myarc_latch_ = 0;
  myarc_ram_.fill(0);
  controller_.reset();
  connect();
}

bool DiskCard::selected() const {
  switch (kind_) {
  case Kind::Ti: return (control_ & kSelect) != 0;
  case Kind::Bwg: return (bwg_latch0_ & 0x01) != 0;
  case Kind::Myarc: return (myarc_latch_ & kMyarcSelect) != 0;
  default: return cc_lines_.port(kCcCard, false);
  }
}

void DiskCard::connect() {
  controller_.drives[0] = nullptr;
  if (kind_ == Kind::Ti) {
    for (int i = 0; i < drive_count(); ++i) {
      drives_[static_cast<std::size_t>(i)].motor_on = clock_ < motor_end_;
      if ((control_ & (kDrive1 << i)) != 0) {
        controller_.drives[0] = &drives_[static_cast<std::size_t>(i)];
      }
    }
    controller_.select(0, (control_ & kSide) != 0 ? 1 : 0, false);
    return;
  }
  for (int i = 0; i < drive_count(); ++i) {
    drives_[static_cast<std::size_t>(i)].motor_on = clock_ < motor_end_;
  }
  int selected = bwg_drive_;
  int side = bwg_side_;
  bool dense = bwg_double_;
  if (kind_ == Kind::CorComp) {
    const auto on = std::ranges::find_if(kCcDrives, [&](int port) { return cc_lines_.port(port, false); });
    selected = on == kCcDrives.end() ? 0 : static_cast<int>(on - kCcDrives.begin()) + 1;
    side = cc_lines_.port(kCcSide, false) ? 1 : 0;
    dense = !cc_lines_.port(kCcSingleDensity, false);
  } else if (kind_ == Kind::Myarc) {
    const int drives = myarc_latch_ / kMyarcFirstDrive;
    selected = drives == 0 ? 0 : std::countr_zero(static_cast<unsigned>(drives)) + 1;
    side = (myarc_latch_ & kMyarcSide) != 0 ? 1 : 0;
    dense = (myarc_latch_ & kMyarcSingleDensity) == 0;
  }
  if (selected >= 1 && selected <= drive_count()) {
    controller_.drives[0] = &drives_[static_cast<std::size_t>(selected - 1)];
  }
  controller_.select(0, side, dense);
  if (kind_ == Kind::Myarc) {
    share_motor();
  } else {
    controller_.set_force_ready(clock_ < motor_end_);
  }
}

// The Myarc's drives all have the controller's motor line.
void DiskCard::share_motor() {
  for (auto& drive : drives_) {
    drive.motor_on = controller_.motor_on();
  }
}

void DiskCard::run_to(std::int64_t cycle) {
  if (cycle <= clock_) {
    return;
  }
  const auto elapsed = static_cast<int>(cycle - clock_);
  controller_.clock(elapsed);
  for (auto& drive : drives_) {
    if (&drive != controller_.drives[0]) {
      drive.clock(elapsed);
    }
    drive.motor_on = kind_ == Kind::Myarc ? controller_.motor_on() : cycle < motor_end_;
  }
  if (kind_ == Kind::Bwg || kind_ == Kind::CorComp) {
    controller_.set_force_ready(cycle < motor_end_);
  }
  clock_ = cycle;
  if (kind_ == Kind::Bwg && bwg_rtc_next_ > 0) {
    // The MM58274C counts seconds from its 32.768 kHz crystal; a fixed 1 Hz tick is enough for the DSR.
    while (clock_ >= bwg_rtc_next_) {
      bwg_rtc_next_ += Console::kCpuHz;
      int seconds = (bwg_rtc_[6] >> 4) * 10 + (bwg_rtc_[6] & 0x0f);
      int minutes = (bwg_rtc_[5] >> 4) * 10 + (bwg_rtc_[5] & 0x0f);
      int hours = (bwg_rtc_[4] >> 4) * 10 + (bwg_rtc_[4] & 0x0f);
      if (++seconds >= 60) {
        seconds = 0;
        if (++minutes >= 60) {
          minutes = 0;
          if (++hours >= 24) {
            hours = 0;
          }
        }
      }
      bwg_rtc_[6] = static_cast<std::uint8_t>(((seconds / 10) << 4) | (seconds % 10));
      bwg_rtc_[5] = static_cast<std::uint8_t>(((minutes / 10) << 4) | (minutes % 10));
      bwg_rtc_[4] = static_cast<std::uint8_t>(((hours / 10) << 4) | (hours % 10));
    }
  }
}

void DiskCard::hold() {
  if (kind_ == Kind::Ti) {
    // CRU bit 2 gates READY on accesses to >5FFx. The CPU catches up
    // with this clock over subsequent frames if a seek spans a frame.
    while ((control_ & kWait) != 0 && !controller_.drq() && !controller_.intrq() && clock_ < motor_end_) {
      run_to(clock_ + 6);
    }
  } else if (kind_ == Kind::Bwg) {
    while ((bwg_latch0_ & 0x04) != 0 && !controller_.drq() && !controller_.intrq() && clock_ < motor_end_) {
      run_to(clock_ + 6);
    }
  } else if (kind_ == Kind::CorComp) {
    const bool trap = cc_lines_.port(kCcWait, false);
    while (trap && !controller_.drq() && !controller_.intrq() && clock_ < motor_end_) {
      run_to(clock_ + 6);
    }
  }
}

bool DiskCard::cru_read(int bit) {
  int n = bit - kCruBase;
  if (kind_ == Kind::Ti) {
    const bool motor = clock_ < motor_end_;
    switch (n) {
    case 0: return (control_ & kHead) != 0;
    case 1:
    case 2:
    case 3: return motor && (control_ & (kDrive1 << (n - 1))) != 0;
    case 4: return !motor;
    case 6: return true;  // controller identification link
    case 7: return (control_ & kSide) != 0;
    default: return false;
    }
  }
  if (kind_ == Kind::Bwg) {
    if (n < 0 || n >= 8) {
      return false;
    }
    // DSK4/DSK1/DSK2/DSK3 connected (all four card connectors fitted), then the DIP switches:
    // step rate 6 ms, no date/time display in the DSR banner, DSK1-DSK4.
    const unsigned reply = 0xC0;
    const bool r = ((reply >> n) & 1) == 0;
    return r;
  }
  if (kind_ == Kind::Myarc) {
    if (!is_myarc_line(n)) {
      return false;
    }
    constexpr int kFirstSwitch = 4;
    n &= 7;
    // The switches are open: steps of 6 ms.
    return n == 0 ? controller_.intrq() : n == 1 ? controller_.drq() : n >= kFirstSwitch;
  }
  if (n < 0 || n >= devices::Tms9901::kBits) {
    return false;
  }
  cc_lines_.set_interrupt_pin(kCcHeadLoaded, controller_.motor_on());
  cc_lines_.set_interrupt_pin(kCcMotorStopped, clock_ >= motor_end_);
  return cc_lines_.read(n ^ kCcFirstPort, clock_);
}

void DiskCard::bwg_write_latch(int n, bool value) {
  if (n < 8) {
    const std::uint8_t before = bwg_latch0_;
    if (value) {
      bwg_latch0_ = static_cast<std::uint8_t>(bwg_latch0_ | (1u << n));
    } else {
      bwg_latch0_ = static_cast<std::uint8_t>(bwg_latch0_ & ~(1u << n));
    }
    if (n == 1) {
      if (value && (before & 0x02) == 0) {
        motor_end_ = clock_ + kMotorCycles;
      }
    } else if (n >= 4 && n <= 6) {
      if (value) {
        bwg_drive_ = n - 3;
      } else if ((bwg_latch0_ & 0x70) == 0 && (bwg_latch8_ & 0x01) == 0) {
        bwg_drive_ = 0;
      }
    } else if (n == 7) {
      bwg_side_ = value ? 1 : 0;
    }
  } else if (n < 16) {
    const int bit = n - 8;
    if (value) {
      bwg_latch8_ = static_cast<std::uint8_t>(bwg_latch8_ | (1u << bit));
    } else {
      bwg_latch8_ = static_cast<std::uint8_t>(bwg_latch8_ & ~(1u << bit));
    }
    if (n == 8) {
      if (value) {
        bwg_drive_ = 4;
      } else if ((bwg_latch0_ & 0x70) == 0 && (bwg_latch8_ & 0x01) == 0) {
        bwg_drive_ = 0;
      }
    } else if (n == 10) {
      bwg_double_ = !value;  // DDEN active low: bit 10 high is single density
    }
  }
}

void DiskCard::cru_write(int bit, bool value) {
  int n = bit - kCruBase;
  if (kind_ == Kind::Ti) {
    const int mask = 1 << (n & 7);
    if (mask == kMotor && value && (control_ & kMotor) == 0) {
      motor_end_ = clock_ + kMotorCycles;
    }
    control_ = static_cast<std::uint8_t>(value ? control_ | mask : control_ & ~mask);
    connect();
    return;
  }
  if (kind_ == Kind::Bwg) {
    if (n >= 0 && n < 16) {
      bwg_write_latch(n, value);
      connect();
    }
    return;
  }
  if (kind_ == Kind::Myarc) {
    if (!is_myarc_line(n)) {
      return;
    }
    const int mask = 1 << (n & 7);
    if (mask == kMyarcRunning && !value && (myarc_latch_ & kMyarcRunning) != 0) {
      controller_.reset();
    }
    myarc_latch_ = static_cast<std::uint8_t>(value ? myarc_latch_ | mask : myarc_latch_ & ~mask);
    connect();
    return;
  }
  if (n >= 0 && n < devices::Tms9901::kBits) {
    const bool started = cc_lines_.port(kCcMotor, false);
    cc_lines_.write(n ^ kCcFirstPort, value, clock_);
    if (!started && cc_lines_.port(kCcMotor, false)) {
      motor_end_ = clock_ + kCcMotorCycles;
    }
    connect();
  }
}

std::uint8_t DiskCard::bwg_rtc_read(int reg) const {
  return reg >= 0 && reg < 16 ? bwg_rtc_[static_cast<std::size_t>(reg)] : 0;
}

void DiskCard::bwg_rtc_write(int reg, std::uint8_t value) {
  if (reg >= 0 && reg < 16) {
    bwg_rtc_[static_cast<std::size_t>(reg)] = value;
  }
}

std::uint8_t DiskCard::peek(std::uint16_t address) const {
  if (kind_ == Kind::Ti) {
    if (address >= kRegisterRead && address < kRegisterWrite && (address & 1) == 0) {
      return static_cast<std::uint8_t>(~controller_.peek((address >> 1) & 3));
    }
    return dsr_[address - kBase];
  }
  if (kind_ == Kind::Bwg) {
    if (address < 0x5c00) {
      const int rompage = (((bwg_latch8_ >> 7) & 1) << 1) | ((bwg_latch8_ >> 3) & 1);
      const auto val = dsr_[static_cast<std::size_t>((rompage << 13) | (address & 0x1fff))];
      return val;
    }
    const bool rtc_mode = (bwg_latch8_ & 0x40) != 0;
    const int ram_page = (bwg_latch8_ >> 5) & 1;
    if (rtc_mode) {
      if ((address & 0x1fe1) == 0x1fe0) {
        return bwg_rtc_read((address & 0x1e) >> 1);
      }
      return bwg_ram_[static_cast<std::size_t>((ram_page << 10) | (address & 0x3ff))];
    }
    if ((address & 1) == 0 && (address & 0x1ff8) == 0x1ff0) {
      return controller_.peek((address >> 1) & 3);
    }
    return bwg_ram_[static_cast<std::size_t>((ram_page << 10) | (address & 0x3ff))];
  }
  if (!selected()) {
    return 0;
  }
  if (kind_ == Kind::Myarc) {
    if (address < kMyarcRam) {
      const int bank = (myarc_latch_ & kMyarcSingleDensity) != 0 ? kMyarcBankBytes : 0;
      return dsr_[static_cast<std::size_t>(bank | (address & (kMyarcBankBytes - 1)))];
    }
    if (address < kMyarcRam + static_cast<int>(myarc_ram_.size())) {
      return myarc_ram_[static_cast<std::size_t>(address - kMyarcRam)];
    }
    return is_myarc_register(address) ? controller_.peek((address >> 1) & 3) : std::uint8_t{0};
  }
  const bool bank = cc_lines_.port(kCcBank, false);
  if (is_cc_ram(address) && bank) {
    return cc_ram_[static_cast<std::size_t>(address) % cc_ram_.size()];
  }
  if (is_cc_register(address) && (address & 9) == 0) {
    return controller_.peek((address >> 1) & 3);
  }
  return dsr_[static_cast<std::size_t>((bank ? kBankBytes : 0) | (address & (kBankBytes - 1)))];
}

std::uint8_t DiskCard::read(std::uint16_t address) {
  if (kind_ == Kind::Ti) {
    if (address >= kRegisterRead) {
      hold();
      if (address < kRegisterWrite) {
        return static_cast<std::uint8_t>(~controller_.read((address >> 1) & 3));
      }
    }
    return peek(address);
  }
  if (kind_ == Kind::Bwg) {
    if (address >= 0x5ff0 && address < 0x5ff8 && (address & 1) == 0) {
      if (address == 0x5ff6) {
        hold();
      }
      const auto v = controller_.read((address >> 1) & 3);
      return v;
    }
    return peek(address);
  }
  if (selected() && kind_ == Kind::Myarc && is_myarc_register(address)) {
    return controller_.read((address >> 1) & 3);
  }
  if (selected() && kind_ == Kind::CorComp && is_cc_register(address) && (address & 9) == 0) {
    if ((address & 6) == 6) {
      hold();
    }
    return controller_.read((address >> 1) & 3);
  }
  return peek(address);
}

std::uint8_t DiskCard::read_odd(std::uint16_t address) {
  return kind_ == Kind::Myarc ? read(address) : peek(address);
}

void DiskCard::write(std::uint16_t address, std::uint8_t data) {
  if (kind_ == Kind::Ti) {
    if (address >= kRegisterWrite && (address & 1) == 0) {
      hold();
      controller_.write((address >> 1) & 3, static_cast<std::uint8_t>(~data));
    }
    return;
  }
  if (kind_ == Kind::Bwg) {
    if (address < 0x5c00) {
      return;  // DSR ROM
    }
    const bool rtc_mode = (bwg_latch8_ & 0x40) != 0;
    const int ram_page = (bwg_latch8_ >> 5) & 1;
    if (rtc_mode) {
      if ((address & 0x1fe1) == 0x1fe0) {
        bwg_rtc_write((address & 0x1e) >> 1, data);
        return;
      }
      bwg_ram_[static_cast<std::size_t>((ram_page << 10) | (address & 0x3ff))] = data;
      return;
    }
    if ((address & 1) == 0 && (address & 0x1ff8) == 0x1ff8) {
      if ((address & 6) == 6) {
        hold();
      }
      controller_.write((address >> 1) & 3, data);
      return;
    }
    bwg_ram_[static_cast<std::size_t>((ram_page << 10) | (address & 0x3ff))] = data;
    return;
  }
  if (!selected()) {
    return;
  }
  if (kind_ == Kind::Myarc) {
    if (address >= kMyarcRam && address < kMyarcRam + static_cast<int>(myarc_ram_.size())) {
      myarc_ram_[static_cast<std::size_t>(address - kMyarcRam)] = data;
    } else if (is_myarc_register(address)) {
      controller_.write((address >> 1) & 3, data);
    }
    return;
  }
  if (is_cc_ram(address) && cc_lines_.port(kCcBank, false)) {
    cc_ram_[static_cast<std::size_t>(address) % cc_ram_.size()] = static_cast<std::uint8_t>(data & 0xf0);
  } else if (is_cc_register(address) && (address & 9) == 8) {
    if ((address & 6) == 6) {
      hold();
    }
    controller_.write((address >> 1) & 3, data);
  }
}

std::size_t DiskCard::add(std::size_t drive, std::span<const std::uint8_t> bytes, std::string name) {
  auto& queue = disks_.at(drive);
  const auto index = queue.add(std::move(name), fnv1a64(std::as_bytes(bytes)), decode(bytes));
  if (!queue.current()) {
    select(drive, index);
  }
  return index;
}

void DiskCard::select(std::size_t drive, std::optional<std::size_t> index) {
  auto& queue = disks_.at(drive);
  queue.set_current(index);
  drives_[drive].disk = queue.current_entry() ? queue.current_entry()->value.disk : nullptr;
}

std::optional<emu::MediaBay::Written> DiskCard::written(std::size_t drive, std::size_t index) const {
  const auto& medium = disks_.at(drive).entries().at(index).value;
  if (!medium.disk || !medium.disk->has_writes()) {
    return std::nullopt;
  }
  const std::size_t track_bytes = static_cast<std::size_t>(medium.sectors) * kSectorBytes;
  std::vector<std::uint8_t> image(static_cast<std::size_t>(medium.tracks) * medium.sides * track_bytes, 0);
  WeakBitRng random(0);
  for (int side = 0; side < medium.sides; ++side) {
    for (int cylinder = 0; cylinder < medium.tracks; ++cylinder) {
      const auto track = medium.disk->track(cylinder, side);
      if (!track) {
        continue;
      }
      const auto sectors = medium.mfm ? mfm_format::decode_sectors(*track, random)
                                      : fm_format::decode_sectors(*track, random);
      for (const auto& sector : sectors) {
        if (sector.r < medium.sectors && sector.data.size() == kSectorBytes) {
          const auto offset = static_cast<std::size_t>(logical_track(cylinder, side, medium.tracks)) * track_bytes +
                              static_cast<std::size_t>(sector.r) * kSectorBytes;
          std::copy(sector.data.begin(), sector.data.end(), image.begin() + static_cast<std::ptrdiff_t>(offset));
        }
      }
    }
  }
  return emu::MediaBay::Written{std::move(image), "dsk"};
}

void DiskCard::sync_state(emu::StateArchive& archive) {
  archive.section("disk", 2, [&] {
    archive.sync("control", control_);
    archive.sync("clock", clock_);
    archive.sync("motor_end", motor_end_);
    archive.sync("bwg_latch0", bwg_latch0_);
    archive.sync("bwg_latch8", bwg_latch8_);
    archive.sync_array("bwg_ram", std::span(bwg_ram_));
    archive.sync_array("bwg_rtc", std::span(bwg_rtc_));
    archive.sync("bwg_rtc_next", bwg_rtc_next_);
    archive.sync("bwg_drive", bwg_drive_);
    archive.sync("bwg_side", bwg_side_);
    archive.sync("bwg_double", bwg_double_);
    cc_lines_.sync_state(archive, "cc_lines");
    archive.sync_array("cc_ram", std::span(cc_ram_));
    archive.sync("myarc_latch", myarc_latch_);
    archive.sync_array("myarc_ram", std::span(myarc_ram_));
    for (int i = 0; i < kDrives; ++i) {
      archive.section("drive" + std::to_string(i), 1, [&] {
        disks_[i].sync_state(archive, "ti99/disk");
        select(static_cast<std::size_t>(i), disks_[i].current());
        for (auto& entry : disks_[i].entries()) {
          entry.value.disk->sync_writes(archive);
        }
        drives_[i].sync_state(archive);
      });
    }
    if (archive.is_reading()) {
      connect();
    }
    controller_.sync_state(archive);
  });
}
} // namespace vitrine::cores::ti99
