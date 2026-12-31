// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2003-2026 Ciaran Anscomb
// Derived from: XRoar @ 0b5fe36a src/mc6821.c (XRoar, a Dragon/Tandy CoCo emulator, GPL-3.0-or-later)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later.

#include "devices/io/mc6821/pia6821.h"

#include <algorithm>

#include "common/least.h"

namespace vitrine::devices {

void Pia6821::reset() {
  for (Side* s : {&a, &b}) {
    s->control = s->direction = s->output = 0;
    s->cx1 = false;
    s->cx2 = false;
    s->irq = false;
    s->irq1_received = s->irq2_received = 0;
    s->cx2_out_sink = true;
    s->irq_at = s->strobe_at = s->restore_at = kNever;
  }
  b.cx2_out_source = false;
  update_a();
  update_b();
  recompute_next();
}

void Pia6821::recompute_next() {
  next_ = least(a.irq_at, a.strobe_at, a.restore_at, b.irq_at, b.strobe_at, b.restore_at);
}

void Pia6821::set_cx1(Side& side, bool level, std::int64_t now) {
  if (level == side.cx1) {
    return;
  }
  side.cx1 = level;
  const bool active_high = (side.control & 0x02) != 0;
  if (active_high != level) {
    return;
  }
  if ((side.control & 0x38) == 0x28) {
    // read/write strobe with Cx1 restore
    side.cx2_out_source = side.cx2_out_sink = true;
  }
  side.irq1_received = 0x80;
  if (irq1_enabled(side)) {
    // the data sheet's figure 13, tRS3 = 1 us
    if (side.irq_at == kNever) {
      side.irq_at = now + irq_delay;
      recompute_next();
    }
  } else {
    side.irq = (side.control & 0x40) != 0;
  }
}

void Pia6821::update_cx2(Side& s, bool level, std::int64_t now) {
  if ((s.control & 0x20) != 0) {  // Cx2 is an output
    s.irq2_received = 0;
    return;
  }
  if (level == s.cx2) {
    return;
  }
  s.cx2 = level;
  const bool active_high = (s.control & 0x10) != 0;
  if (active_high == level) {
    s.irq2_received = 0x40;
    if ((s.control & 0x08) != 0) {
      if (s.irq_at == kNever) {
        s.irq_at = now + irq_delay;
        recompute_next();
      }
    } else {
      s.irq = (s.control & 0x80) != 0;
    }
  }
}

std::uint8_t Pia6821::peek(int reg) const {
  switch (reg & 3) {
  case 0: return (a.control & 0x04) == 0 ? a.direction : static_cast<std::uint8_t>(a.out_sink & a.in_sink);
  case 1: return static_cast<std::uint8_t>(a.control | a.irq1_received | a.irq2_received);
  case 2:
    return (b.control & 0x04) == 0 ? b.direction
                                   : static_cast<std::uint8_t>((b.output & b.direction) | (value_b() & ~b.direction));
  default: return static_cast<std::uint8_t>(b.control | b.irq1_received | b.irq2_received);
  }
}

std::uint8_t Pia6821::read(int reg, std::int64_t now) {
  switch (reg & 3) {
  case 0:
    if ((a.control & 0x04) == 0) {
      return a.direction;
    }
    a.irq1_received = a.irq2_received = 0;
    a.irq = false;
    if ((a.control & 0x30) == 0x20) {
      // read strobe
      a.strobe_at = now + read_strobe_delay;
      a.restore_at = (a.control & 0x08) == 0 ? kNever : now + read_restore_delay;  // Cx1 or E restore
      recompute_next();
    }
    return static_cast<std::uint8_t>(a.out_sink & a.in_sink);
  case 1: return static_cast<std::uint8_t>(a.control | a.irq1_received | a.irq2_received);
  case 2:
    if ((b.control & 0x04) == 0) {
      return b.direction;
    }
    b.irq1_received = b.irq2_received = 0;
    b.irq = false;
    return static_cast<std::uint8_t>((b.output & b.direction) | (value_b() & ~b.direction));
  default: return static_cast<std::uint8_t>(b.control | b.irq1_received | b.irq2_received);
  }
}

void Pia6821::write_cr(Side& s, std::uint8_t d) {
  s.control = static_cast<std::uint8_t>(d & 0x3F);
  if ((d & 0x20) != 0) {
    s.irq2_received = 0;
  }
  if (irq1_enabled(s)) {
    s.irq = s.irq || s.irq1_received != 0;
  } else if (irq2_enabled(s)) {
    s.irq = s.irq || s.irq2_received != 0;
  } else {
    s.irq = false;
  }
}

void Pia6821::write(int reg, std::uint8_t d, std::int64_t now) {
  switch (reg & 3) {
  case 0:
    if ((a.control & 0x04) == 0) {
      a.direction = d;
    } else {
      a.output = d;
    }
    update_a();
    break;
  case 1:
    write_cr(a, d);
    if ((d & 0x20) != 0) {
      a.cx2_out_sink = (d & 0x10) != 0 ? (d & 0x08) != 0 : true;  // set/reset, or a strobe's rest
    } else {
      a.cx2_out_sink = true;  // an input
      update_ca2(now);
    }
    break;
  case 2:
    if ((b.control & 0x04) == 0) {
      b.direction = d;
    } else {
      b.output = d;
      if ((b.control & 0x30) == 0x20) {
        // write strobe
        b.strobe_at = now + write_strobe_delay;
        b.restore_at = (b.control & 0x08) == 0 ? kNever : now + write_restore_delay;
        recompute_next();
      }
    }
    update_b();
    break;
  default:
    write_cr(b, d);
    if ((d & 0x20) != 0) {
      if ((d & 0x10) != 0) {
        b.cx2_out_source = b.cx2_out_sink = (d & 0x08) != 0;
      } else {
        b.cx2_out_source = b.cx2_out_sink = true;
      }
    } else {
      b.cx2_out_source = false;
      b.cx2_out_sink = true;
      update_cb2(now);
    }
    break;
  }
}

void Pia6821::take_events(std::int64_t now) {
  while (next_ <= now) {
    // the earliest due: a's before b's, the IRQ, the strobe, then the restore at the same time
    std::int64_t* slot = nullptr;
    Side* side = nullptr;
    int kind = 0;
    for (Side* s : {&a, &b}) {
      if (s->irq_at == next_) { slot = &s->irq_at; side = s; kind = 0; break; }
      if (s->strobe_at == next_) { slot = &s->strobe_at; side = s; kind = 1; break; }
      if (s->restore_at == next_) { slot = &s->restore_at; side = s; kind = 2; break; }
    }
    if (slot == nullptr) {
      recompute_next();
      continue;
    }
    *slot = kNever;
    switch (kind) {
    case 0:
      // Each source is gated with its own enable; the delayed IRQ is inhibited only if both are disabled (Ian
      // Wellock's finding, in XRoar).
      side->irq = irq1_enabled(*side) || irq2_enabled(*side);
      break;
    case 1: side->cx2_out_source = side->cx2_out_sink = false; break;
    default: side->cx2_out_source = side->cx2_out_sink = true; break;
    }
    recompute_next();
  }
}

void Pia6821::sync_state(emu::StateArchive& ar) {
  ar.section("Pia6821", 1, [&] {
    for (Side* s : {&a, &b}) {
      ar.sync("control", s->control);
      ar.sync("direction", s->direction);
      ar.sync("output", s->output);
      ar.sync("cx1", s->cx1);
      ar.sync("cx2", s->cx2);
      ar.sync("irq1", s->irq1_received);
      ar.sync("irq2", s->irq2_received);
      ar.sync("irq", s->irq);
      ar.sync("out_source", s->out_source);
      ar.sync("out_sink", s->out_sink);
      ar.sync("in_source", s->in_source);
      ar.sync("in_sink", s->in_sink);
      ar.sync("cx2_out_source", s->cx2_out_source);
      ar.sync("cx2_out_sink", s->cx2_out_sink);
      ar.sync("cx2_in_source", s->cx2_in_source);
      ar.sync("cx2_in_sink", s->cx2_in_sink);
      ar.sync("irq_at", s->irq_at);
      ar.sync("strobe_at", s->strobe_at);
      ar.sync("restore_at", s->restore_at);
    }
    if (ar.is_reading()) {
      recompute_next();
    }
  });
}

} // namespace vitrine::devices
