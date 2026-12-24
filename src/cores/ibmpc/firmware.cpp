// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/firmware.h"

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <string>

namespace vitrine::cores::ibmpc {
namespace {

// A 16-bit machine has two ROMs side by side, one for the even addresses and one for the odd.
struct Part {
  std::uint32_t address;
  const char* id;
  const char* odd = nullptr;
};

std::optional<std::vector<std::uint8_t>> find(const emu::CoreCreateParams& params, std::string_view id) {
  return params.firmware ? params.firmware(id) : std::nullopt;
}

std::vector<std::uint8_t> load(const emu::CoreCreateParams& params, std::string_view id) {
  if (auto bytes = find(params, id)) {
    return std::move(*bytes);
  }
  for (const emu::FirmwareRequirement& file : firmware_files()) {
    if (file.id == id) {
      throw std::runtime_error("The PC needs its " + file.description + ".");
    }
  }
  throw std::runtime_error("The PC's ROMs are missing.");
}

std::vector<Part> system_roms(Model model, const emu::SettingsValues& settings) {
  switch (model) {
  case Model::kPcjr:
    return {{0xF0000, "ibmpc.pcjr-bios"}};
  case Model::kTandy1000Sx:
    return {{0xF8000, "ibmpc.1000sx-bios"}};
  case Model::kTandy1000Hx:
    return {{0xE0000, "ibmpc.1000hx-bios"}};
  case Model::kTandy1000Tx:
    return {{0xF8000, "ibmpc.1000tx-bios"}};
  case Model::kTandy1000Tl:
    return {{0, "ibmpc.1000tl-rom-even", "ibmpc.1000tl-rom-odd"}};
  case Model::kTandy1000Sl2:
    return {{0, "ibmpc.1000sl2-rom-even", "ibmpc.1000sl2-rom-odd"}};
  case Model::kAt5170:
    if (settings.get_string("bios_5170") == "1984") {
      return {{0xF0000, "ibmpc.5170-bios-1984-even", "ibmpc.5170-bios-1984-odd"}};
    }
    if (settings.get_string("bios_5170") == "1985-11") {
      return {{0xF0000, "ibmpc.5170-bios-1985-11-even", "ibmpc.5170-bios-1985-11-odd"}};
    }
    if (settings.get_string("bios_5170") == "landmark") {
      return {{0xF0000, "ibmpc.5170-landmark-even", "ibmpc.5170-landmark-odd"}};
    }
    return {{0xF0000, "ibmpc.5170-bios-1985-even", "ibmpc.5170-bios-1985-odd"}};
  case Model::kAt286:
    return {{0xF0000, "ibmpc.at286-bios"}};
  case Model::kAt386:
    return {{0xF0000, "ibmpc.at386-bios"}};
  case Model::kAt486:
    return {{0xF0000, settings.get_string("bios_at486") == "award" ? "ibmpc.at486-award-bios" : "ibmpc.at486-bios"}};
  case Model::kPc1640: {
    const std::string& week = settings.get_string("bios_pc1640");
    const char* even = week == "8738"   ? "ibmpc.pc1640-bios-8738-even"
                       : week == "88xx" ? "ibmpc.pc1640-bios-88xx-even"
                                        : "ibmpc.pc1640-bios-8809-even";
    const char* odd = week == "8738"   ? "ibmpc.pc1640-bios-8738-odd"
                      : week == "88xx" ? "ibmpc.pc1640-bios-88xx-odd"
                                       : "ibmpc.pc1640-bios-8809-odd";
    return {{0xFC000, even, odd}, {0xC0000, "ibmpc.pc1640-iga-bios"}};
  }
  case Model::kM24:
    if (settings.get_string("bios_m24") == "att-1.1") {
      return {{0xFC000, "ibmpc.6300-bios-even", "ibmpc.6300-bios-odd"}};
    }
    return {{0xFC000, "ibmpc.m24-bios-even", "ibmpc.m24-bios-odd"}};
  case Model::kPc1512:
    if (settings.get_string("bios_pc1512") == "1986") {
      return {{0xFC000, "ibmpc.pc1512-bios-1986-even", "ibmpc.pc1512-bios-1986-odd"}};
    }
    return {{0xFC000, "ibmpc.pc1512-bios-1987-even", "ibmpc.pc1512-bios-1987-odd"}};
  default:
    break;
  }
  if (model == Model::kXt5160) {
    if (settings.get_string("bios_5160") == "landmark") {
      return {{0xF0000, "ibmpc.5160-basic-1986"}, {0xF8000, "ibmpc.landmark"}};
    }
    if (settings.get_string("bios_5160") == "1982") {
      return {{0xF0000, "ibmpc.5160-basic-1982"}, {0xF8000, "ibmpc.5160-bios-1982"}};
    }
    return {{0xF0000, "ibmpc.5160-basic-1986"}, {0xF8000, "ibmpc.5160-bios-1986"}};
  }
  const std::string& date = settings.get_string("bios_5150");
  std::vector<Part> parts;
  if (date == "landmark") {
    // An image for the XT's larger socket, with the 8 KB four times; BASIC's ROMs stay in theirs.
    parts = {{0xF8000, "ibmpc.landmark"},
             {0xF6000, "ibmpc.5150-basic11-f6"},
             {0xF8000, "ibmpc.5150-basic11-f8"},
             {0xFA000, "ibmpc.5150-basic11-fa"},
             {0xFC000, "ibmpc.5150-basic11-fc"}};
  } else if (date == "1982") {
    parts = {{0xF6000, "ibmpc.5150-basic11-f6"},
             {0xF8000, "ibmpc.5150-basic11-f8"},
             {0xFA000, "ibmpc.5150-basic11-fa"},
             {0xFC000, "ibmpc.5150-basic11-fc"},
             {0xFE000, "ibmpc.5150-bios-1982"}};
  } else {
    parts = {{0xF6000, "ibmpc.5150-basic10-f6"},
             {0xF8000, "ibmpc.5150-basic10-f8"},
             {0xFA000, "ibmpc.5150-basic10-fa"},
             {0xFC000, "ibmpc.5150-basic10-fc"},
             {0xFE000, date == "1981-04" ? "ibmpc.5150-bios-1981-04" : "ibmpc.5150-bios-1981-10"}};
  }
  return parts;
}

} // namespace

Model model_from(std::string_view name) {
  return name == "5160"      ? Model::kXt5160
         : name == "pcjr"    ? Model::kPcjr
         : name == "1000sx"  ? Model::kTandy1000Sx
         : name == "1000hx"  ? Model::kTandy1000Hx
         : name == "1000tx"  ? Model::kTandy1000Tx
         : name == "1000tl"  ? Model::kTandy1000Tl
         : name == "1000sl2" ? Model::kTandy1000Sl2
         : name == "pc1512"  ? Model::kPc1512
         : name == "pc1640"  ? Model::kPc1640
         : name == "m24"     ? Model::kM24
         : name == "5170"    ? Model::kAt5170
         : name == "at286"   ? Model::kAt286
         : name == "at386"   ? Model::kAt386
         : name == "at486"   ? Model::kAt486
                             : Model::kPc5150;
}

std::span<const emu::FirmwareRequirement> firmware_files() {
  // The hashes are MAME's (src/mame/pc/ibmpc.cpp and ibmpcjr.cpp, src/mame/pc/tandy1t.cpp and src/devices/bus/isa).
  static const std::vector<emu::FirmwareRequirement> kFiles{
      {"ibmpc.characters",
       "display adapters' character generator (5788005)",
       true,
       {{"c2a8b10808bf51a3c123ba3eb1e9dd608231916f", 8192, "5788005.u33"}}},
      {"ibmpc.5150-bios-1982",
       "PC BIOS of 27 October 1982 (1501476)",
       true,
       {{"40fce6a94dda4328a8b608c7ae2f39d1dc688af4", 8192, "1501476.u33"}}},
      {"ibmpc.5150-basic11-f6",
       "PC BASIC C1.1, first ROM (5000019)",
       true,
       {{"64769b7a8b60ffeefa04e4afbec778069a2840c9", 8192, "5000019.u29"}}},
      {"ibmpc.5150-basic11-f8",
       "PC BASIC C1.1, second ROM (5000021)",
       true,
       {{"082ae803994048e225150f771794ca305f73d731", 8192, "5000021.u30"}}},
      {"ibmpc.5150-basic11-fa",
       "PC BASIC C1.1, third ROM (5000022)",
       true,
       {{"c9e0529470edf04da093bb8c8ae2536c688c1a74", 8192, "5000022.u31"}}},
      {"ibmpc.5150-basic11-fc",
       "PC BASIC C1.1, fourth ROM (5000023)",
       true,
       {{"5134dd64721cbf093d059ee5d3fd09c7f86604c7", 8192, "5000023.u32"}}},
      {"ibmpc.5150-bios-1981-10",
       "PC BIOS of 19 October 1981 (5700671)",
       false,
       {{"bdb06f846c4768f39eeff7e16b6dbff8cd2117d2", 8192, "5700671.u33"}}},
      {"ibmpc.5150-bios-1981-04",
       "PC BIOS of 24 April 1981 (5700051)",
       false,
       {{"f046058faa016ad13aed5a082a45b21dea43d346", 8192, "5700051.u33"}}},
      {"ibmpc.5150-basic10-f6",
       "PC BASIC C1.0, first ROM (5700019)",
       false,
       {{"7a5db95370194c73b7921f2d69267268c69d2511", 8192, "5700019.u29"}}},
      {"ibmpc.5150-basic10-f8",
       "PC BASIC C1.0, second ROM (5700027)",
       false,
       {{"ca2f126ba69c1613b7b5a4137d8d8cf1db36a8e6", 8192, "5700027.u30"}}},
      {"ibmpc.5150-basic10-fa",
       "PC BASIC C1.0, third ROM (5700035)",
       false,
       {{"89af8138185938c3da3386f97d3b0549a51de5ef", 8192, "5700035.u31"}}},
      {"ibmpc.5150-basic10-fc",
       "PC BASIC C1.0, fourth ROM (5700043)",
       false,
       {{"22fe58bc853ffd393d5e2f98defda7456924b04f", 8192, "5700043.u32"}}},
      {"ibmpc.5160-bios-1982",
       "XT BIOS of 8 November 1982, with part of BASIC (1501512)",
       false,
       {{"6bac726d8d033491d52507278aa388ec04cf8b7e", 32768, "1501512.u18"}}},
      {"ibmpc.5160-basic-1982",
       "XT BASIC of 1982 (5000027)",
       false,
       {{"2aa781a698a21c332398d9bc8503d4f580df0a05", 32768, "5000027.u19"}}},
      {"ibmpc.5160-bios-1986",
       "XT BIOS of 9 May 1986, with part of BASIC (62X0890)",
       false,
       {{"daa61762d3afdd7262e34edf1a3d2df9a05bcebb", 32768, "62x0890.u18"}}},
      {"ibmpc.5160-basic-1986",
       "XT BASIC of 1986 (68X4370)",
       false,
       {{"045e27a70407d89b7956ecae4d275bd2f6b0f8e2", 32768, "68x4370.u19"}}},
      {"ibmpc.fixed-disk-wd",
       "Western Digital WD1002A-WX1's Super BIOS",
       false,
       {{"601d7ceab282394ebab50763c267e915a6a2166a", 8192, "wdbios.rom"}}},
      {"ibmpc.fixed-disk-ibm-1982",
       "IBM Fixed Disk Adapter BIOS of 1982 (5000059, 6359121)",
       false,
       {{"6691be4f6a8d690c696ad8b259708d3e7e87ad89", 8192, "IBM_XEBEC_5000059_1982.BIN"}}},
      {"ibmpc.fixed-disk-ibm-1985",
       "IBM Fixed Disk Adapter BIOS of 1985 (62X0822)",
       false,
       {{"889110955607c9f1d87c99d117c306f808c2bfaf", 8192, "IBM_XEBEC_62X0822_1985.BIN"}}},
      {"ibmpc.landmark",
       "Supersoft/Landmark diagnostics 1.2 for the PC and XT",
       false,
       {{"6691d33f43eddd3b0a6269ef985f5be8705ba55f", 32768, "Supersoft_PCXT_32KB.bin"}}},
      {"ibmpc.pcjr-bios",
       "PCjr BIOS, with cassette BASIC and diagnostics",
       false,
       {{"1f5f7013f18c08ff50d7942e76c4fbd782412414", 65536, "bios.rom"}}},
      {"ibmpc.pcjr-characters",
       "PCjr character generator",
       false,
       {{"ed08559ce2d7f97f68b9f540bddad5b6295294dd", 4096, "cga.chr"}}},
      {"ibmpc.1000sx-bios",
       "Tandy 1000 SX BIOS (8040328)",
       false,
       {{"e79a9ed9e885736e30d9b135557f0e596ce5a70b", 32768, "8040328.u41"}}},
      {"ibmpc.1000hx-bios",
       "Tandy 1000 HX BIOS 02.00.00, with MS-DOS",
       false,
       {{"976af8c04c3f6fde14d7047f6521d302bdc2d017", 131072, "v020000.u12"}}},
      {"ibmpc.1000tx-bios",
       "Tandy 1000 TX BIOS 01.03.00",
       false,
       {{"0b07e87f6843393f7d4ca4634b832b0c0bec304e", 32768, "t1000tx.bin"}}},
      {"ibmpc.1000tl-rom-even",
       "Tandy 1000 TL ROM 01.04.02 with MS-DOS and DeskMate, even addresses (8079037)",
       false,
       {{"91422085ef541fefede8fcc9a454d0538298d087", 262144, "8079037.u55"}}},
      {"ibmpc.1000tl-rom-odd",
       "Tandy 1000 TL ROM 01.04.02 with MS-DOS and DeskMate, odd addresses (8079038)",
       false,
       {{"9416e85cfcf04b18afc2efb8021a1ed79357ad33", 262144, "8079038.u57"}}},
      {"ibmpc.1000sl2-rom-even",
       "Tandy 1000 SL/2 ROM 01.04.04 with MS-DOS and DeskMate, even addresses (8079047)",
       false,
       {{"7deb71f14c2c418400b639d60066ab61b7e9df32", 262144, "8079047.hu1"}}},
      {"ibmpc.1000sl2-rom-odd",
       "Tandy 1000 SL/2 ROM 01.04.04 with MS-DOS and DeskMate, odd addresses (8079048)",
       false,
       {{"10f1a7204f69b82a18bc94a3010c9660aec0c802", 262144, "8079048.hu2"}}},
      {"ibmpc.tandy-characters",
       "Tandy 1000 character generator (8079027)",
       false,
       {{"b63da2a656b6c0a8a32f2be8bdcb51aed983a450", 16384, "8079027.u31"}}},
      {"ibmpc.pc1512-bios-1987-even",
       "Amstrad PC1512 BIOS of 1987, even addresses (40044)",
       false,
       {{"b12fd73cfc35a240ed6da4dcc4b6c9910be611e0", 8192, "40044v2.ic132"}}},
      {"ibmpc.pc1512-bios-1987-odd",
       "Amstrad PC1512 BIOS of 1987, odd addresses (40043)",
       false,
       {{"c376fd1ad23025081ae16c7949e88eea7f56e1bb", 8192, "40043v2.ic129"}}},
      {"ibmpc.pc1512-bios-1986-even",
       "Amstrad PC1512 BIOS of 1986, even addresses (40044)",
       false,
       {{"7781d4717917262805d514b331ba113b1e05a247", 8192, "40044.ic132"}}},
      {"ibmpc.pc1512-bios-1986-odd",
       "Amstrad PC1512 BIOS of 1986, odd addresses (40043)",
       false,
       {{"74002f5cc542df442eec9e2e7a18db3598d8c482", 8192, "40043.ic129"}}},
      {"ibmpc.pc1512-characters",
       "Amstrad PC1512 character generator (40078)",
       false,
       {{"bc8dc4dcedeea5bc1c04986b1f105ad93cb2ebcd", 8192, "40078.ic127"}}},
      {"ibmpc.pc1640-bios-8809-even",
       "Amstrad PC1640 BIOS of week 9 of 1988, even addresses (40044-1)",
       false,
       {{"a055ea7e933d137623c22fe24004e870653c7952", 8192, "40044-1 8809.ic132"}}},
      {"ibmpc.pc1640-bios-8809-odd",
       "Amstrad PC1640 BIOS of week 9 of 1988, odd addresses (40043-1)",
       false,
       {{"447eff2057e682e51b1c7593cb6fad0e53879fa8", 8192, "40043-1 8809.ic129"}}},
      {"ibmpc.pc1640-bios-88xx-even",
       "Amstrad PC1640 BIOS of 1988, version 3.1, even addresses (40044)",
       false,
       {{"e21ae524d5b4d00696d293dbd4fe4d7bca22e277", 8192, "40044 88xx.ic132"}}},
      {"ibmpc.pc1640-bios-88xx-odd",
       "Amstrad PC1640 BIOS of 1988, version 3.1, odd addresses (40043)",
       false,
       {{"dde1a46c8f83e413d7070f1356fc91b9f595a8b6", 8192, "40043 88xx.ic129"}}},
      {"ibmpc.pc1640-bios-8738-even",
       "Amstrad PC1640 BIOS of week 38 of 1987, even addresses (40044)",
       false,
       {{"eea4a8836f966940a88c88de6c5cc14852545f7d", 8192, "40044 8738.ic132"}}},
      {"ibmpc.pc1640-bios-8738-odd",
       "Amstrad PC1640 BIOS of week 38 of 1987, odd addresses (40043)",
       false,
       {{"ac48cb892417d7998d604f3b79756140c554f476", 8192, "40043 8738.ic129"}}},
      {"ibmpc.pc1640-iga-bios",
       "Amstrad PC1640 Internal Graphics Adapter BIOS (40100)",
       false,
       {{"98302006ee38a17c09bd75504cc18c0649174e33", 32768, "40100.ic913"}}},
      {"ibmpc.m24-bios-even",
       "Olivetti M24 BIOS 1.43, even addresses",
       false,
       {{"13423011a9bae3f3193e8c199f98a496cab48c0f", 8192, "olivetti_m24_version_1.43_low.bin"}}},
      {"ibmpc.m24-bios-odd",
       "Olivetti M24 BIOS 1.43, odd addresses",
       false,
       {{"1066dcc849e6289b5ac6372c84a590e456d497a6", 8192, "olivetti_m24_version_1.43_high.bin"}}},
      {"ibmpc.6300-bios-even",
       "AT&T PC 6300 BIOS 1.1, even addresses",
       false,
       {{"51259cf9fd9f6a6855d52730206ff66ad3367ea4", 8192, "AT&T PC 6300 - BIOS ROM - Version 1.1 - Low.bin"}}},
      {"ibmpc.6300-bios-odd",
       "AT&T PC 6300 BIOS 1.1, odd addresses",
       false,
       {{"c2ede7ce4472c77462d1d841e2b47e8b306c563d", 8192, "AT&T PC 6300 - BIOS ROM - Version 1.1 - High.bin"}}},
      {"ibmpc.m24-characters",
       "Olivetti M24 character generator (GO380 258)",
       false,
       {{"ea34ee527c5632d049ec11a7ae0fde9e6dee545f", 4096, "m24 graphics board go380 258 pqbq.bin"}}},
      {"ibmpc.m24-display-prom",
       "Olivetti M24 display timing PROM (GI 9433-0088)",
       false,
       {{"634c2d165d401883a955e144a0abfa2078a47013", 4096, "m24 graphics board go380 gi 9433-0088.bin"}}},
      {"ibmpc.m24-keyboard-controller",
       "Olivetti M24 keyboard controller (TMS7000)",
       false,
       {{"25b4c24e19ff91924c53557c66513ab242d926c6", 2048, "pdbd.tms2516.kbdmcu_replacement_board.10u"}}},
      {"ibmpc.m24-keyboard",
       "Olivetti M24 keyboard (8049)",
       false,
       {{"b5076d40c255e17dc93478e2254ea19aff4918b3", 2048, "m24_8049_int.bin"}}},
      {"ibmpc.5170-bios-1985-even",
       "AT BIOS of 10 June 1985, even addresses (6480090)",
       false,
       {{"18022e93a0412c8477e58f8c61a87718a0b9ab0e", 32768, "6480090.u27"}}},
      {"ibmpc.5170-bios-1985-odd",
       "AT BIOS of 10 June 1985, odd addresses (6480091)",
       false,
       {{"bfa15d2180a1902cb6d38c6eed3740f5617afd16", 32768, "6480091.u47"}}},
      {"ibmpc.5170-bios-1984-even",
       "AT BIOS of 10 January 1984, even addresses (6181028)",
       false,
       {{"3e52cfa6a6a62b4e8576f4fe076c858c220e6c1a", 32768, "6181028.u27"}}},
      {"ibmpc.5170-bios-1984-odd",
       "AT BIOS of 10 January 1984, odd addresses (6181029)",
       false,
       {{"a7b885cfd38710c9bc509da1e3ba9b543a2760be", 32768, "6181029.u47"}}},
      {"ibmpc.5170-bios-1985-11-even",
       "AT BIOS of 15 November 1985, even addresses (61X9266)",
       false,
       {{"8e8e5c863ae3b8c55fd394e345d8cca48b6e575c", 32768, "BIOS_5170_15NOV85_U27_61X9266_27256.BIN"}}},
      {"ibmpc.5170-bios-1985-11-odd",
       "AT BIOS of 15 November 1985, odd addresses (61X9265)",
       false,
       {{"22ed4e2be9f948682891e2fd056a97dbea01203c", 32768, "BIOS_5170_15NOV85_U47_61X9265_27256.BIN"}}},
      {"ibmpc.5170-landmark-even",
       "Supersoft/Landmark diagnostics 1.2 for the AT, even addresses",
       false,
       {{"c4a5310341f346dd072d096152060ef5e4430a7f", 32768, "5170_EVEN_LOW_U27_27256.bin"}}},
      {"ibmpc.5170-landmark-odd",
       "Supersoft/Landmark diagnostics 1.2 for the AT, odd addresses",
       false,
       {{"97a0cf589b93551ed1d03bd622cbc8fd5634512f", 32768, "5170_ODD_HIGH_U47_27256.bin"}}},
      {"ibmpc.at286-bios",
       "AMI 286 BIOS of 9 April 1990 (D286-6061)",
       false,
       {{"9d95da3b40c5f13d096823f383aba099b3a77183", 65536, "ami_d286-6061-040990-k0.bin"}}},
      {"ibmpc.at386-bios",
       "AMI 386 BIOS of 6 June 1992",
       false,
       {{"8289ba36a3dfc3324333b1a834bc6b0402b546f0", 65536, "ami386.bin"}}},
      {"ibmpc.at486-bios",
       "AMI 486 BIOS of 7 July 1991",
       false,
       {{"51b41fa44d92151025fc9ad06e518e906935e689", 65536, "at486.bin"}}},
      // Bit 7 of F000:FFEC is the board maker's option for the mouse. 306gcd00.awd, the same BIOS of 20 November, has
      // it off.
      {"ibmpc.at486-award-bios",
       "Award 486 BIOS 4.50G of 2 November 1994, which has a PS/2 mouse",
       false,
       {{"ee93a2f1ec84a3d67e267d0a490029f9165f1533", 65536, "3073.bin"}}},
      {"ibmpc.ega-bios",
       "Enhanced Graphics Adapter BIOS (6277356)",
       false,
       {{"dc0794499b3e499c5777b3aa39554bbf0f2cc19b", 16384, "6277356.u44"}}},
      {"ibmpc.vga-bios",
       "PS/2 Display Adapter BIOS, a VGA for the AT (90X8941)",
       false,
       {{"dce6491424f1726203776dfae9a967a98a4ba7b5", 32768, "ibm-vga.bin"}}},
      {"ibmpc.et4000-bios",
       "Tseng ET4000AX BIOS",
       false,
       {{"945d405b0fb4b8f26830d495881f8587d90e5ef9", 32768, "et4000.bin"}}},
  };
  return kFiles;
}

RomSet load_roms(Model model, const emu::CoreCreateParams& params) {
  RomSet roms;
  roms.characters = load(params, model == Model::kPcjr     ? "ibmpc.pcjr-characters"
                                 : is_tandy(model)         ? "ibmpc.tandy-characters"
                                 : model == Model::kPc1512 ? "ibmpc.pc1512-characters"
                                 : model == Model::kPc1640 ? "ibmpc.pc1640-iga-bios" // which has its own
                                 : model == Model::kM24    ? "ibmpc.m24-characters"
                                                           : "ibmpc.characters");
  for (const Part& part : system_roms(model, params.sync_settings)) {
    std::vector<std::uint8_t> bytes = load(params, part.id);
    if (part.odd != nullptr) {
      const std::vector<std::uint8_t> odd = load(params, part.odd);
      std::vector<std::uint8_t> both;
      both.reserve(bytes.size() * 2);
      for (std::size_t i = 0; i < std::min(bytes.size(), odd.size()); ++i) {
        both.push_back(bytes[i]);
        both.push_back(odd[i]);
      }
      bytes = std::move(both);
    }
    roms.images.push_back({part.address, std::move(bytes)});
  }
  if (is_later_tandy(model)) {
    // Its last 64 KB, the BIOS, are always at the top of the memory.
    constexpr std::size_t kFixedBytes = 0x10000;
    constexpr std::size_t kHalf = 0x40000;
    roms.paged = std::move(roms.images.front().bytes);
    if (roms.paged.size() != 2 * kHalf) {
      throw std::runtime_error("The Tandy's ROMs should have 256 KB each.");
    }
    if (model == Model::kTandy1000Sl2) {
      std::rotate(roms.paged.begin(), roms.paged.begin() + kHalf, roms.paged.end()); // its address line is inverted
    }
    roms.images.front() = {0xF0000, {roms.paged.end() - kFixedBytes, roms.paged.end()}};
  }
  if (model == Model::kPc1512) {
    // Four sets of characters, which the links for the language choose from; English is the last.
    constexpr std::ptrdiff_t kCharacterSet = 0x800;
    roms.characters.erase(roms.characters.begin(), roms.characters.end() - kCharacterSet);
  }
  if (model == Model::kM24) {
    const std::vector<std::uint8_t> prom = load(params, "ibmpc.m24-display-prom");
    roms.characters.insert(roms.characters.end(), prom.begin(), prom.end());
    roms.controllers = load(params, "ibmpc.m24-keyboard-controller");
    const std::vector<std::uint8_t> keyboard = load(params, "ibmpc.m24-keyboard");
    roms.controllers.insert(roms.controllers.end(), keyboard.begin(), keyboard.end());
  }
  if (is_at(model)) {
    const std::string& video = params.sync_settings.get_string(at_video_setting(model));
    if (video == "ega" || video == "vga" || video == "et4000") {
      roms.images.push_back({0xC0000, load(params, "ibmpc." + video + "-bios")});
      if (video == "ega" && roms.images.back().bytes.front() != 0x55) {
        std::ranges::reverse(roms.images.back().bytes); // the board has its address lines the other way round
      }
    }
  }
  const bool has_slots = model == Model::kPc5150 || model == Model::kXt5160 || is_fast_8086(model);
  if (has_slots) {
    const std::string& adapter = params.sync_settings.get_string("hard_disk");
    if (adapter != "none") {
      roms.images.push_back({0xC8000, load(params, adapter == "ibm-1982"   ? "ibmpc.fixed-disk-ibm-1982"
                                                   : adapter == "ibm-1985" ? "ibmpc.fixed-disk-ibm-1985"
                                                                           : "ibmpc.fixed-disk-wd")});
      // The dump of 1985 has its 4 KB twice. The computer's BIOS would start a second one at C9000h, which then took
      // the first one's INT 13h for the diskettes', so a card answers for no more than its ROM says that it has.
      constexpr std::size_t kLengthUnit = 512;
      std::vector<std::uint8_t>& bytes = roms.images.back().bytes;
      if (bytes.size() > 2 && bytes[2] != 0 && bytes[2] * kLengthUnit < bytes.size()) {
        bytes.resize(bytes[2] * kLengthUnit);
      }
    }
  }
  return roms;
}

} // namespace vitrine::cores::ibmpc
