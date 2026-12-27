// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/psion3/models.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::cores::psion3 {
namespace {

constexpr std::size_t k128K = 0x20000;
constexpr std::size_t k256K = 0x40000;
constexpr std::size_t k512K = 0x80000;
constexpr std::size_t k1M = 0x100000;
constexpr std::size_t k2M = 0x200000;

constexpr int kSlow = 3'840'000;
constexpr int kFast = 7'680'000;
constexpr int kFastest = 27'648'000;

constexpr Model kModels[] = {
    {"3a2", "Series 3a, 2 MB (1995)", "3a", Board::Three, KeyboardKind::Series3a, "3.40", k2M, kFast, 480, 160, 2,
     "psion3"},
    {"3a", "Series 3a (1993)", "3a", Board::Three, KeyboardKind::Series3a, "3.22", k512K, kFast, 480, 160, 2, "psion3"},
    {"3", "Series 3 (1991)", "3", Board::FirstThree, KeyboardKind::Series3, "1.91m", k256K, kSlow, 240, 80, 2,
     "psion3"},
    {"3s", "Series 3s (1994)", "3s", Board::FirstThree, KeyboardKind::Series3s, "1.91", k256K, kSlow, 240, 80, 2,
     "psion3"},
    {"3c", "Series 3c (1996)", "3c", Board::Three, KeyboardKind::Series3c, "5.20", k2M, kFast, 480, 160, 2, "psion3"},
    {"3mx", "Series 3mx (1998)", "3mx", Board::Three, KeyboardKind::Series3c, "6.16", k2M, kFastest, 480, 160, 2,
     "psion3"},
    {"pocketbook", "Acorn Pocket Book (1992)", "Pocket Book", Board::FirstThree, KeyboardKind::PocketBook, "1.91a",
     k256K, kSlow, 240, 80, 2, "psion3", "psion3.pocketbook.spell", 0},
    {"pocketbook2", "Acorn Pocket Book II (1994)", "Pocket Book II", Board::Three, KeyboardKind::PocketBook2, "1.30a",
     k1M, kFast, 480, 160, 2, "psion3"},
    {"siena", "Siena (1996)", "Siena", Board::Siena, KeyboardKind::Siena, "4.20", k512K, kFast, 240, 160, 1, "psion3"},
    {"workabout", "Workabout (1995)", "Workabout", Board::Workabout, KeyboardKind::Workabout, "2.40", k1M, kFast, 240,
     100, 2, "psionhandheld"},
    {"workaboutmx", "Workabout mx (1998)", "Workabout mx", Board::WorkaboutMx, KeyboardKind::WorkaboutMx, "7.20", k2M,
     kFastest, 240, 100, 2, "psionhandheld"},
    {"hc100", "HC 100 (1991)", "HC 100", Board::Handheld, KeyboardKind::Handheld, "1.72", k128K, kSlow, 160, 80, 2,
     "psionhandheld"},
    {"hc110", "HC 110 (1991)", "HC 110", Board::Handheld, KeyboardKind::Handheld, "1.72", k256K, kSlow, 160, 80, 2,
     "psionhandheld"},
    {"hc120", "HC 120 (1991)", "HC 120", Board::Handheld, KeyboardKind::Handheld, "1.72", k512K, kSlow, 160, 80, 2,
     "psionhandheld"},
    {"mc200", "MC 200 (1989)", "MC 200", Board::Laptop, KeyboardKind::Laptop, "2.12", k128K, kFast, 640, 200, 4,
     "psionmc", "psion3.mc200.disk", 2},
    {"mc400", "MC 400 (1989)", "MC 400", Board::Laptop, KeyboardKind::Laptop, "2.12", k256K, kFast, 640, 400, 4,
     "psionmc", "psion3.mc400.disk", 2},
    {"mcword", "MC Word (1992)", "MC Word", Board::Laptop, KeyboardKind::Laptop, "2.60", k256K, kFast, 640, 400, 4,
     "psionmc", "psion3.mcword.disk", 2},
};

const std::vector<Rom>& all_roms() {
  static const std::vector<Rom> kRoms = {
      {"3a2", "3.40", "Version 3.40, English", {{"psion3.3a.340", "3eb4e7f1fc5611a4d6e65d27d336969ebae94395", k2M}}},
      {"3a2",
       "3.40us",
       "Version 3.40, American",
       {{"psion3.3a.340us", "9dfcb02af268797a15b070ac62e29689f2d18c86", k2M}}},
      {"3a2", "3.40i", "Version 3.40, Italian", {{"psion3.3a.340i", "c4ed29db1c799fda53acf909a5ef553b4953dc32", k2M}}},
      {"3a2", "3.41g", "Version 3.41, German", {{"psion3.3a.341g", "fbb9c3356cf8b1d89b8cf50fc12175568c74ce3e", k2M}}},
      {"3a2", "3.43r", "Version 3.43, Russian", {{"psion3.3a.343r", "24953197f5175596593e5e4045846812ca9b82e3", k2M}}},
      {"3a", "3.22", "Version 3.22, English", {{"psion3.3a.322", "c1a320b43280cfdb74fc1cb1363fca88dd187487", k1M}}},
      {"3",
       "1.91m",
       "Version 1.91, English, French, German, Spanish, Italian",
       {{"psion3.3.191", "cf427216e37930e5edf33fe6c29b551d12e3971a", k512K}}},
      {"3",
       "1.80m",
       "Version 1.80, English, French, German, Italian",
       {{"psion3.3.180", "b349465683ecaebc31b4188469b7c73c7eec00f8", k512K}}},
      {"3",
       "1.77",
       "Version 1.77, English",
       {{"psion3.3.177.1", "1b3f7b2da9cc2f189e88a9aa01fdb6fad7598925", k128K, 2},
        {"psion3.3.177.2", "48cce7dd219fb776bffe247c48ba070a89bff121", k256K}}},
      {"3s", "1.91", "Version 1.91, English", {{"psion3.3s.191", "582ffba8ec81960b2db283ef0c280a6d8444414f", k512K}}},
      {"3c", "5.20", "Version 5.20, English", {{"psion3.3c.520", "23e7570ddbecbfd50953ce6a6b7ead7128814402", k2M}}},
      {"3c", "5.23g", "Version 5.23, German", {{"psion3.3c.523g", "0fb0a0a2c713d007b564b9ea9213cff95765495d", k2M}}},
      {"3mx", "6.16", "Version 6.16, English", {{"psion3.3mx.616", "8c657414513ed57ccf6beddc65dca1fe5ab600fb", k2M}}},
      {"3mx", "6.17d", "Version 6.17, Dutch", {{"psion3.3mx.617d", "7fee6ac2d386f61c7a01cf91033a79a9c2532c6e", k2M}}},
      {"3mx", "6.20f", "Version 6.20, French", {{"psion3.3mx.620f", "26588937d811adf08b973a0188927707d1f6a6e4", k2M}}},
      {"pocketbook",
       "1.91a",
       "Version 1.91, Acorn's",
       {{"psion3.pocketbook.191", "9db07b3de9bcb9cc0c56c9a6fb35b9653eba68b3", k512K}}},
      {"pocketbook2",
       "1.30a",
       "Version 1.30, Acorn's",
       {{"psion3.pocketbook2.130", "2d29a7ac5ec4d6bf63bd7d93cc3763e0f9763136", k2M}}},
      {"siena",
       "4.20",
       "Version 4.20, English",
       {{"psion3.siena.420", "fe0e46540e0aac5aabb2dd1b96689da41e8f55fb", k1M}}},
      {"siena",
       "4.08",
       "Version 4.08, English",
       {{"psion3.siena.408", "250f43d327fbd5eea0b6ac4a7d7f514072b738f4", k1M}}},
      {"siena",
       "4.21f",
       "Version 4.21, French",
       {{"psion3.siena.421f", "d1e12b305cd2de7dbf6b1a342adb7bf196d7abcb", k1M}}},
      {"workabout",
       "2.40",
       "Version 2.40",
       {{"psion3.workabout.240", "d155edf7995c2a799525b53079fff9fb68789f0f", k2M}}},
      {"workabout",
       "1.00",
       "Version 1.00",
       {{"psion3.workabout.100", "316fdc6c54629470f1af3295c46a2e7d58ebdca9", k1M}}},
      {"workabout",
       "0.24",
       "Version 0.24, a test version",
       {{"psion3.workabout.024", "5c35eea431f975cdefc770697a88fe62a1e7af7f", k2M}}},
      {"workaboutmx",
       "7.20",
       "Version 7.20",
       {{"psion3.workaboutmx.720", "9d8aa1e45f52e7fcb52d6e81ac47f60d1104c35d", k2M}}},
      {"hc100,hc110,hc120",
       "1.72",
       "Version 1.72",
       {{"psion3.hc.172.1", "a9348eeb223cdc767e434ec34beae546defab108", k128K, 2},
        {"psion3.hc.172.2", "c6154cd948260729e079c47dea47def5cdc99a36", k128K, 2}}},
      {"hc100,hc110,hc120",
       "1.70",
       "Version 1.70",
       {{"psion3.hc.170.1", "e49273a3d97d5ffb9f9b5958ad031aeedb40af01", k128K, 2},
        {"psion3.hc.170.2", "61344cd38928183b0e2c58ebfe92984518d8e731", k128K, 2}}},
      {"hc100,hc110,hc120",
       "1.64",
       "Version 1.64",
       {{"psion3.hc.164.1", "80d01396a626387e662ffb8da746eb863a040072", k128K, 2},
        {"psion3.hc.164.2", "ef1a9cb651bf8020a6428f0044c01d8603ac225f", k128K, 2}}},
      {"mc200,mc400",
       "2.12",
       "Version 2.12",
       {{"psion3.mc.212.low", "50a01bbd653bbdffb59e37753a3ddd8c1f677ca5", k128K},
        {"psion3.mc.212.high", "3d31b36daa239b0b80ec74855ecfa59fb05c9aaa", k128K}},
       true},
      {"mc400",
       "1.26",
       "Version 1.26",
       {{"psion3.mc.126.low", "8a89a3aa1811e3e41da0e3849c9d98ad61362b33", k128K},
        {"psion3.mc.126.high", "dd630d5905601217dfbae183d3df621f98a82fd3", k128K}},
       true},
      {"mcword",
       "2.60",
       "Version 2.60, English",
       {{"psion3.mcword.260.low", "18bed2f8dfde458953eca2d0c21c4a94ba83bdf1", k128K},
        {"psion3.mcword.260.high", "751d9efd44c4bedaad77ef2ef8a16605eb88787c", k128K}},
       true},
      {"mcword",
       "2.60g",
       "Version 2.60, German",
       {{"psion3.mcword.260g.low", "b84de4c30c78aa6cb9f453ebbe54bf53ae00a842", k128K},
        {"psion3.mcword.260g.high", "9aa665e4e6bc111ffb4bd24c0eeb7da91962e902", k128K}},
       true},
  };
  return kRoms;
}

constexpr Chip kFittedDisks[] = {
    {"psion3.pocketbook.spell", "560a425a19b3f3d12da9a0e2127f2c67aa829082", k512K},
    {"psion3.mc200.disk", "a4ae14bfb30525033e681558e0aa5e4c5b21c62e", k128K},
    {"psion3.mc400.disk", "2ba5dcdb07986f53ac97ca2e397ded0fc839a70a", k128K},
    {"psion3.mcword.disk", "5bc99c5430ad631dd094a0f99c2963a8c32b0556", k256K},
};

} // namespace

