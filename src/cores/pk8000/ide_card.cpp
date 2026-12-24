// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/pk8000/ide_card.h"

#include "common/hash.h"

#include <span>
#include <stdexcept>
#include <utility>

namespace vitrine::cores::pk8000 {
namespace {

constexpr std::uint8_t kRegister = 0x07;
constexpr std::uint8_t kSelects = 0x18;
constexpr std::uint8_t kCommandBlock = 0x08;
constexpr std::uint8_t kControlBlock = 0x10;
constexpr std::uint8_t kWrite = 0x20;
constexpr std::uint8_t kRead = 0x40;
constexpr std::uint8_t kReset = 0x80;

} // namespace

std::size_t IdeCard::add(std::vector<std::uint8_t> image, std::string name) {
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  std::string error;
  auto opened = devices::AtaImage::open(std::move(image), &error);
  if (!opened) {
    throw std::runtime_error("Not a hard disk's image: " + error);
  }
  return enqueue(std::move(name), hash, std::make_shared<devices::AtaImage>(std::move(*opened)));
}

std::optional<emu::MediaBay::Written> IdeCard::written(std::size_t index) const {
  if (index >= queue_.entries().size() || queue_.entries()[index].value->written_sectors() == 0) {
    return std::nullopt;
  }
  const auto& entry = queue_.entries()[index];
  const std::size_t dot = entry.name.rfind('.');
  emu::MediaBay::Written written;
  written.image = entry.value->contents();
  written.extension = dot == std::string::npos ? "img" : entry.name.substr(dot + 1);
  return written;
}

void IdeCard::changed(bool /*restored*/) {
  const auto* entry = queue_.current_entry();
  drive_.attach(entry != nullptr ? entry->value.get() : nullptr);
}

void IdeCard::reset() {
  ppi_.reset();
  drive_.reset();
  control_ = 0;
  data_ = 0;
}

std::uint8_t IdeCard::read(int reg) { return static_cast<std::uint8_t>(ppi_.read(reg)); }

void IdeCard::write(int reg, std::uint8_t value) {
  ppi_.write(reg, value);
  // A control word clears the lines too, with no word from the port.
  control(ppi_.dir_a_input() ? std::uint8_t{0} : static_cast<std::uint8_t>(ppi_.port_a_bus()));
}

void IdeCard::control(std::uint8_t lines) {
  const auto risen = static_cast<std::uint8_t>(lines & ~control_);
  control_ = lines;
  if ((risen & kReset) != 0) {
    drive_.reset();
  }
  const int selects = lines & kSelects;
  if (selects != kCommandBlock && selects != kControlBlock) {
    return;
  }
  const auto block = selects == kCommandBlock ? devices::AtaDevice::Block::Command : devices::AtaDevice::Block::Control;
  const int reg = lines & kRegister;
  if ((risen & kWrite) != 0) {
    drive_.write(block, reg, static_cast<std::uint16_t>((ppi_.port_b_latch() << 8) | ppi_.port_c_latch()));
  }
  if ((risen & kRead) != 0) {
    data_ = drive_.read(block, reg);
  }
}

void IdeCard::sync_state(emu::StateArchive& archive) {
  archive.section("slot_" + slot_.id, 1, [&] {
    sync_queue(archive);
    for (auto& entry : queue_.entries()) {
      entry.value->sync_state(archive);
    }
    ppi_.sync_state(archive);
    drive_.sync_state(archive);
    archive.sync("control", control_);
    archive.sync("data", data_);
  });
}

} // namespace vitrine::cores::pk8000
