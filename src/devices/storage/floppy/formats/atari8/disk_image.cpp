// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: Altirra 4.40 src/ATIO/source/diskimage.cpp (the DCM decoder and the ATX layout), GPL-2.0-or-later,
//   Copyright (C) 2008-2016 Avery Lee

#include "devices/storage/floppy/formats/atari8/disk_image.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <stdexcept>

namespace vitrine::devices::atari8 {

namespace {

constexpr int kTrackUnits = 26042;  // one revolution in ATX's units (8 us; 288 rpm)

std::uint16_t le16(std::span<const std::uint8_t> d, std::size_t at) {
  return static_cast<std::uint16_t>(d[at] | (d[at + 1] << 8));
}
std::uint32_t le32(std::span<const std::uint8_t> d, std::size_t at) {
  return static_cast<std::uint32_t>(d[at] | (d[at + 1] << 8) | (d[at + 2] << 16) | (d[at + 3] << 24));
}

std::string lower_ext(const std::string& name) {
  const auto dot = name.find_last_of('.');
  std::string e = dot == std::string::npos ? std::string() : name.substr(dot + 1);
  for (auto& c : e) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return e;
}

// Where each sector of a track sits, in the drives' standard interleaves: the 810's single density (alternate
// sectors), the 1050's enhanced density, and double density.
std::vector<std::uint8_t> interleave(int per_track) {
  std::vector<std::uint8_t> order;
  if (per_track == 18) {
    for (int s = 1; s <= 18; s += 2) {
      order.push_back(static_cast<std::uint8_t>(s));
    }
    for (int s = 2; s <= 18; s += 2) {
      order.push_back(static_cast<std::uint8_t>(s));
    }
  } else if (per_track == 26) {
    for (int s = 1; s <= 26; s += 2) {
      order.push_back(static_cast<std::uint8_t>(s));
    }
    for (int s = 2; s <= 26; s += 2) {
      order.push_back(static_cast<std::uint8_t>(s));
    }
  } else {
    for (int s = 1; s <= per_track; ++s) {
      order.push_back(static_cast<std::uint8_t>(s));
    }
  }
  return order;
}

}  // namespace

bool DiskImage::is_disk(std::span<const std::uint8_t> image, const std::string& name) {
  if (image.size() >= 16 && image[0] == 0x96 && image[1] == 0x02) {
    return true;
  }
  if (image.size() >= 48 && image[0] == 'A' && image[1] == 'T' && image[2] == '8' && image[3] == 'X') {
    return true;
  }
  if (image.size() >= 4 && (image[0] == 0xF9 || image[0] == 0xFA) && lower_ext(name) == "dcm") {
    return true;
  }
  return lower_ext(name) == "xfd" && image.size() >= 128 && image.size() % 128 == 0;
}

void DiskImage::layout(int sector_size, int sectors_per_track, int count) {
  sector_size_ = sector_size;
  sectors_per_track_ = sectors_per_track;
  sector_count_ = count;
  const int ntracks = std::max(40, (count + sectors_per_track - 1) / sectors_per_track);
  tracks_.assign(static_cast<std::size_t>(ntracks), {});
  const auto order = interleave(sectors_per_track);
  for (int t = 0; t < ntracks; ++t) {
    auto& track = tracks_[static_cast<std::size_t>(t)];
    track.sectors.resize(static_cast<std::size_t>(sectors_per_track));
    track.numbers.resize(static_cast<std::size_t>(sectors_per_track));
    for (int slot = 0; slot < sectors_per_track; ++slot) {
      const int s = order[static_cast<std::size_t>(slot)];
      auto& sec = track.sectors[static_cast<std::size_t>(s - 1)];
      track.numbers[static_cast<std::size_t>(s - 1)] = static_cast<std::uint8_t>(s);
      const int number = t * sectors_per_track + s;
      sec.data.assign(static_cast<std::size_t>(number <= 3 ? 128 : sector_size), 0);
      sec.position = static_cast<std::uint16_t>(slot * kTrackUnits / sectors_per_track);
      sec.fdc_status = number > count ? 0x10 : 0;  // (beyond the image: not there)
    }
  }
}

DiskSector* DiskImage::first_copy(int sector) {
  if (sector < 1 || sector > sector_count_) {
    return nullptr;
  }
  const int t = track_of(sector);
  const int s = (sector - 1) % sectors_per_track_ + 1;
  if (t >= tracks()) {
    return nullptr;
  }
  auto& track = tracks_[static_cast<std::size_t>(t)];
  for (std::size_t i = 0; i < track.sectors.size(); ++i) {
    if (track.numbers[i] == s) {
      return &track.sectors[i];
    }
  }
  return nullptr;
}

std::span<const std::uint8_t> DiskImage::sector_data(int sector) const {
  auto* self = const_cast<DiskImage*>(this);
  const auto* s = self->first_copy(sector);
  if (s == nullptr || (s->fdc_status & 0x10) != 0) {
    return {};
  }
  return s->data;
}

bool DiskImage::write(int sector, std::span<const std::uint8_t> data) {
  auto* s = first_copy(sector);
  if (s == nullptr) {
    return false;
  }
  s->data.assign(data.begin(), data.end());
  s->fdc_status = 0;
  s->weak = false;
  dirty_ = true;
  ++changes_;
  return true;
}

void DiskImage::format(int sector_size, int sectors_per_track) {
  const int count = sector_size == 256 ? 720 : sectors_per_track == 26 ? 1040 : 720;
  layout(sector_size, sectors_per_track, count);
  format_ = Format::Atr;
  dirty_ = true;
  ++changes_;
}

std::vector<std::uint8_t> DiskImage::to_atr() const {
  std::vector<std::uint8_t> out(16, 0);
  for (int s = 1; s <= sector_count_; ++s) {
    const auto d = sector_data(s);
    const auto n = static_cast<std::size_t>(size_of(s));
    for (std::size_t i = 0; i < n; ++i) {
      out.push_back(i < d.size() ? d[i] : 0);
    }
  }
  const std::size_t paragraphs = (out.size() - 16) / 16;
  out[0] = 0x96;
  out[1] = 0x02;
  out[2] = static_cast<std::uint8_t>(paragraphs);
  out[3] = static_cast<std::uint8_t>(paragraphs >> 8);
  out[4] = static_cast<std::uint8_t>(sector_size_);
  out[5] = static_cast<std::uint8_t>(sector_size_ >> 8);
  out[6] = static_cast<std::uint8_t>(paragraphs >> 16);
  return out;
}

DiskImage DiskImage::load(std::span<const std::uint8_t> image, const std::string& name) {
  DiskImage d;
  const auto fill = [&](std::span<const std::uint8_t> raw, int sector_size, bool padded_boot) {
    int count;
    if (sector_size == 128) {
      count = static_cast<int>(raw.size() / 128);
    } else if (padded_boot) {
      count = static_cast<int>(raw.size() / 256);
    } else {
      count = static_cast<int>((raw.size() + 384) / 256);
    }
    const int per_track = (sector_size == 128 && count == 1040) ? 26 : 18;
    d.layout(sector_size, per_track, count);
    std::size_t at = 0;
    for (int s = 1; s <= count; ++s) {
      const auto n = static_cast<std::size_t>(d.size_of(s));
      auto* sec = d.first_copy(s);
      for (std::size_t i = 0; i < n && at + i < raw.size(); ++i) {
        sec->data[i] = raw[at + i];
      }
      at += (padded_boot && s <= 3) ? 256 : n;
    }
  };

  if (image.size() >= 16 && image[0] == 0x96 && image[1] == 0x02) {
    d.format_ = Format::Atr;
    const std::size_t paragraphs = le16(image, 2) | (static_cast<std::size_t>(image[6]) << 16);
    int sector_size = le16(image, 4);
    if (sector_size != 128 && sector_size != 256) {
      throw std::runtime_error(name + ": ATR sectors of " + std::to_string(sector_size) + " bytes are not supported");
    }
    auto raw = image.subspan(16, std::min(paragraphs * 16, image.size() - 16));
    // a double-density ATR either packs its three boot sectors (128 bytes each) or pads them to 256
    const bool padded = sector_size == 256 && (raw.size() % 256) == 0 && ((raw.size() - 384) % 256) != 0;
    fill(raw, sector_size, padded);
    return d;
  }
  if (image.size() >= 48 && image[0] == 'A' && image[1] == 'T' && image[2] == '8' && image[3] == 'X') {
    d.format_ = Format::Atx;
    std::size_t at = le32(image, 28);  // the track data
    std::vector<DiskTrack> tracks(40);
    while (at + 32 <= image.size()) {
      const std::uint32_t size = le32(image, at);
      if (size < 32 || at + size > image.size()) {
        break;
      }
      const auto chunk = image.subspan(at, size);
      const std::uint16_t type = le16(chunk, 4);
      const std::uint8_t track_no = chunk[8];
      const std::uint8_t side = chunk[9];
      const std::uint16_t nsec = le16(chunk, 10);
      const std::uint32_t data_offset = le32(chunk, 20);
      if (type == 0 && side == 0 && track_no < 80) {
        if (track_no >= tracks.size()) {
          tracks.resize(track_no + 1u);
        }
        auto& track = tracks[track_no];
        std::vector<std::uint8_t> headers;
        // the chunks: the sector list, and the weak bits
        std::vector<std::pair<std::uint8_t, std::uint16_t>> weak;
        for (std::size_t c = data_offset; c + 8 <= chunk.size();) {
          const std::uint32_t csize = le32(chunk, c);
          if (csize == 0 || c + csize > chunk.size()) {
            break;
          }
          const std::uint8_t ctype = chunk[c + 4];
          if (ctype == 0x01) {
            headers.assign(chunk.begin() + static_cast<std::ptrdiff_t>(c + 8),
                           chunk.begin() + static_cast<std::ptrdiff_t>(c + csize));
          } else if (ctype == 0x10) {
            weak.emplace_back(chunk[c + 5], le16(chunk, c + 6));
          }
          c += csize;
        }
        for (std::uint16_t k = 0; k < nsec && (k + 1u) * 8u <= headers.size(); ++k) {
          const std::span<const std::uint8_t> h(headers.data() + k * 8u, 8);
          DiskSector sec;
          const std::uint8_t number = h[0];
          sec.fdc_status = h[1];
          sec.position = static_cast<std::uint16_t>(le16(h, 2) % kTrackUnits);
          const std::uint32_t off = le32(h, 4);
          if ((sec.fdc_status & 0x10) == 0 && off + 128 <= chunk.size()) {
            sec.data.assign(chunk.begin() + off, chunk.begin() + off + 128);
          } else {
            sec.data.assign(128, 0);
          }
          for (const auto& [index, offset] : weak) {
            if (index == k && offset < 128) {
              sec.weak = true;
              sec.weak_offset = offset;
            }
          }
          track.sectors.push_back(std::move(sec));
          track.numbers.push_back(number);
        }
      }
      at += size;
    }
    d.sector_size_ = 128;
    // enhanced density shows as 26 sectors on track 0
    int max_number = 0;
    for (const auto n : tracks[0].numbers) {
      max_number = std::max<int>(max_number, n);
    }
    d.sectors_per_track_ = max_number > 18 ? 26 : 18;
    d.sector_count_ = static_cast<int>(tracks.size()) * d.sectors_per_track_;
    d.tracks_ = std::move(tracks);
    return d;
  }
  if (image.size() >= 4 && (image[0] == 0xF9 || image[0] == 0xFA)) {
    d.format_ = Format::Dcm;
    std::size_t at = 0;
    const auto byte = [&]() -> std::uint8_t {
      if (at >= image.size()) {
        throw std::runtime_error(name + ": the DCM image ends early");
      }
      return image[at++];
    };
    std::vector<std::vector<std::uint8_t>> sectors;
    int sector_size = 128, main_count = 720;
    std::array<std::uint8_t, 256> buf{};
    for (;;) {
      const std::uint8_t archive = byte();
      if (archive != 0xF9 && archive != 0xFA) {
        throw std::runtime_error(name + " is not a DCM image");
      }
      const std::uint8_t pass = byte();
      int sector = byte();
      sector |= byte() << 8;
      sector_size = (pass & 0x60) == 0x20 ? 256 : 128;
      main_count = (pass & 0x60) == 0x40 ? 1040 : 720;
      for (;;) {
        const std::uint8_t content = byte();
        if ((content & 0x7F) == 0x45) {
          break;
        }
        if (sector == 0) {
          throw std::runtime_error(name + ": a DCM sector numbered 0");
        }
        const auto size = static_cast<std::size_t>(sector_size);
        switch (content & 0x7F) {
          case 0x41: {  // modify the start (stored backwards)
            const std::uint8_t c = byte();
            for (int i = c; i >= 0; --i) {
              buf[static_cast<std::size_t>(i)] = byte();
            }
            break;
          }
          case 0x42:  // a DOS sector: 123 bytes of one value, then 5
            for (std::size_t i = 123; i < 128; ++i) {
              buf[i] = byte();
            }
            std::fill(buf.begin(), buf.begin() + 123, buf[123]);
            break;
          case 0x43: {  // compressed: alternating literal and fill runs
            std::size_t pos = 0;
            bool compressed = false, first = true;
            while (pos < size) {
              const std::size_t offset = byte();
              const std::size_t end = (offset != 0 || first) ? offset : size;
              if (end < pos) {
                throw std::runtime_error(name + ": a bad DCM run");
              }
              if (compressed) {
                const std::uint8_t c = byte();
                std::fill(buf.begin() + static_cast<std::ptrdiff_t>(pos), buf.begin() + static_cast<std::ptrdiff_t>(end), c);
              } else {
                for (std::size_t i = pos; i < end; ++i) {
                  buf[i] = byte();
                }
              }
              pos = end;
              compressed = !compressed;
              first = false;
            }
            break;
          }
          case 0x44: {  // modify the end
            const std::uint8_t c = byte();
            for (std::size_t i = c; i < size; ++i) {
              buf[i] = byte();
            }
            break;
          }
          case 0x46: break;  // the last sector again
          case 0x47:
            for (std::size_t i = 0; i < size; ++i) {
              buf[i] = byte();
            }
            break;
          default: throw std::runtime_error(name + ": an unknown DCM block");
        }
        if (sectors.size() < static_cast<std::size_t>(sector)) {
          sectors.resize(static_cast<std::size_t>(sector));
        }
        sectors[static_cast<std::size_t>(sector - 1)].assign(buf.begin(),
                                                             buf.begin() + (sector <= 3 ? 128 : sector_size));
        if ((content & 0x80) != 0) {
          ++sector;
        } else {
          sector = byte();
          sector |= byte() << 8;
        }
      }
      if ((pass & 0x80) != 0) {
        break;
      }
    }
    const int count = std::max<int>(main_count, static_cast<int>(sectors.size()));
    d.layout(sector_size, (sector_size == 128 && count == 1040) ? 26 : 18, count);
    for (std::size_t s = 0; s < sectors.size(); ++s) {
      if (!sectors[s].empty()) {
        d.first_copy(static_cast<int>(s + 1))->data = sectors[s];
      }
    }
    return d;
  }
  if (lower_ext(name) == "xfd" && image.size() >= 128 && image.size() % 128 == 0) {
    d.format_ = Format::Xfd;
    const bool dd = image.size() == 183936 || image.size() == 184320;
    fill(image, dd ? 256 : 128, image.size() == 184320);
    return d;
  }
  throw std::runtime_error(name + " is not an Atari disk image (ATR, XFD, DCM or ATX)");
}

emu::DiskInfo::Report disk_report(const DiskImage& disk, const std::string& name) {
  emu::DiskInfo::Report r;
  r.name = name;
  r.cylinders = disk.tracks();
  r.sides = 1;
  const char* density = disk.sector_size() == 256 ? "double density" : disk.enhanced() ? "enhanced density"
                                                                                       : "single density";
  r.layout = std::to_string(disk.sectors_per_track()) + " sectors of " + std::to_string(disk.sector_size()) +
             " bytes (" + density + ")";
  bool flagged = false;
  for (int t = 0; t < disk.tracks(); ++t) {
    const auto& track = disk.track(t);
    emu::DiskInfo::Track tr;
    tr.cylinder = t;
    tr.present = !track.sectors.empty();
    std::vector<int> seen(32, 0);
    for (std::size_t i = 0; i < track.sectors.size(); ++i) {
      const auto& s = track.sectors[i];
      emu::DiskInfo::Sector sec;
      sec.c = static_cast<std::uint8_t>(t);
      sec.r = track.numbers[i];
      sec.n = s.data.size() > 128 ? 1 : 0;
      sec.bytes = static_cast<int>(s.data.size());
      sec.data_crc_error = (s.fdc_status & 0x08) != 0;
      sec.no_data = (s.fdc_status & 0x10) != 0;
      sec.deleted = (s.fdc_status & 0x20) != 0;
      sec.weak = s.weak;
      if (track.numbers[i] < seen.size() && ++seen[track.numbers[i]] > 1) {
        tr.unusual = true;  // a duplicate sector
      }
      if (s.fdc_status != 0 || s.weak) {
        tr.unusual = true;
      }
      tr.sectors.push_back(sec);
    }
    if (static_cast<int>(track.sectors.size()) != disk.sectors_per_track()) {
      tr.unusual = true;
    }
    flagged = flagged || tr.unusual;
    r.tracks.push_back(std::move(tr));
  }
  if (disk.format() == DiskImage::Format::Atx && flagged) {
    r.protection = "Sector-level protection (bad, missing, duplicate or weak sectors)";
  }
  // the boot sectors: a nonzero sector count in sector 1's header
  const auto boot = disk.sector_data(1);
  r.boot_sector = boot.size() >= 6 && boot[1] != 0;
  // an Atari DOS 2 directory: sectors 361-368, eight 16-byte entries each
  if (disk.sector_count() >= 368 && disk.sector_size() == 128) {
    int files = 0;
    for (int s = 361; s <= 368; ++s) {
      const auto d = disk.sector_data(s);
      for (std::size_t e = 0; e + 16 <= d.size() && e < 128; e += 16) {
        const std::uint8_t flag = d[e];
        if (flag == 0) {
          continue;
        }
        if ((flag & 0x80) != 0 || (flag & 0x40) == 0) {
          continue;  // deleted, or not in use
        }
        std::string fname;
        for (std::size_t k = 0; k < 8; ++k) {
          const char c = static_cast<char>(d[e + 5 + k]);
          if (c != ' ') {
            fname += c;
          }
        }
        std::string ext;
        for (std::size_t k = 0; k < 3; ++k) {
          const char c = static_cast<char>(d[e + 13 + k]);
          if (c != ' ') {
            ext += c;
          }
        }
        emu::DiskInfo::File f;
        f.name = ext.empty() ? fname : fname + "." + ext;
        const int sectors = d[e + 1] | (d[e + 2] << 8);
        f.size = sectors * 125;
        f.detail = std::to_string(sectors) + " sectors" + ((flag & 0x20) != 0 ? ", locked" : "");
        r.files.push_back(std::move(f));
        ++files;
      }
    }
    if (files > 0) {
      r.filesystem = "Atari DOS 2";
      const auto vtoc = disk.sector_data(360);
      if (vtoc.size() >= 5) {
        r.free_bytes = (vtoc[3] | (vtoc[4] << 8)) * 125;
      }
    }
  }
  return r;
}

}  // namespace vitrine::devices::atari8
