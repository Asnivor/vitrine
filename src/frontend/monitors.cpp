// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/monitors.h"

#include "frontend/handheld_bezels.h"

#include "host/core_settings.h"

#include <algorithm>
#include <cstring>
#include <format>
#include <map>
#include <utility>

namespace vitrine::frontend {

Screen machine_screen(const emu::CoreFactory& factory, const emu::SettingsValues& sync) {
  const auto* models = host::model_field(factory);
  const std::string model = models != nullptr ? std::string(sync.get_string(models->key)) : std::string{};
  return {factory.flat_screen(model), factory.lcd_dots(model)};
}

BezelTube screen_tube(const BezelModel* monitor, const Screen& screen, bool mask) {
  if (screen.flat) {
    return BezelTube{.mask = BezelTube::Lcd, .dots = screen.dots};
  }
  return monitor != nullptr && (mask || monitor->tube.mask == BezelTube::Lcd) ? monitor->tube : BezelTube{};
}

const BezelModel* machine_monitor(std::string_view core, const emu::SettingsValues& sync,
                                  const emu::SettingsValues& settings) {
  // the machine's own: a CPC's is what its settings say it is plugged into (Monitor or TV); on Auto,
  // the CTM644, the Plus range's white monitor, or the GX4000's white TV
  if (core == "amstradcpc") {
    const auto& model = sync.get_string("machine");
    const auto& display = settings.get_string("display");
    if (display == "Auto") {
      return find_bezel(model == "GX4000"                                 ? "whitetv"
                        : model == "Aleste520EX"                          ? "tv" // (its manual: a television)
                        : model == "CPC464Plus" || model == "CPC6128Plus" ? "plus"
                                                                          : "ctm644");
    }
    return find_bezel(display == "GT65"      ? "gt65"
                      : display == "Plus"    ? "plus"
                      : display == "TV"      ? "tv"
                      : display == "WhiteTV" ? "whitetv"
                                             : "ctm644");
  }
  if (core == "c64") {
    // the period monitors (docs/research/commodore-monitors.md): on Auto, the 1702 for a breadbin, the
    // 1084S for a C64C
    const auto& display = settings.get_string("display");
    if (display == "Auto") {
      const auto& model = sync.get_string("model");
      return find_bezel(model == "C64cNtsc" || model == "C64cPal" || model == "C64Gs" ? "c1084s" : "c1702");
    }
    return find_bezel(display == "1701" ? "c1701" : display == "1084S" ? "c1084s" : display == "TV" ? "tv" : "c1702");
  }
  if (core == "amiga") {
    // the period monitors (the core's Monitor setting): on Automatic, each model's usual one
    std::string display = settings.get_string("monitor");
    if (display == "auto") {
      const auto& model = sync.get_string("model");
      display = model == "a500plus" || model == "a600"  ? "1084S-D"
                : model == "a1200"                      ? "1085S"
                : model == "a4000"                      ? "1942"
                : model == "a3000" || model == "a3000t" ? "1950"
                : model == "a1000"                      ? "1080"
                : model == "cd32" || model == "cdtv"    ? "TV"
                                                        : "1084S";
    }
    static const std::map<std::string, std::string, std::less<>> kAmigaBezels{
        {"1080", "c1080"},   {"1081", "c1081"},    {"1084S", "c1084s"}, {"1084S-D", "c1084sd"},
        {"1083S", "c1083s"}, {"1085S", "c1085s"},  {"1942", "c1942"},   {"1950", "c1950"},
        {"1960", "c1960"},   {"CM8833", "cm8833"}, {"TV", "tv"}};
    const auto it = kAmigaBezels.find(display);
    return find_bezel(it != kAmigaBezels.end() ? it->second : "c1084s");
  }
  if (core == "cbm2") {
    // the 80-column B/CBM machines' green monitor (the CBM case), or a Commodore colour monitor for the P500
    const auto& model = sync.get_string("model");
    return find_bezel(model == "P500" || model == "P500P" ? "c1702" : "cbm8032");
  }
  if (core == "pet") {
    // its own screen: the 2001's white hood, or the later CBM hood (with "Model 8032" on the 80-column machines)
    const auto& model = sync.get_string("model");
    return find_bezel(model == "2001" ? "pet2001" : model == "8032" || model == "8096" ? "cbm8032" : "cbm");
  }
  if (core == "vic20") {
    // the VIC-20 through its modulator, a TV (on Auto too); or Commodore's monitors
    const auto& display = settings.get_string("display");
    return find_bezel(display == "1701" ? "c1701" : display == "1702" ? "c1702" : "tv");
  }
  if (core == "atarist") {
    if (sync.get_string("monitor") == "panel") {
      return find_bezel("stacy"); // its own lid
    }
    return find_bezel(sync.get_string("monitor") == "mono" ? "sm124" : "sc1224");
  }
  if (core == "atari030") {
    return find_bezel("vga14"); // Atari's PTC1426 was a 14-inch VGA monitor from another maker
  }
  if (core == "falcon030") {
    // Atari's colour monitor of the time was the SC1435, the SC1224's successor
    const auto& monitor = sync.get_string("monitor");
    return find_bezel(monitor == "vga" ? "vga14" : monitor == "mono" ? "sm124" : monitor == "tv" ? "tv" : "sc1224");
  }
  if (core == "archimedes") {
    return find_bezel("akf12");
  }
  if (core == "acornsys") {
    // the System 1's picture is its own front; the others had whatever monitor was to hand
    return find_bezel(sync.get_string("model") == "system1" ? "off" : "cub");
  }
  if (core == "riscpc") {
    return find_bezel("vga14"); // the later AKF monitors were other makers' VGA ones
  }
  if (core == "mac") {
    // the screen is built into the machine: its own face
    const auto& model = sync.get_string("model");
    if (model == "ii" || model == "iix" || model == "iicx" || model == "iici" || model == "lc" || model == "lc2" ||
        model == "q700") {
      return find_bezel("applergb"); // the AppleColor High-Resolution RGB Monitor, in the IIGS monitor's style
    }
    if (model == "classic") {
      return find_bezel("macclassic");
    }
    if (model == "portable" || model == "pb100") {
      return find_bezel(model == "portable" ? "macportable" : "powerbook100"); // their own lids
    }
    return find_bezel(model == "se" || model == "sefdhd" || model == "se30" ? "macse"
                      : model == "plus"                                     ? "macplus"
                                                                            : "macintosh");
  }
  if (core == "lisa") {
    return find_bezel("lisa"); // built in too
  }
  if (core == "apple1") {
    return find_bezel("bwtv"); // its owner's television, through a modulator, or a video monitor
  }
  if (core == "apple3") {
    // Apple's own was the Monitor III, green, whose place its Monitor II takes; in colour, an RGB one
    return find_bezel(settings.get_string("monitor") == "colour" ? "applergb" : "applemonitor2");
  }
  if (core == "apple2gs") {
    return find_bezel("applergb"); // the AppleColor RGB Monitor sold with it
  }
  if (core == "ql") {
    return find_bezel("cub"); // Microvitec made the QL its own version of the Cub, the 1451/DQ3
  }
  if (core == "dmv") { // its own case has the screen in it, and isn't drawn yet
    return find_bezel(sync.get_string("video") == "colour" ? "cm8833" : "bwtv");
  }
  if (core == "tandy2000") {
    return find_bezel("ibm5153"); // Tandy's CM-1 isn't drawn yet
  }
  if (core == "rainbow") {
    // Digital's colour VR241 looked like the VR201, larger; no photograph of it was at hand.
    const auto& monitor = settings.get_string("monitor");
    return find_bezel(monitor == "colour" || monitor == "both" ? "vga14" : "vr201");
  }
  if (core == "mbc55x") {
    return find_bezel(settings.get_string("socket") == "monochrome" ? "ibm5151" : "ibm5153");
  }
  if (core == "poisk") {
    return find_bezel("ibm5153"); // both have a CGA's socket
  }
  if (core == "ibmpc") {
    const auto& model = sync.get_string("model");
    if (model == "pcjr" || model.starts_with("1000")) {
      // IBM's 4863 and Tandy's CM-5 were 5153s in other cases.
      return find_bezel(sync.get_string("video_jr") == "cga" ? "ibm5153" : "c1702");
    }
    if (model == "pc1512") {
      return find_bezel("ibm5153"); // the nearest there is to Amstrad's own PC-CM
    }
    if (model.starts_with("es184") || model.starts_with("iskra")) {
      const bool green = model == "es1840" && sync.get_string("video_es") == "mda";
      return find_bezel(green ? "ibm5151" : "ibm5153"); // their own aren't modelled
    }
    if (model == "m24") {
      return find_bezel("ibm5153"); // a colour monitor of 400 lines, whose case is not modelled
    }
    if (model == "pc1640") {
      // The same goes for its PC-ECD, PC-MD and PC-CD.
      const auto& display = sync.get_string("video_pc1640");
      return find_bezel(display == "ecd" ? "ibm5154" : display == "hercules" ? "ibm5151" : "ibm5153");
    }
    const bool clone = model == "at286" || model == "at386" || model == "at486";
    const auto& video = sync.get_string(clone ? "video_at" : model == "5170" ? "video_5170" : "video");
    if (video == "vga" || video == "et4000") {
      return find_bezel("vga14");
    }
    if (video == "ega") {
      return find_bezel("ibm5154");
    }
    if (video == "mda" || video == "hercules") {
      return find_bezel("ibm5151");
    }
    return find_bezel(video == "cga" ? "ibm5153" : "c1702"); // a composite monitor of the time
  }
  if (core == "x68000") {
    return find_bezel("cz603d");
  }
  if (core == "pc98" || core == "pc88va") {
    return find_bezel("pckd854");
  }
  if (core == "fmtowns") {
    // an RGB display; the Marty is a console for the television
    return find_bezel(sync.get_string("model") == "marty" ? "tv" : "cm8833");
  }
  if (core == "bbcmicro" || core == "electron") {
    // the Microvitec Cub, the school BBC's; through the modulator, a TV (the Electron's on Auto: most were on one)
    const auto& display = settings.get_string("display");
    return find_bezel(display == "TV" ? "tv" : "cub");
  }
  if (core == "c16") {
    // the C16/Plus/4 on a TV through its modulator, or Commodore's 1702 or 1084S; clean, no case drawn
    const auto& display = settings.get_string("display");
    return find_bezel(display == "TV" ? "tv" : display == "1702" ? "c1702" : display == "1084S" ? "c1084s" : "off");
  }
  if (core == "apple2") {
    // Automatic: in colour a TV (as most were), a monochrome screen Apple's own: the Monitor IIc on a IIc, else
    // the Monitor II. Monitor: Apple's in colour too, the AppleColor Composite Monitor IIe.
    const auto& display = settings.get_string("display");
    const bool colour = settings.get_string("colour") == "NTSC";
    if (display == "TV" || (colour && display != "Monitor")) {
      return find_bezel("tv");
    }
    const auto& model = sync.get_string("model");
    if (model != "II" && model != "II+" && model != "IIe" && model != "Enhanced IIe" && model != "IIc" &&
        model != "IIc Plus") {
      return find_bezel(colour ? "cm8833" : "gt65"); // the other makers' machines had other makers' monitors
    }
    if (colour) {
      return find_bezel("applecolor");
    }
    return find_bezel(model.starts_with("IIc") ? "applemonitor2c" : "applemonitor2");
  }
  if (core == "tvc") {
    // the Videoton TV-Computer was sold as a TV computer (its modulator fed the family television);
    // its RGB socket could drive a monitor as well
    return find_bezel("tv");
  }
  if (core == "pc6001" || core == "pc88" || core == "fm7" || core == "fm11" || core == "kc85" || core == "bml3") {
    return find_bezel("cm8833"); // RGB monitor
  }
  if (core == "microtan") {
    // The Microtan's 256 x 256 monochrome picture sat in a black-and-white monitor or TV.
    return find_bezel("bwtv");
  }
  if (core == "adam") {
    // the Adam's monitor/TV: a period television (it also has an RGB monitor output)
    return find_bezel("tv");
  }
  if (core == "x1") {
    return find_bezel("tv"); // Sharp CZ-800D display TV
  }
  if (core == "mz80b") {
    return find_bezel(sync.get_string("model") == "MZ-2200" ? "tv" : "gt65");
  }
  if (core == "mz2500") {
    return find_bezel("cm8833"); // Sharp's colour RGB monitor
  }
  if (core == "mz") {
    const auto model = sync.get_string("model");
    return find_bezel(model == "MZ-80K" || model == "MZ-80A" ? "gt65" : "tv");
  }
  if (core == "exl100") {
    return find_bezel("tv"); // the EXL 100 and Exeltel drive a television
  }
  if (core == "microbee") {
    // a period monitor or television; the 16K Standard's picture could be fed to either
    return find_bezel("tv");
  }
  if (core == "hector") {
    // the Interact family computer used the family TV; the later Micronique machines drove a colour RGB monitor
    return find_bezel(sync.get_string("model") == "interact" ? "tv" : "cm8833");
  }
  if (core == "msx") {
    // a TV, as most were; Philips' MSX computers came with its colour monitor in Europe
    return find_bezel(settings.get_string("display") == "Monitor" ? "cm8833" : "tv");
  }
  if (core == "sc3000" || core == "crvision" || core == "nabu") {
    // Sega's computer and consoles, and the CreatiVision family, went through the aerial socket to the family
    // television
    return find_bezel("tv");
  }
  if (core == "radio86rk") {
    // The Radio-86RK plugged into a television through its video modulator.
    return find_bezel("tv");
  }
  if (core == "aquarius") {
    // The Aquarius had no monitor of its own: it plugged into the family television.
    return find_bezel("tv");
  }
  if (core == "cgenie") {
    // EACA sold no monitor of its own: a period colour TV
    return find_bezel("tv");
  }
  if (core == "svi") {
    // the SVI computers were sold to plug into a TV; a monitor on its video output too
    return find_bezel(
        settings.get_string("display") == "Monitor" || settings.get_string("screen") == "Monitor" ? "cm8833" : "tv");
  }
  if (core == "atari800") {
    // a silver colour TV with a monitor input, as in a photograph of an 800 XL set-up; on the monitor socket the
    // Commodore 1702, the monitor Atari owners used (Atari never sold one for its 8-bit computers)
    return find_bezel(settings.get_string("display") == "Monitor" ? "c1702" : "silvertv");
  }
  if (core == "zx80" || core == "zx81" || core == "jupace" || core == "ti992") {
    // a black-and-white portable TV: the picture was black and white, and so were most of the sets
    return find_bezel("bwtv");
  }
  if (core == "super80") {
    // Dick Smith's kit computer was usually shown on a monochrome monitor or a portable TV
    return find_bezel("bwtv");
  }
  if (core == "oric") {
    // the Oric through its modulator, a TV; on its RGB socket or clean, no case drawn
    return find_bezel(settings.get_string("display") == "TV" ? "tv" : "off");
  }
  if (core == "vtech") {
    // the Laser/VZ through its modulator, on a TV of the period
    return find_bezel("tv");
  }
  if (core == "vg5000") {
    // a TV through the machine's SCART RGB socket, sharp like a monitor
    return find_bezel("tv");
  }
  if (core == "p2000t") {
    // the P2000T on a colour TV through its modulator; the P2000M's own monochrome monitor
    return find_bezel(sync.get_string("model") == "P2000M" ? "bwtv" : "tv");
  }
  if (core == "dragonbeta") {
    return find_bezel("cm8833"); // no monitor was ever sold for it: a colour RGB one of the time
  }
  if (core == "dragon") {
    // a Dragon or a CoCo 2 through its modulator, on a TV; a CoCo 3 on its own CM-8 (RGB) or a TV (composite)
    const auto& model = sync.get_string("model");
    if (model == "CoCo3" || model == "CoCo3PAL") {
      return find_bezel(settings.get_string("signal") == "Composite" ? "tv" : "cm8");
    }
    return find_bezel("tv");
  }
  if (core == "c128") {
    // the 1084S, sold for the C128's 80 columns as well as its 40 (as the 1902, of which no free photograph was found)
    return find_bezel("c1084s");
  }
  if (core == "c65") {
    // its RGBA socket's cable went to Commodore's own monitors: the 1084S
    return find_bezel("c1084s");
  }
  if (core == "pcw") {
    // the monitor unit with the drives beside the tube: one drive (the 8256), two (the 8512), or the paper-white
    // 9000 series' (one drive)
    const auto& model = sync.get_string("model");
    return find_bezel(model == "PCW8256" ? "pcw8256" : model == "PCW8512" ? "pcw8512" : "pcw9512");
  }
  if (core == "pcw16") {
    return find_bezel("vga14"); // its own monitor was a paper white one of that size and kind
  }
  if (core == "abc80") {
    return find_bezel("bwtv"); // its monitor was one of Luxor's black-and-white televisions without the tuner
  }
  if (core == "abc800") {
    // Luxor's own monitors, the colour ABC 812 and the yellow ABC 815, have no drawing: the nearest cases stand in
    const auto& model = sync.get_string("model");
    return find_bezel(model == "abc800c" || model == "abc806" ? "cm8833" : "ibm5151");
  }
  if (core == "atom") {
    return find_bezel("bwtv"); // sold for a black-and-white TV
  }
  if (core == "apricot" && sync.get_string("model").starts_with("f")) {
    return find_bezel("tv"); // colour, on ACT's monitor or a TV
  }
  if (core == "apricot" && sync.get_string("model") == "portable") {
    return nullptr; // its own flat display, which hasn't been drawn yet
  }
  if (core == "apricot" || core == "victor9000") {
    return find_bezel("ibm5151"); // their own monitors were green ones too
  }
  if (core == "z100") {
    return find_bezel("tv"); // Zenith's own ZVM-133 colour monitor isn't drawn
  }
  if (core == "octopus") { // LSI sold it with either kind
    return find_bezel(sync.get_string("display") == "mono" ? "ibm5151" : "cm8833");
  }
  if (core == "nimbus") {
    return find_bezel("cm8833"); // an RGB monitor of the kind that schools had with it
  }
  if (core == "mindset") {
    return find_bezel("c1702"); // sold with a monitor of its own and for American televisions
  }
  if (core == "rc759") {
    return find_bezel("cm8833"); // Regnecentralen's own colour monitor was a Philips
  }
  if (core == "compis") {
    return find_bezel("ibm5151"); // its own monitor was a green one too
  }
  if (core == "yes") {
    const auto& monitor = sync.get_string("monitor");
    return find_bezel(monitor == "mono" ? "ibm5151" : monitor == "colour" ? "cm8833" : "tv");
  }
  if (core == "specialist") {
    // built for a black-and-white TV; the colour boards and the MX need a colour one
    const bool colour = sync.get_string("model") == "specialist-mx" || sync.get_string("colour") != "none";
    return find_bezel(colour ? "tv" : "bwtv");
  }
  if (core == "videobrain") {
    return find_bezel("tv"); // an aerial lead
  }
  if (core == "compucolor") {
    return find_bezel("tv"); // built into a 13-inch colour television
  }
  if (core == "apf") {
    return find_bezel("tv"); // an aerial lead, the Imagination Machine's too
  }
  if (core == "sms" && sync.get_string("model").starts_with("gg")) {
    return nullptr; // the Game Gear's own screen
  }
  if (core == "astrocade" || core == "uzebox" || core == "pcengine" || core == "mps7600" || core == "mm57100" || core == "channelf" ||
      core == "studio2" || core == "sv8000" || core == "atari2600" || core == "vc4000" || core == "arcadia" ||
      core == "coleco" || core == "bbcbc" || core == "atari5200" || core == "myvision" || core == "pv1000" || core == "cassvisn" ||
      core == "scv" || core == "ctvboy" || core == "sms" || core == "atari7800" || core == "videoart" ||
      core == "socrates" || core == "nes" || core == "megadrive" || core == "neogeo" || core == "cpschanger" || core == "neogeocd" || core == "snes" ||
      core == "cdi" || core == "pico" || core == "vis" || core == "threedo" || core == "psx" || core == "jaguar" || core == "n64" || core == "tvgc" ||
      core == "odyssey2" || core == "champion2711" || core == "intellivision") {
    return find_bezel("tv"); // it had an aerial lead only
  }
  if (core == "saturn" || core == "loopy" || core == "supracan" || core == "pcfx" || core == "pippin" ||
      core == "cortex" || core == "mpf2") {
    return find_bezel("tv"); // on the family's television
  }
  if (core == "vip") {
    // a black-and-white monitor or television, unless the colour board is in
    return find_bezel(sync.get_bool("colour") ? "tv" : "bwtv");
  }
  if (core == "elf2" || core == "telmac") {
    // the CDP1861's picture has no colour; the Telmac 2000's CDP1864 has
    return find_bezel(core == "telmac" && sync.get_string("model") == "telmac2000" ? "tv" : "bwtv");
  }
  if (core == "gigatron") {
    return find_bezel("vga14");
  }
  if (core == "pong") {
    return find_bezel("tv"); // through its aerial lead, on the television of the day
  }
  if (core == "poly88" || core == "odyssey") {
    return find_bezel("bwtv");
  }
  if (core == "pyldin") {
    return find_bezel("ibm5151"); // a green monitor
  }
  if (core == "concept") {
    return nullptr; // its own monitor, which turns on its side, isn't drawn yet
  }
  if (core == "abc1600") {
    return nullptr; // its own monitor, which turns on its side, isn't drawn yet
  }
  if (core == "dim68k") {
    return find_bezel("c1084s"); // a colour monitor of the time; its own isn't drawn
  }
  if (core == "sage2") {
    return find_bezel("bwtv"); // its terminal, whose case isn't drawn yet
  }
  if (core == "dream6800") {
    return find_bezel("bwtv");
  }
  if (core == "comx35" || core == "pecom" || core == "tmc600") {
    return find_bezel("tv"); // through their modulators, on a colour television
  }
  if (core == "dai") {
    return find_bezel("tv"); // its modulator went to a colour television
  }
  if (core == "applix") {
    return find_bezel("c1084s"); // an RGB monitor of the time, on its RGBI connector
  }
  if (core == "triton") {
    return find_bezel("bwtv"); // the kit has a modulator, for a black-and-white TV
  }
  if (core == "pegasus") {
    return find_bezel("bwtv"); // a black-and-white picture for a television or a monitor
  }
  if (core == "bk") {
    return find_bezel("tv"); // its colour output went to a television with an RGB input
  }
  if (core == "newbrain") {
    return find_bezel("bwtv"); // no colour at all: a black-and-white television or a monitor
  }
  if (core == "rm380z" || core == "rm480z") {
    const std::string& monitor = settings.get_string("monitor");
    return find_bezel(monitor == "colour" ? "cub" : "gt65"); // schools had the Cub, and green Sanyo sets before it
  }
  if (core == "alphatronic") {
    return find_bezel(settings.get_string("monitor") == "amber" ? "gt65"
                                                                : "cm8833"); // a green-screen set, or a colour one
  }
  if (core == "wren") {
    return find_bezel(settings.get_string("monitor") == "amber" ? "gt65" : "cm8833"); // its own case isn't drawn
  }
  if (core == "tiki100") {
    return find_bezel("cm8833"); // it was sold with a colour monitor of the Philips family
  }
  if (core == "homelab" || core == "orao") {
    return find_bezel("bwtv"); // black and white, through a television or a monitor
  }
  if (core == "specnext" || core == "tsconf") {
    return find_bezel("off"); // machines of the flat screen's time, with an HDMI or a VGA socket
  }
  if (core == "jr100") {
    return find_bezel("bwtv"); // black and white, through its modulator
  }
  if (core == "jr200") {
    return find_bezel("tv");
  }
  if (core == "basicmaster") {
    // green or white on a monitor or a television; the colour adapter needs a colour television
    return find_bezel(sync.get_bool("colour") ? "tv" : "bwtv");
  }
  if (core == "lviv" || core == "pk8000") {
    return find_bezel("tv"); // its own RGB lead went to a colour television
  }
  if (core == "ut88") {
    return find_bezel("bwtv"); // their builders' own black-and-white televisions
  }
  if (core == "rx78") {
    return find_bezel("tv"); // its picture went to a television, by RF or composite video
  }
  if (core == "multi8") {
    return find_bezel("cm8833"); // its colours came out of an RGB socket
  }
  if (core == "fp1100") {
    return find_bezel("cm8833"); // Casio sold its own RGB monitor with it
  }
  if (core == "smc777") {
    return find_bezel("tv"); // a television with RGB or composite sockets, as Sony's own were
  }
  if (core == "phc25") {
    return find_bezel("tv"); // Sanyo sold it for a television, by RF in Japan and by its RGB lead in France
  }
  if (core == "vector06") {
    return find_bezel("tv"); // its RGB lead went to a colour television, as the Lviv's
  }
  if (core == "a5105") {
    return find_bezel("tv"); // a colour television, or a monitor on its RGB socket
  }
  if (core == "aquariusplus") {
    return find_bezel("vga14"); // its only socket for a picture is VGA
  }
  if (core == "mega65") {
    return find_bezel("vga14"); // its sockets are VGA and a digital one: a computer monitor either way
  }
  if (core == "agon") {
    return find_bezel("vga14"); // a VGA socket is all it has for a picture
  }
  if (core == "neo6502") {
    return find_bezel("vga14"); // its picture is VGA's, over HDMI
  }
  if (core == "cerberus") {
    return find_bezel("vga14"); // its only picture socket is VGA, at 640x480
  }
  if (core == "x16") {
    // VERA's settings choose the socket: VGA to a computer monitor, which is what it starts with
    return find_bezel("vga14");
  }
  if (core == "juku") {
    return find_bezel("ibm5151"); // it came with a monochrome monitor of its own
  }
  if (core == "ondra") {
    return find_bezel("bwtv"); // on a television, through its modulator
  }
  if (core == "iq151") {
    return find_bezel("bwtv"); // black and white only, for a television or a monitor
  }
  if (core == "pmd85") {
    return find_bezel("tv"); // a television, or a colour one with the RGB socket's lead
  }
  if (core == "pasopia") {
    return find_bezel("tv"); // Toshiba's own RGB monitor isn't drawn: a colour television of the period stands in
  }
  if (core == "orion128") {
    return find_bezel("tv"); // colour needs an RGB lead into a television, as its builders fitted
  }
  if (core == "agat") {
    return find_bezel("cm8833"); // its own monitors were an Elektronika 32 VTC colour set or a monochrome one
  }
  if (core == "uknc") {
    return find_bezel("cm8833"); // it was sold with a colour or a monochrome monitor of its own
  }
  if (core == "dvk") {
    return find_bezel("bwtv"); // its own monochrome monitor, the Elektronika MS 6105, isn't drawn: a plain set is
  }
  if (core == "sprinter") {
    return find_bezel("cm8833"); // it has an RGB socket for a television or a CGA-rate monitor
  }
  if (core == "korvet") {
    return find_bezel("cm8833"); // it was sold with a colour or monochrome monitor of its own
  }
  if (core == "primo") {
    // the A and B series have a black-and-white modulator; the C-64's colour adapter needs a colour television
    return find_bezel(sync.get_string("model") == "c-64" ? "tv" : "bwtv");
  }
  if (core == "spc1000" || core == "mc1000" || core == "bit90" || core == "laser500" || core == "excalibur64") {
    return find_bezel("tv"); // they went to a colour television
  }
  if (core == "kc87") {
    return find_bezel(sync.get_bool("colour") ? "tv" : "bwtv"); // on a television, through its modulator or RGB
  }
  if (core == "z88") {
    return find_bezel("z88"); // its own display, in the lid
  }
  if (core == "nc100") { // its own display; the NC200's is in the lid
    return find_bezel(sync.get_string("model") == "NC200" ? "nc200" : "nc100");
  }
  if (core == "px8" || core == "px4" || core == "x07") { // their own displays
    return find_bezel(core);
  }
  if (core == "m100") { // their own displays
    const auto model = sync.get_string("model");
    if (model.starts_with("PC8201")) {
      return find_bezel("pc8201");
    }
    return find_bezel(model == "T200" ? "t200" : model == "T102" ? "t102" : model == "M10" ? "m10" : "m100");
  }
  if (core == "hp85") {
    // the HP-85 has a white tube in its case; the HP-86B stands under the 82913A, a green 12-inch monitor
    return find_bezel(sync.get_string("model") == "hp86b" ? "ibm5151" : "bwtv");
  }
  if (core == "hx20") {
    return find_bezel("hx20"); // its own display
  }
  if (core == "segaai") {
    return find_bezel("tv"); // a home's or a class's television, by its video or RGB socket
  }
  if (core == "geneve") {
    return find_bezel("cm8833"); // it was sold without one: any analogue RGB monitor of 15 kHz
  }
  if (core == "tutor") {
    return find_bezel("tv"); // a toy for the family's television
  }
  if (core == "z1013") {
    return find_bezel("bwtv"); // sold as a board with a modulator, for a black-and-white TV
  }
  if (core == "galaksija") {
    return find_bezel("bwtv"); // a monochrome TV of the period
  }
  if (core == "osi") {
    // the Superboard II and UK101 were shown on a black-and-white TV; the Challenger 1P's 630 board is in colour
    return find_bezel(sync.get_string("model") == "Challenger 1P" ? "tv" : "bwtv");
  }
  if (core == "nascom") {
    // the Nascoms were usually shown on a monochrome monitor or a portable black-and-white TV
    return find_bezel(sync.get_bool("video_card") ? "c1084s" : "bwtv"); // its card needs one with colours
  }
  if (core == "z80ne") {
    // the LX388 goes to a television through its modulator; the LX529's high-resolution output to a monitor
    const std::string model = sync.get_string("model");
    if (model == "z80ne") {
      return nullptr; // no tube: the hex keypad's panel
    }
    return find_bezel(model == "z80neg" ? "cm8833" : "tv");
  }
  if (core == "altair" || core == "swtpc" || core == "altair680" || core == "horizon" || core == "cromemco") {
    return nullptr; // the terminal's screen is built into it
  }
  if (core == "rc2014") {
    return nullptr; // the picture is the terminal's screen, or the TMS9918A card's own
  }
  if (core == "heathkit" || core == "advantage" || core == "hp150") {
    return nullptr; // the screen is built into the machine
  }
  if (core == "sol20") {
    return find_bezel("bwtv"); // a small black-and-white video monitor stood on its case
  }
  if (core == "sorcerer") {
    // Exidy's own monochrome monitor; the nearest case drawn is the period black-and-white set
    return find_bezel("bwtv");
  }
  if (core == "einstein") {
    return find_bezel("tatung"); // Tatung's colour monitor, sold beside it
  }
  if (core == "osborne") {
    // the machine's own front, its tube built in
    return find_bezel(sync.get_string("model") == "executive" ? "osborneexec" : "osborne1");
  }
  if (core == "bondwell" && sync.get_string("model") == "bw2") {
    return nullptr; // its own flat display, which hasn't been drawn yet
  }
  if (core == "xerox820" || core == "zorba" || core == "bondwell" || core == "attache" || core == "v1050" ||
      core == "rc702" || core == "idpartner" || core == "ampro" || core == "p2000c") {
    return find_bezel("bwtv"); // their own cases have the computer in them, and aren't drawn yet
  }
  if (core == "kaypro") {
    const auto& model = sync.get_string("model");
    return find_bezel(model == "kaypro4" ? "kaypro2" : model.c_str()); // the 4 has the II's front
  }
  if (core == "qx10") {
    const bool colour = sync.get_string("model") == "qx16" ? sync.get_string("dos_screen").starts_with("monitor")
                                                           : sync.get_string("video") == "colour";
    return find_bezel(colour ? "cm8833" : "qx10");
  }
  if (core == "m20") {
    return find_bezel("m20");
  }
  if (core == "lynx") {
    // the Lynx had an aerial lead and an RGB socket; most were tuned into a television (the manual's first
    // chapter is all tuning), and Camputers sold a monitor for the 512-pixel 128K picture
    return find_bezel(settings.get_string("display") == "Green" ? "off" : "tv");
  }
  if (core == "vectrex") {
    return find_bezel("vectrex"); // its own tube
  }
  if (core == "gamewatch" || core == "lcdgames") {
    return handheld_bezel(sync.get_string("model")); // each game's own case
  }
  if (core == "mc10") {
    // the MC-10 and Alice had an aerial/RF lead and no monitor of their own: a period television
    return find_bezel("tv");
  }

  // a TV of the period where the machine had no monitor of its own in common use
  return find_bezel(core == "thomson" || core == "ti99" || core == "ti998" || core == "zxspectrum" || core == "mtx" ||
                            core == "m5" || core == "enterprise" || core == "pv2000"
                        ? "tv"
                    : core == "samcoupe" ? "whitetv"
                                         : "off");
}

BezelFit bezel_fit(std::string_view name) {
  return name == "case" ? BezelFit::Case : name == "chin" ? BezelFit::Chin : BezelFit::Picture;
}

Presenter::Style picture_style(std::string_view name) {
  return name == "crt"       ? Presenter::Style::Crt
         : name == "rounded" ? Presenter::Style::Rounded
                             : Presenter::Style::Sharp;
}

std::vector<BezelText> bezel_lettering(const BezelModel& model, const BezelLayout& layout) {
  const auto& d = layout.device;
  const auto dw = static_cast<float>(d.w);
  const auto dh = static_cast<float>(d.h);
  std::vector<BezelText> text;
  for (const auto& l : model.labels) {
    BezelText t;
    t.text = l.text;
    t.font_px = l.size * dh / 0.72f; // a letter's height is about 0.72 of its font size
    t.top = static_cast<float>(d.y) + l.y * dh - t.font_px / 2;
    const std::string_view word = l.text;
    const auto letters = std::ranges::count_if(word, [](char c) { return (c & 0xC0) != 0x80; }); // not UTF-8's bytes
    // centred: about 0.6 of the font size per letter (Inter), so a boxed name's box hugs it
    // each typeface's letters are about this wide for their size
    const float per_letter = l.style == BezelLabel::Small                                                      ? 0.62f
                             : l.style == BezelLabel::TvLogo                                                   ? 0.85f
                             : l.style == BezelLabel::MonitorLogo || l.style == BezelLabel::MonitorLogoOutline ? 0.43f
                             : l.style == BezelLabel::Plate                                                    ? 0.70f
                                                                                                               : 0.68f;
    const float estimate = static_cast<float>(letters) * t.font_px * per_letter;
    t.left = static_cast<float>(d.x) + l.x * dw - (l.centred ? estimate / 2 : 0.0f);
    t.color = l.color;
    switch (l.style) {
    case BezelLabel::Small:
      t.style = "small";
      break;
    case BezelLabel::Logo:
      t.style = "logo";
      break;
    case BezelLabel::LogoBoxed:
      t.style = "logo boxed";
      break;
    case BezelLabel::TvLogo:
      t.style = "tv-logo";
      break;
    case BezelLabel::MonitorLogo:
      t.style = "monitor-logo";
      break;
    case BezelLabel::MonitorLogoOutline:
      t.style = "monitor-logo outline";
      break;
    case BezelLabel::Plate:
      t.style = "plate";
      break;
    case BezelLabel::Badge:
      t.style = "maker";
      break; // (not "badge": the UI has one)
    }
    // centred exactly, not on the estimate: a box twice its width, centred on the point, its text
    // centred in it (a boxed name keeps the estimate, so its outline hugs it)
    if (l.centred && l.style != BezelLabel::LogoBoxed) {
      t.width = estimate * 2;
      t.left = static_cast<float>(d.x) + l.x * dw - estimate;
      t.style += " centred";
    }
    text.push_back(std::move(t));
  }
  return text;
}

std::string bezel_text_color(std::uint32_t color) { return std::format("#{:06x}", color); }

} // namespace vitrine::frontend