bool Rom::made_for(std::string_view model) const {
  std::string_view rest = models;
  while (!rest.empty()) {
    const std::size_t comma = std::min(rest.find(','), rest.size());
    if (rest.substr(0, comma) == model) {
      return true;
    }
    rest.remove_prefix(std::min(comma + 1, rest.size()));
  }
  return false;
}

std::span<const Model> models() { return kModels; }

const Model& find_model(std::string_view id) {
  const auto* found = std::ranges::find(kModels, id, &Model::id);
  if (found == std::end(kModels)) {
    throw std::runtime_error("There is no such Psion: " + std::string(id));
  }
  return *found;
}

std::span<const Rom> roms() { return all_roms(); }
std::span<const Chip> fitted_disks() { return kFittedDisks; }

const Rom& find_rom(const Model& model, std::string_view version) {
  const Rom* usual = nullptr;
  for (const Rom& rom : all_roms()) {
    if (!rom.made_for(model.id)) {
      continue;
    }
    if (rom.version == version) {
      return rom;
    }
    if (rom.version == model.default_rom) {
      usual = &rom;
    }
  }
  if (usual == nullptr) {
    throw std::runtime_error("No ROM is known for the " + std::string(model.label));
  }
  return *usual;
}

} // namespace vitrine::cores::psion3
