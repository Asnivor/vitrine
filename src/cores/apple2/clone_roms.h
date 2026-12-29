// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/apple2/firmware_types.h"

#include <string_view>

namespace vitrine::cores::apple2 {

// The ROMs of the machines that weren't Apple's. `choice` is the "clone_rom" setting's value for it, or null where the
// model has only the one; `offset` is its place in the system ROM.
struct CloneRom {
  Model model;
  const char* choice;
  std::size_t offset;
  Rom rom;
};

inline constexpr CloneRom kCloneSystem[] = {
    {Model::Ace100, nullptr, 0x1000, {"ace100", "ace100.rom", "8f2b3f2561788bebc7a805f620ec9e7ade973460", 0x3000}},
    {Model::Ace1000, nullptr, 0x1000, {"ace1000_d0", "1331406.g10", "20067d27eb3b5bb03e7b560e44383e0926e39cbb", 2048}},
    {Model::Ace1000, nullptr, 0x1800, {"ace1000_d8", "1331405.g8", "7cf424e7adbc84a4aa6f11d0132bf494bbb6a247", 2048}},
    {Model::Ace1000, nullptr, 0x2000, {"ace1000_e0", "1331404.g7", "0cd57b4a2a79e0fc7f35619edc1be00952947b82", 2048}},
    {Model::Ace1000, nullptr, 0x2800, {"ace1000_e8", "1331403.g5", "37501be96d36d041667c15d63e0c1eff2f7dd4e9", 2048}},
    {Model::Ace1000, nullptr, 0x3000, {"ace1000_f0", "1331402.g3", "e6bf91ed28464f42b807f798fc6422e5948bf581", 2048}},
    {Model::Ace1000, nullptr, 0x3800, {"ace1000_f8", "1331401.g2", "83d225dc3f1a7bd6901cc24cd02287402022469f", 2048}},
    {Model::Unitron,
     "English",
     0x1000,
     {"unitron_en", "unitron_en.d0", "d17a15868dc875c67061c95ec53a6b2699d3a425", 4096}},
    {Model::Unitron,
     "Portuguese",
     0x1000,
     {"unitron_pt", "unitron_pt.d0", "f6379aba9ac982850edc314c93a393844a3349ef", 4096}},
    {Model::Unitron, nullptr, 0x2000, {"unitron_e0", "unitron.e0", "a2fd1223a3ca0cfee24a6afe66ea3c4c144dd98e", 4096}},
    {Model::Unitron, nullptr, 0x3000, {"unitron_f0", "unitron.f0", "78c57c0e00dfce7fdec9437fe2b4c25def447e5d", 4096}},
    // (the first chip has its halves the other way round: IvelUltra's E000 comes first)
    {Model::IvelUltra,
     nullptr,
     0x1000,
     {"ivelultra_1", "ultra1.bin", "b41da28a40c3a22bc10a954a86716a1a2bae04a4", 8192}},
    {Model::IvelUltra,
     nullptr,
     0x3000,
     {"ivelultra_2", "ultra2.bin", "a5b8adec37da91970c303905b5e2c4d1b715ee4e", 4096}},
    {Model::Mpf3,
     "1.3",
     0x0000,
     {"mpf3_cd13", "rom_cd_u25_mos13_2764.bin", "3f91af61576d15abeb71e6da39bdf6a29c01100d", 8192}},
    {Model::Mpf3,
     "1.3",
     0x2000,
     {"mpf3_ef13", "rom_ef_u26_mos13_2764.bin", "d83e109b121066bd529ef5d16ce9c94aaa28e5e3", 8192}},
    {Model::Mpf3,
     "1.3",
     0x4000,
     {"mpf3_ab13", "rom_ab_u24_mos13_2764.bin", "4a8033ad51b205f01f2b5056d61822391c7548eb", 8192}},
    {Model::Mpf3,
     "1.1",
     0x0000,
     {"mpf3_cd11", "rom_cd_u25_mos11_2764.bin", "af3e0308396aefb6b633d653066bfdb2737ad6f4", 8192}},
    {Model::Mpf3,
     "1.1",
     0x2000,
     {"mpf3_ef11", "rom_ef_u26_mos11_2764.bin", "5617b2a5ffe167aa4bf43dd7a24672b362a737ba", 8192}},
    {Model::Mpf3,
     "1.1",
     0x4000,
     {"mpf3_ab11", "rom_ab_u24_mos11_2764.bin", "72cf1c86c048d554f9ae236e17e6f6dcb88d4de3", 8192}},
    {Model::Cec1, "1.21", 0x0000, {"cec1_121_low", "ceci_u7.alt", "ff9673f628390e9b0fb60732acc72b580200b5ae", 0x8000}},
    {Model::Cec1,
     "1.21",
     0x8000,
     {"cec1_121_high", "ceci_u35.alt", "db1ed69b2ed3280b1c90f76dbd637370d5bc11b0", 0x8000}},
    {Model::Cec1,
     "1.1",
     0x0000,
     {"cec1_11_low", "ceci_u7.tmm24256ap.bin", "a2967b3a9a040a1c47eb0fea9a632b833cd1c060", 0x8000}},
    {Model::Cec1,
     "1.1",
     0x8000,
     {"cec1_11_high", "ceci_u35.tmm24256ap.bin", "f4fd7ceda4c9ab9bc626d6abb76b7fd2b5faf2da", 0x8000}},
    {Model::Cec1,
     "SelfTest",
     0x0000,
     {"cec1_test_low", "ceci_u7.selftest.bin", "d2c716d0eb9f1c70e108d16c6a88d44b894e39fd", 0x8000}},
    {Model::Cec1,
     "SelfTest",
     0x8000,
     {"cec1_11_high", "ceci_u35.tmm24256ap.bin", "f4fd7ceda4c9ab9bc626d6abb76b7fd2b5faf2da", 0x8000}},
    {Model::CecE,
     nullptr,
     0x0000,
     {"cece_low", "cece_u20.rom10.27256.bin", "654588f15910a04934d3579b12c14cc44f8ffd47", 0x8000}},
    {Model::CecE,
     nullptr,
     0x8000,
     {"cece_high", "cece_u14.rom20.27256.bin", "32d8ac440a59dc0d2096eadfca057c27c7ad9cc1", 0x8000}},
    {Model::CecG,
     nullptr,
     0x0000,
     {"cecg_low", "cecg_u28.rom1.27256.bin", "8d184aaa3bfa0cb5f6635f0bd063287356108f5b", 0x8000}},
    {Model::CecG,
     nullptr,
     0x8000,
     {"cecg_high", "cecg_u29.rom2.27256.bin", "3cba4ffed1a34e7a50bed6cd7ba1befff150fd18", 0x8000}},
    {Model::CecM,
     nullptr,
     0x0000,
     {"cecm_low", "cecm_u8_st_27256fi_042f.bin", "77ad9185607d65f05f3379f01445bb3fa33dbade", 0x8000}},
    {Model::CecM,
     nullptr,
     0x8000,
     {"cecm_high", "cecm_u35_st_27256fi_a53a.bin", "72fadc11a0f391973e784a2e6f8ea5156d3305eb", 0x8000}},
    {Model::Cec2000,
     nullptr,
     0x0000,
     {"cec2000_low", "cec2000_u34.rom1.27256.bin", "55febac557de02afc6186ffa5dd2dcc33b58b0ef", 0x8000}},
    {Model::Cec2000,
     nullptr,
     0x8000,
     {"cec2000_high", "cec2000_u41.rom2.27256.bin", "d271a204a782f383783376f536fcc94a06bd81f6", 0x8000}},
    {Model::Tk3000, nullptr, 0x0000, {"tk3000", "tk3000.f4f6", "f163e5753c18ff0e812a448e8da406f102600edf", 0x4000}},
    {Model::Ace2200,
     nullptr,
     0x0000,
     {"ace2200_cd", "franklin_ace2000_rom_u2_p2_rev6.bin", "5bdb10089fbdadaee9772afa1f7439a51289636b", 8192}},
    {Model::Ace2200,
     nullptr,
     0x2000,
     {"ace2200_ef", "franklin_ace2000_rom_u3_p1_rev6.bin", "ec9de6da0ca6b6fd97fbef34eec64bf5c3c1b6c5", 8192}},
    {Model::Ace2200,
     nullptr,
     0x4000,
     {"ace2200_ab", "franklin_ace2000_rom_u1_p3_rev6_franklinrom.bin", "7ac8028bbf8cb7730f432e0bae32e364523555fb",
      8192}},
    {Model::Ace500,
     nullptr,
     0x0000,
     {"ace500", "franklin500-rom.bin", "7f82706adc0bfb5f60c207c81271eb0ba8510a11", 0x8000}},
};

// The Chinese characters, in two chips that take turns: the CEC-I and CEC-M's, and the others'.
inline constexpr Rom kCecCharacters[2][2] = {
    {{"cec_characters_33", "ceci_u33.mx231024-0059.bin", "01c787e150bf1378088a9333ec9338387aae0f50", 0x20000},
     {"cec_characters_34", "ceci_u34.mx231024-0060.bin", "dc4cbe19e202d2afb56998ff04255b3171b58e14", 0x20000}},
    {{"cec_characters_4", "cec_u4.c3001.531000.bin", "6ee445c0e7938e2f5de796daac369eb297915129", 0x20000},
     {"cec_characters_7", "cec_u7.c3002.531000.bin", "a255f7d0756ae67510f0bf325dc88371906df59d", 0x20000}},
};

inline constexpr Rom kAceCharacter{"ace1000_character", "1331409.u7", "e1c11495ee538f658d2918bfece8c4629f60fa13", 4096};
inline constexpr Rom kUnitronCharacter{"unitron_character", "unitron.chr", "2f4f90d90f2f3a8c1fbea304e1072780fb22e698",
                                       4096};
inline constexpr Rom kMpf3Character{"mpf3_character", "rom_video_u20_2732.bin",
                                    "e114dcbb512ec24fb457248c1b53cbd78039ed20", 4096};
inline constexpr Rom kCecCharacter{"cec_character", "cec_u13.9433c-0202.rcl-zh-32.bin",
                                   "58ad0008df72896a18601e090ee0d58155ffa5be", 4096};
inline constexpr Rom kTk3000Character{"tk3000_character", "tk3000.f7", "a7922e2137f95271011042441d80466fba7bb828",
                                      8192};
inline constexpr Rom kFranklinCharacter{"franklin_character", "franklin_ace2000_videorom.bin",
                                        "26ebc4b0d3080311f550090bc1b29807cb22d083", 8192};

inline constexpr Rom kUnitronKeyboard{"unitron_keyboard", "unitron_apii+_keyboard.ic3",
                                      "220cc21d86f1ab63a301ae7a9c5ff0f3f6cddb70", 2048};
inline constexpr Rom kIvelCharacter{"ivelultra_character", "ultra.chr", "479fb3f38a3f7332cef2e8c4856871afe8dc6017",
                                    4096};
inline constexpr Rom kIvelKeyboard{"ivelultra_keyboard", "ultra4.bin", "676b6e775d5159049cae5b6143398ec7b2bf437a",
                                   2048};
inline constexpr Rom kTk3000KeyboardRom{"tk3000_keyboard", "tk3000.e13", "6a127f1458f43a00199d3dde94569b8928f05a53",
                                        8192};
inline constexpr Rom kMpf3KeyboardRom{"mpf3_keyboard", "keyboard_u5_2732.bin",
                                      "ada1fdad2f9503a355d798daec6b56773c802c08", 4096};

} // namespace vitrine::cores::apple2
