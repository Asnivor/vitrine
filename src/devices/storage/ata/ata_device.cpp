// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/ata/ata_device.h"

#include <algorithm>
#include <cstring>

namespace vitrine::devices {

namespace {

constexpr std::size_t kHdfIdentify = 0x16;  // an HDF's IDENTIFY data starts here

std::uint16_t word_at(const std::array<std::uint8_t, AtaImage::kSectorSize>& id, int w) {
  return static_cast<std::uint16_t>(id[static_cast<std::size_t>(w) * 2] | (id[static_cast<std::size_t>(w) * 2 + 1] << 8));
}

void set_word(std::array<std::uint8_t, AtaImage::kSectorSize>& id, int w, std::uint16_t v) {
  id[static_cast<std::size_t>(w) * 2] = static_cast<std::uint8_t>(v);
  id[static_cast<std::size_t>(w) * 2 + 1] = static_cast<std::uint8_t>(v >> 8);
}

// An ATA string: space-padded, each word's two characters swapped.
void set_string(std::array<std::uint8_t, AtaImage::kSectorSize>& id, int w, int words, std::string_view s) {
  for (int i = 0; i < words * 2; ++i) {
    const char c = i < static_cast<int>(s.size()) ? s[static_cast<std::size_t>(i)] : ' ';
    id[static_cast<std::size_t>(w) * 2 + static_cast<std::size_t>(i ^ 1)] = static_cast<std::uint8_t>(c);
  }
}

}  // namespace

std::optional<AtaImage> AtaImage::open(std::vector<std::uint8_t> bytes, std::string* error) {
  AtaImage img;
  const auto fail = [&](const char* why) -> std::optional<AtaImage> {
    if (error != nullptr) {
      *error = why;
    }
    return std::nullopt;
  };
  static constexpr std::uint8_t kSig[] = {'R', 'S', '-', 'I', 'D', 'E', 0x1A};
  const bool hdf = bytes.size() >= kHdfIdentify && std::equal(std::begin(kSig), std::end(kSig), bytes.begin());
  if (hdf) {
    // RS-IDE: the version (&10 or &11), flags (bit 0: only the low byte of each word stored, which no SAM
    // interface uses), the sectors' offset, then the drive's IDENTIFY data (106 bytes in 1.0, 512 in 1.1)
    if (bytes[7] != 0x10 && bytes[7] != 0x11) {
      return fail("unknown HDF version");
    }
    if ((bytes[8] & 1) != 0) {
      return fail("HDF images with halved sectors are not supported");
    }
    img.data_offset_ = static_cast<std::size_t>(bytes[9] | (bytes[10] << 8));
    if (img.data_offset_ < kHdfIdentify || img.data_offset_ > bytes.size()) {
      return fail("bad HDF header");
    }
    const auto id_len = std::min(img.data_offset_ - kHdfIdentify, kSectorSize);
    std::copy_n(bytes.begin() + static_cast<std::ptrdiff_t>(kHdfIdentify), id_len, img.identify_.begin());
  } else if (bytes.empty() || bytes.size() % kSectorSize != 0) {
    return fail("not an HDF image or a whole number of 512-byte sectors");
  }
  img.sectors_ = static_cast<std::uint32_t>((bytes.size() - img.data_offset_) / kSectorSize);
  if (img.sectors_ == 0) {
    return fail("the image holds no sectors");
  }
  img.cylinders_ = word_at(img.identify_, 1);
  img.heads_ = word_at(img.identify_, 3);
  img.sectors_per_track_ = word_at(img.identify_, 6);
  if (img.cylinders_ == 0 || img.heads_ == 0 || img.sectors_per_track_ == 0 || img.heads_ > 16) {
    // no usable geometry given: make one up (and the IDENTIFY data with it), within 1023 cylinders where it can
    std::uint16_t heads = 2, spt = 32;
    while (img.sectors_ / heads / spt > 1023 && (heads < 16 || spt < 63)) {
      if (heads < 16) {
        heads = static_cast<std::uint16_t>(heads * 2);
      } else {
        spt = 63;
      }
    }
    img.heads_ = heads;
    img.sectors_per_track_ = spt;
    img.cylinders_ = static_cast<std::uint16_t>(std::clamp<std::uint32_t>(img.sectors_ / heads / spt, 1, 16383));
    img.identify_.fill(0);
    set_word(img.identify_, 0, 0x848A);  // a CompactFlash card: removable, not a magnetic disk
    set_word(img.identify_, 1, img.cylinders_);
    set_word(img.identify_, 3, img.heads_);
    set_word(img.identify_, 6, img.sectors_per_track_);
    set_string(img.identify_, 10, 10, "VITRINE");
    set_string(img.identify_, 23, 4, "1.0");
    set_string(img.identify_, 27, 20, "Vitrine hard disk");
    set_word(img.identify_, 47, 1);                // READ/WRITE MULTIPLE: one sector a block
    set_word(img.identify_, 49, 1 << 9);           // LBA
    set_word(img.identify_, 53, 1);                // words 54-58 valid
    set_word(img.identify_, 54, img.cylinders_);
    set_word(img.identify_, 55, img.heads_);
    set_word(img.identify_, 56, img.sectors_per_track_);
    const auto chs = std::min<std::uint32_t>(img.sectors_, 16383u * 16u * 63u);
    set_word(img.identify_, 57, static_cast<std::uint16_t>(chs));
    set_word(img.identify_, 58, static_cast<std::uint16_t>(chs >> 16));
    const auto lba = std::min<std::uint32_t>(img.sectors_, (1u << 28) - 1);
    set_word(img.identify_, 60, static_cast<std::uint16_t>(lba));
    set_word(img.identify_, 61, static_cast<std::uint16_t>(lba >> 16));
    set_word(img.identify_, 83, (1 << 14) | (1 << 2));  // CFA feature set (its 8-bit transfers)
    set_word(img.identify_, 84, 1 << 14);
    set_word(img.identify_, 86, 1 << 2);
    set_word(img.identify_, 87, 1 << 14);
  }
  img.bytes_ = std::move(bytes);
  img.overlay_.assign(kOverlaySectors * kSectorSize, 0);
  img.slot_lba_.assign(kOverlaySectors, 0);
  img.table_.assign(kOverlaySectors * 2, -1);
  return img;
}

int AtaImage::find(std::uint32_t lba) const {
  const auto mask = table_.size() - 1;
  for (auto h = (lba * 2654435761u) & mask;; h = (h + 1) & mask) {
    const auto slot = table_[h];
    if (slot < 0) {
      return -1;
    }
    if (slot_lba_[static_cast<std::size_t>(slot)] == lba) {
      return slot;
    }
  }
}

bool AtaImage::read(std::uint32_t lba, std::span<std::uint8_t, kSectorSize> out) const {
  if (lba >= sectors_) {
    return false;
  }
  if (const int slot = find(lba); slot >= 0) {
    std::copy_n(overlay_.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(slot) * kSectorSize),
                kSectorSize, out.begin());
  } else {
    std::copy_n(bytes_.begin() + static_cast<std::ptrdiff_t>(data_offset_ + std::size_t{lba} * kSectorSize),
                kSectorSize, out.begin());
  }
  return true;
}

