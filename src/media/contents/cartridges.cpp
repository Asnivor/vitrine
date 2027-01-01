// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/cartridge/atari_car/atari_car.h"
#include "devices/storage/cartridge/cbm_crt/cbm_crt.h"
#include "devices/storage/cartridge/cpc/cpc_cartridge.h"
#include "devices/storage/cartridge/ibm_pcjr/jr_cartridge.h"
#include "devices/storage/cartridge/ti99_rpk/rpk.h"
#include "devices/storage/cartridge/timex_dck/dck.h"
#include "devices/storage/cartridge/x16_crt/x16_cartridge.h"
#include "media/contents/contents.h"
#include "media/contents/parts.h"
#include "media/contents/roms.h"

#include <cstddef>
#include <format>
#include <memory>
#include <utility>

namespace vitrine::media {
namespace {

using View = std::span<const std::uint8_t>;

Contents crt(View data) {
  const auto cart = devices::read_crt(data);
  Contents c;
  const auto* from = reinterpret_cast<const std::uint8_t*>(cart.name.data());
  c.facts.push_back({"name", tape_text(std::span(from, cart.name.size()))});
  c.facts.push_back({"machine", std::string(cart.machine == "C264"    ? "C16, Plus/4"
                                            : cart.machine == "VIC20" ? "VIC-20"
                                                                      : cart.machine)});
  const auto type = devices::crt_type_name(cart.machine, cart.type);
  c.facts.push_back(
      {"hardware", type.empty() ? std::format("number {}", cart.type) : std::format("{} ({})", type, cart.type)});
  if (cart.machine == "C64") {
    c.facts.push_back({"EXROM", cart.exrom ? "low" : "high"});
    c.facts.push_back({"GAME", cart.game ? "low" : "high"});
  }
  auto files = std::make_unique<TapeFiles>("cartridge");
  static constexpr const char* kChips[] = {"ROM", "RAM", "flash", "EEPROM"};
  for (const auto& chip : cart.chips) {
    add_part(*files, std::format("bank-{:02}-{:04X}.bin", chip.bank, chip.address),
             std::format("{} at {}", chip.type < 4 ? kChips[chip.type] : "chip", address(chip.address)), chip.data);
  }
  if (cart.cut_short) {
    c.problem = "it ends before its last chip does";
  }
  c.files = std::move(files);
  return c;
}

Contents car(View data) {
  const auto cart = devices::read_car(data);
  Contents c;
  const auto* type = devices::car_type(cart.type);
  c.facts.push_back({"hardware", type != nullptr ? std::format("{} ({})", type->name, cart.type)
                                                 : std::format("number {}", cart.type)});
  std::uint32_t sum = 0;
  for (const auto b : cart.rom) {
    sum += b;
  }
  if (type != nullptr && cart.rom.size() < static_cast<std::size_t>(type->kb) * 1024) {
    c.problem = "it is shorter than its hardware's ROM";
  } else if (sum != cart.sum) {
    c.problem = "its checksum is wrong";
  }
  auto files = std::make_unique<TapeFiles>("cartridge");
  add_part(*files, "rom.bin", std::format("{}K", cart.rom.size() / 1024), cart.rom);
  c.files = std::move(files);
  return c;
}

Contents cpr(View data) {
  const auto banks = devices::read_cpc_cartridge(data);
  Contents c;
  auto files = std::make_unique<TapeFiles>("cartridge");
  std::size_t count = 0;
  for (std::size_t i = 0; i < banks.size(); ++i) {
    if (!banks[i].empty()) {
      ++count;
      add_part(*files, std::format("bank-{:02}.bin", i), std::format("bank {}", i), banks[i]);
    }
  }
  c.facts.push_back({"banks", std::format("{} of 16K", count)});
  c.files = std::move(files);
  return c;
}

Contents dck(View data) {
  Contents c;
  auto files = std::make_unique<TapeFiles>("cartridge");
  std::size_t empty = 0;
  for (const auto& chunk : devices::read_dck(data)) {
    if (chunk.data.empty()) {
      ++empty;
      continue;
    }
    const auto* bank = chunk.bank == 0 ? "dock" : chunk.bank == 254 ? "exrom" : "home";
    const auto at = static_cast<std::uint32_t>(chunk.index * devices::kDckChunk);
    add_part(*files, std::format("{}-{:04X}.bin", bank, at),
             std::format("{} at {}", chunk.type == devices::DckChunk::Type::Rom ? "ROM" : "RAM", address(at)),
             chunk.data);
  }
  if (empty != 0) {
    c.facts.push_back({"empty RAM", std::format("{}K", empty * 8)});
  }
  c.files = std::move(files);
  return c;
}

Contents jrc(View data) {
  const auto cart = devices::load_jr_cartridge(data);
  Contents c;
  c.facts.push_back({"address", address(cart.address)});
  auto files = std::make_unique<TapeFiles>("cartridge");
  add_part(*files, "rom.bin", std::format("{}K at {}", cart.bytes.size() / 1024, address(cart.address)), cart.bytes);
  c.files = std::move(files);
  return c;
}

Contents rpk(View data) {
  const auto cart = devices::read_rpk(data);
  Contents c;
  c.facts.push_back({"hardware", cart.board});
  auto files = std::make_unique<TapeFiles>("cartridge");
  for (const auto& [socket, bytes] : cart.sockets) {
    const auto name = socket.substr(0, socket.find("_socket"));
    add_part(*files, name + ".bin", socket == "grom_socket" ? "GROM" : "ROM", bytes);
  }
  c.files = std::move(files);
  return c;
}

Contents x16crt(View data) {
  const auto cart = devices::X16Cartridge::read(data);
  Contents c;
  if (!cart.title.empty()) {
    c.facts.push_back({"title", cart.title});
  }
  if (!cart.author.empty()) {
    c.facts.push_back({"author", cart.author});
  }
  if (!cart.copyright.empty()) {
    c.facts.push_back({"copyright", cart.copyright});
  }
  if (!cart.version.empty()) {
    c.facts.push_back({"version", cart.version});
  }
  auto files = std::make_unique<TapeFiles>("cartridge");
  std::size_t held = 0;
  for (std::size_t index = 0; index < cart.banks.size(); ++index) {
    const auto& bank = cart.banks[index];
    const char* kind = "none";
    if (bank.type == devices::X16Cartridge::BankType::kRom) {
      kind = "ROM";
    } else if (bank.type == devices::X16Cartridge::BankType::kRam ||
               bank.type == devices::X16Cartridge::BankType::kFilledRam) {
      kind = "RAM";
    } else if (bank.type == devices::X16Cartridge::BankType::kBatteryRam ||
               bank.type == devices::X16Cartridge::BankType::kFilledBatteryRam) {
      kind = "battery RAM";
    }
    if (bank.type != devices::X16Cartridge::BankType::kNone) {
      ++held;
    }
    add_part(*files, std::format("bank-{:03}.bin", index), kind, bank.data);
  }
  c.facts.push_back({"banks", std::format("{} of 224 held", held)});
  c.files = std::move(files);
  return c;
}

} // namespace

Contents open_cartridge(const Format& format, View data, std::string_view name) {
  const auto id = format.id;
  return id == "crt"   ? crt(data)
         : id == "car" ? car(data)
         : id == "cpr" ? cpr(data)
         : id == "dck" ? dck(data)
         : id == "jrc" ? jrc(data)
         : id == "rpk" ? rpk(data)
         : id == "x16crt" ? x16crt(data)
         : id == "stc" ? open_rom(format, data.subspan(4), name) // after its empty heading
                       : open_rom(format, data, name);
}

} // namespace vitrine::media
