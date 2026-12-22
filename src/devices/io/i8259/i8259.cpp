// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/i8259/i8259.h"

namespace vitrine::devices {

namespace {

constexpr std::uint8_t bit(int level) {
  return static_cast<std::uint8_t>(1U << level);
}

} // namespace

void I8259::reset() {
  const std::uint8_t lines = lines_;
  *this = I8259(master_);
  lines_ = lines;
}

std::uint8_t I8259::requests() const {
  // In edge mode a request that goes away before it is acknowledged is forgotten.
  return level_triggered_ ? lines_ : static_cast<std::uint8_t>(edges_ & lines_);
}

void I8259::set_request(int line, bool high) {
  if (high) {
    if ((lines_ & bit(line)) == 0) {
      edges_ |= bit(line);
    }
    lines_ |= bit(line);
  } else {
    lines_ &= static_cast<std::uint8_t>(~bit(line));
    edges_ &= static_cast<std::uint8_t>(~bit(line));
  }
}

int I8259::highest_in_service(std::uint8_t levels) const {
  for (int rank = 0; rank < 8; ++rank) {
    const int level = (lowest_ + 1 + rank) & 7;
    if ((levels & bit(level)) != 0) {
      return level;
    }
  }
  return -1;
}

// The request that INT is raised for, or -1.
int I8259::highest_request() const {
  const auto waiting = static_cast<std::uint8_t>(requests() & ~mask_);
  const int level = highest_in_service(waiting);
  if (level < 0) {
    return -1;
  }
  // In special mask mode a level that is masked while in service holds nothing back.
  const auto blocking = static_cast<std::uint8_t>(special_mask_ ? in_service_ & ~mask_ : in_service_);
  const int serving = highest_in_service(blocking);
  if (serving < 0 || priority(level) < priority(serving)) {
    return level;
  }
  // Special fully nested mode: a slave can interrupt again while an earlier request of its own is in service.
  const bool slave_input = master_ && (cascade_lines_ & bit(level)) != 0;
  if (special_nested_ && slave_input && level == serving) {
    return level;
  }
  return -1;
}

// The first INTA pulse, or a poll: the request goes into service. -1 if it has gone away.
int I8259::resolve() {
  const int level = highest_request();
  if (level >= 0) {
    in_service_ |= bit(level);
    edges_ &= static_cast<std::uint8_t>(~bit(level));
  }
  return level;
}

std::uint8_t I8259::inta() {
  if (acknowledge_pulse_ == 0) {
    const int level = resolve();
    // With no request left the chip answers for IR7 all the same, without putting it in service.
    acknowledged_ = level < 0 ? 7 : level;
    const bool slave_input = master_ && !single_ && (cascade_lines_ & bit(acknowledged_)) != 0;
    cascade_ = slave_input ? acknowledged_ : -1;
  }
  ++acknowledge_pulse_;
  const bool last = acknowledge_pulse_ == (word8086_ ? 2 : 3);
  std::uint8_t value = 0xFF;
  if (word8086_) {
    if (last && cascade_ < 0) {
      value = static_cast<std::uint8_t>((vector_ & 0xF8) | acknowledged_);
    }
  } else if (acknowledge_pulse_ == 1) {
    value = 0xCD; // CALL, always from the master
  } else if (cascade_ < 0) {
    if (acknowledge_pulse_ == 2) {
      value = static_cast<std::uint8_t>(interval4_ ? (vector_low_ & 0xE0) | (acknowledged_ << 2)
                                                   : (vector_low_ & 0xC0) | (acknowledged_ << 3));
    } else {
      value = vector_;
    }
  }
  if (last) {
    acknowledge_pulse_ = 0;
    if (automatic_end_ && (in_service_ & bit(acknowledged_)) != 0) {
      end_of_interrupt(acknowledged_, rotate_automatic_);
    }
  }
  return value;
}

void I8259::end_of_interrupt(int level, bool rotate) {
  if (level < 0) {
    return;
  }
  in_service_ &= static_cast<std::uint8_t>(~bit(level));
  if (rotate) {
    lowest_ = level;
  }
}

void I8259::write_command(std::uint8_t value) {
  if ((value & 0x08) != 0) { // OCW3
    if ((value & 0x40) != 0) {
      special_mask_ = (value & 0x20) != 0;
    }
    if ((value & 0x04) != 0) {
      polling_ = true;
    } else if ((value & 0x02) != 0) {
      read_in_service_ = (value & 0x01) != 0;
    }
    return;
  }
  const int level = value & 7; // OCW2
  // A non-specific EOI doesn't see levels masked in special mask mode.
  const auto visible = static_cast<std::uint8_t>(special_mask_ ? in_service_ & ~mask_ : in_service_);
  switch (value >> 5) {
  case 0: rotate_automatic_ = false; break;
  case 1: end_of_interrupt(highest_in_service(visible), false); break;
  case 2: break;
  case 3: end_of_interrupt(level, false); break;
  case 4: rotate_automatic_ = true; break;
  case 5: end_of_interrupt(highest_in_service(visible), true); break;
  case 6: lowest_ = level; break;
  default: end_of_interrupt(level, true); break;
  }
}

void I8259::write(int a0, std::uint8_t value) {
  if (a0 == 0) {
    if ((value & 0x10) == 0) {
      write_command(value);
      return;
    }
    // ICW1 starts the initialisation again. An input must fall and rise once more to be seen.
    single_ = (value & 0x02) != 0;
    interval4_ = (value & 0x04) != 0;
    level_triggered_ = (value & 0x08) != 0;
    needs_word4_ = (value & 0x01) != 0;
    vector_low_ = value;
    expected_word_ = 2;
    edges_ = 0;
    in_service_ = 0;
    mask_ = 0;
    lowest_ = 7;
    cascade_lines_ = master_ ? 0 : 7;
    special_mask_ = false;
    read_in_service_ = false;
    polling_ = false;
    rotate_automatic_ = false;
    acknowledge_pulse_ = 0;
    cascade_ = -1;
    word8086_ = false;
    automatic_end_ = false;
    special_nested_ = false;
    return;
  }
  switch (expected_word_) {
  case 2:
    vector_ = value;
    expected_word_ = !single_ ? 3 : needs_word4_ ? 4 : 0;
    break;
  case 3:
    cascade_lines_ = master_ ? value : static_cast<std::uint8_t>(value & 7);
    expected_word_ = needs_word4_ ? 4 : 0;
    break;
  case 4:
    word8086_ = (value & 0x01) != 0;
    automatic_end_ = (value & 0x02) != 0;
    special_nested_ = (value & 0x10) != 0;
    expected_word_ = 0;
    break;
  default: mask_ = value; break;
  }
}

std::uint8_t I8259::read(int a0) {
  if (polling_) {
    polling_ = false;
    const int level = resolve();
    if (level < 0) {
      return 0x07;
    }
    if (automatic_end_) {
      end_of_interrupt(level, rotate_automatic_);
    }
    return static_cast<std::uint8_t>(0x80 | level);
  }
  if (a0 != 0) {
    return mask_;
  }
  return read_in_service_ ? in_service_ : requests();
}

void I8259::sync_state(emu::StateArchive& archive) {
  archive.section("I8259", 1, [&] {
    archive.sync("lines", lines_);
    archive.sync("edges", edges_);
    archive.sync("in_service", in_service_);
    archive.sync("mask", mask_);
    archive.sync("vector", vector_);
    archive.sync("vector_low", vector_low_);
    archive.sync("cascade_lines", cascade_lines_);
    archive.sync("lowest", lowest_);
    archive.sync("expected_word", expected_word_);
    archive.sync("needs_word4", needs_word4_);
    archive.sync("single", single_);
    archive.sync("level_triggered", level_triggered_);
    archive.sync("interval4", interval4_);
    archive.sync("word8086", word8086_);
    archive.sync("automatic_end", automatic_end_);
    archive.sync("rotate_automatic", rotate_automatic_);
    archive.sync("special_nested", special_nested_);
    archive.sync("special_mask", special_mask_);
    archive.sync("read_in_service", read_in_service_);
    archive.sync("polling", polling_);
    archive.sync("acknowledge_pulse", acknowledge_pulse_);
    archive.sync("acknowledged", acknowledged_);
    archive.sync("cascade", cascade_);
  });
}

} // namespace vitrine::devices
