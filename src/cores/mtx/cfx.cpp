// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/mtx/cfx.h"

#include <stdexcept>

namespace vitrine::cores::mtx {

void Cfx::reset() {
  a_ = b_ = c_ = 0;
  mode_ = 0x9B;
  ata_.reset();
}

void Cfx::insert(std::vector<std::uint8_t> image, std::string name, std::uint64_t hash) {
  std::string error;
  auto img = devices::AtaImage::open(std::move(image), &error);
  if (!img) {
    throw std::runtime_error("Not a CompactFlash image: " + error);
  }
  image_ = std::make_unique<devices::AtaImage>(std::move(*img));
  name_ = std::move(name);
  hash_ = hash;
  ata_.attach(image_.get());
}

void Cfx::eject() {
  ata_.attach(nullptr);
  image_.reset();
  name_.clear();
  hash_ = 0;
}

void Cfx::control(std::uint8_t c) {
  const auto before = c_;
  c_ = c;
  if ((c & 0x80) != 0) {
    ata_.reset();
  }
  const int reg = c & 7;
  const int select = (c >> 3) & 3;  // 1: CS0 (the command block), 2: CS1 (the control block)
  if (select != 1 && select != 2) {
    return;
  }
  const auto block = select == 1 ? devices::AtaDevice::Block::Command : devices::AtaDevice::Block::Control;
  if ((c & 0x20) != 0 && (before & 0x20) == 0) {
    ata_.write(block, reg, static_cast<std::uint16_t>((b_ << 8) | a_));
  }
  if ((c & 0x40) != 0 && (before & 0x40) == 0) {
    const auto word = ata_.read(block, reg);
    a_ = static_cast<std::uint8_t>(word);
    b_ = static_cast<std::uint8_t>(word >> 8);
  }
}

bool Cfx::read(int port, std::uint8_t& value) {
  switch (port) {
  case 0x6C: value = a_; return true;
  case 0x6D: value = b_; return true;
  case 0x6E: value = c_; return true;
  case 0x6F: value = mode_; return true;
  default: return false;
  }
}

bool Cfx::write(int port, std::uint8_t value) {
  switch (port) {
  case 0x6C: a_ = value; return true;
  case 0x6D: b_ = value; return true;
  case 0x6E: control(value); return true;
  case 0x6F:
    if ((value & 0x80) != 0) {
      mode_ = value;  // (a mode set clears the outputs)
      a_ = b_ = 0;
      control(0);
    } else {
      // bit set/reset of one of port C's lines
      const int bit = (value >> 1) & 7;
      control(static_cast<std::uint8_t>((value & 1) != 0 ? (c_ | (1 << bit)) : (c_ & ~(1 << bit))));
    }
    return true;
  default: return false;
  }
}

void Cfx::sync_state(emu::StateArchive& ar) {
  ar.section("cfx", 1, [&] {
    ar.sync("a", a_);
    ar.sync("b", b_);
    ar.sync("c", c_);
    ar.sync("mode", mode_);
    std::uint64_t hash = hash_;
    ar.sync("image", hash);
    if (ar.is_reading() && hash != hash_) {
      throw emu::StateError("this state has a different CompactFlash card in the CFX");
    }
    if (image_) {
      image_->sync_state(ar);
    }
    ata_.sync_state(ar);
  });
}

} // namespace vitrine::cores::mtx
