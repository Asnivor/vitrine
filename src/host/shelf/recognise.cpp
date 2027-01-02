// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/shelf/recognise.h"

#include "common/archive_reader.h"
#include "devices/cpu/upd777/upd777.h"
#include "devices/storage/cartridge/game_boy_advance/gba_cartridge.h"
#include "devices/storage/cartridge/n64/n64_header.h"
#include "devices/storage/cartridge/loopy/loopy_cartridge.h"
#include "devices/storage/cartridge/mangajuku/mangajuku_cartridge.h"
#include "devices/storage/cartridge/super_acan/super_acan_cartridge.h"
#include "devices/storage/drives/hp_amigo/hp150_disk.h"
#include "devices/storage/floppy/controllers/northstar_mdsad/mdsad.h"
#include "devices/storage/floppy/formats/acorn/acorn_formats.h"
#include "devices/storage/floppy/formats/exeldos/exeldos.h"
#include "devices/storage/floppy/formats/fd5_dos/fd5_dos.h"
#include "devices/storage/floppy/formats/mits_dsk/mits_dsk.h"
#include "devices/storage/floppy/formats/nas_dos/nas_dos.h"
#include "devices/storage/floppy/formats/twiggy/twiggy_image.h"
#include "devices/storage/hard_disk/profile/profile_image.h"
#include "devices/storage/memory_card/psx/psx_card.h"
#include "devices/storage/memory_card/vmu/vmu_flash.h"
#include "devices/storage/program/sprinter_exe/sprinter_exe.h"
#include "devices/storage/tape/formats/bally_prg/bally_prg.h"
#include "devices/storage/tape/formats/bmjr_tape/bmjr_tape.h"
#include "devices/storage/tape/formats/cjr/cjr.h"
#include "devices/storage/tape/formats/ct2_tape/ct2_tape.h"
#include "devices/storage/tape/formats/ep128_tape/ep128_tape.h"
#include "devices/storage/tape/formats/iq151_tape/iq151_tape.h"
#include "devices/storage/tape/formats/l3_tape/l3_tape.h"
#include "devices/storage/tape/formats/laser500_tape/laser500_tape.h"
#include "devices/storage/tape/formats/mc1000_tape/mc1000_tape.h"
#include "devices/storage/tape/formats/nascom_cas/nascom_cas.h"
#include "devices/storage/tape/formats/newbrain_tape/newbrain_tape.h"
#include "devices/storage/tape/formats/ondra_tap/ondra_tap.h"
#include "devices/storage/tape/formats/orao_tap/orao_tap.h"
#include "devices/storage/tape/formats/pmd85_tape/pmd85_tape.h"
#include "devices/storage/tape/formats/s1_tape/s1_tape.h"
#include "devices/storage/tape/formats/spc1000_tape/spc1000_tape.h"
#include "devices/storage/tape/formats/x07_tape/x07_tape.h"
#include "host/media/media_files.h"
#include "host/shelf/vic20_memory.h"
#include "host/typing/apple2_tapes.h"
#include "media/registry/formats.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <fstream>
#include <iterator>
#include <optional>
#include <set>
#include <utility>