bool AtaImage::write(std::uint32_t lba, std::span<const std::uint8_t, kSectorSize> in) {
  if (lba >= sectors_) {
    return false;
  }
  int slot = find(lba);
  if (slot < 0) {
    if (used_ == kOverlaySectors) {
      return false;
    }
    slot = static_cast<int>(used_++);
    slot_lba_[static_cast<std::size_t>(slot)] = lba;
    const auto mask = table_.size() - 1;
    auto h = (lba * 2654435761u) & mask;
    while (table_[h] >= 0) {
      h = (h + 1) & mask;
    }
    table_[h] = slot;
  }
  std::copy(in.begin(), in.end(),
            overlay_.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(slot) * kSectorSize));
  return true;
}

std::vector<std::uint8_t> AtaImage::contents() const {
  auto out = bytes_;
  for (std::size_t s = 0; s < used_; ++s) {
    std::copy_n(overlay_.begin() + static_cast<std::ptrdiff_t>(s * kSectorSize), kSectorSize,
                out.begin() + static_cast<std::ptrdiff_t>(data_offset_ + std::size_t{slot_lba_[s]} * kSectorSize));
  }
  return out;
}

void AtaImage::clear_overlay() {
  std::fill(table_.begin(), table_.end(), -1);
  used_ = 0;
}

