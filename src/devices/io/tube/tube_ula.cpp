// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: b2 by Tom Seddon (github.com/tom-seddon/b2) @ 2cd8e53a8a, src/beeb/src/tube.cpp, GPL-3.0

#include "devices/io/tube/tube_ula.h"

namespace vitrine::devices {

// a 1-byte FIFO read or written
void TubeUla::latch_read(Side& self, Side& other) {
  if (self.available) {
    self.available = false;
    other.not_full = true;
  }
}

void TubeUla::latch_write(Side& self, Side& other) {
  self.not_full = false;
  other.available = true;
}

void TubeUla::reset() {
  h1_ = p1_ = Side{};
  p2h1_w_ = p2h1_r_ = p2h1_n_ = 0;
  h2_ = p2_ = Side{};
  // FIFO 3 comes out of reset with a byte for the host (the last one across), and room for none more
  h3_.not_full = true;
  h3_.available = true;
  p3_.not_full = false;
  p3_.available = false;
  if (p2h3_n_ == 0) {
    p2h3_[0] = last_p2h_;
  }
  p2h3_n_ = 1;
  h2p3_n_ = 0;
  pnmi_ = false;
  h4_ = p4_ = Side{};
  update_pnmi();
  update_pirq();
  update_hirq();
}

// ---- the control register ----

std::uint8_t TubeUla::host_read(int reg) {
  switch (reg & 7) {
  case 0: return static_cast<std::uint8_t>(h1_.value() | (status_ & 0x3F));
  case 1: {
    std::uint8_t v = last_p2h_;
    if (p2h1_n_ > 0) {
      v = p2h1_[p2h1_r_];
      p2h1_r_ = static_cast<std::uint8_t>((p2h1_r_ + 1) % kFifo1Size);
      --p2h1_n_;
      p1_.not_full = true;
      if (p2h1_n_ == 0) {
        h1_.available = false;
      }
    }
    return v;
  }
  case 2: return h2_.value();
  case 3: latch_read(h2_, p2_); return p2h2_;
  case 4: return h3_.value();
  case 5: {
    const auto v = read3(h3_, p3_, p2h3_, p2h3_n_, last_p2h_);
    if (p2h3_n_ == 0) {
      pnmi_ = true;
      update_pnmi();
    }
    return v;
  }
  case 6: return h4_.value();
  default:
    latch_read(h4_, p4_);
    update_hirq();
    return p2h4_;
  }
}

std::uint8_t TubeUla::host_peek(int reg) const {
  switch (reg & 7) {
  case 0: return static_cast<std::uint8_t>(h1_.value() | (status_ & 0x3F));
  case 1: return p2h1_n_ > 0 ? p2h1_[p2h1_r_] : last_p2h_;
  case 2: return h2_.value();
  case 3: return p2h2_;
  case 4: return h3_.value();
  case 5: return p2h3_n_ > 0 ? p2h3_[0] : last_p2h_;
  case 6: return h4_.value();
  default: return p2h4_;
  }
}

void TubeUla::host_write(int reg, std::uint8_t value) {
  switch (reg & 7) {
  case 0:
    if ((value & 0x80) != 0) {
      status_ |= static_cast<std::uint8_t>(value & 0x7F);
    } else {
      status_ &= static_cast<std::uint8_t>(~value);
    }
    update_hirq();
    update_pirq();
    update_pnmi();
    break;
  case 1:
    h2p1_ = value;
    latch_write(h1_, p1_);
    update_pirq();
    break;
  case 3:
    h2p2_ = value;
    latch_write(h2_, p2_);
    break;
  case 5:
    write3(h3_, p3_, h2p3_, h2p3_n_, value);
    if ((status_ & kV) != 0 ? h2p3_n_ == 2 : h2p3_n_ >= 1) {
      pnmi_ = true;
      update_pnmi();
    }
    break;
  case 7:
    h2p4_ = value;
    latch_write(h4_, p4_);
    update_pirq();
    break;
  default: return;  // (the status registers: nothing)
  }
  last_h2p_ = value;
}

std::uint8_t TubeUla::parasite_read(int reg) {
  switch (reg & 7) {
  case 0: return static_cast<std::uint8_t>(p1_.value() | (status_ & 0x3F));
  case 1:
    latch_read(p1_, h1_);
    update_pirq();
    return h2p1_;
  case 2: return p2_.value();
  case 3: latch_read(p2_, h2_); return h2p2_;
  case 4: {
    Side s = p3_;
    s.available = pnmi_;
    return s.value();
  }
  case 5: {
    const auto v = read3(p3_, h3_, h2p3_, h2p3_n_, last_h2p_);
    if (h2p3_n_ == 0) {
      pnmi_ = false;
      update_pnmi();
    }
    return v;
  }
  case 6: return p4_.value();
  default:
    latch_read(p4_, h4_);
    update_pirq();
    return h2p4_;
  }
}

void TubeUla::parasite_write(int reg, std::uint8_t value) {
  switch (reg & 7) {
  case 1:
    if (p2h1_n_ < kFifo1Size) {
      p2h1_[p2h1_w_] = value;
      p2h1_w_ = static_cast<std::uint8_t>((p2h1_w_ + 1) % kFifo1Size);
      if (++p2h1_n_ == kFifo1Size) {
        p1_.not_full = false;
      }
      h1_.available = true;
    }
    break;
  case 3:
    p2h2_ = value;
    latch_write(p2_, h2_);
    break;
  case 5:
    write3(p3_, h3_, p2h3_, p2h3_n_, value);
    if ((status_ & kV) == 0 || p2h3_n_ == 2) {
      pnmi_ = false;
      update_pnmi();
    }
    break;
  case 7:
    p2h4_ = value;
    latch_write(p4_, h4_);
    update_hirq();
    break;
  default: return;
  }
  last_p2h_ = value;
}

// ---- FIFO 3: one byte, or two in V mode ----

std::uint8_t TubeUla::read3(Side& self, Side& other, std::array<std::uint8_t, 2>& fifo, std::uint8_t& n, std::uint8_t dummy) {
  std::uint8_t v = dummy;
  if (n > 0) {
    v = fifo[0];
    fifo[0] = fifo[1];
    --n;
  }
  if (n == 0) {
    self.available = false;
    other.not_full = true;
  }
  update_pnmi();
  return v;
}

void TubeUla::write3(Side& self, Side& other, std::array<std::uint8_t, 2>& fifo, std::uint8_t& n, std::uint8_t value) {
  if (n < 2) {
    fifo[n++] = value;
  }
  if ((status_ & kV) != 0) {
    if (n == 2) {
      self.not_full = false;
      other.available = true;
    }
  } else {
    latch_write(self, other);
  }
  update_pnmi();
}

void TubeUla::sync_state(emu::StateArchive& ar) {
  ar.section("TubeUla", 1, [&] {
    ar.sync("status", status_);
    ar.sync("hirq", hirq_);
    ar.sync("pirq", pirq_);
    ar.sync("pnmi", pnmi_);
    ar.sync("pnmi_out", pnmi_out_);
    for (Side* s : {&h1_, &p1_, &h2_, &p2_, &h3_, &p3_, &h4_, &p4_}) {
      ar.sync("available", s->available);
      ar.sync("not_full", s->not_full);
    }
    ar.sync("h2p1", h2p1_);
    ar.sync_array("p2h1", std::span(p2h1_));
    ar.sync("p2h1_w", p2h1_w_);
    ar.sync("p2h1_r", p2h1_r_);
    ar.sync("p2h1_n", p2h1_n_);
    ar.sync("h2p2", h2p2_);
    ar.sync("p2h2", p2h2_);
    ar.sync_array("p2h3", std::span(p2h3_));
    ar.sync_array("h2p3", std::span(h2p3_));
    ar.sync("p2h3_n", p2h3_n_);
    ar.sync("h2p3_n", h2p3_n_);
    ar.sync("h2p4", h2p4_);
    ar.sync("p2h4", p2h4_);
    ar.sync("last_p2h", last_p2h_);
    ar.sync("last_h2p", last_h2p_);
  });
}

} // namespace vitrine::devices