namespace vitrine::host {

namespace {

std::string lower(std::string_view s) {
  std::string out(s);
  std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

std::string extension_of(std::string_view name) {
  const auto dot = name.rfind('.');
  return dot == std::string_view::npos ? std::string{} : lower(name.substr(dot + 1));
}

// ---- the folders ----

struct FolderWord {
  std::string_view word; // in a folder's name, lower case, not inside a longer word
  std::string_view core;
  std::string_view preset = {}; // the machine of that core, where the name says more than the core
};
// Of several in a name the longest wins.
constexpr FolderWord kFolders[] = {
    {"microdigital tk90x", "zxspectrum", "tk90x"},
    {"tk90x", "zxspectrum", "tk90x"},
    {"tk95", "zxspectrum", "tk95"},
    {"inves spectrum", "zxspectrum", "inves"},
    {"didaktik gama", "zxspectrum", "gama"},
    {"didaktik kompakt", "zxspectrum", "kompakt"},
    {"didaktik m", "zxspectrum", "didaktikm-80"},
    {"intercompex hobbit", "zxspectrum", "hobbit"},
    {"elwro 800", "zxspectrum", "elwro"},
    {"cobra", "zxspectrum", "cobra"},
    {"hc-85", "zxspectrum", "hc85"},
    {"hc-90", "zxspectrum", "hc90"},
    {"hc-91+", "zxspectrum", "hc128"},
    {"hc-91", "zxspectrum", "hc91"},
    {"hc-128", "zxspectrum", "hc128"},
    {"hc-2000", "zxspectrum", "hc2000"},
    {"elwro", "zxspectrum", "elwro"},
    {"pevm byte", "zxspectrum", "byte"},
    {"leningrad", "zxspectrum", "leningrad"},
    {"kay-1024", "zxspectrum", "kay1024"},
    {"profi plus", "zxspectrum", "profi"},
    {"zx profi", "zxspectrum", "profi"},
    {"profi 1024", "zxspectrum", "profi"},
    {"kay 1024", "zxspectrum", "kay1024"},
    {"atm turbo 2+", "zxspectrum", "atm2plus"},
    {"atm turbo 2", "zxspectrum", "atm2"},
    {"atm turbo", "zxspectrum", "atm1"},
    {"spectrum next", "specnext"},
    {"zxnext", "specnext"},
    {"specnext", "specnext"},
    {"tsconf", "tsconf"},
    {"ts-conf", "tsconf"},
    {"zx evolution", "tsconf"},
    {"zx spectrum", "zxspectrum"},
    {"spectrum", "zxspectrum"},
    {"zxspectrum", "zxspectrum"},
    {"zx81", "zx81"},
    {"tk85", "zx81", "tk85"},
    {"ringo", "zx81", "ringo470"},
    {"zx80", "zx80"},
    {"timex sinclair 1000", "zx81"},
    {"sinclair ql", "ql"},
    {"ql", "ql"},
    {"amstrad cpc", "amstradcpc"},
    {"cpc", "amstradcpc"},
    {"kc compact", "amstradcpc", "kccompact-floppy"},
    {"kccompact", "amstradcpc", "kccompact-floppy"},
    {"aleste 520", "amstradcpc", "aleste"},
    {"aleste520", "amstradcpc", "aleste"},
    {"gx4000", "amstradcpc"},
    {"amstrad pcw16", "pcw16"},
    {"pcw16", "pcw16"},
    {"amstrad pcw", "pcw"},
    {"pcw", "pcw"},
    {"commodore max machine", "c64", "max"},
    {"max machine", "c64", "max"},
    {"ultimax", "c64", "max"},
    {"commodore c64", "c64"},
    {"commodore 64", "c64"},
    {"c64", "c64"},
    {"c65", "c65"},
    {"commodore 65", "c65"},
    {"c64dx", "c65"},
    {"mega65", "mega65"},
    {"mega 65", "mega65"},
    {"c128", "c128"},
    {"commodore 128", "c128"},
    {"vic-20", "vic20"},
    {"vic20", "vic20"},
    {"vic 20", "vic20"},
    {"plus-4", "c16"},
    {"plus4", "c16"},
    {"c16", "c16"},
    {"superpet", "pet", "superpet"},
    {"cbm 8296", "pet", "8296"},
    {"commodore pet", "pet"},
    {"pet", "pet"},
    {"cbm-ii", "cbm2"},
    {"cbm2", "cbm2"},
    {"amiga", "amiga"},
    {"atari falcon", "falcon030"},
    {"falcon030", "falcon030"},
    {"atari tt", "atari030"},
    {"tt030", "atari030"},
    {"atari stacy", "atarist", "stacy"},
    {"atari st", "atarist"},
    {"atarist", "atarist"},
    {"arcadia", "arcadia"},
    {"leisure-vision", "arcadia"},
    {"leisurevision", "arcadia"},
    {"mpt-03", "arcadia", "mpt03"},
    {"mpt03", "arcadia", "mpt03"},
    {"hmg-2650", "arcadia", "hmg2650"},
    {"hmg2650", "arcadia", "hmg2650"},
    {"vc4000", "vc4000"},
    {"vc 4000", "vc4000"},
    {"interton", "vc4000"},
    {"mpu-1000", "vc4000", "mpu1000"},
    {"mpu1000", "vc4000", "mpu1000"},
    {"voltmace", "vc4000", "database"},
    {"rwtrntcs", "vc4000", "rowtron"},
    {"atari 2600", "atari2600"},
    {"atari - 2600", "atari2600"},
    {"atari2600", "atari2600"},
    {"a2600", "atari2600"},
    {"my vision", "myvision"},
    {"myvision", "myvision"},
    {"pv-1000", "pv1000"},
    {"pv1000", "pv1000"},
    {"super cassette vision", "scv"},
    {"scv", "scv"},
    {"ctvboy", "ctvboy"},
    {"gakken", "ctvboy"},
    {"gamepock", "gamepock"},
    {"gamepocket", "gamepock"},
    {"bbcbc", "bbcbc"},
    {"bridgecompanion", "bbcbc"},
    {"sms", "sms"},
    {"mastersystem", "sms"},
    {"segamastersystem", "sms"},
    {"markiii", "sms"},
    {"segamarkiii", "sms"},
    {"gamegear", "sms", "gg"},
    {"segagamegear", "sms", "gg"},
    {"atari 7800", "atari7800"},
    {"atari - 7800", "atari7800"},
    {"atari7800", "atari7800"},
    {"a7800", "atari7800"},
    {"videoart", "videoart"},
    {"video art", "videoart"},
    {"ljnvideoart", "videoart"},
    {"socrates", "socrates"},
    {"vtechsocrates", "socrates"},
    {"copera", "pico", "copera"},
    {"yamaha copera", "pico", "copera"},
    {"sega pico", "pico"},
    {"segapico", "pico"},
    {"pico", "pico"},
    {"mega-cd", "megadrive", "megacd"},
    {"mega cd", "megadrive", "megacd"},
    {"megacd", "megadrive", "megacd"},
    {"sega cd", "megadrive", "segacd"},
    {"sega-cd", "megadrive", "segacd"},
    {"segacd", "megadrive", "segacd"},
    {"laseractive", "megadrive", "laseractive"},
    {"mega ld", "megadrive", "laseractive"},
    {"sega 32x", "megadrive", "genesis-32x"},
    {"sega - 32x", "megadrive", "genesis-32x"},
    {"sega32x", "megadrive", "genesis-32x"},
    {"32x", "megadrive", "genesis-32x"},
    {"megadrive", "megadrive"},
    {"mega drive", "megadrive"},
    {"mega-drive", "megadrive"},
    {"sega genesis", "megadrive"},
    {"segamegadrive", "megadrive"},
    {"segagenesis", "megadrive"},
    {"segamegadrivegenesis", "megadrive"},
    {"nes", "nes"},
    {"famicom", "nes"},
    {"nintendoentertainmentsystem", "nes"},
    {"nintendofamicom", "nes"},
    {"familycomputer", "nes"},
    {"dendy", "nes"},
    {"famicomdisksystem", "nes", "famicom-disk"},
    {"familycomputerdisksystem", "nes", "famicom-disk"},
    {"fds", "nes", "famicom-disk"},
    {"twinfamicom", "nes", "twin"},
    {"genesis", "megadrive"},
    {"megadriv", "megadrive"},
    {"gameboy", "gameboy"},
    {"game boy", "gameboy"},
    {"gameboycolor", "gameboy", "color"},
    {"game boy color", "gameboy", "color"},
    {"nintendo game boy", "gameboy"},
    {"gbcolor", "gameboy", "color"},
    {"gba", "gba"},
    {"game boy advance", "gba"},
    {"gameboy advance", "gba"},
    {"game boy advance sp", "gba", "sp"},
    {"game boy micro", "gba", "micro"},
    {"atarilynx", "atarilynx"},
    {"atari lynx", "atarilynx"},
    {"atari - lynx", "atarilynx"},
    {"game master", "gamemaster"},
    {"gamemaster", "gamemaster"},
    {"gmaster", "gamemaster"},
    {"hartung", "gamemaster"},
    {"mega duck", "megaduck"},
    {"megaduck", "megaduck"},
    {"cougar boy", "megaduck"},
    {"cougarboy", "megaduck"},
    {"cpschanger", "cpschanger"},
    {"cps changer", "cpschanger"},
    {"capcom cps changer", "cpschanger"},
    {"capcom power system", "cpschanger"},
    {"cps1", "cpschanger"},
    {"cps-1", "cpschanger"},
    {"vboy", "vboy"},
    {"virtual boy", "vboy"},
    {"virtualboy", "vboy"},
    {"nintendo virtual boy", "vboy"},
    {"wswan", "wonderswan"},
    {"wonderswan", "wonderswan"},
    {"bandai wonderswan", "wonderswan"},
    {"wscolor", "wonderswan", "color"},
    {"wonderswancolor", "wonderswan", "color"},
    {"wonderswan color", "wonderswan", "color"},
    {"bandai wonderswan color", "wonderswan", "color"},
    {"swancrystal", "wonderswan", "crystal"},
    {"ngp", "ngp"},
    {"neogeo pocket", "ngp"},
    {"neo geo pocket", "ngp"},
    {"snk neo geo pocket", "ngp"},
    {"ngpc", "ngp", "color"},
    {"neogeo pocket color", "ngp", "color"},
    {"neo geo pocket color", "ngp", "color"},
    {"snk neo geo pocket color", "ngp", "color"},
    {"loopy", "loopy"},
    {"supracan", "supracan"},
    {"super acan", "supracan"},
    {"super a'can", "supracan"},
    {"casloopy", "loopy"},
    {"casio loopy", "loopy"},
    {"pockstat", "pockstat"},
    {"pocketstation", "pockstat"},
    {"sony pocketstation", "pockstat"},
    {"sony - pocketstation", "pockstat"},
    {"vmu", "vmu"},
    {"svmu", "vmu"},
    {"visual memory", "vmu"},
    {"dreamcast vmu", "vmu"},
    {"sega visual memory system", "vmu"},
    {"mangajuku", "mangajuku"},
    {"bdesignm", "mangajuku"},
    {"denshi mangajuku", "mangajuku"},
    {"design master denshi mangajuku", "mangajuku"},
    {"bandai design master denshi mangajuku", "mangajuku"},
    {"gamecom", "gamecom"},
    {"game.com", "gamecom"},
    {"game com", "gamecom"},
    {"tiger game.com", "gamecom"},
    {"tiger gamecom", "gamecom"},
    {"neogeo", "neogeo"},
    {"neo geo", "neogeo"},
    {"neo-geo", "neogeo"},
    {"neogeoaes", "neogeo"},
    {"neogeo aes", "neogeo"},
    {"neo geo aes", "neogeo"},
    {"snk neo geo", "neogeo"},
    {"snes", "snes"},
    {"sfc", "snes"},
    {"super nintendo", "snes"},
    {"super nes", "snes"},
    {"super famicom", "snes"},
    {"superfamicom", "snes"},
    {"supernintendo", "snes"},
    {"super nintendo entertainment system", "snes"},
    {"nintendo super nintendo", "snes"},
    {"nintendo super famicom", "snes"},
    {"nintendo super nintendo entertainment system", "snes"},
    {"nintendo super entertainment system", "snes"},
    {"cdi", "cdi"},
    {"cd-i", "cdi"},
    {"philips cd-i", "cdi"},
    {"philips cdi", "cdi"},
    {"tandy vis", "vis"},
    {"memorex vis", "vis"},
    {"vis", "vis"},
    {"playstation", "psx"},
    {"sony playstation", "psx"},
    {"psx", "psx"},
    {"ps one", "psx"},
    {"3do", "threedo"},
    {"3do interactive multiplayer", "threedo"},
    {"panasonic 3do", "threedo"},
    {"jaguar", "jaguar"},
    {"nintendo 64", "n64"},
    {"atari jaguar", "jaguar"},
    {"jaguar cd", "jaguar", "cd-ntsc"},
    {"jaguarcd", "jaguar", "cd-ntsc"},
    {"atari jaguar cd", "jaguar", "cd-ntsc"},
    {"pc-fx", "pcfx"},
    {"pcfx", "pcfx"},
    {"nec pc-fx", "pcfx"},
    {"nec - pc-fx", "pcfx"},
    {"pippin", "pippin"},
    {"bandai pippin", "pippin"},
    {"bandai - pippin", "pippin"},
    {"apple pippin", "pippin"},
    {"apple-bandai pippin", "pippin"},
    {"apple - bandai pippin", "pippin"},
    {"bandai-apple pippin", "pippin"},
    {"saturn", "saturn"},
    {"sega saturn", "saturn"},
    {"sega - saturn", "saturn"},
    {"lk3000", "lk3000"},
    {"lk-3000", "lk3000"},
    {"lexicon lk-3000", "lk3000"},
    {"cassette vision", "cassvisn"},
    {"epoch cassette vision", "cassvisn"},
    {"cassvisn", "cassvisn"},
    {"neo geo cd", "neogeocd"},
    {"neogeocd", "neogeocd"},
    {"neocd", "neogeocd"},
    {"neo-geo cd", "neogeocd"},
    {"snk neo geo cd", "neogeocd"},
    {"neo geo cdz", "neogeocd"},
    {"vectrex", "vectrex"},
    {"atari 5200", "atari5200"},
    {"atari - 5200", "atari5200"},
    {"atari5200", "atari5200"},
    {"a5200", "atari5200"},
    {"atari 8bit", "atari800"},
    {"atari 8-bit", "atari800"},
    {"atari800", "atari800"},
    {"400 800 xl xe", "atari800"},
    {"bbc", "bbcmicro"},
    {"electron", "electron"},
    {"acorn atom", "atom"},
    {"atom", "atom"},
    {"archimedes", "archimedes"},
    {"acorn system", "acornsys"},
    {"risc pc", "riscpc"},
    {"riscpc", "riscpc"},
    {"a7000", "riscpc", "a7000"},
    {"msx turbo r", "msx", "fsa1st"},
    {"msx turbo-r", "msx", "fsa1st"},
    {"msx2", "msx", "nms8245"},
    {"msx 2", "msx", "nms8245"},
    {"msx", "msx"},
    {"sam coupe", "samcoupe"},
    {"coco 3", "dragon", "coco3"},
    {"coco3", "dragon", "coco3"},
    {"color computer 3", "dragon", "coco3"},
    {"trs-80 color", "dragon", "coco"},
    {"color computer", "dragon", "coco"},
    {"colour computer", "dragon", "coco"},
    {"coco", "dragon", "coco"},
    {"dragon beta", "dragonbeta"},
    {"dragon 128", "dragonbeta"},
    {"dragon alpha", "dragon", "dragonpro"},
    {"dragon professional", "dragon", "dragonpro"},
    {"dragon 200-e", "dragon", "dragon200e"},
    {"dragon 200e", "dragon", "dragon200e"},
    {"dragon200e", "dragon", "dragon200e"},
    {"dragon 200", "dragon", "dragon200"},
    {"tano dragon", "dragon", "tanodragon"},
    {"cp 400", "dragon", "cp400"},
    {"cp-400", "dragon", "cp400"},
    {"cp400", "dragon", "cp400"},
    {"mx-1600", "dragon", "mx1600"},
    {"mx1600", "dragon", "mx1600"},
    {"cd-6809", "dragon", "cd6809"},
    {"cd6809", "dragon", "cd6809"},
    {"micro-sep", "dragon", "microsep"},
    {"dragon data", "dragon"},
    {"dragon", "dragon"},
    {"mc-10", "mc10"},
    {"mc10", "mc10"},
    {"matra alice", "mc10"},
    {"colour genie", "cgenie"},
    {"trs-80 model 100", "m100"},
    {"trs 80 model 100", "m100"},
    // before "tandy 200", which it begins with
    {"tandy 2000", "tandy2000"},
    {"tandy2000", "tandy2000"},
    {"tandy2k", "tandy2000"},
    {"tandy 102", "m100", "t102"},
    {"tandy 200", "m100", "t200"},
    {"hx-20", "hx20"},
    {"hx20", "hx20"},
    {"sega ai", "segaai"},
    {"segaai", "segaai"},
    {"olivetti m10", "m100", "m10"},
    {"pc-8201a", "m100", "pc8201a"},
    {"pc8201a", "m100", "pc8201a"},
    {"pc-8201", "m100", "pc8201"},
    {"pc8201", "m100", "pc8201"},
    {"video genie", "trs80", "videogenie"},
    {"system 80", "trs80", "videogenie"},
    {"system-80", "trs80", "videogenie"},
    {"pmc-80", "trs80", "videogenie"},
    {"ht-1080z", "trs80", "ht1080z"},
    {"ht1080z", "trs80", "ht1080z"},
    {"genie iii", "trs80", "genieiii"},
    {"genie-iii", "trs80", "genieiii"},
    {"genie", "trs80", "geniei"},
    {"lnw80", "trs80", "lnw80"},
    {"lnw-80", "trs80", "lnw80"},
    {"aster ct-80", "trs80", "ct80"},
    {"aster ct80", "trs80", "ct80"},
    {"ct-80", "trs80", "ct80"},
    {"max-80", "trs80", "max80"},
    {"lobo max80", "trs80", "max80"},
    {"cp-500", "trs80", "cp500"},
    {"cp500", "trs80", "cp500"},
    {"meritum ii", "trs80", "meritumii"},
    {"meritum 2", "trs80", "meritumii"},
    {"meritum", "trs80", "meritumi"},
    {"trs-80 model iii", "trs80", "modeliii"},
    {"trs-80 model ii", "trs80m2", "model2"},
    {"trs-80 model 2", "trs80m2", "model2"},
    {"trs-80 model 12", "trs80m2", "model12"},
    {"trs-80 model 16", "trs80m2", "model12"},
    {"trs80m2", "trs80m2", "model2"},
    {"trs80m12", "trs80m2", "model12"},
    {"trs 80", "trs80"},
    {"alice 32", "mc10", "alice32"},
    {"alice 90", "mc10", "alice90"},
    {"alice", "mc10"},
    {"trs-80", "trs80"},
    {"trs80", "trs80"},
    {"telestrat", "oric", "telestrat"},
    {"telstrat", "oric", "telestrat"},
    {"oric", "oric"},
    {"memotech", "mtx"},
    {"mtx", "mtx"},
    {"einstein 256", "einstein", "einstein256"},
    {"einst256", "einstein", "einstein256"},
    {"einstein", "einstein"},
    {"lynx", "lynx"},
    {"jupiter ace", "jupace"},
    {"enterprise", "enterprise"},
    {"apple iii", "apple3"},
    {"apple 3", "apple3"},
    {"apple3", "apple3"},
    {"apple i", "apple1"},
    {"apple 1", "apple1"},
    {"apple1", "apple1"},
    {"apple-1", "apple1"},
    {"laser 128", "apple2", "laser128"},
    {"laser128", "apple2", "laser128"},
    {"franklin", "apple2", "ace1000"},
    {"unitron", "apple2", "unitron"},
    {"ivel ultra", "apple2", "ivelultra"},
    {"apple iic plus", "apple2", "iic plus"},
    {"apple iic+", "apple2", "iic plus"},
    {"tk3000", "apple2", "tk3000"},
    {"tk 3000", "apple2", "tk3000"},
    {"cec-i", "apple2", "cec1"},
    {"china education computer", "apple2", "cec1"},
    {"apple ii gs", "apple2gs"},
    {"apple iigs", "apple2gs"},
    {"apple 2gs", "apple2gs"},
    {"apple2gs", "apple2gs"},
    {"iigs", "apple2gs"},
    {"apple ii", "apple2"},
    {"apple 2", "apple2"},
    {"apple2", "apple2"},
    {"macintosh lc ii", "mac", "lc2"},
    {"macintosh lc", "mac", "lc"},
    {"macintosh iici", "mac", "iici"},
    {"macintosh iicx", "mac", "iicx"},
    {"macintosh iix", "mac", "iix"},
    {"macintosh ii", "mac", "ii"},
    {"macintosh se/30", "mac", "se30"},
    {"macintosh se 30", "mac", "se30"},
    {"macintosh se fdhd", "mac", "sefdhd"},
    {"macintosh classic", "mac", "classic"},
    {"macintosh portable", "mac", "portable"},
    {"macintosh quadra", "mac", "q700"},
    {"quadra 700", "mac", "q700"},
    {"powerbook 100", "mac", "pb100"},
    {"apple lisa", "lisa"},
    {"macintosh xl", "lisa", "xl"},
    {"macintosh", "mac"},
    {"mac_hdflop", "mac"},
    {"mac_flop", "mac"},
    {"x68000", "x68000"},
    {"x68k", "x68000"},
    {"pc-98", "pc98"},
    {"pc98", "pc98"},
    {"pc-9801", "pc98"},
    {"pc-9821", "pc98"},
    {"fm towns", "fmtowns"},
    {"fmtowns", "fmtowns"},
    {"fm-7", "fm7"},
    {"fm-11", "fm11"},
    {"fm11", "fm11"},
    {"fm7", "fm7"},
    {"fm77-av", "fm7", "fm77av"},
    {"fm77av", "fm7", "fm77av"},
    {"fm-77av", "fm7", "fm77av"},
    {"fm-77", "fm7"},
    {"pc-88va", "pc88va"},
    {"pc-88 va", "pc88va"},
    {"pc88va", "pc88va"},
    {"pc-88", "pc88"},
    {"pc88", "pc88"},
    {"pc-8801", "pc88"},
    {"pc-8001", "pc88", "pc8001"},
    {"pc-6001", "pc6001"},
    {"pc-6601", "pc6001"},
    {"sharp x1", "x1"},
    {"x1", "x1"},
    {"mz-2500", "mz2500"},
    {"mz-80b", "mz80b", "mz-80b"},
    {"mz-2000", "mz80b", "mz-2000"},
    {"mz-700", "mz", "mz-700"},
    {"mz-800", "mz", "mz-800"},
    {"mz-1500", "mz", "mz-1500"},
    {"mz-80k", "mz", "mz-80k"},
    {"sord m5", "m5"},
    {"pv-2000", "pv2000"},
    {"sc-3000", "sc3000"},
    {"sf-7000", "sc3000"},
    {"sg-1000", "sc3000"},
    {"master system", "sms"},
    {"mark iii", "sms"},
    {"game gear", "sms", "gg"},
    {"svi-318", "svi"},
    {"svi-328", "svi"},
    {"svi-3x8", "svi"},
    {"spectravideo", "svi"},
    {"colecovision adam", "adam"},
    {"coleco adam", "adam"},
    {"colecovision", "coleco"},
    {"coleco_homebrew", "coleco"},
    {"splice vision", "coleco", "splice"},
    {"splicevision", "coleco", "splice"},
    {"genmod", "geneve", "genmod"},
    {"geneve", "geneve", "geneve"},
    {"ti-99-2", "ti992"},
    {"ti-99 2", "ti992"},
    {"ti992", "ti992"},
    {"ti-99-8", "ti998"},
    {"ti-99 8", "ti998"},
    {"ti998", "ti998"},
    {"ti-99", "ti99"},
    {"creativision", "crvision"},
    {"aquarius+", "aquariusplus"},
    {"aquariusplus", "aquariusplus"},
    {"aquarius-plus", "aquariusplus"},
    {"aquarius plus", "aquariusplus"},
    {"aquarius", "aquarius"},
    {"swtpc", "swtpc"},
    {"swtp", "swtpc"},
    {"flex 2", "swtpc"},
    {"altair 680", "altair680"},
    {"altair680", "altair680"},
    {"north star advantage", "advantage"},
    {"northstar advantage", "advantage"},
    {"north star horizon", "horizon"},
    {"northstar horizon", "horizon"},
    {"horizon", "horizon"},
    {"ti-74", "ti74"},
    {"pc-1500", "pc1500"},
    {"pc1500", "pc1500"},
    {"ti74", "ti74"},
    {"ti-95", "ti74"},
    {"watara supervision", "svision"},
    {"supervision", "svision"},
    {"svision", "svision"},
    {"quickshot", "svision"},
    {"travell mate", "svision"},
    {"ti95", "ti74"},
    {"cc-40", "cc40"},
    {"cc40", "cc40"},
    {"compact computer 40", "cc40"},
    {"gigatron", "gigatron"},
    {"gamate", "gamate"},
    {"pc engine", "pcengine"},
    {"pc engine cd", "pcengine", "scd"},
    {"pcenginecd", "pcengine", "scd"},
    {"turbografx-cd", "pcengine", "tgcd"},
    {"pcengine", "pcengine"},
    {"pce", "pcengine"},
    {"sgx", "pcengine", "sgx"},
    {"supergrafx", "pcengine", "sgx"},
    {"tg16", "pcengine", "tg16"},
    {"turbografx-16", "pcengine", "tg16"},
    {"uzebox", "uzebox"},
    {"mcb-216", "cromemco"},
    {"mcb216", "cromemco"},
    {"cb-308", "cromemco"},
    {"cb308", "cromemco"},
    {"poly-8813", "poly88"},
    {"poly 8813", "poly88"},
    {"poly-88", "poly88"},
    {"poly 88", "poly88"},
    {"poly88", "poly88"},
    {"mits 680", "altair680"},
    {"altair", "altair"},
    {"imsai", "altair"},
    {"rc2014", "rc2014"},
    {"rc2014 classic", "rc2014", "classic"},
    {"rc2014 classic ii", "rc2014", "classic"},
    {"rc2014 mini", "rc2014", "mini"},
    {"rc2014 pro", "rc2014", "pro"},
    {"rc2014 zed", "rc2014", "zed"},
    {"heathkit", "heathkit"},
    {"heath h8", "heathkit"},
    {"heath-zenith", "heathkit"},
    {"zenith data systems", "heathkit"},
    {"hdos", "heathkit"},
    {"sol-20", "sol20"},
    {"sol 20", "sol20"},
    {"sol20", "sol20"},
    {"processor technology", "sol20"},
    {"sorcerer", "sorcerer"},
    {"nascom", "nascom"},
    {"z80ne", "z80ne"},
    {"z80-ne", "z80ne"},
    {"nuova elettronica", "z80ne"},
    {"z80net", "z80ne"},
    {"microtan", "microtan"},
    {"ohio scientific", "osi"},
    {"to7", "thomson", "to7"},
    {"to8", "thomson", "to8"},
    {"to9", "thomson", "to9"},
    {"mo5", "thomson", "mo5"},
    {"mo6", "thomson", "mo6"},
    {"thomson", "thomson"},
    {"vg 5000", "vg5000"},
    {"vg-5000", "vg5000"},
    {"vg5000", "vg5000"},
    {"p2000c", "p2000c"},
    {"p 2000", "p2000t"},
    {"p2000", "p2000t"},
    {"p2000t", "p2000t"},
    {"exl 100", "exl100"},
    {"exelvision", "exl100"},
    {"2hr", "hector", "hec2hr"},
    {"hector", "hector"},
    {"vz-200", "vtech"},
    {"vz200", "vtech"},
    {"laser 2001", "crvision"},
    {"laser 310", "vtech", "laser310"},
    {"laser 110", "vtech", "laser110"},
    {"laser 200", "vtech"},
    {"vtech laser", "vtech"},
    {"super-80", "super80"},
    {"super 80", "super80"},
    {"microbee", "microbee"},
    {"galaksija plus", "galaksija", "galaksija-plus"},
    {"galaksija", "galaksija"},
    {"tomy tutor", "tutor"},
    {"tomy pyuuta jr", "tutor", "pyuutajr"},
    {"pyuuta jr", "tutor", "pyuutajr"},
    {"tomy pyuuta", "tutor", "pyuuta"},
    {"pyuuta", "tutor", "pyuuta"},
    {"psion organiser ii", "psion2"},
    {"psion organiser 2", "psion2"},
    {"psion organiser i", "psion2", "org1"},
    {"psion organiser", "psion2"},
    {"psion series 3mx", "psion3", "3mx"},
    {"psion series 3c", "psion3", "3c"},
    {"psion series 3", "psion3"},
    {"psion siena", "psion3", "siena"},
    {"psion workabout", "psion3", "workabout"},
    {"acorn pocket book", "psion3", "pocketbook"},
    {"psion mc", "psion3", "mc400"},
    {"psion3", "psion3"},
    {"husky hunter 2", "husky", "hunter2"},
    {"husky hunter", "husky", "hunter"},
    {"canon x-07", "x07"},
    {"x-07", "x07"},
    {"x07", "x07"},
    {"epson px-4", "px4"},
    {"px4", "px4"},
    {"epson px-8", "px8"},
    {"px8", "px8"},
    {"amstrad nc-200", "nc100", "nc200"},
    {"amstrad nc200", "nc100", "nc200"},
    {"nc200", "nc100", "nc200"},
    {"amstrad nc-100", "nc100"},
    {"amstrad nc100", "nc100"},
    {"nc100", "nc100"},
    {"nc150", "nc100", "nc150"},
    {"cambridge z88", "z88"},
    {"z88", "z88"},
    {"z9001", "kc87"},
    {"z 9001", "kc87"},
    {"kc87", "kc87"},
    {"kc 87", "kc87"},
    {"kc85-1", "kc87"},
    {"kc 85-1", "kc87"},
    {"kc85", "kc85"},
    {"kc 85", "kc85"},
    {"robotron kc", "kc85"},
    {"z1013", "z1013"},
    {"z 1013", "z1013"},
    {"tv-computer", "tvc"},
    {"tv computer", "tvc"},
    {"tvc", "tvc"},
    {"primo", "primo"},
    {"abc 80", "abc80"},
    {"abc80", "abc80"},
    {"abc 800", "abc800", "abc800m"},
    {"abc800", "abc800", "abc800m"},
    {"abc800c", "abc800", "abc800c"},
    {"facit dtc", "abc800", "dtc"},
    {"abc 802", "abc800", "abc802"},
    {"abc802", "abc800", "abc802"},
    {"abc 806", "abc800", "abc806"},
    {"abc806", "abc800", "abc806"},
    {"spc-1000", "spc1000"},
    {"spc1000", "spc1000"},
    {"spc-1500", "spc1000"},
    {"spc1500", "spc1000"},
    {"samsung spc", "spc1000"},
    {"bit 90", "bit90"},
    {"bit90", "bit90"},
    {"bit-90", "bit90"},
    {"mc-1000", "mc1000"},
    {"mc1000", "mc1000"},
    {"gem 1000", "mc1000"},
    {"gem-1000", "mc1000"},
    {"laser 350", "laser500"},
    {"laser 500", "laser500"},
    {"laser 700", "laser500"},
    {"laser350", "laser500"},
    {"laser500", "laser500"},
    {"laser700", "laser500"},
    {"wren executive", "wren"},
    {"thorn emi wren", "wren"},
    {"excalibur 64", "excalibur64"},
    {"excalibur64", "excalibur64"},
    {"lviv", "lviv"},
    {"interact", "hector", "interact"},
    {"apf imagination", "apf", "imagination"},
    {"apfimag", "apf", "imagination"},
    {"apf m-1000", "apf", "m1000"},
    {"apfm1000", "apf", "m1000"},
    {"astrocade", "astrocade"},
    {"videobrain", "videobrain"},
    {"channelf", "channelf"},
    {"microvision", "microvision"},
    {"selectagame", "selectagame"},
    {"select-a-game", "selectagame"},
    {"entex_sag", "selectagame"},
    {"advision", "advision"},
    {"adventure vision", "advision"},
    {"adventurevision", "advision"},
    {"micro vision", "microvision"},
    {"channel f", "channelf"},
    {"videoplay", "channelf"},
    {"visicom", "studio2", "visicom"},
    {"mpt-02", "studio2", "mpt02"},
    {"studio2", "studio2"},
    {"studio ii", "studio2"},
    {"sv8000", "sv8000"},
    {"super vision 8000", "sv8000"},
    {"tv jack 8000", "sv8000"},
    {"vidbrain", "videobrain"},
    {"compucolor", "compucolor"},
    {"compclr2", "compucolor"},
    {"astrocde", "astrocade"},
    {"professional arcade", "astrocade"},
    {"pk8000", "pk8000"},
    {"pk 8000", "pk8000"},
    {"pk-8000", "pk8000"},
    {"ut-88", "ut88", "ut-88"},
    {"ut88", "ut88", "ut-88"},
    {"mikro-80", "ut88", "micro-80"},
    {"mikro80", "ut88", "micro-80"},
    {"micro-80", "ut88", "micro-80"},
    {"multi 8", "multi8"},
    {"multi-8", "multi8"},
    {"multi8", "multi8"},
    {"fp-1100", "fp1100"},
    {"fp1100", "fp1100"},
    {"fp-1000", "fp1100"},
    {"smc-777", "smc777"},
    {"smc777", "smc777"},
    {"rx-78", "rx78"},
    {"rx78", "rx78"},
    {"phc-25", "phc25"},
    {"phc25", "phc25"},
    {"dream 6800", "dream6800"},
    {"dream6800", "dream6800"},
    {"pyldin", "pyldin"},
    {"hp-150", "hp150"},
    {"hp150", "hp150"},
    {"piccoline", "rc759"},
    {"rc759", "rc759"},
    {"hp 150", "hp150"},
    {"hp-85b", "hp85", "hp85b"},
    {"hp-85", "hp85"},
    {"hp-87", "hp85", "hp87xm"},
    {"hp87", "hp85", "hp87xm"},
    {"hp-86", "hp85", "hp86b"},
    {"hp86", "hp85", "hp86b"},
    {"hp85", "hp85"},
    {"hp 85", "hp85"},
    {"series 80", "hp85"},
    {"pyldin-601", "pyldin"},
    {"pyldin 601", "pyldin"},
    {"pyl601", "pyldin"},
    {"sage ii", "sage2"},
    {"sage 2", "sage2"},
    {"sage2", "sage2"},
    {"corvus concept", "concept"},
    {"corvus", "concept"},
    {"dimension 68000", "dim68k"},
    {"micro craft dimension", "dim68k"},
    {"dim68k", "dim68k"},
    {"abc 1600", "abc1600"},
    {"abc1600", "abc1600"},
    {"abcenix", "abc1600"},
    {"dream-6800", "dream6800"},
    {"cosmac vip", "vip"},
    {"rca vip", "vip"},
    {"vip", "vip"},
    {"chip-8", "vip"},
    {"kim-1", "kim1"},
    {"kim1", "kim1"},
    {"sym-1", "sym1"},
    {"sym1", "sym1"},
    {"aim 65", "aim65"},
    {"aim-65", "aim65"},
    {"aim65", "aim65"},
    {"siemens pc100", "aim65", "pc100"},
    {"tec-1a", "tec1", "tec1a"},
    {"tec-1", "tec1"},
    {"tec1", "tec1"},
    {"pmi-80", "pmi80"},
    {"pmi80", "pmi80"},
    {"et-3400", "et3400"},
    {"et3400", "et3400"},
    {"lc 80", "lc80"},
    {"lc-80", "lc80"},
    {"lc80", "lc80"},
    {"tk2000", "mpf2", "tk2000"},
    {"tk 2000", "mpf2", "tk2000"},
    {"tkdos", "mpf2", "tk2000"},
    {"mpf-ii", "mpf2", "mpf-ii"},
    {"mpf2", "mpf2", "mpf-ii"},
    {"mpf-ip", "mpf1p"},
    {"mpf-1p", "mpf1p"},
    {"mpf1p", "mpf1p"},
    {"micro-professor i plus", "mpf1p"},
    {"micro-professor", "mpf1"},
    {"microprofessor", "mpf1"},
    {"mpf-i", "mpf1"},
    {"mpf-1", "mpf1"},
    {"mpf1", "mpf1"},
    {"mk-14", "mk14"},
    {"mk14", "mk14"},
    {"instructor 50", "instructor50"},
    {"elektor", "tvgc"},
    {"intvecs", "intellivision", "ecs"},
    {"intellivision", "intellivision"},
    {"intv", "intellivision"},
    {"champion 2711", "champion2711"},
    {"champion2711", "champion2711"},
    {"unichamp", "champion2711"},
    {"videopac+", "odyssey2", "g7400"},
    {"videopac plus", "odyssey2", "g7400"},
    {"g7400", "odyssey2", "g7400"},
    {"jopac", "odyssey2", "jo7400"},
    {"videopac", "odyssey2", "g7000"},
    {"g7000", "odyssey2", "g7000"},
    {"odyssey2", "odyssey2"},
    {"odyssey 2", "odyssey2"},
    {"odyssey^2", "odyssey2"},
    {"elf ii", "elf2"},
    {"elf2", "elf2"},
    {"netronics", "elf2"},
    {"tmc-600", "tmc600"},
    {"tmc600", "tmc600"},
    {"telmac 1800", "telmac", "telmac1800"},
    {"telmac", "telmac"},
    {"oscom nano", "telmac", "nano"},
    {"comx-35", "comx35"},
    {"comx35", "comx35"},
    {"comx", "comx35"},
    {"pecom 32 & 64", "pecom"},
    {"pecom 32", "pecom", "pecom32"},
    {"pecom", "pecom"},
    {"dai personal computer", "dai"},
    {"aamber pegasus", "pegasus"},
    {"applix 1616", "applix"},
    {"transam triton", "triton"},
    {"powertran cortex", "cortex"},
    {"polycorp poly", "poly1"},
    {"applix", "applix"},
    {"indata dai", "dai"},
    {"vector-06c", "vector06"},
    {"vector 06c", "vector06"},
    {"vector06c", "vector06"},
    {"vector-06", "vector06"},
    {"vector 06", "vector06"},
    {"vector06", "vector06"},
    {"pasopia 7", "pasopia", "pasopia7"},
    {"pasopia7", "pasopia", "pasopia7"},
    {"pasopia", "pasopia", "pasopia"},
    {"ondra", "ondra"},
    {"juku", "juku"},
    {"agon light 2", "agon", "light2"},
    {"agon light", "agon"},
    {"agonlight2", "agon", "light2"},
    {"agonlight", "agon"},
    {"console8", "agon", "console8"},
    {"agon", "agon"},
    {"neo6502", "neo6502"},
    {"cerberus 2100", "cerberus", "2100"},
    {"cerberus2100", "cerberus", "2100"},
    {"cerberus 2080", "cerberus", "2080"},
    {"cerberus2080", "cerberus", "2080"},
    {"cerberus", "cerberus"},
    {"the byte attic cerberus", "cerberus"},
    {"commander x16", "x16"},
    {"commanderx16", "x16"},
    {"cx16", "x16"},
    {"x16", "x16"},
    {"a5105", "a5105"},
    {"a 5105", "a5105"},
    {"iq 151", "iq151"},
    {"iq-151", "iq151"},
    {"iq151", "iq151"},
    {"pmd 85", "pmd85"},
    {"pmd-85", "pmd85"},
    {"pmd85", "pmd85"},
    {"didaktik alfa", "pmd85", "didaktik-alfa"},
    {"bk-0010", "bk"},
    {"bk-0011", "bk"},
    {"bk 0010", "bk"},
    {"bk 0011", "bk"},
    {"bk0010", "bk"},
    {"bk0011", "bk"},
    {"bk-0011m", "bk"},
    {"bk 0011m", "bk"},
    {"bk0011m", "bk"},
    {"newbrain", "newbrain"},
    {"380z", "rm380z"},
    {"480z", "rm480z"},
    {"rm480z", "rm480z"},
    {"rm380z", "rm380z"},
    {"alphatronic pc", "alphatronic"},
    {"alphatro", "alphatronic"},
    {"nabu", "nabu"},
    {"kontiki-100", "tiki100"},
    {"tiki-100", "tiki100"},
    {"tiki100", "tiki100"},
    {"homelab", "homelab"},
    {"brailab", "homelab"},
    {"orao", "orao"},
    {"jr-100", "jr100"},
    {"jr100", "jr100"},
    {"jr-200", "jr200"},
    {"jr200", "jr200"},
    {"basic master level 3", "bml3", "mb6892"},
    {"basic master jr. level 3", "bml3", "mb6892"},
    {"hitachi s1", "bml3", "mbs1"},
    {"basic master", "basicmaster"},
    {"orion-128", "orion128"},
    {"orion 128", "orion128"},
    {"specialist", "specialist"},
    {"apricot", "apricot"},
    {"victor 9000", "victor9000"},
    {"victor9000", "victor9000"},
    {"sirius 1", "victor9000"},
    {"z-100", "z100"},
    {"z100", "z100"},
    {"h-100", "z100"},
    {"octopus", "octopus"},
    {"nimbus", "nimbus"},
    {"mindset", "mindset"},
    {"compis", "compis"},
    {"philips yes", "yes"},
    {"philips :yes", "yes"},
    {"agat-7", "agat", "agat7"},
    {"agat7", "agat", "agat7"},
    {"agat-9", "agat", "agat9"},
    {"agat9", "agat", "agat9"},
    {"agat", "agat"},
    {"sprinter", "sprinter"},
    {"korvet", "korvet"},
    {"pk8020", "korvet"},
    {"uknc", "uknc"},
    {"ms-0511", "uknc"},
    {"ms 0511", "uknc"},
    {"ms0511", "uknc"},
    {"dvk-1", "dvk", "dvk-1"},
    {"dvk-2", "dvk", "dvk-2"},
    {"dvk-3", "dvk", "dvk-3"},
    {"dvk", "dvk"},
    {"partner-01.01", "radio86rk", "Partner 01.01"},
    {"partner 01.01", "radio86rk", "Partner 01.01"},
    {"radio-86rk", "radio86rk"},
    {"radio 86rk", "radio86rk"},
    {"osborne executive", "osborne", "executive"},
    {"osborne", "osborne"},
    {"kaypro 10", "kaypro", "kaypro10"},
    {"kaypro 4", "kaypro", "kaypro4"},
    {"kaypro iv", "kaypro", "kaypro4"},
    {"kaypro ii", "kaypro", "kaypro2"},
    {"kaypro", "kaypro"},
    {"xerox 820-ii", "xerox820", "820ii"},
    {"xerox 820", "xerox820"},
    {"zorba", "zorba"},
    {"otrona attache", "attache"},
    {"visual 1050", "v1050"},
    {"ampro", "ampro"},
    {"iskra delta", "idpartner"},
    {"idpartner", "idpartner"},
    {"rc703", "rc702", "rc703"},
    {"rc702", "rc702"},
    {"bondwell 2", "bondwell", "bw2"},
    {"bondwell 12", "bondwell", "bw12"},
    {"bondwell", "bondwell"},
    {"big board", "xerox820", "bigboard"},
    {"bigboard", "xerox820", "bigboard"},
    {"qx-16", "qx10", "qx16"},
    {"qx 16", "qx10", "qx16"},
    {"qx16", "qx10", "qx16"},
    {"qx-10", "qx10"},
    {"qx 10", "qx10"},
    {"qx10", "qx10"},
    {"olivetti m20", "m20"},
    // MAME's names for its software lists
    {"osborne1", "osborne"},
    {"osborne2", "osborne", "executive"},
    {"qx10_flop", "qx10"},
    {"xerox820ii", "xerox820", "820ii"},
    {"xerox820", "xerox820"},
    {"m20", "m20"},
    {"jupace", "jupace"},
    {"cgenie", "cgenie"},
    {"m5", "m5"},
    {"mbee", "microbee"},
    {"svi318", "svi"},
    {"svi328", "svi"},
    {"laser2001", "crvision"},
    {"mt65", "microtan"},
    {"sg1000", "sc3000"},
    {"sc3000", "sc3000"},
    {"adam", "adam"},
    {"pc8801", "pc88"},
    {"mz700", "mz"},
    {"mz2500", "mz2500"},
    {"exl100", "exl100"},
    {"pcjr", "ibmpc", "pcjr"},
    {"ibmpcjr", "ibmpc", "pcjr"},
    {"ibm5160", "ibmpc", "5160"},
    {"ibm5170", "ibmpc", "5170"},
    {"ibm5150", "ibmpc", "5150"},
    {"tandy 1000tx", "ibmpc", "1000tx"},
    {"tandy 1000 tx", "ibmpc", "1000tx"},
    {"tandy 1000tl", "ibmpc", "1000tl"},
    {"tandy 1000 tl", "ibmpc", "1000tl"},
    {"tandy 1000sl", "ibmpc", "1000sl2"},
    {"tandy 1000 sl", "ibmpc", "1000sl2"},
    {"tandy 1000hx", "ibmpc", "1000hx"},
    {"tandy 1000 hx", "ibmpc", "1000hx"},
    {"tandy 1000", "ibmpc", "1000sx"},
    {"tandy 1000sx", "ibmpc", "1000sx"},
    {"t1000", "ibmpc", "1000sx"},
    {"pc1512", "ibmpc", "pc1512"},
    {"pc-1512", "ibmpc", "pc1512"},
    {"pc1640", "ibmpc", "pc1640"},
    {"pc-1640", "ibmpc", "pc1640"},
    {"olivetti m24", "ibmpc", "m24"},
    {"m24", "ibmpc", "m24"},
    {"at&t 6300", "ibmpc", "m24"},
    {"ec1840", "ibmpc", "es1840"},
    {"es1840", "ibmpc", "es1840"},
    {"ec1841", "ibmpc", "es1841"},
    {"es1841", "ibmpc", "es1841"},
    {"ec1845", "ibmpc", "es1845"},
    {"es1845", "ibmpc", "es1845"},
    {"iskra 1030", "ibmpc", "iskra1030"},
    {"iskra 1031", "ibmpc", "iskra1031"},
    {"thomson to16", "ibmpc", "to16"},
    {"decision mate", "dmv"},
    {"decisionmate", "dmv"},
    {"ncr dmv", "dmv"},
    {"dmv", "dmv"},
    {"dec rainbow", "rainbow", "100b"},
    {"rainbow 100", "rainbow", "100b"},
    {"rainbow100", "rainbow", "100b"},
    {"mbc-55", "mbc55x", "mbc555-2"},
    {"mbc55", "mbc55x", "mbc555-2"},
    {"mbc 55", "mbc55x", "mbc555-2"},
    {"poisk", "poisk", "poisk1"},
    {"mc1502", "poisk", "ms1502"},
    {"ms1502", "poisk", "ms1502"},
    {"ms 1502", "poisk", "ms1502"},
    {"mc 1502", "poisk", "ms1502"},
    {"ibm pc", "ibmpc"},
    {"ibm-pc", "ibmpc"},
    {"ibmpc", "ibmpc"},
    {"pc compatible", "ibmpc"},
    {"ms-dos", "ibmpc"},
    {"msdos", "ibmpc"},
};

bool has_word(std::string_view text, std::string_view word) {
  for (auto at = text.find(word); at != std::string_view::npos; at = text.find(word, at + 1)) {
    const auto edge = [&](std::size_t i) {
      return i >= text.size() || !std::isalnum(static_cast<unsigned char>(text[i]));
    };
    if ((at == 0 || edge(at - 1)) && edge(at + word.size())) {
      return true;
    }
  }
  return false;
}

// The machine that the nearest folder with a machine's name in it says. A game's own folder, as TOSEC names it, doesn't
// count: "Dragon Buster (1987)(Dempa)" is for no Dragon. Nor does a format's: "[M5]".
FolderWord folder_core(const std::filesystem::path& path) {
  for (auto folder = path.parent_path(); folder.has_filename(); folder = folder.parent_path()) {
    const auto u = folder.filename().u8string();
    const auto name = lower(std::string_view(reinterpret_cast<const char*>(u.data()), u.size()));
    if (name.starts_with('[') || name.find("(19") != std::string::npos || name.find("(20") != std::string::npos) {
      continue;
    }
    // A short N64 folder name can also occur in unrelated project names.
    if (name == "n64") {
      return {"n64", "n64"};
    }
    FolderWord found; // the longest: "Super NES" isn't an NES
    for (const auto& entry : kFolders) {
      if (entry.word.size() > found.word.size() && has_word(name, entry.word)) {
        found = entry;
      }
    }
    if (!found.word.empty()) {
      return found;
    }
  }
  return {};
}

// ---- the files ----

bool starts(std::span<const std::uint8_t> data, std::string_view text, std::size_t at = 0) {
  return data.size() >= at + text.size() &&
         std::equal(text.begin(), text.end(), data.begin() + static_cast<std::ptrdiff_t>(at),
                    [](char a, std::uint8_t b) { return static_cast<std::uint8_t>(a) == b; });
}

// The first sector number on a DSK or Extended DSK's first track: a CPC's AMSDOS formats number theirs from &C1 or &41,
// a +3's and a PCW's from 1.
std::optional<int> dsk_first_sector(std::span<const std::uint8_t> d) {
  if ((!starts(d, "MV - CPC") && !starts(d, "EXTENDED CPC DSK")) || !starts(d, "Track-Info", 0x100) ||
      d.size() < 0x11B || d[0x115] == 0) {
    return std::nullopt;
  }
  int first = 255;
  for (std::size_t s = 0; s < d[0x115] && 0x11A + s * 8 < d.size(); ++s) {
    first = std::min<int>(first, d[0x11A + s * 8]);
  }
  return first;
}

// An Elwro 800 Junior's disk: 80 tracks and two sides, with the sectors in the order that CP/J's FORMAT gives them.
bool is_elwro_disk(std::span<const std::uint8_t> d) {
  constexpr std::array<std::uint8_t, 4> kOrder{1, 6, 2, 7};
  if (!starts(d, "EXTENDED CPC DSK") || !starts(d, "Track-Info", 0x100) || d.size() < 0x11A + kOrder.size() * 8 ||
      d[0x30] < 80 || d[0x31] != 2) {
    return false;
  }
  for (std::size_t i = 0; i < kOrder.size(); ++i) {
    if (d[0x11A + i * 8] != kOrder[i]) {
      return false;
    }
  }
  return true;
}

// The disks of ICE Felix's HC computers, both in the order of the format they were described by: BASIC's, of 16 sectors
// of 256 bytes, and CP/M's, whose first sector drives the interface's controller at &85 and &87.
enum class HcDisk { No, Basic, Cpm40, Cpm80 };
HcDisk hc_disk(std::span<const std::uint8_t> d) {
  constexpr std::size_t kFirstSector = 0x200;
  constexpr int kIn = 0xDB;
  constexpr int kOut = 0xD3;
  if ((!starts(d, "MV - CPC") && !starts(d, "EXTENDED CPC DSK")) || !starts(d, "Track-Info", 0x100) ||
      d.size() < kFirstSector + 512 || d[0x31] != 2 || dsk_first_sector(d) != 1) {
    return HcDisk::No;
  }
  const int sectors = d[0x115];
  const int size = d[0x11B];
  if (sectors == 16 && size == 1) {
    return HcDisk::Basic;
  }
  if (sectors != 9 || size != 2) {
    return HcDisk::No;
  }
  bool out = false;
  bool in = false;
  for (std::size_t i = kFirstSector; i + 1 < kFirstSector + 512; ++i) {
    out = out || (d[i] == kOut && d[i + 1] == 0x87);
    in = in || (d[i] == kIn && d[i + 1] == 0x85);
  }
  return !out || !in ? HcDisk::No : d[0x30] < 80 ? HcDisk::Cpm40 : HcDisk::Cpm80;
}

// An MSX's CAS that is a PK8000's: BASIC and machine code go to the memory from &4000, where an MSX has its ROM. A
// program in BASIC is at &4001 and starts with the address of its second line, and code starts with its own.
bool is_pk8000_tape(std::span<const std::uint8_t> d) {
  constexpr std::size_t kMark = 8;
  constexpr std::size_t kHeader = 16; // ten bytes of the type, and the name
  constexpr std::uint8_t kCode = 0xD0;
  constexpr std::uint8_t kBasic = 0xD3;
  if (d.size() <= kMark || (d[kMark] != kCode && d[kMark] != kBasic)) {
    return false;
  }
  std::size_t next = kMark + kHeader;
  while (next + kMark + 1 < d.size() &&
         !std::equal(d.begin(), d.begin() + kMark, d.begin() + static_cast<std::ptrdiff_t>(next))) {
    next += kMark;
  }
  if (next + kMark + 1 >= d.size()) {
    return false;
  }
  const int address = d[next + kMark] | (d[next + kMark + 1] << 8);
  constexpr int kFirstLine = 0x4001;
  constexpr int kLongestLine = 0x0105; // 255 characters, the next line's address, its own number and a zero
  constexpr int kPastCode = 0x8000;
  return d[kMark] == kBasic ? address > kFirstLine && address <= kFirstLine + kLongestLine
                            : address >= kFirstLine - 1 && address < kPastCode;
}

// A Macintosh's disk: its file system's mark in the third sector (HFS or MFS), after a DiskCopy 4.2 header if it has one.
bool is_macintosh_disk(std::span<const std::uint8_t> d) {
  constexpr std::size_t kHeader = 0x54;
  const auto volume = [&](std::size_t start) {
    const std::size_t mark = start + 0x400;
    return d.size() > mark + 1 && ((d[mark] == 0x42 && d[mark + 1] == 0x44) || (d[mark] == 0xD2 && d[mark + 1] == 0xD7));
  };
  const bool disk_copy = d.size() > kHeader && d[0] < 64 && d[0x52] == 0x01 && d[0x53] == 0x00;
  return volume(0) || (disk_copy && volume(kHeader));
}

// A Lisa's disk that starts: its boot block begins with a jump over the operating system's mark, or, on a disk that
// brings its own system (MacWorks, Xenix, LisaTest), with MOVE #2700,SR. A Macintosh's begins "LK". Most images have
// DiskCopy 4.2's header first.
// An Apple II's hard disk, or a larger floppy: ProDOS's blocks, bare or in a 2MG file. One with GS/OS has its SYSTEM
// folder in the volume's directory, and is the IIGS's; ProDOS 8's start from a IIe too. Empty: no volume of ProDOS's.
std::vector<std::string> prodos_cores(std::span<const std::uint8_t> d) {
  constexpr std::size_t kBlock = 512, kEntry = 39, kEntries = 13;
  const std::size_t directory = (starts(d, "2IMG") ? 64 : 0) + 2 * kBlock;
  if (d.size() < directory + kBlock || (d[directory + 4] >> 4) != 0xf) { // the volume's own entry
    return {};
  }
  constexpr std::string_view kSystem = "\xD6SYSTEM"; // a folder, and the length of its name
  for (std::size_t entry = 1; entry < kEntries; ++entry) {
    if (starts(d, kSystem, directory + 4 + entry * kEntry)) {
      return {"apple2gs"};
    }
  }
  return {"apple2", "apple2gs"};
}

bool is_lisa_boot_disk(std::span<const std::uint8_t> d, std::uint64_t size) {
  constexpr std::size_t kHeader = 0x54;
  constexpr std::size_t kCode = 12;
  constexpr std::uint64_t kDisk = 409600;
  const bool disk_copy = d.size() > kHeader + kCode && d[0] < 64 && d[0x52] == 0x01 && d[0x53] == 0x00;
  if (!disk_copy && (size != kDisk || d.size() < kCode)) {
    return false;
  }
  const std::size_t at = disk_copy ? kHeader : 0;
  const bool office = d[at] == 0x4E && d[at + 1] == 0xFA && d[at + 4] == 0xAA && d[at + 5] == 0xAA;
  const bool own = d[at] == 0x46 && d[at + 1] == 0xFC && d[at + 2] == 0x27 && d[at + 3] == 0x00;
  return office || own;
}

// A DMK says how long its tracks are. One of 8 inches or high density has over 10,000 bytes, a TRS-80's own 6,400.
bool has_long_dmk_tracks(std::span<const std::uint8_t> d) {
  constexpr std::size_t kHeader = 16;
  constexpr int kLong = 10'000;
  return d.size() >= kHeader && (d[2] | d[3] << 8) >= kLong;
}

constexpr std::size_t kM5TapeType = 0x12; // what a .cas of the Sord M5 says its first program is

// A disk that the Sord M5's Brno board starts from: its first sector begins with SYR.
bool starts_m5_brno(std::span<const std::uint8_t> d) {
  constexpr std::size_t kFirstSector = 0x200; // in a DSK
  constexpr std::string_view kMark("SYR\0", 4);
  return starts(d, starts(d, "EXTENDED") || starts(d, "MV - CPC") ? kMark : std::string_view("SYR\0\xEA\xC1", 6),
                starts(d, "EXTENDED") || starts(d, "MV - CPC") ? kFirstSector : 0);
}

// The contents' machines, or nothing where they don't tell.
// A disk of the TI-99/4A's kind (its first sector says DSK) with the Geneve's system on it.
bool is_geneve_system(std::span<const std::uint8_t> d) {
  constexpr std::size_t kTiSector = 256;
  constexpr std::size_t kMark = 13;
  if (d.size() < kTiSector || !starts(d.subspan(kMark), "DSK")) {
    return false;
  }
  for (std::size_t at = kTiSector; at + kTiSector <= d.size(); at += kTiSector) {
    if (starts(d.subspan(at), "SYSTEM/SYS") || starts(d.subspan(at), "SYSTEM-SYS")) {
      return true;
    }
  }
  return false;
}

// An Orion-128 disk whose system the Z80 card's monitor 3.5 starts: OS-DOS 3 for 60K, which has its name in the first
// sector, or one of the ACP/M family. OS-DOS 2 for 48K prints through the monitor into a page that isn't shown there, and
// needs the ROM disk's DOS.
bool orion_system_disk(std::span<const std::uint8_t> d) {
  constexpr std::uint8_t kJump = 0xC3;
  constexpr std::size_t kSector = 0x400;
  if (d.size() < 2 * kSector || d[0] != kJump) {
    return false;
  }
  const std::size_t code = static_cast<std::size_t>(d[1] | (d[2] << 8));
  if (code >= kSector) {
    return false;
  }
  using namespace std::string_view_literals;
  return starts(d, "OS-DOS 6", 0x20) || starts(d, "\x21\x00\xCB"sv, code) || starts(d, "\x21\xDB\x00"sv, code) ||
         starts(d, "\xF3\x31\xC0"sv, code);
}

// A disk of the Z80NE: the preset that starts it, by the first instructions of its system. The 5.5K floppy BASIC's
// disks are known by the shape of their first track, a disk of files by the name in z80ne.com's ImageDisk files. Empty
// for any other. A DMK has each byte twice.
std::string_view z80ne_disk(std::string_view ext, std::span<const std::uint8_t> d) {
  if (ext != "imd" && ext != "dmk" && ext != "dsk") {
    return {};
  }
  constexpr std::array<std::uint8_t, 6> kNeDos{0x31, 0xFC, 0x41, 0x21, 0xDC, 0x42};
  constexpr std::array<std::uint8_t, 6> kGraphicNeDos{0x31, 0xFC, 0x41, 0xCD, 0xDA, 0x42};
  constexpr std::array<std::uint8_t, 6> kSone{0xC3, 0x21, 0x10, 'I', 'P', 'L'};
  const bool imd = starts(d, "IMD ");
  const auto first_track = d.first(std::min<std::size_t>(d.size(), 7000));
  const auto has = [&](std::span<const std::uint8_t> code) {
    std::vector<std::uint8_t> bytes;
    for (const std::uint8_t byte : code) {
      bytes.insert(bytes.end(), imd ? 1 : 2, byte);
    }
    return !std::ranges::search(first_track, bytes).empty();
  };
  if (has(kNeDos)) {
    return "z80netf";
  }
  if (has(kGraphicNeDos)) {
    return "z80neg";
  }
  if (has(kSone)) {
    return "z80neg-sone";
  }
  if (!imd) {
    return {};
  }
  const auto end = std::ranges::find(d, std::uint8_t{0x1A});
  if (d.end() - end < 6) {
    return {};
  }
  const auto track = std::span(d).subspan(static_cast<std::size_t>(end - d.begin()) + 1);
  if ((track[0] == 0 || track[0] == 2) && track[3] == 17 && track[4] == 0) {
    return "z80netf-basic";
  }
  const std::string_view comment(reinterpret_cast<const char*>(d.data()), static_cast<std::size_t>(end - d.begin()));
  return comment.find("Z80 N.E.") != std::string_view::npos ? "z80neg-sone" : std::string_view{};
}

std::vector<std::string> cores_by_contents(std::string_view ext, std::span<const std::uint8_t> d, std::uint64_t size) {
  if (ext == "dsk" && is_geneve_system(d)) {
    return {"geneve"};
  }
  if (ext == "dsk" && devices::is_mits_disk_size(size) && devices::is_mits_disk(d)) {
    return {"altair"};
  }
  if (devices::is_hp150_disk(d)) {
    return {"hp150"};
  }
  if (ext == "nsi" && devices::starts_advantage(d)) {
    return {"advantage"};
  }
  if (devices::is_ep128_tape(d)) {
    return {"enterprise"};
  }
  if (ext == "dsk" && (starts(d, "MFM_DISK") || starts(d, "ORICDISK"))) {
    return {"oric"};
  }
  if (ext == "dsk" && starts(d, "DSK", 0x0D) && d[0x0C] != ' ') { // a TI-99's: a name, the sectors in a track, and this
    return {"ti99"};
  }
  if (starts(d, "C64-TAPE-RAW") && d.size() > 13) {
    return {d[13] == 1 ? "vic20" : d[13] == 2 ? "c16" : "c64"};
  }
  if (starts(d, "C16-TAPE-RAW")) {
    return {"c16"};
  }
  if (starts(d, "C64 CARTRIDGE") || starts(d, "C64S tape") || starts(d, "C64 tape image")) {
    return {"c64"};
  }
  if (starts(d, "C128 CARTRIDGE")) {
    return {"c128"};
  }
  if (starts(d, "NEO\x01")) {
    return {"neogeo"};
  }
  if (starts(d, "\x03NEO")) {
    return {"neo6502"};
  }
  // MOS's header, after its jump: a version, and whether it runs with addresses of 24 bits
  if (ext == "bin" && d.size() > 0x44 && starts(d.subspan(0x40), "MOS") && d[0x43] == 0 && d[0x44] <= 1) {
    return {"agon"};
  }
  if (starts(d, "CX16 CARTRIDGE")) {
    return {"x16"};
  }
  if (starts(d, "VIC20 CARTRIDGE")) {
    return {"vic20"};
  }
  if (starts(d, "GCR-1541") || starts(d, "GCR-1571") || starts(d, "P64-1541")) {
    return {"c64", "c128", "vic20", "c16"};
  }
  if (ext == "snp" && starts(d, "LOAD:")) {
    return {"apple1"};
  }
  if (starts(d, "MV - SNA")) {
    return {"amstradcpc"};
  }
  if (starts(d, "RIFF") && starts(d, "AMS!", 8)) {
    return {"amstradcpc"};
  }
  if (starts(d, "ZXST") || starts(d, "SINCLAIR")) {
    return {"zxspectrum"};
  }
  if (ext == "bas" && devices::is_newbrain_tape(d)) {
    return {"newbrain"};
  }
  if (ext == "ct2" && starts(d, "CTK2")) {
    return {"mpf2"};
  }
  if (ext == "tap" && devices::is_orao_tap(d)) {
    return {"orao"};
  }
  if (ext == "tap" && devices::is_nascom_basic_tap(d)) {
    return {"nascom"};
  }
  if ((ext == "bin" || ext == "chf") && size % 0x400 == 0 && size <= 0x10000 &&
      (starts(d, "\x55\x2B") || starts(d, "\x55\x08"))) {
    return {"channelf"}; // the byte that its console looks for, and what follows it on nearly every cartridge
  }
  if (ext == "bin" && size >= 0x18000 && starts(d, std::string_view("\0\0\x55\xAA", 4))) {
    return {"segaai"}; // the mark that its ROM looks for on a card
  }
  if ((ext == "bin" || ext == "rom") && size >= 0x8000 && std::has_single_bit(size) && starts(d, "\xA5\xF1")) {
    return {"psion3"}; // the mark of a flash disk
  }
  if (ext == "prg" && starts(d, std::string_view("PROG\1\0\0\0", 8))) {
    return {"jr100"};
  }
  if ((ext == "bin" && devices::is_bmjr_tape(d)) || (ext == "s" && devices::is_s_record_program(d))) {
    return {"basicmaster"};
  }
  if (ext == "cjr" && devices::is_cjr(d)) {
    return {"jr200"};
  }
  if (ext == "l3" && devices::is_l3_tape(d)) {
    return {"bml3"};
  }
  if ((ext == "l3b" && devices::is_s1_bits(d)) || (ext == "l3c" && devices::is_s1_levels(d))) {
    return {"bml3"};
  }
  if (ext == "bin" && d.size() >= 4) {
    // A BK's program: its address and length come first, and little or nothing follows it.
    constexpr std::uint64_t kLongestTail = 512;
    const int address = d[0] | (d[1] << 8);
    const std::uint64_t length = d[2] | (d[3] << 8);
    if (address >= 0200 && address <= 01000 && address % 2 == 0 && length != 0 && size >= length + 4 &&
        size - length - 4 < kLongestTail) {
      return {"bk"};
    }
  }
  if (ext == "sna" && (size == 49179 || size == 131103 || size == 147487)) {
    return {"zxspectrum"};
  }
  if (starts(d, "UEF File!")) {
    return {"bbcmicro", "electron"};
  }
  if (ext == "z80" && starts(d, "\xD3\xD3\xD3", 13)) { // Headersave, the Z 1013's own
    return {"z1013"};
  }
  // A Z 9001's program counts its records from 0, a KC 85/2's from 1; BASIC's files do on both.
  if (starts(d, "KC-TAPE by AF", 1) && d.size() > 16) {
    return d[16] == 0 ? std::vector<std::string>{"kc87"} : std::vector<std::string>{"kc85", "kc87"};
  }
  if ((ext == "com" || ext == "bas") &&
      (starts(d, std::string_view("\0\4", 2)) || starts(d, std::string_view("\0\5", 2)))) {
    // an Enterprise program's header: its kind and its length, which leaves out the header's 16 bytes
    if (d.size() > 16 && d[2] + d[3] * 256U + 16 <= size && (d[2] | d[3]) != 0) {
      return {"enterprise"};
    }
  }
  if (ext == "com") { // a Z 9001's by its header record or an emulator plug-in's; else a PC's or CP/M's program
    const bool header = starts(d, "COM", 8) && d.size() > 16 && d[16] >= 2 && d[16] <= 4;
    return starts(d, "\xCD\x20" "B:") || header ? std::vector<std::string>{"kc87"} : std::vector<std::string>{};
  }
  if ((ext == "tap" && devices::begins_as_ondra_tap(d)) ||
      (ext == "bin" && devices::begins_as_ondra_program(d, size))) {
    return {"ondra"};
  }
  if (ext == "hex") {
    // Intel hex is anyone's; the IQ 151's monitor writes it with 80 bytes to a line
    constexpr std::size_t kLongRecord = 64;
    auto lines = d;
    while (lines.size() < size && !lines.empty() && lines.back() != '\n' && lines.back() != '\r') {
      lines = lines.first(lines.size() - 1); // the line that is cut short
    }
    const auto code = devices::read_iq151_code(lines);
    if (code && code->longest_record >= kLongRecord) {
      return {"iq151"};
    }
  }
  if (ext == "ptp" && devices::is_pmd85_tape(d)) { // else a Primo's
    return {"pmd85"};
  }
  if (ext == "prg" && devices::is_bally_prg(d)) { // else a Commodore's, or a Bally program that isn't a listing
    return {"astrocade"};
  }
  if (starts(d, "BANDAI SFC-ADX")) { // a small cartridge for the Sufami Turbo; else .st is an Atari ST's disk
    return {"snes"};
  }
  if (starts(d, "RSY")) {
    return {"atarist"};
  }
  if (ext == "prg" || ext == "tos") {
    // A TOS program: 601Ah, then the lengths of its text, data and symbols, which the file has room for. A Commodore's
    // PRG begins with its load address, so one for 1A60h has the same first two bytes and seldom the rest.
    if (starts(d, "\x60\x1A") && d.size() >= 28) {
      const auto length = [&](std::size_t at) {
        std::uint64_t value = 0;
        for (std::size_t i = 0; i < 4; ++i) {
          value = value << 8 | d[at + i];
        }
        return value;
      };
      const auto text = length(2);
      if (text != 0 && 28 + text + length(6) + length(14) <= size) {
        return {"atarist"};
      }
    }
  }
  if (d.size() >= 16 && d[0] == 0x96 && d[1] == 0x02 &&
      ((d[4] == 128 && d[5] == 0) || (d[4] == 0 && d[5] <= 2))) { // ATR
    return {"atari800"};
  }
  constexpr std::array<std::uint8_t, 6> kMyVisionStart = {0xF3, 0xED, 0x56, 0xC3, 0x3B, 0x00};
  if (d.size() >= kMyVisionStart.size() && std::equal(kMyVisionStart.begin(), kMyVisionStart.end(), d.begin())) {
    return {"myvision"};
  }
  if (ext == "dcm" && size == devices::kVmuFlashSize) { // an ATR's is packed, and smaller
    return {"vmu"};
  }
  constexpr std::array<std::string_view, 7> kPsxCards = {"mcr", "mcd", "mem", "vgs", "psm", "ddf", "bin"};
  if (std::ranges::find(kPsxCards, ext) != kPsxCards.end()) {
    const auto kind = devices::psx_card_file(d, size);
    if (kind != devices::PsxCardFile::None && (kind != devices::PsxCardFile::Save || devices::is_pocketstation_program(d))) {
      return {"pockstat"};
    }
  }
  if ((ext == "z64" || ext == "v64" || ext == "n64" || ext == "bin") && devices::n64_header(d).valid()) {
    return {"n64"};
  }
  if (ext == "bin" && devices::is_gba_cartridge(d)) {
    return {"gba"};
  }
  if (ext == "bin" && devices::is_loopy_cartridge(d)) {
    return {"loopy"};
  }
  constexpr std::size_t kSegaHeader = 0x100; // the console's name, one place later in some
  // (Sega's cartridges begin with a 68000's stack and start as well)
  if (ext == "bin" && devices::is_super_acan_cartridge(d) && !starts(d, "SEGA", kSegaHeader)) {
    return {"supracan"};
  }
  if (ext == "bin" && devices::mangajuku_cartridge(d, size) != devices::MangajukuCartridge::None) {
    return {"mangajuku"};
  }
  if (ext == "bin" && devices::is_upd777_image(d, size)) {
    return {"cassvisn"};
  }
  if (ext == "bin" && (starts(d, "HH$") || starts(d, "H\x04\xD2\xFF") || starts(d, "H\x04\xD0\xFF") ||
                       starts(d, "H\x10h\xFF"))) {
    return {"scv"}; // its ROM looks for the H, and most programs then set the stack or forbid interrupts
  }
  if (starts(d, "NES\x1A") || starts(d, "FDS\x1A") || starts(d, "*NINTENDO-HVC*", 1)) {
    return {"nes"};
  }
  constexpr std::size_t kLynxProgramMark = 6;
  if (starts(d, std::string_view("LYNX\0", 5)) || starts(d, "BS93", kLynxProgramMark)) {
    return {"atarilynx"};
  }
  constexpr std::size_t kGameBoyLogo = 0x104;
  if (starts(d, "\xCE\xED\x66\x66\xCC\x0D", kGameBoyLogo)) {
    return {"gameboy"};
  }
  for (const unsigned volume : {16u * 2048, 16u * 2352 + 24, 16u * 2352 + 16}) {
    if (starts(d, "CD001", volume + 1) && starts(d, "PLAYSTATION", volume + 8)) {
      return {"psx"};
    }
  }
  constexpr std::string_view kMegaCdDisc = "SEGADISCSYSTEM";
  constexpr std::size_t kRawHeader = 0x10; // of a sector with all its bytes
  if (starts(d, kMegaCdDisc) || starts(d, kMegaCdDisc, kRawHeader)) {
    return {"megadrive"};
  }
  constexpr std::string_view kSaturnDisc = "SEGA SEGASATURN";
  if (starts(d, kSaturnDisc) || starts(d, kSaturnDisc, kRawHeader)) {
    return {"saturn"};
  }
  constexpr std::string_view kOperaDisc = "\x01ZZZZZ\x01"; // the file system of the 3DO's discs
  if (starts(d, kOperaDisc) || starts(d, kOperaDisc, kRawHeader)) {
    return {"threedo"};
  }
  for (const std::string_view name : {"SEGA PICO", "SEGATOYS PICO", "SAMSUNG PICO"}) {
    if (starts(d, name, kSegaHeader)) {
      return {"pico"};
    }
  }
  if (starts(d, "SEGA", kSegaHeader) || starts(d, "SEGA", kSegaHeader + 1)) {
    return {"megadrive"};
  }
  if (starts(d, "ATARI7800", 1)) { // the header that collectors gave its cartridges
    return {"atari7800"};
  }
  // Sega's mark, at one of three places, with the region and size after it: from 5 to 7 they are a Game Gear's
  for (const std::size_t mark : {std::size_t{0x1FF0}, std::size_t{0x3FF0}, std::size_t{0x7FF0}}) {
    constexpr std::size_t kRegion = 15;
    if (starts(d, "TMR SEGA", mark) && d.size() > mark + kRegion && d[mark + kRegion] >> 4 < 8) {
      return {"sms"};
    }
  }
  if (starts(d, "g GCE")) { // the copyright line that a Vectrex's ROM looks for
    return {"vectrex"};
  }
  if (starts(d, "CART") && d.size() > 7 && d[4] == 0 && d[5] == 0 && d[6] == 0) { // with its board's number
    constexpr std::array<std::uint8_t, 10> kConsole = {4, 6, 7, 16, 19, 20, 71, 72, 73, 74};
    if (std::ranges::find(kConsole, d[7]) != kConsole.end()) {
      return {"atari5200"};
    }
  }
  if (starts(d, "AT8X") || starts(d, "CART") || starts(d, "FUJI")) {
    return {"atari800"};
  }
  if (constexpr std::size_t kDrive = 49; ext == "a2r" && starts(d, "A2R") && d.size() > kDrive) {
    switch (d[kDrive]) { // Applesauce's number for the drive the disk was in
    case 1:
      return {"apple2"};
    case 2:
      return {"mac", "apple2gs"};
    case 3:
      return {"victor9000"};
    default:
      break;
    }
  }
  // Machines that run MS-DOS without being a PC: by an image's header or a disk's label, or by their maker's mark in the
  // boot sector.
  if (starts(d, "ACT Apricot disk image")) {
    return {"apricot"};
  }
  if (ext == "img" && (size == 626'688 || size == 1'224'192) && d.size() > 27 && d[26] == 0 && d[27] == 2) {
    return {"victor9000"}; // the label's sector size, on a disk of a size that only its zones give
  }
  const auto boot = ext == "flp" && starts(d, "PCM") && d.size() > 13 ? d.subspan(13) : d;
  if (boot.size() >= 16 && (ext == "img" || ext == "dsk" || ext == "flp")) {
    if (starts(boot, "RML$", 3) || starts(boot, "RMX ", 3)) {
      return {"nimbus"};
    }
    if (starts(boot, "R7TA8", 2) || starts(boot, "R7TA8", 4)) {
      return {"compis"};
    }
    // Regnecentralen's own disks for the Piccoline and the Partner, and its MS-DOS's.
    if (starts(boot, "RC759 ") || starts(boot, "RC750 ") || starts(boot, "Rc Dos", 3)) {
      return {"rc759"};
    }
    if (starts(boot, "YES     ", 4)) { // Philips's; the byte before it is 0
      return {"yes"};
    }
  }
  if (starts(d, "MOOF") || (starts(d, "ER") && (ext == "hda" || ext == "img"))) { // ER: a hard disk's driver map
    return {"mac"};
  }
  constexpr std::size_t kA2rDrive = 49;
  if (starts(d, "A2R") && d.size() > kA2rDrive && d[kA2rDrive] == 2) { // 3.5 inches; a 5.25-inch one is an Apple II's
    return {"mac"};
  }
  if (is_lisa_boot_disk(d, size)) { // before the Macintosh's: MacWorks' disks can hold its file system
    return {"lisa"};
  }
  if ((ext == "img" || ext == "dsk" || ext == "image" || ext == "dc42") && is_macintosh_disk(d)) {
    return {"mac"};
  }
  // A PC's boot sector: a jump, and what DOS says of the disk where it says it. An MSX's has the same layout, but its
  // jump goes to itself.
  const bool plain = ext == "img" || ext == "ima" || ext == "360" || ext == "dsk";
  const bool jump = d.size() >= 24 && ((d[0] == 0xEB && d[1] != 0xFE) || d[0] == 0xE9);
  if (plain && jump && d[11] == 0 && d[12] == 2 && d[21] >= 0xF0 &&
      (size == 163840 || size == 184320 || size == 327680 || size == 368640 || size == 737280 || size == 1228800 ||
       size == 1474560)) {
    // Sanyo's DOS for its MBC-550 signs what it formats.
    if (std::string_view(reinterpret_cast<const char*>(d.data()) + 3, 5) == "Sanyo") {
      return {"mbc55x"};
    }
    return {"ibmpc"};
  }
  if (ext == "msa" && d.size() >= 2 && d[0] == 0x0E && d[1] == 0x0F) {
    return {"atarist"};
  }
  if ((ext == "dsk" || ext == "img" || ext == "edsk") && (devices::is_fd5_disk(d) || starts_m5_brno(d))) {
    return {"m5"};
  }
  if ((ext == "fd" || ext == "img") && devices::is_exeldos_disk(d, size)) {
    return {"exl100"};
  }
  // A Nascom 2's: NAS-DOS's by its directory, CP/M's by the mark on a system disk, or a size that nothing else has.
  constexpr std::uint64_t kNascomCpmSide = 77 * 10 * 512;
  if ((ext == "dsk" || ext == "img") && (devices::is_nas_dos_disk(d, size) || size == kNascomCpmSide ||
                                         (size == 2 * kNascomCpmSide && starts(d, "NCB")))) {
    return {"nascom"};
  }
  // A DVK's system disk: 800K, with NOP first and the address of the disk controller, 172140, in the boot block.
  constexpr std::string_view kKmdAddress("\x60\xF4", 2);
  constexpr std::size_t kSector = 512;
  if ((ext == "dsk" || ext == "img") && size == 819'200 && d.size() >= kSector &&
      starts(d, std::string_view("\xA0\x00", 2)) &&
      std::string_view(reinterpret_cast<const char*>(d.data()), kSector).find(kKmdAddress) !=
          std::string_view::npos) {
    return {"dvk"};
  }
  // OS-9's on a Color Computer: the first sector has the number of sectors, and 18 for those of a track, twice.
  if (ext == "dsk" && d.size() > 0x12 && (d[0] << 16 | d[1] << 8 | d[2]) * std::uint64_t{256} == size && d[3] == 18 &&
      d[0x11] == 0 && d[0x12] == 18) {
    return {"dragon"};
  }
  // A KC 85's, whose D004 looks for one of these names in the boot sector: a disk for MicroDOS, or one for CAOS.
  if ((ext == "dsk" || ext == "img") && (starts(d, "SYSL\xAF") || starts(d, "SYXL\xAF"))) {
    return {"kc85"};
  }
  // z88dk's start of a PV-2000 cartridge, at C000. TOSEC has one among the P2000T's, under the same name but for the "V".
  if ((ext == "rom" || ext == "bin") && starts(d, "\xC3\x03\xC0\xF3\x3E\xC3\x32")) {
    return {"pv2000"};
  }
  // A P2000M's: 140K, with CP/M's loader or the UCSD p-System's first.
  if ((ext == "dsk" || ext == "img" || ext == "bin") && size == 143'360 &&
      (starts(d, std::string_view("\xC3\x80\x36", 3)) || starts(d, std::string_view("\0\0\xC3\x0D\x81", 5)))) {
    return {"p2000t"};
  }
  // A DVK-2's: an 8-inch disk, whose first track is left out, with NOP and a branch at the start of the second.
  constexpr std::uint64_t kRx01Disk = 77 * 26 * 128;
  constexpr std::size_t kSecondTrack = 26 * 128;
  if ((ext == "dsk" || ext == "img") && size == kRx01Disk && d.size() > kSecondTrack + 4 &&
      starts(d.subspan(kSecondTrack), std::string_view("\xA0\x00", 2)) && d[kSecondTrack + 3] == 1) {
    return {"dvk"};
  }
  // A UKNC's system disk: ten sectors of 512 bytes a track, and a boot block that begins with NOP and BR .+34.
  constexpr std::uint64_t kUkncSide = 80 * 10 * 512;
  if ((ext == "dsk" || ext == "img") && size >= kUkncSide && size <= 3 * kUkncSide &&
      starts(d, std::string_view("\xA0\x00\x0D\x01", 4))) {
    return {"uknc"};
  }
  // An Agat's 840K disk: 160 tracks of 21 sectors, perhaps with a comment after them, or the same as nibbles.
  constexpr std::uint64_t kAgatDisk = 160 * 21 * 256;
  if ((ext == "dsk" && size >= kAgatDisk && size <= kAgatDisk + 256) || (ext == "nib" && size == 947'520)) {
    return {"agat"};
  }
  if ((ext == "po" || ext == "do" || ext == "dsk") && size == 143'360) {
    // SOS's first block says so after its jump; ProDOS's has the words too, but elsewhere
    return {starts(d, "SOS BOOT", 3) ? "apple3" : "apple2"};
  }
  if (ext == "dsk" && !starts(d, "MV - CPC") && !starts(d, "EXTENDED CPC DSK")) { // plain sectors: no CPC's or +3's
    if (size == 819'200) {
      return {"samcoupe", "zxspectrum"}; // MGT's 800 KB
    }
    if (size == 737'280 || size == 368'640) {
      return {"msx"};
    }
  }
  if (ext == "d80") { // a Commodore 8050's 2083 sectors, with or without their error bytes; else a Didaktik's
    return size == 533'248 || size == 535'331 ? std::vector<std::string>{"pet", "cbm2"}
                                              : std::vector<std::string>{"zxspectrum"};
  }
  if (ext == "cmd") { // a TRS-80 program: a name (05h) or a block to load (01h); not a Windows script
    return !d.empty() && (d[0] == 0x05 || d[0] == 0x01) ? std::vector<std::string>{"trs80"} : std::vector<std::string>{};
  }
  if (!z80ne_disk(ext, d).empty()) {
    return {"z80ne"};
  }
  // 77 long tracks are a Model II's (or a MAX-80's), 80 a Dragon Beta's.
  if (ext == "dmk" && has_long_dmk_tracks(d)) {
    if (d[1] == 77) {
      return {"trs80m2", "trs80"};
    }
    if (d[1] == 80) {
      return {"dragonbeta", "trs80"};
    }
  }
  if (ext == "imd") { // the Piccoline's first sector names it, wherever in its track it is written
    constexpr std::size_t kFirstTrack = 9 * 1024;
    const auto label = d.first(std::min(d.size(), kFirstTrack));
    const auto named = [&](std::string_view words) {
      return !std::ranges::search(label, words, {}, {}, [](char c) { return static_cast<std::uint8_t>(c); }).empty();
    };
    if (named("RC759 ") || named("RC750 ")) {
      return {"rc759"};
    }
  }
  if (ext == "imd") { // the Super-80's DOS names itself in its first sector, and its CP/M in the BIOS's greeting
    constexpr std::size_t kSystemTrack = 14 * 1024;
    const std::string_view text(reinterpret_cast<const char*>(d.data()), std::min(d.size(), kSystemTrack));
    if (text.find("<<< DOS >>>") != std::string_view::npos || text.find("BIOS FOR SUPER 80") != std::string_view::npos) {
      return {"super80"};
    }
  }
  if (ext == "imd") { // the two words a TRS-80 Model II's boot ROM looks for on track 0
    const std::string_view text(reinterpret_cast<const char*>(d.data()), std::min<std::size_t>(d.size(), 4096));
    if (text.find("BOOT") != std::string_view::npos && text.find("DIAG") != std::string_view::npos) {
      return {"trs80m2"};
    }
  }
  if (starts(d, "SYSTEME D'ARCHIVAGE PUKALL", 1)) { // SAP
    return {"thomson"};
  }
  if (ext == "img" && size == 1'021'696) { // an FM-11 2HD disk's sectors, whose first track is shorter
    return {"fm11"};
  }
  if (starts(d, "XM7 TAPE IMAGE")) { // T77
    return {"fm7"};
  }
  // a hard disk, the Lisa 1's floppy or a later one
  if (devices::ProfileImage::recognise(d, size) || devices::is_twiggy_image(d, size) || is_lisa_boot_disk(d, size)) {
    return {"lisa"};
  }
  constexpr std::uint64_t kHardDisk = 1'000'000; // more than any floppy
  if ((ext == "hdv" || ext == "2mg" || ext == "po") && size > kHardDisk) {
    if (auto cores = prodos_cores(d); !cores.empty()) {
      return cores;
    }
  }
  if (starts(d, "2IMG")) { // a disk of 800 KB, or a hard disk, is the GS's
    return size > 200'000 ? std::vector<std::string>{"apple2gs", "apple2"} : std::vector<std::string>{"apple2"};
  }
  if (starts(d, "WOZ") && d.size() > 21) { // INFO's disk type: 1 is 5.25 inches, 2 is 3.5
    return d[21] == 2 ? std::vector<std::string>{"apple2gs", "apple2", "mac"}
                      : std::vector<std::string>{"apple2", "apple2gs"};
  }
  if (starts(d, "\xE5\x37") || starts(d, "\xE5\x37", 0x4000)) { // an Epson ROM capsule's directory
    return {"px8", "px4"};
  }
  if (starts(d, "NC100PRG", 0x200) || starts(d, "NCBOOT", 4)) { // a card's program, and a disk that starts an NC200
    return {"nc100"};
  }
  if (ext == "rom" && (starts(d, "AB") || starts(d, "AB", 0x4000))) {
    return {"msx"};
  }
  if (ext == "mgt" && !d.empty()) { // the first file's type: SAMDOS has its own, after G+DOS's for the Spectrum
    constexpr std::uint8_t kTypeBits = 0x3F, kLastSpectrum = 11, kUnused = 0;
    const std::uint8_t type = d[0] & kTypeBits;
    if (type != kUnused) {
      return type <= kLastSpectrum ? std::vector<std::string>{"zxspectrum", "samcoupe"}
                                   : std::vector<std::string>{"samcoupe", "zxspectrum"};
    }
  }
  if (ext == "tap" && devices::spc1000_tape_form(d) == devices::Spc1000TapeForm::Text) {
    return {"spc1000"};
  }
  if (ext == "cas" && devices::spc1000_tape_form(d) == devices::Spc1000TapeForm::Packed) {
    return {"spc1000"};
  }
  if (ext == "cas" && devices::is_laser500_cas(d)) {
    return {"laser500"};
  }
  if (ext == "cas" && d.size() == size && devices::is_mc1000_cas(d)) {
    return {"mc1000"};
  }
  if ((ext == "cas" || ext == "k7") && devices::is_x07_tape(d)) { // NEC's have the same ten bytes
    return {"pc88", "pc6001", "x07"};
  }
  if (ext == "cas" && starts(d, "SORDM5")) {
    return {"m5"};
  }
  if (ext == "cas" && starts(d, std::string(16, 'U') + '\x7F')) { // the leader and sync byte of its own tapes
    return {"svi"};
  }
  if (ext == "cas" && d.size() >= 8 && d[0] == 0x1F && d[1] == 0xA6 && d[2] == 0xDE && d[3] == 0xBA) {
    return {is_pk8000_tape(d) ? "pk8000" : "msx"};
  }
  if (ext == "cas" && size == 7680) { // the one block of an Imagination Machine with 8K
    return {"apf"};
  }
  if ((ext == "adf" || ext == "adz") && (starts(d, "DOS") || starts(d, "KICK"))) { // or a Kickstart disk
    return {"amiga"};
  }
  // The PC-98's FDI: a type byte of 10h to 90h, a header of 4096 bytes, sectors of 128 to 1024 and one or two sides.
  if (ext == "fdi" && d.size() >= 32 && starts(d, std::string_view("\0\0\0\0", 4)) && d[4] != 0 && (d[4] & 0x0F) == 0 &&
      starts(d, std::string_view("\0\0\0\0\x10\0\0", 7), 5)) {
    return {"pc98"};
  }
  if ((ext == "exe" || ext == "psexe" || ext == "cpe") && (starts(d, "PS-X EXE") || starts(d, "CPE\x01"))) {
    return {"psx"};
  }
  if (ext == "exe" && devices::is_sprinter_exe(d)) {
    return {"sprinter"};
  }
  if (starts(d, "T98FDDIMAGE.R")) { // NFD
    return {"pc98"};
  }
  if (is_elwro_disk(d) || hc_disk(d) != HcDisk::No) {
    return {"zxspectrum"};
  }
  if (const auto first = dsk_first_sector(d)) {
    // &C1 data, &41 system: the CPC's own. From 1: a +3's, or a CPC game's own format, which the folder has to tell.
    return *first >= 0x41 ? std::vector<std::string>{"amstradcpc"}
                          : std::vector<std::string>{"zxspectrum", "amstradcpc"};
  }
  if (ext == "adf" && size < 1'700'000) { // the root folder of RISC OS's disks, or its high density ones' size
    constexpr std::uint64_t kHighDensity = 1'638'400;
    constexpr std::size_t kFormatD = 0x401, kFormatE = 0x801;
    if (size == kHighDensity || starts(d, "Hugo", kFormatD) || starts(d, "Nick", kFormatD) ||
        starts(d, "Nick", kFormatE)) {
      return {"archimedes", "riscpc"};
    }
  }
  if (ext == "ipf" && starts(d, "CAPS")) {
    // the INFO record's platforms, four of them, big-endian: 1 Amiga, 2 Atari ST, 4 CPC, 5 Spectrum, 6 SAM, 7
    // Archimedes, 8 C64
    constexpr std::array<const char*, 9> kPlatforms{"",           "amiga",    "atarist",    "",   "amstradcpc",
                                                    "zxspectrum", "samcoupe", "archimedes", "c64"};
    std::vector<std::string> cores;
    constexpr std::size_t kInfo = 12 + 12; // the CAPS record, then INFO's own header
    constexpr std::size_t kPlatform = kInfo + 12 * 4;
    if (starts(d, "INFO", 12) && d.size() >= kPlatform + 16) {
      for (std::size_t i = 0; i < 4; ++i) {
        const auto* p = d.data() + kPlatform + i * 4;
        if (p[0] == 0 && p[1] == 0 && p[2] == 0 && p[3] < kPlatforms.size() && kPlatforms[p[3]][0] != 0) {
          cores.emplace_back(kPlatforms[p[3]]);
        }
      }
    }
    return cores;
  }
  return {};
}

struct ExtensionCores {
  std::string_view extension;
  std::vector<std::string> cores; // one: only that machine's files have it
};

const std::vector<ExtensionCores>& extensions() {
  static const std::vector<ExtensionCores> table{
      {"pce", {"pcengine"}},
      {"sgx", {"pcengine"}},
      {"tzx", {"zxspectrum"}},
      {"z80", {"zxspectrum"}},
      {"szx", {"zxspectrum"}},
      {"nex", {"specnext"}},
      {"spg", {"tsconf"}},
      {"trd", {"zxspectrum", "tsconf"}},
      {"scl", {"zxspectrum", "tsconf"}},
      {"opd", {"zxspectrum"}},
      {"rzx", {"zxspectrum"}},
      {"cdt", {"amstradcpc"}},
      {"a26", {"atari2600"}},
      {"chf", {"channelf"}},
      {"mvc", {"microvision"}},
      {"sag", {"selectagame"}},
      {"st2", {"studio2"}},
      {"int", {"intellivision"}},
      {"itv", {"intellivision"}},
      {"cpr", {"amstradcpc"}},
      {"d64", {"c64", "c128", "vic20", "c16"}},
      {"g64", {"c64", "c128", "vic20", "c16"}},
      {"nib", {"c64", "apple2"}},
      {"t64", {"c64"}},
      {"prg", {"c64", "vic20", "c16", "c128", "c65", "astrocade", "mega65"}},
      {"crt", {"c64"}},
      {"d81", {"c64", "c128", "c65", "mega65"}},
      {"d71", {"c128", "c64"}},
      {"p64", {"c64"}},
      {"adf", {"amiga", "archimedes", "riscpc"}},
      {"adz", {"amiga"}},
      {"dms", {"amiga"}},
      {"st", {"atarist"}},
      {"tos", {"atarist", "falcon030", "atari030"}},
      {"msa", {"atarist"}},
      {"stx", {"atarist"}},
      {"ssd", {"bbcmicro", "electron", "acornsys"}},
      {"dsd", {"bbcmicro", "electron"}},
      {"uef", {"bbcmicro", "electron"}},
      {"atr", {"atari800"}},
      {"atx", {"atari800"}},
      {"xex", {"atari800"}},
      {"car", {"atari800"}},
      {"a52", {"atari5200"}},
      {"a78", {"atari7800"}},
      {"vec", {"vectrex"}},
      {"mgt", {"samcoupe", "zxspectrum"}},
      {"sad", {"samcoupe"}},
      {"tap", {"zxspectrum", "oric", "c64"}},
      {"profile", {"lisa"}},
      {"dsk", {"amstradcpc", "zxspectrum", "msx", "apple2", "samcoupe", "oric", "altair"}},
      {"sna", {"zxspectrum", "amstradcpc"}},
      {"ipf", {"amiga", "atarist", "amstradcpc", "zxspectrum"}},
      {"rom", {}},
      {"cas", {"msx", "atari800", "dragon"}},
      {"woz", {"apple2"}},
      {"hfe", {}},
      {"mfm", {}},
      {"scp", {}},
      {"mfi", {}},
      {"d88", {}},
      {"1dd", {"smc777"}},
      {"xdf", {"x68000", "pc98"}},
      {"hdm", {"pc98", "x68000"}},
      {"nfd", {"pc98"}},
      {"hdi", {"pc98"}},
      {"nhd", {"pc98"}},
      {"fdi", {"zxspectrum"}}, // UKV's; the PC-98's format of the same name is told by its contents
      {"ima", {"ibmpc"}},
      {"360", {"ibmpc"}},
      {"dim", {"x68000", "atarist"}},
      {"lha", {"amiga"}},
      // Those with no machine need a folder that names one.
      {"d77", {"fm7", "fm11"}},
      {"t77", {"fm7"}},
      {"88d", {"pc88", "pc6001"}},
      {"t88", {"pc88"}},
      {"cmt", {"pc88", "multi8"}},
      {"2d", {"x1"}},
      {"p6", {"pc6001"}},
      {"p6t", {"pc6001"}},
      {"p", {"zx81"}},
      {"81", {"zx81"}},
      {"p81", {"zx81"}},
      {"ace", {"jupace"}},
      {"dti", {"jupace"}},
      {"cgd", {"cgenie"}},
      {"caq", {"aquarius"}},
      {"vz", {"vtech"}},
      {"cvz", {"vtech"}},
      {"mzf", {"mz", "mz80b"}},
      {"mzt", {"mz", "mz80b"}},
      {"m12", {"mz"}},
      {"mtw", {"mz2500", "mz80b"}},
      {"sg", {"sc3000", "sms"}},
      {"sms", {"sms"}},
      {"gg", {"sms"}},
      {"nes", {"nes"}},
      {"fds", {"nes"}},
      {"neo", {"neogeo", "neo6502"}},
      {"vb", {"vboy"}},
      {"vboy", {"vboy"}},
      {"ws", {"wonderswan"}},
      {"wsc", {"wonderswan"}},
      {"ngp", {"ngp"}},
      {"ngc", {"ngp"}},
      {"ngpc", {"ngp"}},
      {"tgc", {"gamecom"}},
      {"gme", {"pockstat"}},
      {"mcs", {"pockstat"}},
      {"vms", {"vmu"}},
      {"dci", {"vmu"}},
      {"vmu", {"vmu"}},
      {"cps", {"cpschanger"}},
      {"md", {"megadrive"}},
      {"gen", {"megadrive"}},
      {"32x", {"megadrive"}},
      {"smd", {"megadrive"}},
      {"j64", {"jaguar"}},
      {"z64", {"n64"}},
      {"jag", {"jaguar"}},
      {"cof", {"jaguar"}},
      {"abs", {"jaguar"}},
      {"sfc", {"snes"}},
      {"bs", {"snes"}},
      {"smc", {"snes"}},
      {"swc", {"snes"}},
      {"fig", {"snes"}},
      {"gb", {"gameboy"}},
      {"lnx", {"atarilynx"}},
      {"lyx", {"atarilynx"}},
      {"gbc", {"gameboy"}},
      {"sgb", {"gameboy"}},
      {"gba", {"gba"}},
      {"agb", {"gba"}},
      {"sf7", {"sc3000"}},
      {"gtp", {"galaksija"}},
      {"gal", {"galaksija"}},
      {"mwb", {"microbee"}},
      {"mbp", {"microbee"}},
      {"mbn", {"microbee"}},
      {"bee", {"microbee"}},
      {"ds40", {"microbee"}},
      {"ds80", {"microbee"}},
      {"ss80", {"microbee"}},
      {"ldf", {"lynx"}},
      {"k7", {"thomson", "vg5000", "mc10", "hector", "exl100", "x07"}},
      {"k5", {"thomson"}},
      {"cram", {"exl100"}},
      {"bkp", {"exl100"}},
      {"sap", {"thomson"}},
      {"fd", {"thomson"}},
      {"c10", {"mc10"}},
      {"ddp", {"adam"}},
      {"col", {"coleco", "adam", "pv2000", "bit90"}},
      {"kcc", {"kc85", "kc87"}},
      {"sss", {"kc85", "kc87"}},
      {"ba", {"m100"}},
      {"asc", {"hx20"}},
      {"hti", {"hp85"}},
      {"lif", {"hp85", "hp150"}},
      {"hpi", {"hp85", "hp150"}},
      {"co", {"m100"}},
      {"opk", {"psion2"}},
      {"op1", {"psion2"}},
      {"hba", {"husky"}},
      {"epr", {"z88"}},
      {"nabu", {"nabu"}},
      {"npz", {"nabu"}},
      {"63", {"z88"}},
      {"crd", {"nc100"}},
      {"com", {}},
      {"tp2", {"kc85"}},
      {"853", {"kc85"}},
      {"rpk", {"ti99", "ti998"}},
      {"lod", {"osi"}},
      {"cin", {"hector"}},
      {"mdv", {"ql"}},
      {"2mg", {"apple2gs", "apple2"}},
      {"do", {}},
      {"po", {}},
      {"z13", {"z1013"}},
      {"lvt", {"lviv"}},
      {"bac", {"abc80", "abc800"}},
      {"spc", {"spc1000"}},
      {"nic", {"laser500"}},
      {"phc", {"phc25"}},
      {"ch8", {"vip", "telmac", "elf2"}},
      {"c8", {"vip", "telmac", "elf2"}},
      {"c8x", {"vip"}},
      {"comx", {"comx35"}},
      {"kim", {"kim1", "sym1", "aim65"}},
      {"z26", {"aim65"}},
      {"pgm", {"instructor50", "tvgc"}},
      {"tvc", {"tvgc"}},
      {"pecom", {"pecom"}},
      {"tmc600", {"tmc600"}},
      {"dai", {"dai"}},
      {"r0m", {"vector06"}},
      {"fdd", {"vector06"}},
      {"edd", {"vector06"}},
      {"vec", {"vector06"}},
      {"ptp", {"primo", "pmd85"}},
      {"iqd", {"iq151"}},
      {"juk", {"juku"}},
      {"aqx", {"aquariusplus"}},
      {"baq", {"aquariusplus"}},
      {"bbc", {"agon", "cerberus"}},
      {"cx16", {"x16"}},
      {"basl", {"x16"}},
      {"x16", {"x16"}},    // AUTOBOOT.X16, which its KERNAL starts
      {"dump", {"a5105"}}, // an AnaDisk one
      {"mon", {"iq151"}},
      {"hex", {}},
      {"pmd", {"pmd85"}},
      {"02b", {"pmd85"}},
      {"rmm", {"pmd85"}},
      {"pac", {"pasopia"}},
      {"bkd", {"bk"}},
      {"nbb", {"newbrain"}},
      {"cjr", {"jr200"}},
      {"l3", {"bml3"}},
      {"htp", {"homelab"}},
      {"l3b", {"bml3"}},
      {"l3c", {"bml3"}},
      {"sv", {"svision"}},
      {"bin", {}}, // these three are known by their contents, or not at all
      {"bas", {}},
      {"wav", {}}, // an Apple I's tape, by its name; any other is a recording of anything
      {"s", {}},
      {"ord", {"orion128"}},
      {"kdi", {"korvet"}},
      {"aim", {"agat"}},
      {"im", {"agat"}},
      {"rks", {"specialist"}},
      {"rk", {"radio86rk", "specialist"}},
      {"ccvf", {"compucolor"}},
      {"cpf", {"apf"}},
      {"apt", {"apf"}},
      {"rkp", {"radio86rk"}},
      {"rku", {"ut88"}},
      {"rk8", {"ut88"}},
      {"pki", {"radio86rk", "ut88"}},
      {"rka", {"radio86rk"}},
      {"rkr", {"radio86rk"}},
      {"d40", {"zxspectrum"}}, // a Didaktik's
      {"d80", {"pet", "cbm2", "zxspectrum"}},
      {"d82", {"pet", "cbm2"}},
      {"g71", {"c128", "c64"}},
      {"tsx", {"msx"}},
      {"mx1", {"msx"}},
      {"mx2", {"msx"}},
      {"vdk", {"dragon"}},
      {"dgn", {"dragon"}},
      {"ccc", {"dragon"}},
      {"mtx", {"mtx"}},
      {"run", {"mtx"}},
      {"mfloppy", {"mtx"}},
      {"snp", {"sorcerer", "apple1"}},
      {"h8d", {"heathkit"}},
      {"h8t", {"heathkit"}},
      {"svt", {"sol20"}},
      {"ent", {"sol20"}},
      {"nas", {"nascom"}},
      {"m65", {"microtan"}},
      {"jv1", {"trs80"}},
      {"jv3", {"trs80"}},
      {"dmk", {"trs80", "dragonbeta", "trs80m2", "z80ne"}},
      {"cmd", {}},
      {"sbt", {"samcoupe"}},
      {"sdf", {"samcoupe"}},
      {"apd", {"archimedes", "riscpc"}},
      {"jfd", {"archimedes", "riscpc"}},
      {"cv", {"crvision"}},
      {"hdv", {"apple2gs", "apple2"}},
      {"dc42", {"mac", "apple2gs", "lisa"}},
      {"image", {"mac", "apple2gs", "lisa"}},
      {"moof", {"mac"}}, // a Lisa reads them too, but nobody makes them of its disks: a folder can say so
      {"hda", {"mac"}},
      {"a2r", {}},
      {"cpm", {}},
      {"com", {}},
      {"img", {}},
      {"imd", {}},
      {"flp", {}},
      {"td0", {}},
      {"chd", {}},
      {"cue", {}},
      {"iso", {}},
      {"mmi", {}}, // for either of a LaserActive's modules: below
  };
  return table;
}

// ---- the models ----

// Whether a TRS-80 disk's first track is in double density. A Model 4 starts from it, with the Model III's DOSes too.
bool double_density_trs80(std::string_view ext, std::span<const std::uint8_t> d) {
  constexpr std::size_t kDmkFirstPointer = 16;  // the first track's table, after the file's header
  constexpr std::uint8_t kDouble = 0x80;        // the same bit in a DMK's pointers and a JV3's flags
  constexpr std::size_t kDmkLongestTrack = 0x4000;
  constexpr std::size_t kDmkShortestTrack = 0x900;
  if ((ext != "dmk" && ext != "dsk" && ext != "jv3") || d.size() < 4 * kDmkFirstPointer) {
    return false;
  }
  const std::size_t length = d[2] | d[3] << 8;
  const auto blank = [](std::uint8_t b) { return b == 0; };
  const bool dmk = (d[0] == 0x00 || d[0] == 0xFF) && d[1] != 0 && d[1] <= 96 && length >= kDmkShortestTrack &&
                   length < kDmkLongestTrack && std::ranges::all_of(d.subspan(5, 7), blank);
  if (dmk) {
    return (d[kDmkFirstPointer + 1] & kDouble) != 0;
  }
  // a JV3's table: three bytes for each sector, of which the first are track 0's
  const bool jv3 = d[0] == 0 && d[3] == 0 && d[6] == 0 && d[9] == 0 && d[1] != d[4] && d[1] < 18 && d[4] < 18 && d[7] < 18;
  return jv3 && (d[2] & kDouble) != 0 && (d[5] & kDouble) != 0;
}

// Whether an Apricot PC's ROM may start an Apridisk image: its label says that a disk is for another model.
bool by_apricot_pc(std::span<const std::uint8_t> start) {
  constexpr std::size_t kFirstRecord = 128;
  constexpr std::size_t kHeaderSize = 6; // where a record says how long its header is
  constexpr std::size_t kMachine = 11;   // in the label, which is the first sector
  constexpr std::uint8_t kLaterModels = 2;
  constexpr std::array<std::uint8_t, 6> kPlainSector = {0x01, 0x00, 0x1D, 0xE3, 0x90, 0x9E};
  if (!starts(start, "ACT Apricot disk image") || start.size() < kFirstRecord + 512) {
    return true;
  }
  const auto record = start.subspan(kFirstRecord);
  const std::size_t machine = record[kHeaderSize] + kMachine;
  return !std::ranges::equal(record.first(kPlainSector.size()), kPlainSector) || record[machine] != kLaterModels;
}

// An FM-11's disk drives and processor: by a D88's kind of disk, and by the jump that the first sector begins with.
std::string fm11_preset(std::string_view ext, std::span<const std::uint8_t> start) {
  constexpr std::size_t kD88Kind = 0x1B;
  constexpr std::size_t kD88Sector = 0x2C0;
  constexpr std::uint8_t kShortJump = 0xEB; // the 8088's
  constexpr std::uint8_t kJump = 0xE9;
  const bool d88 = ext != "img" && start.size() > kD88Sector;
  const std::size_t sector = d88 ? kD88Sector : 0;
  const bool intel = start.size() > sector && (start[sector] == kShortJump || start[sector] == kJump);
  const bool small = d88 && start[kD88Kind] == 0;
  return std::string(intel ? "ex" : "ad2") + (small ? "-2d" : "");
}

// Whether a BBC Micro disc uses *MLOAD or *MRUN, which only Watford's DFS has: load, and run, through a buffer, for a
// program whose place in memory is the disc system's own.
bool wants_watford(std::span<const std::uint8_t> disc) {
  for (auto at = std::ranges::find(disc, '*'); at != disc.end(); at = std::find(at + 1, disc.end(), '*')) {
    std::string command;
    for (auto c = at + 1; c != disc.end() && command.size() < 6 && (*c != ' ' || command.empty()); ++c) {
      if (*c != ' ') {
        command += static_cast<char>(*c >= 'a' && *c <= 'z' ? *c - 32 : *c);
      }
    }
    if (command.starts_with("MLOAD") || command.starts_with("MRUN")) {
      return true;
    }
  }
  return false;
}

// All of a file, for what its first bytes don't tell. Empty if it can't be read.
std::vector<std::uint8_t> whole_file(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// The same for a file that may be in an archive, by its name there.
std::vector<std::uint8_t> whole_file(const std::filesystem::path& path, std::string_view name) {
  auto data = whole_file(path);
  if (!is_archive(path)) {
    return data;
  }
  const auto entry = ArchiveReader(std::as_bytes(std::span(data))).read(name);
  if (!entry) {
    return {};
  }
  const auto* bytes = reinterpret_cast<const std::uint8_t*>(entry->data());
  return {bytes, bytes + entry->size()};
}

// A disk of the Color Computer's Disk BASIC: 18 sectors of 256 bytes a track, and the directory on the 18th. `size`
// alone rules nearly all others out before the file is read.
bool has_disk_basic_size(std::uint64_t size) {
  constexpr std::uint64_t kTrack = 18 * 256;
  constexpr std::uint64_t kLargestHeader = 5; // a JVC image's, if it has one
  const std::uint64_t tracks = size / kTrack;
  return size % kTrack <= kLargestHeader && (tracks == 35 || tracks == 40 || tracks == 70 || tracks == 80);
}
bool is_disk_basic_disk(std::span<const std::uint8_t> d) {
  constexpr std::size_t kTrack = 18 * 256;
  constexpr std::size_t kGranules = 68;
  constexpr std::size_t kEntry = 32;
  if (!has_disk_basic_size(d.size())) {
    return false;
  }
  d = d.subspan(d.size() % kTrack);
  const std::size_t sides = d.size() / kTrack >= 70 ? 2 : 1;
  const auto directory = d.subspan(17 * sides * kTrack + 512, 9 * 256);
  int files = 0;
  for (std::size_t at = 0; at + kEntry <= directory.size() && directory[at] != 0xFF; at += kEntry) {
    const auto entry = directory.subspan(at, kEntry);
    if (entry[0] == 0) { // deleted
      continue;
    }
    const auto name = entry.first(11);
    if (std::ranges::any_of(name, [](std::uint8_t letter) { return letter < 0x20 || letter > 0x7E; }) ||
        entry[11] > 3 || (entry[12] != 0 && entry[12] != 0xFF) || entry[13] >= kGranules) {
      return false;
    }
    ++files;
  }
  return files != 0;
}
// Whether a program writes to what only the Color Computer 3 has: its video mode, its memory map or its palette.
bool writes_to_gime(std::span<const std::uint8_t> d) {
  constexpr std::array<std::uint8_t, 5> kStores{0xB7, 0xF7, 0xFD, 0xBF, 0x7F}; // STA, STB, STD, STX, CLR
  for (std::size_t at = 0; at + 3 <= d.size(); ++at) {
    if (d[at + 1] == 0xFF && d[at + 2] >= 0x90 && d[at + 2] <= 0xBF &&
        std::ranges::find(kStores, d[at]) != kStores.end()) {
      return true;
    }
  }
  return false;
}

// By the file's header if it says, or else by the names that collectors give their files.
std::string nes_preset(std::string_view name, std::string_view ext, std::span<const std::uint8_t> start) {
  if (ext == "fds" || starts(start, "FDS\x1A") || starts(start, "*NINTENDO-HVC*", 1)) {
    return "famicom-disk";
  }
  constexpr std::size_t kHeader = 16;
  constexpr std::array<std::string_view, 4> kByTiming = {"", "nes-pal", "", "dendy"};
  if (start.size() >= kHeader && (start[7] & 0x0C) == 0x08 && !kByTiming[start[12] & 3U].empty()) {
    return std::string(kByTiming[start[12] & 3U]);
  }
  const auto has = [&](std::string_view tag) { return name.find(tag) != std::string_view::npos; };
  if (has("(usa") || has("(us)") || has("(world")) {
    return "nes";
  }
  if (has("(japan") || has("(jp")) {
    return "famicom";
  }
  return has("(europe") || has("(eu)") || has("(pal)") ? "nes-pal" : "";
}

// A Game Gear, by the file's kind or by the region beside Sega's mark: 5 is Japan, 6 and 7 the rest of the world.
std::string gear_preset(std::string_view name, std::string_view ext, std::span<const std::uint8_t> start) {
  constexpr unsigned kJapan = 5;
  constexpr unsigned kLast = 7;
  constexpr std::size_t kRegion = 15;
  unsigned region = 0;
  for (const std::size_t mark : {std::size_t{0x1FF0}, std::size_t{0x3FF0}, std::size_t{0x7FF0}}) {
    if (starts(start, "TMR SEGA", mark) && start.size() > mark + kRegion) {
      region = start[mark + kRegion] >> 4;
    }
  }
  if (ext != "gg" && (ext == "sms" || region < kJapan || region > kLast)) {
    return "";
  }
  const bool japan = name.find("(japan)") != std::string_view::npos || name.find("(jp)") != std::string_view::npos;
  return japan || region == kJapan ? "gg-jp" : "gg";
}

// By the names that collectors give their files, or else by the regions in the header: letters, or one digit of bits.
std::string megadrive_preset(std::string_view name, std::string_view ext, std::span<const std::uint8_t> start) {
  const auto has = [&](std::string_view tag) { return name.find(tag) != std::string_view::npos; };
  if (ext == "mmi") {
    return has("(j") || has("peasj") ? "laseractive-jp" : "laseractive";
  }
  if (ext == "chd" || ext == "cue" || ext == "iso") {
    return has("(usa") || has("(us)")        ? "segacd"
           : has("(japan") || has("(jp")     ? "megacd-jp"
           : has("(europe") || has("(eu)") ? "megacd"
                                             : "";
  }
  constexpr std::size_t kConsole = 0x100;
  const bool with_32x = ext == "32x" || starts(start, "SEGA 32X", kConsole);
  const std::string america = with_32x ? "genesis-32x" : "genesis";
  const std::string europe = with_32x ? "megadrive-32x" : "megadrive";
  const std::string japan = with_32x ? "megadrive-32x-jp" : "megadrive-jp";
  if ((with_32x && has("usa)")) || has("(usa") || has("(us)") || has("(world")) {
    return america;
  }
  if (has("(japan") || has("(jp")) {
    return japan;
  }
  if (has("(europe") || has("(eu)") || has("(pal)")) {
    return europe;
  }
  constexpr std::size_t kRegions = 0x1F0;
  constexpr std::size_t kLetters = 3;
  if (start.size() < kRegions + kLetters) {
    return with_32x ? america : "";
  }
  if (starts(start, "EUROPE", kRegions)) {
    return europe;
  }
  std::string regions;
  for (const std::uint8_t letter : start.subspan(kRegions, kLetters)) {
    regions.push_back(static_cast<char>(letter));
  }
  const auto in = [&](std::string_view letters) { return regions.find_first_of(letters) != std::string::npos; };
  if (in("U4567CDF")) {
    return america;
  }
  return in("E89AB") ? europe : in("J13") ? japan : with_32x ? america : "";
}

// By the names that collectors give their files, or else by the region in the header, wherever one adds up.
std::string snes_preset(std::string_view name, std::span<const std::uint8_t> start) {
  const auto has = [&](std::string_view tag) { return name.find(tag) != std::string_view::npos; };
  if (has("(usa") || has("(us)") || has("(world")) {
    return "snes";
  }
  if (has("(japan") || has("(jp")) {
    return "sfc";
  }
  if (has("(europe") || has("(eu)") || has("(pal)")) {
    return "snes-pal";
  }
  constexpr std::size_t kCopier = 0x200;
  constexpr std::size_t kSums = 7; // up to the end of the complement and the sum
  for (const std::size_t region : {0x7FD9, 0xFFD9}) {
    for (const std::size_t at : {region, region + kCopier}) {
      if (start.size() < at + kSums) {
        continue;
      }
      const auto word = [&](std::size_t place) { return start[at + place] | start[at + place + 1] << 8; };
      if (word(3) + word(5) == 0xFFFF && word(3) != 0) {
        constexpr std::uint8_t kFirstPal = 0x02;
        constexpr std::uint8_t kLastPal = 0x0C;
        return start[at] == 0                                      ? "sfc"
               : start[at] >= kFirstPal && start[at] <= kLastPal ? "snes-pal"
                                                                   : "snes";
      }
    }
  }
  return "";
}

std::string preset_for(std::string_view core, std::string_view name, std::string_view ext,
                       const std::filesystem::path& path, std::span<const std::uint8_t> start, std::uint64_t size) {
  const auto n = lower(name);
  const auto has = [&](const auto& tag) { return n.find(tag) != std::string::npos; };
  if (core == "pcengine" && ext == "mmi") {
    return n.find("(j") != std::string::npos || n.find("peanj") != std::string::npos ? "laseractivejp" : "laseractive";
  }
  if (core == "psx") {
    bool whole = false;
    for (const unsigned offset : {4u * 2048, 4u * 2352 + 24, 4u * 2352 + 16}) {
      if (start.size() < offset + 80) {
        continue;
      }
      whole = true;
      std::string licence(start.begin() + offset, start.begin() + offset + 80);
      std::erase(licence, ' ');
      if (licence.find("Europe") != licence.npos) {
        return "scph5502";
      }
      if (licence.find("America") != licence.npos) {
        return "scph5501";
      }
      if (licence.find("EntertainmentInc.") != licence.npos || licence.find("Japan") != licence.npos) {
        return "scph5500";
      }
    }
    if (whole && ext != "exe" && ext != "psexe" && ext != "cpe") {
      return "modchip"; // a disc with no licence text: homebrew
    }
    return has("(japan") || has("(asia") ? "scph5500" : has("(europe") || has("(pal)") ? "scph5502" : "scph5501";
  }
  if (core == "pcengine" && (ext == "sgx" || folder_core(path).preset == "sgx")) {
    return "sgx";
  }
  if (core == "pcengine" && folder_core(path).preset == "tg16") {
    return "tg16";
  }
  if (core == "iq151" && ext == "iqd") {
    // The command processor starts on the fourteenth sector with a jump into itself: with 32K it lies below &8000.
    constexpr std::size_t kSystem = 0x680;
    constexpr std::uint8_t kJump = 0xC3;
    const bool small = start.size() >= kSystem + 3 && start[kSystem] == kJump && start[kSystem + 2] < 0x80;
    return small ? "iq151-disk-32k" : "iq151-disk";
  }
  if (core == "orion128" && ext == "odi") {
    return orion_system_disk(start) ? "z80-card-2-disk" : "";
  }
  if (core == "hp150") {
    constexpr std::uint64_t kFloppyMost = 1024 * 1024;
    return size > kFloppyMost ? "hp150-hard-disk" : "";
  }
  if (core == "p2000t" && ext != "cas" && ext != "wav" && ext != "csw" && ext != "rom" && size > 0x4000) {
    return starts(start, std::string_view("\xC3\x80\x36", 3)) ? "p2000m-cpm" : "p2000m-disk";
  }
  if (core == "px4" && ext != "rom" && ext != "bin" && ext != "wav" && ext != "csw") {
    return "px4-tf20";
  }
  if (core == "hx20" && ext != "rom" && ext != "bin" && ext != "wav" && ext != "csw" && ext != "asc" && ext != "bas" &&
      ext != "txt") {
    return "hx20-tf20";
  }
  if (core == "px8" && ext != "rom" && ext != "bin") {
    return "px8-tf20"; // its disks need the drives
  }
  if (core == "oric" && ext == "dsk" && starts(start, "MFM_DISK")) {
    // Telemon's first sector, after its data mark: a start of its own, at D400 (an Atmos's has 01 00 there)
    constexpr std::array<std::uint8_t, 6> kTelemon{0xFB, 0x00, 0x11, 0x2C, 0x00, 0xD4};
    return std::ranges::search(start, kTelemon).empty() ? "" : "telestrat";
  }
  if (core == "archimedes" && (ext == "adf" || ext == "jfd" || ext == "apd")) {
    // Many games want more than the first models' 1 MB; the high density disks want the later drive.
    constexpr std::uint64_t kDoubleDensity = 1'000'000;
    return ext == "adf" && size > kDoubleDensity ? "a5000" : "a420";
  }
  if (core == "apple2" && (ext == "wav" || ext == "csw")) {
    // The first Apple II's ROM has Integer BASIC, and starts in the monitor
    return wants_first_apple2(apple2_records(whole_file(path, name), ext == "csw")) ? "ii" : "";
  }
  if (core == "apple2" && size > 1'000'000 && (ext == "hdv" || ext == "2mg" || ext == "po")) {
    return "enhanced iie"; // a hard disk, whose software is mostly later than the other models
  }
  if (core == "ti74" && !start.empty() && !starts(start, "\xA5\x5A")) {
    return "ti95"; // the TI-74's cartridges have that mark
  }
  if (core == "sprinter" && (ext == "vhd" || ext == "hdf" || ext == "hdd" || ext == "chd")) {
    return "sprinter-306"; // a hard disk made up today has a DSS that wants it
  }
  if (core == "fm11") {
    return fm11_preset(ext, start);
  }
  if (core == "pc6001" && (has("[mode 2") || has("[mode 3") || has("[mode 4") || has("[mode 5"))) {
    return "pc6001mk2"; // BASIC with more memory than the first model has, or the mkII's own
  }
  if (core == "poly88" && (ext == "pm" || ext == "pms")) {
    return "poly-8813";
  }
  if (core == "exl100" && (ext == "fd" || ext == "img" || ext == "td0")) {
    return "exl100-disk";
  }
  if (core == "exl100" && (ext == "cram" || ext == "bkp")) {
    return "exl100-exelmemoire";
  }
  if (core == "m5" && ext == "cas" && start.size() > kM5TapeType) { // BASIC-F and G want more memory than its 4K
    // an archive, maybe of a whole side for more than one BASIC
    const bool cassette = path.extension() != ".cas" && path.extension() != ".CAS";
    return cassette || start[kM5TapeType] == 0x60 || start[kM5TapeType] >= 0x80 ? "m5-em5" : "";
  }
  if (core == "m5" && (ext == "dsk" || ext == "img" || ext == "edsk")) { // the Brno board's drives have 80 tracks
    constexpr std::uint64_t kLargestFd5 = 400'000;
    return starts_m5_brno(start) || size > kLargestFd5 ? "m5-brno" : "m5-fd5";
  }
  if (core == "nascom" && (ext == "dsk" || ext == "img")) {
    return devices::is_nas_dos_disk(start, size) ? "nascom2-nasdos" : "nascom-2-cp-m";
  }
  if (core == "zx81" && (ext == "p" || ext == "81" || ext == "p81")) {
    const auto program = whole_file(path);
    // What a program for the Chroma 81 has for its port, LD BC,&7FEF; and one for the Character Board, a copy of the
    // ROM's characters to it: LD HL,&1E00 and soon LD DE,&8400
    constexpr std::array<std::uint8_t, 3> kChromaPort{0x01, 0xEF, 0x7F}, kCharacters{0x21, 0x00, 0x1E},
        kBoard{0x11, 0x00, 0x84};
    if (!std::ranges::search(program, kChromaPort).empty()) {
      return "zx81-chroma";
    }
    const auto characters = std::ranges::search(program, kCharacters);
    if (!characters.empty()) {
      constexpr std::ptrdiff_t kNear = 8;
      const auto end = program.end() - characters.begin() > kNear ? characters.begin() + kNear : program.end();
      if (!std::ranges::search(characters.begin(), end, kBoard.begin(), kBoard.end()).empty()) {
        return "zx81-qs";
      }
    }
    return "";
  }
  if (core == "jupace" && ext == "tap") { // more than the bare machine's 1K, or than a 16K pack
    constexpr std::uint64_t kBare = 800, kSmallPack = 15'000;
    return size <= kBare ? "ace" : size <= kSmallPack ? "ace16k" : "ace48k";
  }
  if (core == "gameboy") {
    constexpr std::size_t kColorFlag = 0x143;
    return start.size() > kColorFlag && (start[kColorFlag] & 0x80) != 0 ? "color" : "";
  }
  if (core == "wonderswan" && ext == "ws") {
    return "wonderswan"; // the first one
  }
  if (core == "megadrive") {
    return megadrive_preset(n, ext, start);
  }
  if (core == "n64") {
    const auto header = devices::n64_header(start);
    if (header.region_free) {
      return {};
    }
    if (header.country == 'B') {
      return "br";
    }
    if (header.pal()) {
      return header.country == 'U' ? "au" : "eu";
    }
    return header.country == 'J' ? "jp" : "us";
  }
  if (core == "snes") {
    return snes_preset(n, start);
  }
  if (core == "sms") {
    return gear_preset(n, ext, start);
  }
  if (core == "nes") {
    return nes_preset(n, ext, start);
  }
  if (core == "nc100" && (ext == "img" || ext == "ima" || ext == "dsk")) {
    return "nc200"; // the one with a drive
  }
  if (core == "bbcmicro" && (ext == "ssd" || ext == "dsd") && devices::is_torch_cpn_disc(start)) {
    return "b-torch";
  }
  if (core == "svi" && ext == "dsk") {
    constexpr std::string_view kStart = "LDR SYS.ENV"; // ZCPR3's first command: it writes to the 80-column card alone
    const bool zcpr3 =
        !std::ranges::search(start, kStart, {}, [](std::uint8_t c) { return static_cast<char>(c); }).empty();
    return zcpr3 ? "328-disk-80" : "";
  }
  if (core == "bbcmicro" && (ext == "ssd" || ext == "dsd") &&
      wants_watford(size <= start.size() ? std::vector(start.begin(), start.end()) : whole_file(path, name))) {
    return "b-watford";
  }
  if (core == "zxspectrum") {
    if (ext == "dsk") {
      const auto hc = hc_disk(start);
      return is_elwro_disk(start) ? "elwro"
             : hc == HcDisk::Cpm40 ? "hc91-disk" // (whose CP/M ROM these need)
             : hc != HcDisk::No    ? "hc2000"
                                   : "plus3";
    }
    if (ext == "mgt" || ext == "opd") {
      return "48k"; // whose interface the shelf fits
    }
    if (ext == "trd" || ext == "scl") {
      return "pentagon";
    }
    if (ext == "pro") {
      return "profi";
    }
    if (ext == "mdr") {
      return "48k-if1";
    }
    if (has("(128k)") || has("[128k]") || has("(48k-128k)")) {
      return "128k";
    }
    return has("(16k)") ? "16k" : "48k";
  }
  if (core == "amiga") {
    const auto folder = lower(path.parent_path().filename().string());
    if (ext == "lha") {
      return "whdload";
    }
    if (ext == "adf" && starts(start, "KICKSUP")) { // a SuperKickstart disk, for the A3000's boot ROM
      return "a3000-superkickstart";
    }
    if (has("(a3000)") || folder == "a3000") {
      return "a3000";
    }
    return has("(aga)") || has("[aga]") || folder.find("aga") != std::string::npos ? "a1200" : "";
  }
  if (core == "altair") { // told by the folders' names
    return lower(path.string()).find("imsai") != std::string::npos || has("imsai") ? "imsai8080" : "altair8800";
  }
  if (core == "heathkit") {
    return ext == "h8d" ? "h89" : "h88"; // disks, or the cassette interface; the H8 has both, and is for the user to pick
  }
  if (core == "lisa" && devices::is_twiggy_image(start, size)) { // only the first Lisa has drives for it
    return "1";
  }
  if (core == "pet") {
    if (const auto folder = folder_core(path); folder.core == core && !folder.preset.empty()) {
      return std::string(folder.preset);
    }
    // The first PETs' BASIC can't load from a disk.
    return ext == "d64" || ext == "d80" || ext == "d82" ? "4032" : "";
  }
  if (core == "trs80") {
    const auto folder = folder_core(path);
    if (folder.core == core &&
        (folder.preset == "ct80" || folder.preset == "max80" || folder.preset == "genieiii" ||
         folder.preset == "modeliii" || folder.preset == "cp500" || folder.preset == "meritumii")) {
      return std::string(folder.preset); // they start from double density too
    }
    if (ext == "dmk" && has_long_dmk_tracks(start)) { // only the MAX-80 has drives for it
      return "max80";
    }
    if (double_density_trs80(ext, start)) { // the Model I starts from single density only
      return "model4";
    }
  }
  if (core == "vip" && ext == "c8x") { // CHIP-8X draws in colour
    return "vp-711-colour";
  }
  if (core == "super80" && (ext == "imd" || ext == "dsk" || ext == "td0")) {
    return "super80v";
  }
  if (core == "z80ne") {
    const auto disk = z80ne_disk(ext, start);
    return disk.empty() && (ext == "wav" || ext == "csw") ? "z80net" : std::string(disk);
  }
  if (core == "comx35" && (ext == "img" || ext == "imd" || ext == "td0" || ext == "hfe")) {
    return "comx35p-box";
  }
  constexpr std::uint64_t kLargeCaq = 19'000; // more than the 16K cartridge has beside BASIC's own
  if (core == "aquarius" && ext == "caq" && size > kLargeCaq) {
    return "aquarius-32k";
  }
  if (core == "vic20" && (ext == "prg" || ext == "tap" || ext == "d64")) {
    const auto lower_name = "x." + std::string(ext);
    auto memory =
        vic20_memory(size <= start.size() ? std::vector(start.begin(), start.end()) : whole_file(path), lower_name);
    memory = std::max(memory, vic20_memory_by_name(n));
    return memory == Vic20Memory::Three   ? "vic-3k"
           : memory == Vic20Memory::Eight ? "vic-8k"
           : memory == Vic20Memory::All   ? "vic-35k"
                                          : "";
  }
  if (core == "msx" && has("(jp)")) { // its kana are other letters on a European machine
    const auto folder = folder_core(path);
    const std::string_view preset = folder.core == core ? folder.preset : std::string_view{};
    return preset.empty() ? "japan" : preset == "nms8245" ? "hbf1xd" : std::string(preset);
  }
  if (core == "amstradcpc" && ext == "cpr") {
    return "gx4000";
  }
  if (core == "apricot" && !by_apricot_pc(start)) { // its ROM refuses the later machines' system disks
    return "portable";
  }
  if (core == "bk") {
    // The programs of the TOSEC's lists start on the BK-0010; the disks are the BK-0011M's.
    return ext == "bkd" || ext == "img" || ext == "dsk" ? "bk-0011m" : "bk-0010-01";
  }
  if (core == "dragon" && (ext == "cas" || ext == "wav" || ext == "csw") &&
      folder_core(path).preset.empty()) {
    return "dragon32-tape"; // a disk system takes memory that many tapes need
  }
  if (core == "galaksija" && ext == "gtp" &&
      (has("plus") || (start.size() > 6 && start[5] == 0xA5 && start[6] == 0xFF))) { // the header of its QSAVE
    return "galaksija-plus";
  }
  if (core == "dragon" && ext == "ccc") {
    return "coco";
  }
  if (core == "dragon" && ext == "dsk" && start.size() > 3 && start[0] == 0 && start[3] == 18) {
    return "coco3"; // OS-9, whose Level 2 most of the disks are for
  }
  if (core == "dragon" && ext == "dsk" && has_disk_basic_size(size)) {
    if (const auto disk = whole_file(path, name); is_disk_basic_disk(disk)) {
      return has("coco 3") || has("coco3") || writes_to_gime(disk) ? "coco3" : "coco";
    }
  }
  if (core == "thomson") {
    for (const std::string_view model : {"mo5", "mo6", "to8", "to9", "to7"}) {
      if (has("(" + std::string(model) + ")") || has("_" + std::string(model) + ".")) {
        return std::string(model);
      }
    }
  }
  if (core == "pc98" && (ext == "hdi" || ext == "nhd")) {
    // A SASI drive's sectors have 256 bytes, an IDE drive's 512. It is a word of either format's header.
    const std::size_t at = ext == "hdi" ? 0x10 : 0x11C;
    const bool sasi = start.size() > at + 1 && start[at] == 0 && start[at + 1] == 1;
    return sasi ? "fs" : "us";
  }
  if (core == "mac") {
    // The 1.44 MB disks need a SuperDrive. The IIcx runs every system that came on them.
    constexpr std::uint64_t kHighDensity = 1474560;
    constexpr std::uint8_t kMoofHighDensity = 3;
    const bool moof = starts(start, "MOOF") && start.size() > 21 && start[21] == kMoofHighDensity;
    return size == kHighDensity || moof ? "iicx" : "";
  }
  if (core == "rc702" && ext == "imd") { // the first track: 26 sectors on an 8-inch disk, 10 on an RC703's
    const auto end = std::find(start.begin(), start.end(), std::uint8_t{0x1A});
    const int sectors = start.end() - end > 4 ? end[4] : 0;
    return sectors == 26 ? "rc702maxi" : sectors == 10 ? "rc703" : "";
  }
  if (core == "dvk" && size == 77 * 26 * 128) { // the DVK-2's 8-inch disk
    return "dvk-2";
  }
  if (core == "ut88" && ext == "pki") { // the first module's programs, loaded by hand on a keypad
    return "ut-88-board";
  }
  if (core == "radio86rk" && ext == "rkp") { // the Partner's own, though the family's files are all alike
    return "Partner 01.01";
  }
  if (core == "bml3") {
    return ext == "l3b" || ext == "l3c" ? "mbs1" : ext == "l3" ? "mb6892" : "";
  }
  if (core == "agat") { // collections mark their files "[a7]" and "[a9]"
    if (has("[a7]")) {
      return "agat7";
    }
    // Hardly a disk of 840K needs the Agat-7, and most need the Agat-9.
    constexpr std::uint64_t kLargeDisk = 160 * 21 * 256;
    const std::string_view folder = folder_core(path).preset;
    return has("[a9]") || (size >= kLargeDisk && folder != "agat7") ? "agat9" : "";
  }
  if (core == "ibmpc") {
    // By the drive that reads the disk: a 3.5-inch one came with the later machines, and high density with the AT.
    constexpr std::uint64_t kThreeInch = 737280;
    constexpr std::uint64_t kHighDensityThreeInch = 1474560;
    constexpr std::uint64_t kHighDensityFiveInch = 1228800;
    const bool double_density = size == kThreeInch || has("[3.5dd]") || (starts(start, "HXCMFM") && start.size() > 13 &&
                                                                         start[7] >= 79 && (start[12] | start[13] << 8) < 400);
    if (double_density && folder_core(path).preset.starts_with("1000")) {
      return "1000tl"; // the Tandys had such a drive before the AT's clones
    }
    if (double_density || size == kHighDensityThreeInch || has("[3.5hd]")) {
      return "at486";
    }
    return size == kHighDensityFiveInch || has("[5.25hd]") ? "at286" : "";
  }
  return {};
}

// Whether a name has the addresses that an Apple I's tape is loaded at, as TOSEC gives them: "[2000.21FFR, 2000R]".
bool names_addresses(std::string_view name) {
  constexpr std::string_view kHex = "0123456789ABCDEFabcdef";
  constexpr std::string_view kWords = "load at ";
  constexpr std::size_t kLeast = 2; // digits on either side of the dot; "[v1.2]" and "[1.2]" are versions
  for (auto open = name.find('['); open != std::string_view::npos; open = name.find('[', open + 1)) {
    auto label = name.substr(open + 1);
    if (label.starts_with(kWords)) {
      label.remove_prefix(kWords.size());
    }
    const auto dot = label.find_first_not_of(kHex);
    if (dot == std::string_view::npos || dot < kLeast || label[dot] != '.') {
      continue;
    }
    if (label.substr(dot + 1).find_first_not_of(kHex) >= kLeast) {
      return true;
    }
  }
  return false;
}

// Machines that run MS-DOS without being a PC. Nothing on many of their disks says so, but the folder may.
bool runs_dos_alone(std::string_view core) {
  return core == "nimbus" || core == "mindset" || core == "compis" || core == "yes" ||
         core == "apricot" || core == "z100";
}

std::vector<std::string> words(std::string_view text) {
  std::vector<std::string> out;
  while (!text.empty()) {
    const auto end = std::min(text.find(' '), text.size());
    if (end != 0) {
      out.emplace_back(text.substr(0, end));
    }
    text.remove_prefix(std::min(end + 1, text.size()));
  }
  return out;
}

// Extensions that say nothing of a machine, or that files of every sort have: only their contents count, and a folder
// isn't searched for them.
bool says_nothing(std::string_view ext) {
  static const std::set<std::string_view> kThese = {
      "raw", "hda", "hdd", "hdf", "hds", "h0",  "cf",  "vhd", "hd",  "exe", "txt", "hex", "mon", "dat", "for", "tab",
      "c",   "d",   "g",   "m",   "o",   "80",  "bit", "app", "com", "flp", "vfd", "xfd", "720", "144", "2hd", "di1",
      "di2", "jvc", "udi", "csw", "wv",  "a0",  "e0",  "image"};
  return kThese.contains(ext);
}

// The machines whose files alone have this extension, as the media registry knows them. Empty if it says too little.
std::vector<std::string> cores_by_registry_name(std::string_view ext) {
  std::vector<std::string> cores;
  if (ext.empty() || says_nothing(ext)) {
    return cores;
  }
  for (const auto& format : media::formats()) {
    const auto its = words(format.extensions);
    if (std::ranges::find(its, ext) == its.end()) {
      continue;
    }
    if (format.machines.empty() || format.kind == media::Kind::Archive || format.kind == media::Kind::Music) {
      return {};
    }
    for (auto& core : words(format.machines)) {
      if (std::ranges::find(cores, core) == cores.end()) {
        cores.push_back(std::move(core));
      }
    }
  }
  return cores;
}

// What the tables here don't know, the media registry may: by what is in the file, or by a name only one kind has.
Recognised by_registry(const std::filesystem::path& path, std::string_view name, std::span<const std::uint8_t> start,
                       std::uint64_t size) {
  Recognised result;
  const auto ext = extension_of(name);
  std::vector<std::string> cores;
  for (const auto& match : media::identify(start, size, name)) {
    if (match.certainty < media::Certainty::Contents) {
      break; // the likeliest come first
    }
    for (auto& core : words(match.format->machines)) {
      if (std::ranges::find(cores, core) == cores.end()) {
        cores.push_back(std::move(core));
      }
    }
  }
  // a name the tables have, and left without an answer, says too little by itself
  if (cores.empty() && std::ranges::find(extensions(), ext, &ExtensionCores::extension) == extensions().end()) {
    cores = cores_by_registry_name(ext);
  }
  const auto folder = folder_core(path);
  const auto at = std::ranges::find(cores, folder.core);
  const bool told = at != cores.end();
  if (told) {
    std::rotate(cores.begin(), at, at + 1);
  }
  for (const auto& core : cores) {
    auto preset = preset_for(core, name, ext, path, start, size);
    if (preset.empty() && core == folder.core) {
      preset = folder.preset;
    }
    result.machines.push_back({core, std::move(preset)});
  }
  result.sure = cores.size() == 1 || told;
  return result;
}

Recognised by_tables(const std::filesystem::path& path, std::string_view name, std::span<const std::uint8_t> start,
                     std::uint64_t size) {
  Recognised result;
  const auto ext = extension_of(name);
  const auto entry = std::ranges::find(extensions(), ext, &ExtensionCores::extension);
  if (entry == extensions().end()) {
    return result;
  }
  const auto folder = folder_core(path);
  auto cores = cores_by_contents(ext, start, size);
  constexpr std::uint64_t kLargestTeledisk = 1'000'000; // of the disks looked for; it has to be unpacked to be known
  if (cores.empty() && ext == "td0" && size < kLargestTeledisk && !devices::exeldos_sectors(whole_file(path)).empty()) {
    cores = {"exl100"};
  }
  if (cores.empty() && ext == "dsk" && has_disk_basic_size(size) && is_disk_basic_disk(whole_file(path, name))) {
    cores = {"dragon"};
  }
  if (cores.empty() ? entry->cores == std::vector<std::string>{"atarist"} : cores.front() == "atarist") {
    // The TT's and the Falcon's disks are an ST's in every byte but the program: TOSEC's names say which, or the folder.
    const auto low = lower(name);
    const auto has = [&](std::string_view tag) { return low.find(tag) != std::string::npos; };
    if (has("(falcon030)") || has("(falcon)")) {
      cores = {"falcon030"};
    } else if (has("(tt030)") || has("(tt)")) {
      cores = {"atari030"};
    } else if (folder.core == "falcon030" || folder.core == "atari030") {
      cores = {std::string(folder.core)};
    }
  }
  if (cores.empty() && ext == "prg" && (has_word(lower(name), "cx16") || has_word(lower(name), "x16"))) {
    cores = {"x16"}; // else a Commodore's, which is the same in its bytes
  }
  if (ext == "pgm" && !start.empty()) { // the Instructor's begins with a mark, and the other is memory from 0 up
    cores = {start.front() == 0xC5 ? "instructor50" : "tvgc"};
  }
  if (ext == "mmi") { // a LaserActive's: Pioneer's numbers say which module, Sega's (PEAS) or NEC's (PEAN)
    cores = {lower(name).find("pean") == std::string::npos ? "megadrive" : "pcengine"};
  }
  if (ext == "fdd" && folder.core == "pk8000") { // a plain image, as the Vector's
    cores = {"pk8000"};
  }
  // The PC-88VA has the PC-98's disks, and its images are in the same formats: only a folder can tell them apart.
  if (folder.core == "pc88va" && cores == std::vector<std::string>{"pc98"}) {
    cores.push_back("pc88va");
  }
  if (ext == "dsk" && !cores.empty() && cores.front() == "amstradcpc" && name.find("(+3") != std::string_view::npos) {
    cores = {"zxspectrum", "amstradcpc"}; // some of the +3's own disks have a CPC's sector numbers
  }
  // One machine's own format. Not so sure: a cartridge's "AB", two bytes that another machine's may begin with too; a
  // C64's TAP, which some programs also wrote for a VIC-20's tape; and a DSK's sectors.
  const bool certain = cores.size() == 1 && (ext != "rom" || cores.front() == "pv2000") && ext != "tap" && ext != "dsk" &&
                       !(runs_dos_alone(folder.core) && cores.front() == "ibmpc");
  const bool by_contents = !cores.empty();
  // A .bin or a .bas is anything, except where the folder is of a machine whose cartridges or programs are kept so.
  constexpr std::array<std::string_view, 65> kKeptAsBin = {
      "gba", "pockstat", "supracan", "loopy", "vmu", "mangajuku", "gamecom", "ngp", "wonderswan", "vboy", "tutor", "z88", "psion3", "rx78", "vip",
      "elf2", "telmac", "astrocade", "apf", "videobrain", "nc100", "px8", "px4", "x07", "svision", "gamate",
      "pcengine", "cassvisn", "lk3000", "jaguar", "n64", "pico", "snes", "megaduck", "gamemaster", "atarilynx",
      "gameboy", "megadrive", "nes", "socrates", "videoart", "atari7800", "sms", "bbcbc", "gamepock", "ctvboy",
      "scv", "pv1000", "myvision", "atari2600", "vectrex", "atari5200", "arcadia", "coleco", "microvision",
      "selectagame", "advision", "vc4000", "odyssey2", "champion2711", "intellivision", "channelf", "studio2",
      "sv8000", "cerberus"};
  // The single-board computers' programs are bytes or hex.
  constexpr std::array<std::string_view, 12> kBoards = {"uzebox", "et3400", "kim1", "sym1",  "aim65", "tec1",        "pmi80",
                                                        "lc80",   "mpf1", "mpf1p", "mk14",  "instructor50"};
  const bool boards = (ext == "bin" || ext == "hex") && std::ranges::find(kBoards, folder.core) != kBoards.end();
  const bool kept_so = boards || (ext == "bin" && std::ranges::find(kKeptAsBin, folder.core) != kKeptAsBin.end());
  // An A 5105's BASIC program is as an MSX's, an HX-20's and an Agon's are text, a Neo6502's is its own, and hex with short lines is anyone's.
  const bool program =
      (ext == "bas" && (folder.core == "a5105" || folder.core == "hx20" || folder.core == "agon" ||
                        folder.core == "neo6502" || folder.core == "rc2014" || folder.core == "x16")) ||
      (ext == "hex" && (folder.core == "iq151" || folder.core == "altair" || folder.core == "rc2014")) ||
      (ext == "com" && folder.core == "rc2014");
  if (!by_contents && !kept_so && !program && (ext == "bin" || ext == "bas" || ext == "s" || ext == "hex")) {
    return result;
  }
  if (ext == "wav") {
    if (names_addresses(name)) {
      result.machines.push_back({"apple1", {}});
      result.sure = true;
    }
    return result;
  }
  if (!by_contents) {
    cores = entry->cores;
  }
  // The folder chooses among several, or stands alone where nothing else tells; it never overrules a machine's own format.
  const auto at = std::ranges::find(cores, folder.core);
  bool told = false;
  if (at != cores.end()) {
    std::rotate(cores.begin(), at, at + 1);
    told = true;
  } else if (!folder.core.empty() && !certain) {
    told = by_contents || entry->cores.size() != 1;
    cores.insert(cores.begin(), std::string(folder.core));
  }
  for (const auto& core : cores) {
    auto preset = preset_for(core, name, ext, path, start, size);
    if (preset.empty() && core == folder.core) {
      preset = folder.preset;
    }
    result.machines.push_back({core, std::move(preset)});
  }
  result.sure = !cores.empty() && (cores.size() == 1 || told);
  return result;
}

} // namespace

bool may_be_game(std::string_view name) {
  const auto ext = extension_of(name);
  return std::ranges::any_of(extensions(), [&](const auto& e) { return e.extension == ext; }) ||
         !cores_by_registry_name(ext).empty();
}

Recognised recognise(const std::filesystem::path& path, std::string_view name, std::span<const std::uint8_t> start,
                     std::uint64_t size) {
  auto result = by_tables(path, name, start, size);
  return result.known() ? result : by_registry(path, name, start, size);
}

std::string preset_of(std::string_view core, const std::filesystem::path& path, std::string_view name,
                      std::span<const std::uint8_t> start, std::uint64_t size) {
  return preset_for(core, name, extension_of(name), path, start, size);
}

Recognised recognise_set(std::span<const std::string> names) {
  Recognised result;
  const auto holds = [&](std::string_view ext) {
    return std::ranges::any_of(names, [&](const std::string& name) { return extension_of(name) == ext; });
  };
  if (holds("c1") && holds("m1")) { // a Neo Geo's graphics and sound program
    result.machines.push_back({"neogeo", {}});
    result.sure = true;
  }
  // The sound program of each game that was a cartridge for the CPS Changer
  static constexpr auto kCapcom = std::to_array<std::string_view>(
      {"tk2_qa", "sfz09", "sfz_09", "ff_09", "ff_23", "ffe_23", "kd_09", "kd_9", "kd_23", "kr_09", "kr_23", "cc_09",
       "ccj_09", "ccu_09", "mb_q", "q5_23", "q5 - 09", "s92_09"});
  if (std::ranges::any_of(names, [](const std::string& name) {
        const std::string file = lower(name.substr(name.find_last_of("/\\|") + 1));
        return std::ranges::any_of(kCapcom, [&](std::string_view start) { return file.starts_with(start); });
      })) {
    result.machines.push_back({"cpschanger", {}});
    result.sure = true;
  }
  return result;
}

GameName game_name(std::string_view file_name) {
  GameName game;
  const auto slash = file_name.find_last_of("/\\|");
  if (slash != std::string_view::npos) {
    file_name.remove_prefix(slash + 1);
  }
  if (const auto dot = file_name.rfind('.'); dot != std::string_view::npos && dot > 0) {
    file_name = file_name.substr(0, dot);
  }
  const auto trim = [](std::string_view s) {
    while (!s.empty() && s.front() == ' ') {
      s.remove_prefix(1);
    }
    while (!s.empty() && s.back() == ' ') {
      s.remove_suffix(1);
    }
    return std::string(s);
  };
  const auto first = file_name.find_first_of("([", 1);
  game.title = trim(file_name.substr(0, first));
  bool publisher_next = false;
  for (auto at = first; at != std::string_view::npos && at < file_name.size();) {
    const char open = file_name[at];
    if (open != '(' && open != '[') {
      ++at;
      continue;
    }
    const auto close = file_name.find(open == '(' ? ')' : ']', at);
    if (close == std::string_view::npos) {
      break;
    }
    const auto tag = file_name.substr(at + 1, close - at - 1);
    const auto low = lower(tag);
    const bool year = open == '(' && tag.size() >= 4 && (tag.starts_with("19") || tag.starts_with("20"));
    if (year && game.year.empty()) {
      game.year = std::string(tag.substr(0, 4));
      if (game.year.find('x') != std::string::npos) {
        game.year.clear(); // "19xx": not known
      }
      publisher_next = true;
    } else if (publisher_next && open == '(') {
      game.publisher = tag == "-" ? std::string{} : std::string(tag);
      publisher_next = false;
    } else if (open == '(' && (low.starts_with("side ") || low.starts_with("disk ") || low.starts_with("disc ") ||
                               low.starts_with("tape ") || low.starts_with("part "))) {
      game.part = std::string(tag);
    } else {
      game.version += file_name.substr(at, close - at + 1);
    }
    at = close + 1;
  }
  return game;
}

} // namespace vitrine::host
