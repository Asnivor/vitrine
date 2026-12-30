// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/msx/disk.h"

#include "devices/storage/floppy/controllers/wd1772/wd1793_states.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>

namespace vitrine::cores::msx {

DiskInterface::DiskInterface(std::int64_t cpu_hz, bool tc8566, bool banked) : tc8566_(tc8566), banked_(banked) {
  if (tc8566_) {
    upd765_.drives = {&drives_[0], &drives_[1], nullptr, nullptr};
    upd765_.configure_timing(cpu_hz);
    upd765_.reset();
  }
  fdc_.set_1793(true);
  fdc_.set_drive_ready(true);
  fdc_.set_type1_commit_us(32);
  fdc_.set_external_motor(true);
  fdc_.drives = {&drives_[0], &drives_[1]};
  fdc_.configure_timing(cpu_hz);
  for (auto& d : drives_) {
    d.configure_timing(cpu_hz);
  }
  fdc_.reset();
}

void DiskInterface::catch_up(std::int64_t cycle) {
  auto delta = cycle - last_;
  last_ = cycle;
  while (delta > 0) {
    const int step = static_cast<int>(std::min<std::int64_t>(delta, 100'000));
    if (tc8566_) {
      upd765_.clock(step);
    } else {
      fdc_.clock(step); // (the drives too)
    }
    delta -= step;
  }
}

void DiskInterface::reset(std::int64_t cycle) {
  catch_up(cycle);
  if (tc8566_) {
    upd765_.reset();
    rom_bank_ = 0;
    control_ = 0;
    for (auto& d : drives_) {
      d.motor_on = false;
    }
    return;
  }
  fdc_.reset();
  side_ = 0;
  control_ = 0x03;
  select();
}

// The drive latch to the FDC and the drives: the selected drive's motor runs while bit 7 is set.
void DiskInterface::select() {
  const int d = control_ & 3;
  const bool motor = (control_ & 0x80) != 0;
  const bool valid = d < drive_count_;
  // (no drive there: nothing answers, by which the disk ROMs count the drives; the first drive answering for the second
  // had them find two)
  fdc_.select(valid ? d : -1, side_ & 1, true);
  for (int i = 0; i < 2; ++i) {
    drives_[static_cast<std::size_t>(i)].motor_on = valid && i == d && motor;
  }
}

std::uint8_t DiskInterface::peek(std::uint16_t address) const {
  if (tc8566_) {
    return 0xFF; // (a debugger's peek: the TC8566AF's registers all have side effects or need the bus)
  }
  switch (address & 7) {
  case 1:
    return fdc_.peek(1);
  case 2:
    return fdc_.peek(2);
  case 4:
    return static_cast<std::uint8_t>(0xFE | side_);
  case 5:
    return control_;
  case 7:
    return static_cast<std::uint8_t>(0x3F | (fdc_.intrq() ? 0 : 0x40) | (fdc_.drq() ? 0 : 0x80));
  default:
    return 0xFF;
  }
}

// The MSX turbo R's registers (at &7FF0 and &BFF0): 0 the ROM's bank, 1 the disk-change lines (bits 4 and 5, low when
// the disk was changed), 2 the digital output register, 3 control register 1, 4 the main status register, 5 the FIFO.
bool DiskInterface::read_banked(int reg, std::uint8_t& value) {
  switch (reg) {
  case 0:
    value = rom_bank_;
    return true;
  case 1:
    value = 0x03;
    for (int i = 0; i < drive_count_; ++i) {
      value = static_cast<std::uint8_t>(value | (change_line(i) ? 0 : 0x10 << i));
    }
    return true;
  case 4:
    value = upd765_.read_status();
    return true;
  case 5:
    value = upd765_.read_data();
    return true;
  default:
    return false;
  }
}

bool DiskInterface::write_banked(int reg, std::uint8_t value) {
  switch (reg) {
  case 0:
    rom_bank_ = value & 3;
    return true;
  case 2:
    write_output_register(value);
    return true;
  case 3:
    if ((value & 0x01) != 0) {
      upd765_.terminal_count();
    }
    return true;
  case 5:
    upd765_.write_data(value);
    return true;
  default:
    return false;
  }
}

// The TC8566AF's digital output register: bit 2 low resets the controller, bits 4-5 the motors.
void DiskInterface::write_output_register(std::uint8_t value) {
  control_ = value;
  if ((value & 0x04) == 0) {
    upd765_.reset();
  }
  for (int i = 0; i < drive_count_; ++i) {
    drive(i).motor_on = (value & (0x10 << i)) != 0;
  }
}

bool DiskInterface::read(std::uint16_t address, std::int64_t cycle, std::uint8_t& value) {
  if (banked_) {
    if ((address & 0x3FF0) != 0x3FF0) {
      return false;
    }
    catch_up(cycle);
    return read_banked(address & 0x0F, value);
  }
  if ((address & 0x3FF8) != 0x3FF8) {
    return false;
  }
  catch_up(cycle);
  if (tc8566_) {
    // &7FFA the main status register, &7FFB the FIFO
    if ((address & 7) == 2) {
      value = upd765_.read_status();
    } else if ((address & 7) == 3) {
      value = upd765_.read_data();
    } else {
      return false;
    }
    return true;
  }
  switch (address & 7) {
  case 0:
    value = fdc_.read(0);
    break;
  case 3:
    value = fdc_.read(3);
    break;
  default:
    value = peek(address);
    break;
  }
  return true;
}

bool DiskInterface::write(std::uint16_t address, std::uint8_t value, std::int64_t cycle) {
  if (banked_) {
    if ((address & 0x3FF0) != 0x3FF0) {
      return false;
    }
    catch_up(cycle);
    return write_banked(address & 0x0F, value);
  }
  if ((address & 0x3FF8) != 0x3FF8) {
    return false;
  }
  catch_up(cycle);
  // The TC8566AF (Panasonic's FS-A1WX): its digital output register at &7FF8, control register 1 at &7FF9, the
  // main status register and FIFO at &7FFA and &7FFB.
  if (tc8566_) {
    switch (address & 7) {
    case 0:
      write_output_register(value);
      break;
    case 1: // CR1: bit 0 is the terminal count, which the disk ROM pulses after each 512-byte block (at &79CA)
      if ((value & 0x01) != 0) {
        upd765_.terminal_count();
      }
      break;
    case 3:
      upd765_.write_data(value);
      break;
    default:
      return false;
    }
    return true;
  }
  switch (address & 7) {
  case 0:
    fdc_.write(0, value);
    break;
  case 1:
    fdc_.write(1, value);
    break;
  case 2:
    fdc_.write(2, value);
    break;
  case 3:
    fdc_.write(3, value);
    break;
  case 4:
    side_ = value & 1;
    select();
    break;
  case 5:
    control_ = value;
    select();
    break;
  default:
    break;
  }
  return true;
}

void DiskInterface::sync_state(emu::StateArchive& ar) {
  ar.section("disk_interface", 2, [&] {
    const bool current = ar.section_version() >= 2;
    ar.sync("side", side_);
    ar.sync("control", control_);
    ar.sync("last", last_);
    if (tc8566_) {
      upd765_.sync_state(ar);
    } else {
      devices::sync_1793_state(fdc_, ar, current);
      if (!current) {
        const int d = control_ & 3;
        fdc_.select(d < drive_count_ ? d : -1, side_ & 1, true);
      }
    }
    for (auto& d : drives_) {
      d.sync_state(ar);
    }
    if (banked_) {
      ar.sync("rom_bank", rom_bank_);
      ar.sync_array("changed", std::span(changed_));
      ar.sync_array("changed_at", std::span(changed_at_));
    }
  });
}

namespace {

devices::DiskGeometry geometry_of(std::size_t size) {
  switch (size) {
  case 737280:
    return {80, 2, 9, 512, 1, 84};
  case 368640:
    return {80, 1, 9, 512, 1, 84};
  case 655360:
    return {80, 2, 8, 512, 1, 84};
  case 327680:
    return {80, 1, 8, 512, 1, 84};
  case 184320: // (40 tracks, single-sided: the 5.25" disks of the first drives)
    return {40, 1, 9, 512, 1, 84};
  case 163840:
    return {40, 1, 8, 512, 1, 84};
  default:
    return {};
  }
}

} // namespace

devices::FluxDisk load_msx_disk(std::span<const std::uint8_t> data) {
  if (devices::is_flux_image(data)) {
    return devices::load_disk_image(data);
  }
  if (devices::is_cpc_dsk(data)) {
    return devices::flux_from_cpc_dsk(data);
  }
  auto g = geometry_of(data.size());
  if (g.cylinders == 0) {
    // (a short image: its boot sector's geometry, the sectors it has, the rest blank)
    if (data.size() >= 512 && data.size() < 737280 && data.size() % 512 == 0) {
      const int per_track = data[0x18] | (data[0x19] << 8), heads = data[0x1A] | (data[0x1B] << 8);
      if ((per_track == 8 || per_track == 9) && (heads == 1 || heads == 2)) {
        g = {80, heads, per_track, 512, 1, 84};
        std::vector<std::uint8_t> padded(data.begin(), data.end());
        padded.resize(static_cast<std::size_t>(80 * heads * per_track * 512), 0xE5);
        return devices::flux_from_raw_sectors(padded, g);
      }
    }
    throw devices::DiskFormatError("Not an MSX disk image: a raw .dsk is 720K, 360K, 640K, 320K, 180K or 160K");
  }
  return devices::flux_from_raw_sectors(data, g);
}

std::vector<std::uint8_t> dsk_from_flux(const devices::FluxDisk& disk) {
  // the shape: two sides if any track on side 1 has sectors; 9 a track if any has a 9th; 80 cylinders if any past 40
  int heads = 1, per_track = 8, cylinders = 40;
  devices::WeakBitRng rng;
  for (int c = 0; c < 80; ++c) {
    for (int h = 0; h < 2; ++h) {
      const auto t = disk.track(c, h);
      if (!t) {
        continue;
      }
      for (const auto& s : devices::mfm_format::decode_sectors(*t, rng)) {
        if (h == 1) {
          heads = 2;
        }
        if (s.r == 9) {
          per_track = 9;
        }
        if (c >= 40) {
          cylinders = 80;
        }
      }
    }
  }
  const std::size_t track = static_cast<std::size_t>(per_track) * 512;
  std::vector<std::uint8_t> out(static_cast<std::size_t>(cylinders * heads) * track, 0);
  for (int c = 0; c < cylinders; ++c) {
    for (int h = 0; h < heads; ++h) {
      const auto t = disk.track(c, h);
      if (!t) {
        continue;
      }
      const auto base = static_cast<std::size_t>(c * heads + h) * track;
      for (const auto& s : devices::mfm_format::decode_sectors(*t, rng)) {
        if (s.r >= 1 && s.r <= per_track && s.has_data) {
          std::copy_n(s.data.begin(), std::min<std::size_t>(512, s.data.size()),
                      out.begin() + static_cast<std::ptrdiff_t>(base + static_cast<std::size_t>(s.r - 1) * 512));
        }
      }
    }
  }
  return out;
}

} // namespace vitrine::cores::msx
