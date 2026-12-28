// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/misc/3do_clio.{h,cpp} (the registers, the interrupts, the timers and the
// expansion bus), license BSD-3-Clause, copyright-holders Angelo Salese, Wilbert Pol

#include "cores/threedo/clio.h"

#include <span>

namespace vitrine::cores::threedo {

namespace {

constexpr std::uint32_t kRevision = 0x02020000; // "Green"
constexpr std::uint32_t kInputChannels = 0x1FFF;
constexpr std::uint32_t kSoundChannels = 0x000F1FFF;
constexpr std::uint32_t kDriveTransfer = 1U << 20;

// The expansion bus's control.
constexpr std::uint32_t kProcessorHasBus = 1U << 7;
constexpr std::uint32_t kTransferHasBus = 1U << 10;
constexpr std::uint32_t kExpansionBits = 0xCA00; // a program also gives the bus up, but keeps it while nothing else wants it

// A unit's poll register.
constexpr std::uint8_t kStatusWanted = 0x01;
constexpr std::uint8_t kDataWanted = 0x02;
constexpr std::uint8_t kStatusValid = 0x10;
constexpr std::uint8_t kDataValid = 0x20;
constexpr std::uint8_t kNewDisc = 0x80;

constexpr std::uint32_t kInUse = 0x8000;
constexpr std::uint32_t kBeforeReset = 0x4000;

constexpr std::uint8_t kDrive = 0x00;
constexpr std::uint8_t kDetector = 0x8F; // an external unit 15: who is new there?

void combine(std::uint32_t& into, std::uint32_t value, std::uint32_t mask) { into = (into & ~mask) | (value & mask); }

} // namespace

void Clio::power_on() {
  dspp.reset();
  drive.reset();
  const auto line = line_;
  const bool field = field_;
  system_ = audio_in_ = audio_out_ = seed_ = h_delay_ = outputs_ = output_control_ = 0;
  first_line_ = second_line_ = 0xFFFFFFFF;
  status_ = 1;
  pending_ = {};
  wanted_ = {};
  mode_ = bad_bits_ = 0;
  interrupting_ = false;
  counts_ = {};
  reloads_ = {};
  timer_control_ = 0;
  slack_ = 336;
  enabled_ = 0;
  expansion_ = kProcessorHasBus;
  bus_type_ = transfer_count_ = 0;
  new_discs_ = {};
  unit_ = drive_poll_ = other_poll_ = 0;
  had_status_ = had_data_ = false;
  reset_ = timeout_ = false;
  period_changed_ = true;
  line_ = line;
  field_ = field;
}

// ---- interrupts ----

void Clio::raise(std::uint32_t first, std::uint32_t second) {
  pending_[0] |= first;
  pending_[1] |= second;
  update_interrupt();
}

void Clio::update_interrupt() {
  if ((pending_[1] & wanted_[1]) != 0) {
    pending_[0] |= kSecondWord;
  } else {
    pending_[0] &= ~kSecondWord;
  }
  interrupting_ = (pending_[0] & (wanted_[0] | kSecondWord)) != 0;
}

void Clio::begin_line(int line, bool field) {
  line_ = line;
  field_ = field;
  if (static_cast<std::uint32_t>(line) == second_line_)
    raise(kLineInterrupt);
}

void Clio::tick_timers() {
  constexpr std::uint32_t kOn = 1;
  constexpr std::uint32_t kReload = 2;
  constexpr std::uint32_t kCascade = 4;
  bool carry = true;
  for (unsigned i = 0; i < counts_.size(); ++i) {
    const auto control = static_cast<std::uint32_t>(timer_control_ >> (4 * i) & 15);
    if ((control & kOn) == 0)
      continue;
    const int step = (control & kCascade) == 0 || carry ? 1 : 0;
    carry = counts_[i] < step;
    if (!carry) {
      counts_[i] = static_cast<std::uint16_t>(counts_[i] - step);
      continue;
    }
    if (i % 2 != 0)
      raise(1U << (10 - i / 2)); // only the odd ones interrupt
    if ((control & kReload) != 0) {
      counts_[i] = reloads_[i];
    } else {
      counts_[i] = 0xFFFF;
      timer_control_ &= ~(std::uint64_t{kOn} << (4 * i));
    }
  }
}

void Clio::look() {
  if (dspp.take_interrupt())
    raise(kSoundInterrupt);
  if (const std::uint32_t channels = dspp.take_rollovers(); channels != 0) {
    raise((channels & kInputChannels) * kFirstInputInterrupt & mode_ & 0x1FFF0000);
    raise((channels >> devices::Dspp::kFirstOutput & 15) * kFirstOutputInterrupt);
  }
  update_drive();
}

// ---- the expansion bus ----

void Clio::update_drive() {
  const bool status = drive.status_ready();
  const bool data = drive.data_ready();
  if ((status && !had_status_ && (drive_poll_ & kStatusWanted) != 0) ||
      (data && !had_data_ && (drive_poll_ & kDataWanted) != 0)) {
    raise(kBusInterrupt);
  }
  had_status_ = status;
  had_data_ = data;
  if (drive.take_media_change()) {
    drive_poll_ |= kNewDisc;
    new_discs_[(new_discs_[0] & kInUse) != 0 ? 1 : 0] = kInUse | kDrive;
    raise(0, kDiscInterrupt);
  }
}

void Clio::end_transfer() {
  expansion_ = (expansion_ | kProcessorHasBus) & ~kTransferHasBus;
  enabled_ &= ~kDriveTransfer;
  raise(kTransferInterrupt);
}

std::uint32_t Clio::read_bus(std::uint32_t offset) {
  if (offset < 0x540)
    return unit_;
  if (unit_ != kDrive && unit_ != kDetector) {
    timeout_ = true;
    return 0xFF;
  }
  if (offset < 0x580) {
    if (unit_ == kDetector)
      return other_poll_;
    return drive_poll_ | (drive.status_ready() ? kStatusValid : 0U) | (drive.data_ready() ? kDataValid : 0U);
  }
  if (unit_ == kDetector)
    return offset < 0x5C0 ? 0 : 0xFF;
  const std::uint8_t value = offset < 0x5C0 ? drive.read_status() : drive.read_data();
  update_drive();
  return value;
}

void Clio::write_bus(std::uint32_t offset, std::uint32_t value, std::uint32_t mask) {
  if ((mask & 0xFF) == 0)
    return;
  const auto byte = static_cast<std::uint8_t>(value & 0xFF);
  if (offset < 0x540) {
    unit_ = byte;
    return;
  }
  if (unit_ != kDrive && unit_ != kDetector) {
    timeout_ = true;
    return;
  }
  if (offset < 0x580) {
    if (unit_ == kDetector) {
      other_poll_ = byte & 0x0F;
    } else {
      drive_poll_ = static_cast<std::uint8_t>((byte & 0x0F) | (drive_poll_ & ~byte & kNewDisc));
    }
  } else if (offset < 0x5C0 && unit_ == kDrive) {
    drive.write(byte);
    update_drive();
  }
}

// ---- registers ----

std::uint32_t Clio::read(std::uint32_t offset) {
  offset &= 0x3FFC;
  if (offset >= 0x3C00)
    return dspp.read_output((offset - 0x3C00) / 4);
  if (offset >= 0x3800) {
    const std::uint32_t index = (offset - 0x3800) / 2 & 0xFF;
    const std::uint32_t high = dspp.read_output(index);
    return high << 16 | dspp.read_output(index + 1);
  }
  if (offset >= 0x500 && offset < 0x600)
    return read_bus(offset);
  if (offset >= 0x380 && offset < 0x400)
    return static_cast<std::uint32_t>(dspp.queued(static_cast<int>((offset - 0x380) / 4)));
  if (offset >= 0x100 && offset < 0x180) {
    const std::uint32_t which = (offset - 0x100) / 8;
    return (offset & 4) != 0 ? reloads_[which] : counts_[which];
  }
  switch (offset) {
  case 0x000:
    return kRevision;
  case 0x004:
    return system_;
  case 0x020:
    return audio_in_;
  case 0x024:
    return audio_out_;
  case 0x028:
    return status_;
  case 0x030:
    return static_cast<std::uint32_t>(dot_);
  case 0x034:
    return (field_ ? 0x800U : 0U) | static_cast<std::uint32_t>(line_);
  case 0x038:
    return seed_;
  case 0x040:
  case 0x044:
    return pending_[0];
  case 0x048:
  case 0x04C:
    return wanted_[0] | kSecondWord;
  case 0x060:
  case 0x064:
    return pending_[1];
  case 0x068:
  case 0x06C:
    return wanted_[1];
  case 0x080:
    return h_delay_;
  case 0x084:
    return outputs_;
  case 0x088:
    return output_control_;
  case 0x200:
  case 0x204:
    return static_cast<std::uint32_t>(timer_control_ & 0xFFFFFFFF);
  case 0x208:
  case 0x20C:
    return static_cast<std::uint32_t>(timer_control_ >> 32);
  case 0x220:
    return slack_;
  case 0x304:
  case 0x308:
    return enabled_;
  case 0x400:
  case 0x404:
    return expansion_;
  case 0x40C:
    return transfer_count_;
  case 0x410:
    return new_discs_[0];
  case 0x414:
    return new_discs_[1];
  case 0x17D0:
    return dspp.semaphore();
  case 0x17F0:
    return dspp.noise();
  default:
    return 0;
  }
}

void Clio::write_status(std::uint32_t value, std::uint32_t mask) {
  constexpr std::uint32_t kReset = 0x10;
  constexpr std::uint32_t kClearDisc = 0x20;
  if ((value & mask & kReset) != 0) {
    status_ = 0x40;
    for (std::uint32_t& disc : new_discs_) {
      disc = (disc & kInUse) != 0 ? (disc & 0xFF) | kBeforeReset : 0;
    }
    pending_[1] &= ~kDiscInterrupt;
    update_interrupt();
    reset_ = true;
  } else if ((value & mask & kClearDisc) != 0) {
    for (std::uint32_t& disc : new_discs_) {
      disc &= ~kInUse;
    }
    pending_[1] &= ~kDiscInterrupt;
    update_interrupt();
  } else {
    combine(status_, value, mask);
  }
}

void Clio::write(std::uint32_t offset, std::uint32_t value, std::uint32_t mask) {
  offset &= 0x3FFC;
  if (offset >= 0x17D0) {
    write_sound(offset, value, mask);
    return;
  }
  if (offset >= 0x500) {
    if (offset < 0x600)
      write_bus(offset, value, mask);
    return;
  }
  if (offset >= 0x100 && offset < 0x180) {
    const std::uint32_t which = (offset - 0x100) / 8;
    std::uint16_t& number = (offset & 4) != 0 ? reloads_[which] : counts_[which];
    number = static_cast<std::uint16_t>((number & ~mask) | (value & mask));
    return;
  }
  const std::uint32_t bits = value & mask;
  switch (offset) {
  case 0x004:
    combine(system_, value, mask);
    break;
  case 0x008:
    combine(first_line_, value, mask);
    break;
  case 0x00C:
    combine(second_line_, value, mask);
    break;
  case 0x020:
    combine(audio_in_, value, mask);
    break;
  case 0x024:
    combine(audio_out_, value, mask);
    break;
  case 0x028:
    write_status(value, mask);
    break;
  case 0x038:
    combine(seed_, value, mask);
    seed_ &= 0x0FFF0FFF;
    break;
  case 0x040:
    raise(bits);
    break;
  case 0x044:
    pending_[0] &= ~bits;
    update_interrupt();
    break;
  case 0x048:
    wanted_[0] |= bits;
    update_interrupt();
    break;
  case 0x04C:
    wanted_[0] &= ~bits;
    update_interrupt();
    break;
  case 0x050:
    mode_ |= bits;
    break;
  case 0x054:
    mode_ &= ~bits;
    break;
  case 0x058:
    combine(bad_bits_, value, mask);
    break;
  case 0x060:
    raise(0, bits);
    break;
  case 0x064:
    pending_[1] &= ~bits;
    update_interrupt();
    break;
  case 0x068:
    wanted_[1] |= bits;
    update_interrupt();
    break;
  case 0x06C:
    wanted_[1] &= ~bits;
    update_interrupt();
    break;
  case 0x080:
    combine(h_delay_, value, mask);
    break;
  case 0x084:
    combine(outputs_, value, mask);
    outputs_ &= 0xFF;
    break;
  case 0x088:
    combine(output_control_, value, mask);
    break;
  case 0x200:
    timer_control_ |= bits;
    break;
  case 0x204:
    timer_control_ &= ~std::uint64_t{bits};
    break;
  case 0x208:
    timer_control_ |= std::uint64_t{bits} << 32;
    break;
  case 0x20C:
    timer_control_ &= ~(std::uint64_t{bits} << 32);
    break;
  case 0x220:
    combine(slack_, value, mask);
    slack_ &= 0x7FF;
    period_changed_ = true;
    break;
  case 0x300:
    dspp.clear_queues(bits);
    break;
  case 0x304:
  case 0x308: {
    const bool was = transferring();
    if (offset == 0x304) {
      enabled_ |= bits;
      dspp.enable(bits & kSoundChannels);
    } else {
      enabled_ &= ~bits;
      dspp.disable(bits & kSoundChannels);
    }
    if (transferring() && !was)
      expansion_ = (expansion_ & ~kProcessorHasBus) | kTransferHasBus;
    if (!transferring() && was)
      expansion_ |= kProcessorHasBus;
    break;
  }
  case 0x400:
  case 0x404: {
    const bool was = transferring();
    if (offset == 0x400) {
      expansion_ |= bits & kExpansionBits;
    } else {
      expansion_ &= ~(bits & kExpansionBits);
    }
    if (transferring() && !was)
      expansion_ = (expansion_ & ~kProcessorHasBus) | kTransferHasBus;
    if (!transferring() && was)
      expansion_ |= kProcessorHasBus;
    break;
  }
  case 0x408:
    combine(bus_type_, value, mask);
    break;
  case 0x40C:
    combine(transfer_count_, value, mask);
    break;
  default:
    break;
  }
}

void Clio::write_sound(std::uint32_t offset, std::uint32_t value, std::uint32_t mask) {
  const auto high = static_cast<std::uint16_t>(value >> 16);
  const auto low = static_cast<std::uint16_t>(value & 0xFFFF);
  const bool has_high = (mask >> 16) != 0;
  const bool has_low = (mask & 0xFFFF) != 0;
  if (offset >= 0x3400) {
    if (offset < 0x3800 && has_low)
      dspp.write_input((offset - 0x3400) / 4, low);
  } else if (offset >= 0x3000) {
    const std::uint32_t index = (offset - 0x3000) / 2;
    if (offset < 0x3200 && has_high)
      dspp.write_input(index, high);
    if (offset < 0x3200 && has_low)
      dspp.write_input(index + 1, low);
  } else if (offset >= 0x2000) {
    if (has_low)
      dspp.write_program((offset - 0x2000) / 4, low);
  } else if (offset >= 0x1800) {
    const std::uint32_t index = (offset - 0x1800) / 2;
    if (has_high)
      dspp.write_program(index, high);
    if (has_low)
      dspp.write_program(index + 1, low);
  } else {
    switch (offset) {
    case 0x17D0:
      dspp.write_semaphore(low);
      break;
    case 0x17D4:
      if (has_high)
        dspp.acknowledge_semaphore();
      break;
    case 0x17E4:
      dspp.restart_frame(false);
      break;
    case 0x17E8:
      dspp.restart_frame(true);
      break;
    case 0x17FC:
      dspp.write_control(value);
      break;
    default:
      break;
    }
  }
}

void Clio::sync_state(emu::StateArchive& archive) {
  dspp.sync_state(archive);
  drive.sync_state(archive);
  archive.section("clio", 1, [&] {
    archive.sync("system", system_);
    archive.sync("first_line", first_line_);
    archive.sync("second_line", second_line_);
    archive.sync("audio_in", audio_in_);
    archive.sync("audio_out", audio_out_);
    archive.sync("status", status_);
    archive.sync("seed", seed_);
    archive.sync("h_delay", h_delay_);
    archive.sync("outputs", outputs_);
    archive.sync("output_control", output_control_);
    archive.sync_array("pending", std::span(pending_));
    archive.sync_array("wanted", std::span(wanted_));
    archive.sync("mode", mode_);
    archive.sync("bad_bits", bad_bits_);
    archive.sync_array("counts", std::span(counts_));
    archive.sync_array("reloads", std::span(reloads_));
    archive.sync("timer_control", timer_control_);
    archive.sync("slack", slack_);
    archive.sync("enabled", enabled_);
    archive.sync("expansion", expansion_);
    archive.sync("bus_type", bus_type_);
    archive.sync("transfer_count", transfer_count_);
    archive.sync_array("new_discs", std::span(new_discs_));
    archive.sync("unit", unit_);
    archive.sync("drive_poll", drive_poll_);
    archive.sync("other_poll", other_poll_);
    archive.sync("had_status", had_status_);
    archive.sync("had_data", had_data_);
    archive.sync("line", line_);
    archive.sync("field", field_);
  });
  if (archive.is_reading())
    update_interrupt();
}

} // namespace vitrine::cores::threedo