void AtaImage::sync_state(emu::StateArchive& ar) {
  ar.section("AtaImage", 1, [&] {
    // the written sectors: their LBAs, then their data (the image itself is the medium's)
    std::uint32_t count = static_cast<std::uint32_t>(used_);
    ar.sync("written", count);
    std::vector<std::uint8_t> lbas, data;
    if (!ar.is_reading()) {
      lbas.resize(std::size_t{count} * 4);
      for (std::size_t s = 0; s < count; ++s) {
        for (int b = 0; b < 4; ++b) {
          lbas[s * 4 + static_cast<std::size_t>(b)] = static_cast<std::uint8_t>(slot_lba_[s] >> (8 * b));
        }
      }
      data.assign(overlay_.begin(), overlay_.begin() + static_cast<std::ptrdiff_t>(std::size_t{count} * kSectorSize));
    }
    ar.sync_vector("lbas", lbas);
    ar.sync_vector("data", data);
    if (ar.is_reading()) {
      clear_overlay();
      if (count > kOverlaySectors || lbas.size() != std::size_t{count} * 4 || data.size() != std::size_t{count} * kSectorSize) {
        throw emu::StateError("AtaImage: bad overlay");
      }
      for (std::size_t s = 0; s < count; ++s) {
        std::uint32_t lba = 0;
        for (int b = 0; b < 4; ++b) {
          lba |= std::uint32_t{lbas[s * 4 + static_cast<std::size_t>(b)]} << (8 * b);
        }
        write(lba, std::span<const std::uint8_t, kSectorSize>(data.data() + s * kSectorSize, kSectorSize));
      }
    }
  });
}

// ---- the device ----

void AtaDevice::reset(bool soft) {
  // (ATA's signature after a reset: count and sector 1, the cylinder 0, diagnostics passed)
  error_ = 1;
  count_ = 1;
  sector_ = 1;
  cyl_lo_ = cyl_hi_ = 0;
  device_ = 0;
  status_ = kReady | kSeekDone;
  pos_ = buffer_.size();
  eight_bit_ = soft ? eight_bit_default_ : false;
  if (!soft) {
    eight_bit_default_ = false;
  }
}

bool AtaDevice::transfer(bool write) {
  std::uint32_t lba = 0;
  if ((device_ & kLba) != 0) {
    lba = (std::uint32_t{device_ & 0x0Fu} << 24) | (std::uint32_t{cyl_hi_} << 16) | (std::uint32_t{cyl_lo_} << 8) |
          sector_;
  } else {
    const std::uint32_t cyl = (std::uint32_t{cyl_hi_} << 8) | cyl_lo_;
    const std::uint32_t head = device_ & 0x0Fu;
    if (sector_ == 0 || sector_ > image_->sectors_per_track() || head >= image_->heads() || cyl >= image_->cylinders()) {
      return false;
    }
    lba = (cyl * image_->heads() + head) * image_->sectors_per_track() + (sector_ - 1u);
  }
  return write ? image_->write(lba, buffer_) : image_->read(lba, buffer_);
}

void AtaDevice::next_sector() {
  if ((device_ & kLba) != 0) {
    // the 28-bit address counts on through the registers
    if (++sector_ == 0 && ++cyl_lo_ == 0 && ++cyl_hi_ == 0) {
      device_ = static_cast<std::uint8_t>((device_ & 0xF0) | ((device_ + 1) & 0x0F));
    }
  } else if (++sector_ > image_->sectors_per_track()) {
    sector_ = 1;
    auto head = (device_ & 0x0F) + 1;
    if (head >= image_->heads()) {
      head = 0;
      const auto cyl = static_cast<std::uint16_t>(((cyl_hi_ << 8) | cyl_lo_) + 1);
      cyl_lo_ = static_cast<std::uint8_t>(cyl);
      cyl_hi_ = static_cast<std::uint8_t>(cyl >> 8);
    }
    device_ = static_cast<std::uint8_t>((device_ & 0xF0) | head);
  }
}

std::uint16_t AtaDevice::read(Block block, int reg) {
  if (image_ == nullptr || (device_ & 0x10) != 0) {
    return 0;  // nothing there (no device 1 on this interface): the bus reads 0, as SimCoupe has it
  }
  if (block == Block::Control) {
    return reg == 6 ? status_ : 0xFF;  // the alternate status; the drive address register is a legacy disk's
  }
  switch (reg & 7) {
  case 0: {
    if (buffer_busy()) {
      data_ = buffer_[pos_++];
      if (!eight_bit_) {
        data_ = static_cast<std::uint16_t>(data_ | (buffer_[pos_++] << 8));
      }
      if (!buffer_busy() && command_ != 0xEC && --count_ != 0) {
        // the next sector of a multi-sector read
        next_sector();
        if (transfer(false)) {
          pos_ = 0;
        } else {
          status_ |= kError;
          error_ = kIdNotFound;
        }
      }
    }
    return data_;
  }
  case 1: return error_;
  case 2: return count_;
  case 3: return sector_;
  case 4: return cyl_lo_;
  case 5: return cyl_hi_;
  case 6: return static_cast<std::uint8_t>(device_ | 0xA0);
  default:
    return static_cast<std::uint8_t>(buffer_busy() ? (status_ | kDrq) : (status_ & ~kDrq));
  }
}

