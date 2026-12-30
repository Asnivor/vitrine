// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "devices/video/psx_gpu/psx_gpu.h"

#include <algorithm>

namespace vitrine::devices {

PsxGpu::PsxGpu(bool early) : early_(early) {
  gp1(0);
}

void PsxGpu::flush() {
  colour_count_ = 0;
  queued_ = 0;
  used_ = 0;
  busy_ = 0;
  remaining_ = 0;
  downloading_ = false;
  continuation_ = false;
}

void PsxGpu::gp1(std::uint32_t value) {
  const unsigned op = (value >> 24) & 63;
  switch (op) {
  case 0: // Reset leaves VRAM intact.
    flush();
    irq_ = false;
    disabled_ = true;
    dma_ = 0;
    start_ = 0;
    horizontal_ = (0xc00 << 12) | 0x200;
    vertical_ = (0x100 << 10) | 0x10;
    mode_ = 0;
    settings_.fill(0);
    invalidate();
    break;
  case 1:
    flush();
    break;
  case 2:
    irq_ = false;
    break;
  case 3:
    disabled_ = (value & 1) != 0;
    break;
  case 4:
    dma_ = value & 3;
    break;
  case 5:
    start_ = value & 0x7fffe;
    break;
  case 6:
    horizontal_ = value & 0xffffff;
    break;
  case 7:
    vertical_ = value & 0xfffff;
    break;
  case 8:
    mode_ = value & 0x7f;
    break;
  case 9:
    // Changing this gate leaves TBY2 latched until the next draw mode
    // or polygon page write (gpu/gp0-e1 hardware capture).
    high_page_ = !early_ && (value & 1) != 0;
    break;
  default:
    if ((op & 0x30) == 0x10) {
      // GP1(10h) takes a snapshot. A v0 GPU has no version register and
      // mirrors the low three selector bits (psx-spx GPU Detection).
      const unsigned index = value & (early_ ? 7 : 15);
      if (index >= kWindow && index <= kOffset) {
        latch_ = settings_[index];
      } else if (!early_ && index == 7) {
        latch_ = 2;
      } else if (index == 8) {
        latch_ = 0;
      }
    }
    break;
  }
}

unsigned PsxGpu::dot_divisor() const {
  constexpr unsigned kDivisors[] = {10, 8, 5, 4};
  return (mode_ & 64) != 0 ? 7 : kDivisors[mode_ & 3];
}

void PsxGpu::scan(unsigned line, unsigned field) {
  field_ = field & 1;
  odd_ = (mode_ & 0x24) == 0x24 ? field_ : line & 1;
}

std::uint32_t PsxGpu::status() const {
  unsigned status = (settings_[kPage] & 0x7ff) | (settings_[kMask] << 11);
  status |= (settings_[kPage] & 0x800) << 4;
  status |= (mode_ & 32) == 0 || field_ != 0 ? 0x2000u : 0u;
  status |= ((mode_ & 63) << 17) | ((mode_ & 64) << 10);
  status |= disabled_ ? 0x800000u : 0u;
  status |= irq_ ? 0x1000000u : 0u;
  const bool space = queued_ < fifo_.size();
  // GPUSTAT.28 is WFEP, not the FIFO-not-full signal selected by DMA mode 1.
  // A pending VRAM read leaves the write FIFO empty (gpu/mask-bit DrawSync).
  const bool primitive = used_ != 0 && ((command_ >> 5) == kLine || (command_ >> 5) == kPolygon);
  const bool empty = queued_ == 0 && busy_ == 0 && !primitive;
  if ((dma_ == 1 && space) || (dma_ == 2 && empty) || (dma_ == 3 && downloading_)) {
    status |= 1u << 25;
  }
  if (empty && used_ == 0 && remaining_ == 0) {
    status |= 1u << 26;
  }
  if (downloading_) {
    status |= 1u << 27;
  }
  if (empty) {
    status |= 1u << 28;
  }
  return status | (dma_ << 29) | (odd_ << 31);
}

std::uint32_t PsxGpu::pixel(unsigned column, unsigned row) const {
  if (disabled_) {
    return 0xff000000;
  }
  const unsigned y = (start_ >> 10) + row;
  if ((mode_ & 16) != 0) {
    // The 24-bit display shifter spans halfword boundaries.
    const auto byte = [&](unsigned offset) {
      const unsigned part = column * 3 + offset;
      return (vram_[address(start_ + part / 2, y)] >> ((part & 1) * 8)) & 255u;
    };
    return 0xff000000 | (byte(0) << 16) | (byte(1) << 8) | byte(2);
  }
  const auto colour = vram_[address(start_ + column, y)];
  const auto expand = [](unsigned component) {
    component &= 31;
    return (component << 3) | (component >> 2);
  };
  return 0xff000000 | (expand(colour) << 16) | (expand(colour >> 5) << 8) | expand(colour >> 10);
}

void PsxGpu::read_line(unsigned skip, unsigned row, std::span<std::uint32_t> pixels) const {
  if (disabled_ || (mode_ & 16) != 0) {
    for (auto& out : pixels) {
      out = pixel(skip++, row);
    }
    return;
  }
  const unsigned line = address(0, (start_ >> 10) + row);
  for (unsigned column = start_ + skip; auto& out : pixels) {
    const unsigned colour = vram_[line | (column++ & 1023)];
    // Red, green and blue in their bytes, then each one's highest bits below them.
    const unsigned parts = (colour & 31) << 19 | (colour & 0x3e0) << 6 | (colour & 0x7c00) >> 7;
    out = 0xff000000 | parts | (parts >> 5 & 0x070707);
  }
}

bool PsxGpu::gp0(std::uint32_t value) {
  if (queued_ == fifo_.size()) {
    return false;
  }
  fifo_[(head_ + queued_) & 15] = value;
  ++queued_;
  pump();
  return true;
}

void PsxGpu::pump() {
  while (queued_ != 0 && busy_ == 0 && !downloading_) {
    const auto word = fifo_[head_];
    head_ = (head_ + 1) & 15;
    --queued_;
    accept(word);
  }
}

void PsxGpu::advance(unsigned clocks) {
  while (busy_ != 0 && clocks >= busy_) {
    clocks -= busy_;
    busy_ = 0;
    pump();
  }
  busy_ -= std::min(busy_, clocks);
}

unsigned PsxGpu::length() const {
  const unsigned textured = (command_ >> 2) & 1;
  const unsigned gouraud = (command_ >> 4) & 1;
  switch (command_ >> 5) {
  case kMisc:
    return command_ == 2 ? 3 : 1;
  case kPolygon:
    return 1 + (3 + ((command_ >> 3) & 1)) * (1 + textured + gouraud) - gouraud;
  case kLine:
    return 3 + gouraud;
  case kRectangle:
    return 2 + textured + ((command_ & 0x18) == 0 ? 1 : 0);
  case kCopy:
    return 4;
  case kUpload:
  case kDownload:
    return 3;
  default:
    return 1;
  }
}

void PsxGpu::accept(std::uint32_t value) {
  if (remaining_ != 0) {
    store(next_pixel(), value & 0xffff);
    if (remaining_ != 0) {
      store(next_pixel(), value >> 16);
    }
    return;
  }
  if (used_ == 0) {
    command_ = value >> 24;
  } else if (continuation_ && used_ == 2 && (value & 0xf000f000) == 0x50005000) {
    used_ = 0;
    continuation_ = false;
    return;
  }
  packet_[used_++] = value;
  if (used_ == length()) {
    used_ = 0;
    execute();
  }
}

void PsxGpu::execute() {
  switch (command_ >> 5) {
  case kMisc:
    if (command_ == 1) {
      invalidate();
      colour_count_ = 0;
    } else if (command_ == 2) {
      fill();
    } else if (command_ == 0x1f) {
      irq_ = true;
    }
    break;
  case kPolygon:
    polygon();
    break;
  case kLine:
    line();
    if ((command_ & 8) != 0) {
      // Streaming polyline. Retain only the common endpoint and its colour.
      if ((command_ & 16) != 0) {
        packet_[0] = packet_[2];
        packet_[1] = packet_[3];
      } else {
        packet_[1] = packet_[2];
      }
      used_ = 2;
      continuation_ = true;
    }
    break;
  case kRectangle:
    rectangle();
    break;
  case kCopy:
  case kUpload:
  case kDownload:
    transfer();
    break;
  case kEnvironment:
    if (command_ >= 0xe1 && command_ <= 0xe6) {
      constexpr unsigned kMasks[] = {0, 0x3fff, 0xfffff, 0x7ffff, 0x7ffff, 0x3fffff, 3};
      const unsigned index = command_ & 7;
      settings_[index] = packet_[0] & kMasks[index];
      if (index == kPage && !high_page_) {
        settings_[kPage] &= ~0x800u;
      }
    }
    break;
  }
}

void PsxGpu::fill() {
  // Fill rounds outwards in 16-pixel groups and bypasses both mask controls.
  const auto rgb = packet_[0];
  const auto colour = static_cast<std::uint16_t>(((rgb >> 3) & 31) | ((rgb >> 6) & 992) | ((rgb >> 9) & 31744));
  const unsigned x = packet_[1] & 0x3f0;
  const unsigned y = packet_[1] >> 16;
  const unsigned width = ((packet_[2] & 1023) + 15) & ~15u;
  const unsigned height = (packet_[2] >> 16) & 511;
  for (unsigned row = 0; row < height; ++row) {
    if (!writable_line(y + row)) {
      continue;
    }
    for (unsigned col = 0; col < width; ++col) {
      vram_[address(x + col, y + row)] = colour;
    }
  }
  busy_ = 46 + (width / 8 + 9) * height;
}

void PsxGpu::store(unsigned destination, unsigned colour) {
  if ((settings_[kMask] & 2) == 0 || (vram_[destination] & 0x8000) == 0) {
    vram_[destination] = static_cast<std::uint16_t>(colour | ((settings_[kMask] & 1) << 15));
  }
}

void PsxGpu::transfer() {
  const unsigned group = command_ >> 5;
  const bool copy = group == kCopy;
  const auto size = packet_[copy ? 3 : 2];
  width_ = ((size - 1) & 1023) + 1;
  const unsigned height = (((size >> 16) - 1) & 511) + 1;
  origin_ = packet_[copy ? 2 : 1];
  cursor_ = 0;
  remaining_ = width_ * height;
  downloading_ = group == kDownload;
  if (!downloading_) {
    invalidate();
  }
  if (copy) {
    busy_ = remaining_ * 2;
    // Read a group before writing it so a horizontal overlap doesn't smear
    // the first pixel over the entire destination.
    std::array<std::uint16_t, 128> buffer{};
    for (unsigned y = 0; y < height; ++y) {
      for (unsigned x = 0; x < width_; x += 128) {
        const auto count = std::min(128u, width_ - x);
        for (unsigned i = 0; i < count; ++i) {
          buffer[i] = vram_[address(packet_[1] + x + i, (packet_[1] >> 16) + y)];
        }
        for (unsigned i = 0; i < count; ++i) {
          store(next_pixel(), buffer[i]);
        }
      }
    }
  }
}

unsigned PsxGpu::next_pixel() {
  const auto result = address(origin_ + cursor_ % width_, (origin_ >> 16) + cursor_ / width_);
  ++cursor_;
  --remaining_;
  return result;
}

std::uint32_t PsxGpu::read() {
  if (downloading_) {
    latch_ = vram_[next_pixel()];
    if (remaining_ != 0) {
      latch_ |= static_cast<unsigned>(vram_[next_pixel()]) << 16;
    }
    if (remaining_ == 0) {
      downloading_ = false;
      pump();
    }
  }
  return latch_;
}

void PsxGpu::sync_state(emu::StateArchive& archive) {
  archive.section("PsxGpu", 1, [&] {
    archive.sync_array("vram", std::span(vram_));
    archive.sync_array("fifo", std::span(fifo_));
    archive.sync_array("packet", std::span(packet_));
    archive.sync_array("settings", std::span(settings_));
    archive.sync("head", head_);
    archive.sync("queued", queued_);
    archive.sync("used", used_);
    archive.sync("busy", busy_);
    archive.sync("command", command_);
    archive.sync("palette", palette_);
    archive.sync("continuation", continuation_);
    archive.sync("origin", origin_);
    archive.sync("width", width_);
    archive.sync("cursor", cursor_);
    archive.sync("remaining", remaining_);
    archive.sync("downloading", downloading_);
    archive.sync("latch", latch_);
    archive.sync("dma", dma_);
    archive.sync("mode", mode_);
    archive.sync("start", start_);
    archive.sync("horizontal", horizontal_);
    archive.sync("vertical", vertical_);
    archive.sync("field", field_);
    archive.sync("odd", odd_);
    archive.sync("disabled", disabled_);
    archive.sync("irq", irq_);
    archive.sync("high_page", high_page_);
    archive.sync_array("colours", std::span(colours_));
    archive.sync("cached_palette", cached_palette_);
    archive.sync("colour_count", colour_count_);
    for (auto& entry : texture_cache_) {
      archive.sync("tag", entry.tag);
      archive.sync_array("texels", std::span(entry.data));
    }
  });
}

} // namespace vitrine::devices
