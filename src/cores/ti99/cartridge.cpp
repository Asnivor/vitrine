// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ti99/cartridge.h"

#include "common/hash.h"

#include <miniz.h>

#include <algorithm>
#include <cctype>
#include <map>
#include <stdexcept>

namespace vitrine::cores::ti99 {
namespace {
std::string lowercase(std::string text) {
  for (auto& letter : text) {
    letter = static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
  }
  return text;
}

std::string title(std::string name) {
  name = lowercase(name);
  // TOSEC places the part number before the PHM catalogue number.
  for (const auto* marker : {"(part ", "(file "}) {
    const auto position = name.find(marker);
    if (position != std::string::npos) {
      return name.substr(0, position);
    }
  }
  return name.substr(0, name.rfind('.'));
}

char extension(const std::string& name) {
  if (name.size() < 2 || name[name.size() - 2] != '.') {
    return 0;
  }
  return lowercase(name).back();
}

// RPK uses a small XML manifest. Resolve file names by resource id,
// independent of the order of the <rom> and <socket> elements.
std::string attribute(std::string_view tag, std::string_view key) {
  auto position = tag.find(key);
  if (position == std::string_view::npos) {
    return {};
  }
  position = tag.find_first_not_of(" \t\n\r=", position + key.size());
  if (position == std::string_view::npos || (tag[position] != '"' && tag[position] != '\'')) {
    return {};
  }
  const auto end = tag.find(tag[position], position + 1);
  if (end == std::string_view::npos) {
    return {};
  }
  return std::string(tag.substr(position + 1, end - position - 1));
}

struct Archive {
  mz_zip_archive zip_{};
  ~Archive() { mz_zip_reader_end(&zip_); }
  std::vector<std::uint8_t> extract(const std::string& name) {
    const int index = mz_zip_reader_locate_file(&zip_, name.c_str(), nullptr, 0);
    mz_zip_archive_file_stat info{};
    if (index < 0 || !mz_zip_reader_file_stat(&zip_, index, &info) || info.m_uncomp_size > 65536) {
      throw std::runtime_error("Missing or oversized RPK resource " + name);
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(info.m_uncomp_size));
    if (!mz_zip_reader_extract_to_mem(&zip_, index, bytes.data(), bytes.size(), 0)) {
      throw std::runtime_error("Damaged RPK resource");
    }
    return bytes;
  }
};
constexpr std::string_view kBundle = "TI99CDG";
} // namespace

void Cartridge::socket(char type, std::span<const std::uint8_t> data) {
  if (data.empty()) {
    throw std::runtime_error("Empty TI command module socket");
  }
  if (type == 'g' && data.size() <= grom_.size()) {
    std::copy(data.begin(), data.end(), grom_.begin());
    sockets_ |= kGraphics;
  } else if (type == 'c' && data.size() <= rom_.size()) {
    std::copy(data.begin(), data.end(), rom_.begin());
    sockets_ |= kFirst;
    if (data.size() > kBankSize) {
      sockets_ |= kSecond;
    }
  } else if (type == 'd' && data.size() <= kBankSize) {
    std::copy(data.begin(), data.end(), rom_.begin() + kBankSize);
    sockets_ |= kSecond;
  } else {
    throw std::runtime_error("Unsupported TI command module socket or size");
  }
}

Cartridge Cartridge::load(std::span<const std::uint8_t> image, const std::string& name) {
  Cartridge module;
  module.title_ = title(name);
  const auto label = lowercase(name);
  module.mini_ = label.find("mini memory") != std::string::npos || label.find("phm 3058") != std::string::npos;
  if (image.size() == kBundle.size() + 2 + module.rom_.size() + module.grom_.size() &&
      std::equal(kBundle.begin(), kBundle.end(), image.begin())) {
    image = image.subspan(kBundle.size());
    module.sockets_ = image[0];
    module.mini_ = image[1] != 0;
    std::copy_n(image.begin() + 2, module.rom_.size(), module.rom_.begin());
    std::copy_n(image.begin() + 2 + module.rom_.size(), module.grom_.size(), module.grom_.begin());
  } else if (label.ends_with(".rpk")) {
    Archive archive;
    if (!mz_zip_reader_init_mem(&archive.zip_, image.data(), image.size(), 0)) {
      throw std::runtime_error("Invalid TI RPK archive");
    }
    const auto manifest = archive.extract("layout.xml");
    const std::string xml(manifest.begin(), manifest.end());
    std::map<std::string, std::string> resources, sockets;
    bool paged12k = false;
    for (auto position = xml.find('<'); position != std::string::npos; position = xml.find('<', position + 1)) {
      const auto tag = std::string_view(xml).substr(position, xml.find('>', position) - position);
      if (tag.starts_with("<rom ")) {
        resources[attribute(tag, "id")] = attribute(tag, "file");
      }
      if (tag.starts_with("<socket ")) {
        sockets[attribute(tag, "id")] = attribute(tag, "uses");
      }
      if (tag.starts_with("<pcb ")) {
        const auto type = attribute(tag, "type");
        module.mini_ = type == "minimem";
        paged12k = type == "paged12k";
        if (!module.mini_ && type != "standard" && type != "paged" && type != "paged12k") {
          throw std::runtime_error("Unsupported TI cartridge board " + type);
        }
      }
    }
    for (const auto& [socket_name, id] : sockets) {
      if (socket_name == "ram_socket") {
        continue;
      }
      if (!resources.contains(id)) {
        throw std::runtime_error("Missing RPK socket resource " + id);
      }
      const auto data = archive.extract(resources.at(id));
      module.socket(socket_name == "grom_socket" ? 'g' : socket_name == "rom2_socket" ? 'd' : 'c', data);
    }
    if (paged12k) {
      // The 12K Extended BASIC board has a fixed lower 4K and two
      // upper pages in the second socket (cartridges.cpp, paged12k).
      constexpr int kPage = kBankSize / 2;
      auto& bytes = module.rom_;
      std::copy_n(bytes.begin() + kBankSize, kPage, bytes.begin() + kPage);
      std::copy_n(bytes.begin(), kPage, bytes.begin() + kBankSize);
    }
    if (module.sockets_ == 0) {
      throw std::runtime_error("RPK contains no ROMs");
    }
  } else {
    module.socket(extension(name), image);
  }
  return module;
}

bool Cartridge::combine(const Cartridge& previous) {
  if (title_ != previous.title_ || (sockets_ & previous.sockets_) != 0) {
    return false;
  }
  if ((previous.sockets_ & kGraphics) != 0) {
    grom_ = previous.grom_;
  }
  if ((previous.sockets_ & kFirst) != 0) {
    std::copy_n(previous.rom_.begin(), kBankSize, rom_.begin());
  }
  if ((previous.sockets_ & kSecond) != 0) {
    std::copy_n(previous.rom_.begin() + kBankSize, kBankSize, rom_.begin() + kBankSize);
  }
  sockets_ |= previous.sockets_;
  mini_ |= previous.mini_;
  return true;
}

std::optional<std::vector<std::uint8_t>> Cartridge::merge(std::span<const emu::NamedFile> files) {
  Cartridge module;
  // Extended BASIC v110 also contains an alternate [h] GROM dump.
  for (const auto& file : files) {
    if (file.name.find("[h]") != std::string::npos) {
      continue;
    }
    const auto type = extension(file.name);
    if (type != 'c' && type != 'd' && type != 'g') {
      return std::nullopt;
    }
    const auto key = title(file.name);
    if (module.sockets_ != 0 && module.title_ != key) {
      return std::nullopt;
    }
    module.title_ = key;
    module.mini_ |= key.find("mini memory") != std::string::npos;
    module.socket(type, file.data);
  }
  if (module.sockets_ == 0) {
    return std::nullopt;
  }
  std::vector<std::uint8_t> result(kBundle.begin(), kBundle.end());
  result.push_back(static_cast<std::uint8_t>(module.sockets_));
  result.push_back(module.mini_ ? 1 : 0);
  result.insert(result.end(), module.rom_.begin(), module.rom_.end());
  result.insert(result.end(), module.grom_.begin(), module.grom_.end());
  return result;
}

std::uint64_t Cartridge::hash() const {
  return fnv1a64(std::as_bytes(std::span(rom_))) ^ (fnv1a64(std::as_bytes(std::span(grom_))) << 1) ^ sockets_ ^
         (mini_ ? 8 : 0);
}

std::uint8_t Cartridge::read(std::uint16_t address) const {
  if (mini_ && address >= kRamBase) {
    return ram_[address - kRamBase];
  }
  return rom_[bank_ * kBankSize + address - kBase];
}

void Cartridge::write(std::uint16_t address, std::uint8_t value) {
  if (mini_ && address >= kRamBase) {
    ram_[address - kRamBase] = value;
  } else if ((sockets_ & kSecond) != 0) {
    // Extended BASIC selects the bank with A14, independent of write data.
    bank_ = (address >> 1) & 1;
  }
}

void Cartridge::sync_state(emu::StateArchive& archive) {
  archive.sync("bank", bank_);
  bank_ &= 1;
  if (mini_) {
    archive.sync_array("mini", std::span(ram_));
  }
}
} // namespace vitrine::cores::ti99