void AtaDevice::write(Block block, int reg, std::uint16_t value) {
  const auto v = static_cast<std::uint8_t>(value);
  if (block == Block::Control) {
    if (reg == 6) {
      control_ = v;
      if ((control_ & kSrst) != 0) {
        reset(true);
      }
    }
    return;
  }
  if (image_ == nullptr || (control_ & kSrst) != 0) {
    return;
  }
  switch (reg & 7) {
  case 0:
    if (buffer_busy() && (device_ & 0x10) == 0) {
      buffer_[pos_++] = v;
      if (!eight_bit_) {
        buffer_[pos_++] = static_cast<std::uint8_t>(value >> 8);
      }
      if (!buffer_busy()) {
        if (!transfer(true)) {
          status_ |= kError;
          error_ = kIdNotFound;
        } else if (--count_ != 0) {
          next_sector();
          pos_ = 0;  // ready for the next sector of a multi-sector write
        }
      }
    }
    return;
  case 1: features_ = v; return;
  case 2: count_ = v; return;
  case 3: sector_ = v; return;
  case 4: cyl_lo_ = v; return;
  case 5: cyl_hi_ = v; return;
  case 6: device_ = v; status_ = kReady | kSeekDone; return;
  default: break;
  }
  // the command register
  status_ = kReady | kSeekDone;
  error_ = 0;
  if ((device_ & 0x10) != 0 && v != 0x90) {
    return;  // for device 1, which isn't there
  }
  command_ = v;
  pos_ = buffer_.size();
  switch (v) {
  case 0x20: case 0x21: case 0xC4:  // READ SECTOR(S), READ MULTIPLE
  case 0x40: case 0x41:             // READ VERIFY SECTOR(S)
    if (!transfer(false)) {
      status_ |= kError;
      error_ = kIdNotFound;
    } else if (v < 0x40 || v == 0xC4) {
      pos_ = 0;
    }
    return;
  case 0x30: case 0x31: case 0xC5:  // WRITE SECTOR(S), WRITE MULTIPLE
    buffer_.fill(0);
    pos_ = 0;
    return;
  case 0x90:  // EXECUTE DEVICE DIAGNOSTIC: device 0 passed, no device 1
    error_ = 1;
    return;
  case 0xE0: case 0xE1: case 0xE2: case 0xE3: case 0xE6:  // standby, idle, sleep: nothing to do
    return;
  case 0xE5:  // CHECK POWER MODE: active
    count_ = 0xFF;
    return;
  case 0xEC:  // IDENTIFY DEVICE
    buffer_ = image_->identify();
    pos_ = 0;
    return;
  case 0xEF:  // SET FEATURES
    switch (features_) {
    case 0x01: eight_bit_ = true; return;   // 8-bit transfers (CompactFlash)
    case 0x81: eight_bit_ = false; return;
    case 0x66: eight_bit_default_ = eight_bit_; return;  // keep the features over a soft reset
    case 0xCC: eight_bit_default_ = false; return;
    default: break;
    }
    [[fallthrough]];
  default:
    status_ |= kError;
    error_ = kAbort;
    return;
  }
}

void AtaDevice::sync_state(emu::StateArchive& ar) {
  ar.section("AtaDevice", 1, [&] {
    ar.sync("error", error_);
    ar.sync("features", features_);
    ar.sync("count", count_);
    ar.sync("sector", sector_);
    ar.sync("cyl_lo", cyl_lo_);
    ar.sync("cyl_hi", cyl_hi_);
    ar.sync("device", device_);
    ar.sync("status", status_);
    ar.sync("command", command_);
    ar.sync("control", control_);
    ar.sync("data", data_);
    ar.sync("eight_bit", eight_bit_);
    ar.sync("eight_bit_default", eight_bit_default_);
    ar.sync_array("buffer", std::span(buffer_));
    std::uint32_t pos = static_cast<std::uint32_t>(pos_);
    ar.sync("pos", pos);
    pos_ = std::min<std::size_t>(pos, buffer_.size());
  });
}

} // namespace vitrine::devices
