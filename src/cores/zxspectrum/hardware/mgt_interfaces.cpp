// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/zxspectrum/hardware/mgt_interfaces.h"


#include <algorithm>

namespace vitrine::cores::zx {

MgtInterface::MgtInterface(Kind kind, std::function<std::int64_t()> cycles, std::int64_t clock_hz,
                           std::vector<std::uint8_t> rom, bool mdos2)
    : kind_(kind), cycles_(std::move(cycles)), rom_(std::move(rom)) {
  if (kind_ == Kind::Didaktik && mdos2) {
    upd_ = std::make_unique<devices::Upd765>();
    upd_->drives = {&drives_[0], &drives_[1], nullptr, nullptr};
    upd_->ready_tied = true;  // (MAME's set_ready_line_connected(false))
    upd_->configure_timing(clock_hz);
    upd_->reset();
  }
  rom_.resize(kind_ == Kind::Didaktik ? 0x3800 : 0x2000, 0xFF);  // (a 16K Didaktik dump has its RAM after)
  fdc_.drives = {&drives_[0], &drives_[1]};
  fdc_.set_1770(kind_ == Kind::Opus);  // (the Opus's WD1770 steps at 6, 12, 20 or 30 ms)
  fdc_.set_2797(kind_ == Kind::Didaktik);
  fdc_.configure_timing(clock_hz);
  pia_.reset();
  pia_.input_a = 0xBF;  // the printer's BUSY low: ready
  fdc_.reset();
  apply_control();
  last_cycle_ = cycles_();
  printed_.reserve(kPrintedRoom);
}

std::uint8_t MgtInterface::read(std::uint16_t addr) {
  if (kind_ == Kind::Opus && (addr & 0x3800) == 0x2800) {
    catch_up();
    return fdc_.read(addr & 3);
  }
  return peek(addr);
}

std::uint8_t MgtInterface::peek(std::uint16_t addr) const {
  if (kind_ == Kind::Didaktik) {
    return addr >= 0x3800 ? ram_[addr & 0x07FF] : rom_[addr];
  }
  if (kind_ == Kind::Opus) {
    switch (addr & 0x3800) {
    case 0x2000: return ram_[addr & 0x07FF];
    case 0x2800: return fdc_.peek(addr & 3);
    case 0x3000: return pia_.read(addr & 3);
    case 0x3800: return ram_[addr & 0x0FFF];
    default: return rom_[addr & 0x1FFF];
    }
  }
  const bool upper = addr >= 0x2000;
  const bool rom_here = kind_ == Kind::Disciple && boot_ ? upper : !upper;
  return rom_here ? rom_[addr & 0x1FFF] : ram_[addr & 0x1FFF];
}

void MgtInterface::write(std::uint16_t addr, std::uint8_t value) {
  if (kind_ == Kind::Didaktik) {
    if (addr >= 0x3800) {
      ram_[addr & 0x07FF] = value;
    }
    return;
  }
  if (kind_ == Kind::Opus) {
    switch (addr & 0x3800) {
    case 0x2000: ram_[addr & 0x07FF] = value; break;
    case 0x2800:
      catch_up();
      fdc_.write(addr & 3, value);
      break;
    case 0x3000:
      pia_.write(addr & 3, value);
      apply_control();
      if (pia_.cb2_fell() && printed_.size() < kPrintedRoom) {
        printed_.push_back(pia_.b_output());  // the printer's strobe: port B's byte
      }
      break;
    case 0x3800: ram_[addr & 0x0FFF] = value; break;
    default: break;  // (its ROM)
    }
    return;
  }
  const bool upper = addr >= 0x2000;
  const bool ram_here = kind_ == Kind::Disciple && boot_ ? !upper : upper;
  if (ram_here) {
    ram_[addr & 0x1FFF] = value;
  }
}

void MgtInterface::catch_up() {
  std::int64_t delta = cycles_() - last_cycle_;
  last_cycle_ = cycles_();
  while (delta > 0) {
    const int step = static_cast<int>(std::min<std::int64_t>(delta, 100'000));
    if (upd_ != nullptr) {
      upd_->clock(step);
    } else {
      fdc_.clock(step);
    }
    delta -= step;
  }
}

// The control latch: which drive (and so which head and side the FDC sees).
void MgtInterface::apply_control() {
  if (upd_ != nullptr) {
    return;  // (the MDOS 2 board has no such latch: its DOR has the motors, the commands the drive)
  }
  int drive = -1;
  int side = 0;
  bool dden = true;
  if (kind_ == Kind::Didaktik) {
    // the latch: drive 2 if its select is set, else drive 1 if its is; the side is the 2797's own (SSO); each
    // drive's motor its own bit
    drive = (control_ & 0x02) != 0 ? 1 : (control_ & 0x01) != 0 ? 0 : -1;
    side = fdc_.selected_side();
    drives_[0].motor_on = (control_ & 0x04) != 0;
    drives_[1].motor_on = (control_ & 0x08) != 0;
  } else if (kind_ == Kind::Opus) {
    // the PIA's port A, as driven (an input pin pulled high: nothing selected after a reset)
    const auto a = pia_.a_output();
    drive = (a & 0x02) == 0 ? 0 : (a & 0x01) == 0 ? 1 : -1;
    side = (a & 0x10) != 0 ? 1 : 0;
    dden = (a & 0x20) == 0;
  } else if (kind_ == Kind::PlusD) {
    drive = (control_ & 0x01) != 0 ? 0 : (control_ & 0x02) != 0 ? 1 : -1;
    side = (control_ & 0x80) != 0 ? 1 : 0;
  } else {
    drive = (control_ & 0x01) != 0 ? 0 : 1;
    side = (control_ & 0x02) != 0 ? 1 : 0;
    dden = (control_ & 0x04) == 0;  // b2 set: single density (not modelled: nothing is found)
  }
  fdc_.select(drive, side, dden);
}

bool MgtInterface::read_port(std::uint16_t port, std::uint8_t& value, bool& paging_changed) {
  paging_changed = false;
  if (kind_ == Kind::Opus) {
    return false;  // (all in memory)
  }
  const auto low = static_cast<std::uint8_t>(port & 0xFF);
  if (kind_ == Kind::Didaktik) {
    if (upd_ != nullptr) {
      if ((low & 0xF9) == 0x81) {
        catch_up();
        value = (low & 0x04) != 0 ? upd_->read_data() : upd_->read_status();  // &85/&87 data, &81/&83 status
        return true;
      }
      if ((low & 0xF9) == 0x89) {
        value = dor_;
        return true;
      }
      return false;
    }
    if ((low & 0xF9) == 0x81) {
      catch_up();
      value = fdc_.read((low >> 1) & 3);  // &81, &83, &85, &87
      return true;
    }
    return false;
  }
  if (kind_ == Kind::PlusD) {
    switch (low & 0x7F) {  // A7 isn't decoded
    case 0xE3 & 0x7F: catch_up(); value = fdc_.read(0); return true;
    case 0xEB & 0x7F: catch_up(); value = fdc_.read(1); return true;
    case 0xF3 & 0x7F: catch_up(); value = fdc_.read(2); return true;
    case 0xFB & 0x7F: catch_up(); value = fdc_.read(3); return true;
    case 0xE7 & 0x7F:
      paging_changed = !paged_;
      paged_ = true;
      value = 0xFF;
      return true;
    case 0xF7 & 0x7F: value = 0x7F; return true;  // the printer, never busy
    default: return false;
    }
  }
  if (inhibited()) {
    return false;
  }
  switch (low) {
  case 0x1B: catch_up(); value = fdc_.read(0); return true;
  case 0x5B: catch_up(); value = fdc_.read(1); return true;
  case 0x9B: catch_up(); value = fdc_.read(2); return true;
  case 0xDB: catch_up(); value = fdc_.read(3); return true;
  case 0x7B:
    boot_ = false;  // ROM back at &0000
    paging_changed = true;
    value = 0xFF;
    return true;
  case 0xBB:
    paging_changed = !paged_;
    paged_ = true;
    value = 0xFF;
    return true;
  default: return false;  // &1F: the machine's Kempston reading, with the printer's bit (joystick_port)
  }
}

bool MgtInterface::write_port(std::uint16_t port, std::uint8_t value, bool& paging_changed) {
  paging_changed = false;
  if (kind_ == Kind::Opus) {
    return false;
  }
  const auto low = static_cast<std::uint8_t>(port & 0xFF);
  if (kind_ == Kind::Didaktik && upd_ != nullptr) {
    if ((low & 0xF9) == 0x81) {
      catch_up();
      if ((low & 0x04) != 0) {
        upd_->write_data(value);
      }
      return true;
    }
    if ((low & 0xF9) == 0x89) {
      catch_up();
      write_dor(value);
      return true;
    }
    return false;
  }
  if (kind_ == Kind::Didaktik) {
    if ((low & 0xF9) == 0x81) {
      catch_up();
      fdc_.write((low >> 1) & 3, value);
      if ((low & 0x06) == 0 && (value & 0xF0) != 0xD0) {
        apply_control();  // (a Type II or III command may have moved the 2797's SSO)
      }
      return true;
    }
    if ((low & 0xF9) == 0x89) {
      catch_up();
      control_ = value;
      apply_control();
      return true;
    }
    return false;
  }
  if (kind_ == Kind::PlusD) {
    switch (low & 0x7F) {
    case 0xE3 & 0x7F: catch_up(); fdc_.write(0, value); return true;
    case 0xEB & 0x7F: catch_up(); fdc_.write(1, value); return true;
    case 0xF3 & 0x7F: catch_up(); fdc_.write(2, value); return true;
    case 0xFB & 0x7F: catch_up(); fdc_.write(3, value); return true;
    case 0xEF & 0x7F: {
      catch_up();
      const auto old = control_;
      control_ = value;
      apply_control();
      strobe(old);
      return true;
    }
    case 0xE7 & 0x7F:
      paging_changed = paged_;
      paged_ = false;
      return true;
    case 0xF7 & 0x7F: printer_data_ = value; return true;  // printer data
    default: return false;
    }
  }
  if (inhibited()) {
    return false;
  }
  switch (low) {
  case 0x1B: catch_up(); fdc_.write(0, value); return true;
  case 0x5B: catch_up(); fdc_.write(1, value); return true;
  case 0x9B: catch_up(); fdc_.write(2, value); return true;
  case 0xDB: catch_up(); fdc_.write(3, value); return true;
  case 0x1F: {
    catch_up();
    const auto old = control_;
    control_ = value;
    apply_control();
    strobe(old);
    paging_changed = true;  // b3 (the ROM bank) and b4 (inhibit) can change what is seen
    return true;
  }
  case 0x7B:
    boot_ = true;  // RAM to &0000
    paging_changed = true;
    return true;
  case 0xBB:
    paging_changed = paged_;
    paged_ = false;
    return true;
  case 0x3B: return true;  // the network's wait: no network, no wait
  case 0xFB: printer_data_ = value; return true;  // printer data
  default: return false;
  }
}

// The MDOS 2 board's DOR (MAME's upd765_family_device::dor_w): b2 falling resets the controller (held there until it
// rises, which only ends it); b4 and b5 the drives' motors.
void MgtInterface::write_dor(std::uint8_t value) {
  const auto diff = static_cast<std::uint8_t>(dor_ ^ value);
  dor_ = value;
  if ((diff & 0x04) != 0 && (value & 0x04) == 0) {
    upd_->reset();
  }
  drives_[0].motor_on = (dor_ & 0x10) != 0;
  drives_[1].motor_on = (dor_ & 0x20) != 0;
}

// The printer takes the byte latched as the control latch's STROBE (bit 6) rises: G+DOS and GDOS pulse it high
// round each byte, and the reset's cleared latch leaves it low.
void MgtInterface::strobe(std::uint8_t old_control) {
  if ((~old_control & control_ & 0x40) != 0 && printed_.size() < kPrintedRoom) {
    printed_.push_back(printer_data_);
  }
}

void MgtInterface::reset() {
  catch_up();
  fdc_.reset();
  control_ = 0;
  if (upd_ != nullptr) {
    upd_->reset();
    write_dor(0x00);  // (MAME's: the controller held in reset, the motors off)
  }
  if (kind_ == Kind::Opus) {
    paged_ = false;
    pending_ = 0;
    pia_.reset();
    pia_.input_a = 0xBF;
  }
  if (kind_ == Kind::Didaktik) {
    paged_ = false;  // (the reset's fetch from &0000 pages it straight back in)
  }
  if (upd_ == nullptr) {
    apply_control();
  }
  if (kind_ == Kind::Disciple) {
    paged_ = false;
    boot_ = false;
    after_reset_ = true;
  }
}

void MgtInterface::insert(int drive, std::shared_ptr<devices::FluxDisk> disk) {
  catch_up();
  drives_[static_cast<std::size_t>(drive & 1)].disk = std::move(disk);
}

void MgtInterface::eject(int drive) {
  catch_up();
  drives_[static_cast<std::size_t>(drive & 1)].disk.reset();
}

MgtInterface::PlusDRegisters MgtInterface::plus_d_registers() {
  catch_up();
  return {paged_, control_, fdc_.read(1), fdc_.read(2), fdc_.read(3)};
}

void MgtInterface::restore_plus_d(const PlusDRegisters& registers, std::span<const std::uint8_t> ram) {
  catch_up();
  std::copy_n(ram.begin(), std::min(ram.size(), ram_.size()), ram_.begin());
  paged_ = registers.paged;
  control_ = registers.control;
  apply_control();
  fdc_.write(1, registers.track);
  fdc_.write(2, registers.sector);
  fdc_.write(3, registers.data);
}

void MgtInterface::sync_state(emu::StateArchive& ar) {
  ar.section("MgtInterface", 3, [&] {
    ar.sync("last_cycle", last_cycle_);
    ar.sync_array("ram", std::span(ram_));
    ar.sync("paged", paged_);
    ar.sync("control", control_);
    ar.sync("boot", boot_);
    ar.sync("inhibit_button", inhibit_button_);
    ar.sync("after_reset", after_reset_);
    fdc_.sync_state(ar);
    drives_[0].sync_state(ar);
    drives_[1].sync_state(ar);
    if (kind_ == Kind::Opus) {
      ar.sync("pending", pending_);
      pia_.sync_state(ar);
    }
    if (kind_ == Kind::Didaktik && (!ar.is_reading() || ar.section_version() >= 2)) {
      ar.sync("button", button_);
      ar.sync("snap", snap_);
      ar.sync("rst0", rst0_);
    }
    if (upd_ != nullptr) {
      ar.sync("dor", dor_);
      upd_->sync_state(ar);
    }
    if (kind_ == Kind::PlusD && ar.section_version() >= 3) {
      ar.sync("no_irq_paging", no_irq_paging_);
    }
  });
  if (ar.is_reading() && upd_ == nullptr) {
    apply_control();
  }
}

} // namespace vitrine::cores::zx
