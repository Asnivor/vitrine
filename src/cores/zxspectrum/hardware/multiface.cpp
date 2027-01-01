// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2005, 2007-2017 Gergely Szasz
// Copyright (C) 2017-2021 Fredrick Meunier
// Copyright (C) 2026 Vitrine contributors
// Derived from: Fuse @ be08653c4b
//               peripherals/multiface.c (the Multiface One, 128 and 3: paging, ports and the red button),
// GPL-2.0-or-later

#include "cores/zxspectrum/hardware/multiface.h"

#include <algorithm>
#include <span>

namespace vitrine::cores::zx {

Multiface::Multiface(Kind kind, std::vector<std::uint8_t> rom, bool switch_on) : kind_(kind), switch_on_(switch_on) {
  std::copy_n(rom.begin(), std::min(rom.size(), kSize), rom_.begin());
  reset();
}

void Multiface::reset() {
  paged_ = false;
  activated_ = false;
  armed_ = true;
  visible_ = kind_ == Kind::One ? switch_on_ : false;
  xffd_.fill(0);
}

void Multiface::page_in() {
  if (kind_ == Kind::One && !switch_on_) {
    return;
  }
  paged_ = true;
  if (kind_ != Kind::One) {
    visible_ = true;
  }
}

bool Multiface::read_port(std::uint16_t port, std::uint8_t last_7ffd, std::uint8_t& value) {
  const auto low = port & 0x72;
  if (low != (kind_ == Kind::One ? 0x12 : 0x32)) {
    return false;
  }
  const bool a7 = (port & 0x80) != 0;
  value = 0xFF;
  switch (kind_) {
  case Kind::One:
    if (!a7) {
      paged_ = false;
    } else if (visible_ && switch_on_) {
      paged_ = true;
    }
    break;
  case Kind::M128:
    if (!a7) {
      paged_ = false;
    } else if (visible_) {
      page_in();
      value = (last_7ffd & 0x08) != 0 ? 0xFF : 0x7F;
    }
    break;
  case Kind::M3:
    if (a7) {
      paged_ = false;
    } else if (visible_) {
      page_in();
    }
    if (visible_) {
      value = static_cast<std::uint8_t>(xffd_[static_cast<std::size_t>((port & 0x6000) >> 13)] | 0xF0);
    }
    break;
  }
  return true;
}

void Multiface::write_port(std::uint16_t port, std::uint8_t value) {
  if (kind_ == Kind::M3 && (port & 0x90FF) == 0x10FD) {
    xffd_[static_cast<std::size_t>((port & 0x6000) >> 13)] = static_cast<std::uint8_t>(value & 0x0F);
  }
  if ((port & 0x72) != (kind_ == Kind::One ? 0x12 : 0x32)) {
    return;
  }
  if (kind_ != Kind::One && paged_) {
    visible_ = (port & 0x80) != 0;
  }
  armed_ = true;
}

// A press pulls the NMI if the button is armed (and, on the One, its switch is on: Fuse disables the NMI with it, as
// the interface is unusable switched off); it is then spent until an OUT to the port arms it again.
void Multiface::set_button(bool pressed) {
  if (pressed && !button_ && armed_ && (kind_ != Kind::One || (switch_on_ && visible_))) {
    armed_ = false;
    activated_ = true;
    nmi_ = true;
  }
  if (!pressed) {
    nmi_ = false;
  }
  button_ = pressed;
}

void Multiface::restore(std::span<const std::uint8_t> ram, bool paged, bool hidden, bool armed,
                        std::uint8_t port_7ffd, std::uint8_t port_1ffd) {
  std::copy_n(ram.begin(), std::min(ram.size(), kSize), ram_.begin());
  paged_ = kind_ == Kind::One ? (switch_on_ && paged) : paged;
  visible_ = kind_ == Kind::One ? switch_on_ : !hidden;
  armed_ = armed;
  activated_ = false;
  nmi_ = false;
  xffd_.fill(0);
  xffd_[0] = static_cast<std::uint8_t>(port_1ffd & 0x0F);
  xffd_[3] = static_cast<std::uint8_t>(port_7ffd & 0x0F);
}

void Multiface::sync_state(emu::StateArchive& ar) {
  ar.section("Multiface", 1, [&] {
    ar.sync_array("ram", std::span(ram_));
    ar.sync("paged", paged_);
    ar.sync("activated", activated_);
    ar.sync("armed", armed_);
    ar.sync("visible", visible_);
    ar.sync("button", button_);
    ar.sync("nmi", nmi_);
    ar.sync_array("xffd", std::span(xffd_));
  });
}

} // namespace vitrine::cores::zx
