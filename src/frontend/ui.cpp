// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/ui.h"

#include "frontend/window_layout.h"

#include "common/version.h"
#include "cores/registry.h"
#include "host/avdump/ffmpeg_tool.h"
#include "host/core_settings.h"
#include "window/ui_fonts.h"

#include <RmlUi/Core.h>
#include <RmlUi_Platform_SDL.h>
#include <RmlUi_Renderer_SDL_GPU.h>

#include <algorithm>
#include <map>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <vector>

namespace vitrine::frontend {

namespace {

constexpr Uint64 kToastMilliseconds = 3000;
constexpr Uint64 kNoticeMilliseconds = 3500;
constexpr Uint64 kMenuButtonMilliseconds = 2500;

struct ModelRow {
  Rml::String value;
  Rml::String label;
  bool selected = false;
};

struct FirmwareLink {
  int index = 0;
  Rml::String name;
  Rml::String summary;
  bool missing = false;
  bool selected = false;
};

// One printed legend (emu::KeyLegend): `place` is its CSS class ("above1", "main", "top2"...), the
// number counting the legends in that place from the top.
struct OskLegend {
  Rml::String place;
  Rml::String text;
  Rml::String color;  // "#rrggbb", or empty for the style's
  bool graphic = false;
  bool q0 = false, q1 = false, q2 = false, q3 = false;  // a block graphic's ink quadrants
  bool boxed = false;
};

struct OskKey {
  Rml::String control;
  Rml::String label;
  Rml::String alt;
  Rml::String width;  // "84dp"
  bool down = false;
  bool lit = false;
  std::vector<OskLegend> legends;
  bool plain = true;  // no legends: label and alt
  bool word = false;  // its main legend is a word (CAPS SHIFT), not a character
  bool modifier = false;  // in the keyboard's second colour
  bool accent = false;    // in its third colour
  bool spacer = false;    // a gap, not a key
};

struct CoreMenuEntry {
  Rml::String id, label;
  bool separator = false;
};

struct BezelTextView {
  Rml::String text, left, top, width, size, color, style;
};

struct OskRow {
  std::vector<OskKey> keys;
  Rml::String indent;  // "22dp"
};

// One standard key, and the gap between keys (the .osk-key margin in theme.rcss), by keyboard shape.
struct KeySize {
  const char* shape;
  float key_dp;
  float gap_dp;
};
constexpr KeySize kKeySizes[] = {{"", 40.0f, 4.0f},
                                 {"zx-48k", 50.0f, 12.0f},
                                 {"zx-plus", 52.0f, 4.0f},
                                 {"zx-plus2", 46.0f, 4.0f},
                                 {"zx-plus3", 46.0f, 4.0f},
                                 {"timex-2068", 52.0f, 12.0f},
                                 {"timex-2048", 52.0f, 12.0f},
                                 {"sam", 44.0f, 4.0f},
                                 {"cpc", 44.0f, 4.0f},
                                 {"cpc464", 44.0f, 4.0f},
                                 {"tk95", 52.0f, 4.0f},
                                 {"didaktik-gama", 58.0f, 4.0f},
                                 {"didaktik-m", 56.0f, 4.0f},
                                 {"hobbit", 44.0f, 3.0f},
                                 {"atm", 42.0f, 4.0f},
                                 {"elwro", 42.0f, 4.0f},
                                 {"byte", 58.0f, 4.0f},
                                 {"kccompact", 44.0f, 4.0f},
                                 {"aleste", 44.0f, 4.0f},
                                 {"cpc664", 44.0f, 4.0f},
                                 {"bbc", 44.0f, 4.0f},
                                 {"master", 44.0f, 4.0f},
                                 {"compact", 44.0f, 4.0f},
                                 {"c65", 42.0f, 4.0f},
                                 {"mega65", 42.0f, 4.0f},
                                 {"c64", 44.0f, 4.0f},
                                 {"c64c", 44.0f, 4.0f},
                                 {"cmax", 44.0f, 6.0f},
                                 {"vic20", 44.0f, 4.0f},
                                 {"pet", 38.0f, 6.0f},
                                 {"pet-travel", 42.0f, 4.0f},
                                 {"cbm2", 40.0f, 4.0f},
                                 {"c128", 38.0f, 4.0f},
                                 {"atari400", 44.0f, 4.0f},
                                 {"atari800", 44.0f, 4.0f},
                                 {"atari1200xl", 44.0f, 4.0f},
                                 {"atarixl", 44.0f, 4.0f},
                                 {"atarixe", 44.0f, 4.0f},
                                 {"atarist", 36.0f, 4.0f},
                                 {"x68000", 36.0f, 4.0f},
                                 {"pc98", 38.0f, 4.0f},
                                 {"pc88va", 38.0f, 4.0f},
                                 {"fmtowns", 36.0f, 4.0f},
                                 {"ibmpc", 38.0f, 4.0f},
                                 {"ql", 48.0f, 4.0f},
                                 {"lisa", 42.0f, 4.0f},
                                 {"mac-m0110", 46.0f, 4.0f},
                                 {"mac-m0110a", 42.0f, 4.0f},
                                 {"mac-m0116", 42.0f, 4.0f},
                                 {"archimedes", 40.0f, 4.0f},
                                 {"riscpc", 40.0f, 4.0f},
                                 {"acornsys", 42.0f, 4.0f},
                                 {"acornsys1", 52.0f, 6.0f},
                                 {"pc6001", 44.0f, 4.0f},
                                 {"pc88", 44.0f, 4.0f},
                                 {"fm7", 44.0f, 4.0f},
                                 {"fm11", 46.0f, 4.0f},
                                 {"adam", 46.0f, 4.0f},
                                 {"atmos", 44.0f, 4.0f},
                                 {"to7", 44.0f, 4.0f},
                                 {"mo5", 44.0f, 4.0f},
                                 {"x1", 44.0f, 4.0f},
                                 {"mz80b", 42.0f, 4.0f},
                                 {"mz2500", 44.0f, 4.0f},
                                 {"mz700", 44.0f, 4.0f},
                                 {"mz1500", 46.0f, 4.0f},
                                 {"mz80k", 44.0f, 4.0f},
                                 {"microbee", 44.0f, 4.0f},
                                 {"ti99", 44.0f, 4.0f},
                                 {"ti994", 46.0f, 8.0f},
                                 {"exl100", 40.0f, 4.0f},
                                 {"oric1", 44.0f, 4.0f},
                                 {"pravetz", 44.0f, 4.0f},
                                 {"mtx", 44.0f, 4.0f},
                                 {"zx81", 54.0f, 3.0f},
                                 {"lambda8300", 52.0f, 6.0f},
                                 {"tk85", 54.0f, 5.0f},
                                 {"ringo470", 46.0f, 4.0f},
                                 {"dragon", 44.0f, 4.0f},
                                 {"dragonpro", 44.0f, 4.0f},
                                 {"dragonbeta", 42.0f, 4.0f},
                                 {"cp400", 44.0f, 4.0f},
                                 {"coco3", 44.0f, 4.0f},
                                 {"c16", 44.0f, 4.0f},
                                 {"plus4", 44.0f, 4.0f},
                                 {"c116", 42.0f, 6.0f},
                                 {"electron", 44.0f, 4.0f},
                                 {"msx", 44.0f, 4.0f},
                                 {"crvision", 42.0f, 4.0f},
                                 {"laser2001", 44.0f, 4.0f},
                                 {"sc3000", 44.0f, 4.0f},
                                 {"aquarius", 44.0f, 4.0f},
                                 {"zx80", 44.0f, 4.0f},
                                 {"svi", 44.0f, 4.0f},
                                 {"apple1", 44.0f, 4.0f},
                                 {"apple3", 40.0f, 4.0f},
                                 {"apple3plus", 40.0f, 4.0f},
                                 {"apple2", 44.0f, 4.0f},
                                 {"apple2e", 44.0f, 4.0f},
                                 {"laser128", 40.0f, 4.0f},
                                 {"apple2gs", 42.0f, 4.0f},
                                 {"pravetz82", 46.0f, 4.0f},
                                 {"pravetz8m", 46.0f, 4.0f},
                                 {"atom", 44.0f, 4.0f},
                                 {"einstein", 44.0f, 4.0f},
                                 {"osborne", 44.0f, 4.0f},
                                 {"kaypro", 44.0f, 4.0f},
                                 {"qx10", 36.0f, 4.0f},
                                 {"m20", 44.0f, 4.0f},
                                 {"m5", 44.0f, 4.0f},
                                 {"trs80", 44.0f, 4.0f},
                                 {"enterprise", 40.0f, 4.0f},
                                 {"pcw", 40.0f, 4.0f},
                                 {"max80", 44.0f, 4.0f},
                                 {"genie3", 40.0f, 4.0f},
                                 {"trs80m2", 44.0f, 4.0f},
                                 {"trs80m12", 44.0f, 4.0f},
                                 {"sorcerer", 44.0f, 4.0f},
                                 {"jupace", 44.0f, 4.0f},
                                 {"vtech", 44.0f, 4.0f},
                                 {"lynx", 44.0f, 4.0f},
                                 {"cgenie", 44.0f, 4.0f},
                                 {"mc10", 44.0f, 4.0f},
                                 {"alice", 44.0f, 4.0f},
                                 {"vg5000", 44.0f, 4.0f},
                                 {"p2000t", 44.0f, 4.0f},
                                 {"galaksija", 44.0f, 4.0f},
                                 {"super80", 44.0f, 4.0f},
                                 {"radio86rk", 44.0f, 4.0f},
                                 {"pv2000", 44.0f, 4.0f},
                                 {"nascom", 44.0f, 4.0f},
                                 {"tvc", 44.0f, 4.0f},
                                 {"kc85", 44.0f, 4.0f},
                                 {"amiga", 36.0f, 4.0f},
                                 {"microtan", 40.0f, 4.0f},
                                 {"osi", 44.0f, 4.0f},
                                 {"hector", 44.0f, 4.0f},
                                 {"astrocade", 62.0f, 6.0f},
                                 {"apf", 58.0f, 6.0f},
                                 {"apfimag", 44.0f, 4.0f},
                                 {"compucolor", 38.0f, 4.0f},
                                 {"videobrain", 50.0f, 5.0f},
                                 {"abc80", 44.0f, 4.0f},
                                 {"abc800", 40.0f, 4.0f},
                                 {"spc1000", 44.0f, 4.0f},
                                 {"mc1000", 48.0f, 4.0f},
                                 {"bit90", 48.0f, 4.0f},
                                 {"poisk", 42.0f, 4.0f},
                                 {"mbc55x", 40.0f, 4.0f},
                                 {"dmv", 38.0f, 4.0f},
                                 {"rainbow", 38.0f, 4.0f},
                                 {"aquariusplus", 40.0f, 4.0f},
                                 {"laser350", 48.0f, 4.0f},
                                 {"laser500", 38.0f, 4.0f},
                                 {"excalibur64", 42.0f, 4.0f},
                                 {"wren", 42.0f, 4.0f},
                                 {"advantage", 42.0f, 4.0f},
                                 {"p2000c", 46.0f, 4.0f},
                                 {"vip", 48.0f, 4.0f},
                                 {"dream6800", 52.0f, 4.0f},
                                 {"elf2", 52.0f, 5.0f},
                                 {"kim1", 52.0f, 5.0f},
                                 {"sym1", 52.0f, 5.0f},
                                 {"aim65", 44.0f, 4.0f},
                                 {"tec1", 52.0f, 5.0f},
                                 {"pmi80", 52.0f, 5.0f},
                                 {"et3400", 60.0f, 6.0f},
                                 {"lc80", 52.0f, 5.0f},
                                 {"mpf1", 52.0f, 9.0f},
                                 {"mpf1p", 52.0f, 11.0f},
                                 {"mk14", 56.0f, 6.0f},
                                 {"handheld", 52.0f, 5.0f},
                                 {"studio2", 52.0f, 4.0f},
                                 {"sv8000", 52.0f, 7.0f},
                                 {"atari2600", 52.0f, 5.0f},
                                 {"vc4000", 52.0f, 5.0f},
                                 {"arcadia", 48.0f, 5.0f},
                                 {"coleco", 48.0f, 5.0f},
                                 {"myvision", 44.0f, 4.0f},
                                 {"bbcbc", 52.0f, 5.0f},
                                 {"scv", 48.0f, 5.0f},
                                 {"atari5200", 48.0f, 5.0f},
                                 {"atari7800", 52.0f, 5.0f},
                                 {"videoart", 56.0f, 3.0f},
                                 {"socrates", 52.0f, 5.0f},
                                 {"tvgc", 52.0f, 5.0f},
                                 {"odyssey2", 48.0f, 5.0f},
                                 {"intellivision", 44.0f, 4.0f},
                                 {"instructor50", 52.0f, 5.0f},
                                 {"nano", 52.0f, 5.0f},
                                 {"telmac", 48.0f, 4.0f},
                                 {"comx35", 42.0f, 4.0f},
                                 {"pecom", 46.0f, 4.0f},
                                 {"tmc600", 38.0f, 4.0f},
                                 {"poly1", 38.0f, 4.0f},
                                 {"cortex", 40.0f, 4.0f},
                                 {"triton", 40.0f, 4.0f},
                                 {"pegasus", 42.0f, 4.0f},
                                 {"dai", 44.0f, 4.0f},
                                 {"z1013-membrane", 48.0f, 4.0f},
                                 {"z1013-keys", 42.0f, 4.0f},
                                 {"kc87", 42.0f, 4.0f},
                                 {"psion1", 60.0f, 6.0f},
                                 {"psion2", 60.0f, 6.0f},
                                 {"psion3", 48.0f, 6.0f},
                                 {"psionhandheld", 56.0f, 6.0f},
                                 {"psionmc", 40.0f, 4.0f},
                                 {"husky", 52.0f, 6.0f},
                                 {"hunter", 44.0f, 4.0f},
                                 {"hx20", 42.0f, 4.0f},
                                 {"nc100", 42.0f, 4.0f},
                                 {"px8", 42.0f, 4.0f},
                                 {"x07", 42.0f, 6.0f},
                                 {"z88", 42.0f, 4.0f},
                                 {"m100", 42.0f, 4.0f},
                                 {"m10", 42.0f, 4.0f},
                                 {"pc8201", 42.0f, 4.0f},
                                 {"tutor", 42.0f, 6.0f},
                                 {"specialist", 44.0f, 4.0f},
                                 {"lviv", 42.0f, 4.0f},
                                 {"sol20", 40.0f, 4.0f},
                                 {"heathkit", 40.0f, 4.0f},
                                 {"heathkit-h8", 36.0f, 4.0f},
                                 {"altair", 40.0f, 4.0f},
                                 {"vector06", 42.0f, 4.0f},
                                 {"iq151", 42.0f, 4.0f},
                                 {"ondra", 48.0f, 6.0f},
                                 {"x16", 40.0f, 4.0f},
                                 {"juku", 42.0f, 4.0f},
                                 {"a5105", 42.0f, 4.0f},
                                 {"phc25", 44.0f, 4.0f},
                                 {"rx78", 44.0f, 4.0f},
                                 {"smc777", 40.0f, 4.0f},
                                 {"smc777c", 40.0f, 4.0f},
                                 {"fp1100", 40.0f, 4.0f},
                                 {"pyldin", 40.0f, 4.0f},
                                 {"cc40", 40.0f, 4.0f},
                                 {"hp85", 38.0f, 4.0f},
                                 {"hp150", 40.0f, 4.0f},
                                 {"multi8", 40.0f, 4.0f},
                                 {"pmd85", 42.0f, 4.0f},
                                 {"didaktik-alfa", 42.0f, 4.0f},
                                 {"pasopia", 40.0f, 4.0f},
                                 {"bk0010", 42.0f, 4.0f},
                                 {"bk001001", 44.0f, 4.0f},
                                 {"newbrain", 44.0f, 4.0f},
                                 {"tiki100", 38.0f, 4.0f},
                                 {"z80ne", 38.0f, 4.0f},
                                 {"specnext", 48.0f, 4.0f},
                                 {"tsconf", 44.0f, 4.0f},
                                 {"alphatronic", 40.0f, 4.0f},
                                 {"rm380z", 42.0f, 4.0f},
                                 {"rm480z", 40.0f, 4.0f},
                                 {"nabu", 42.0f, 4.0f},
                                 {"pk8000", 40.0f, 4.0f},
                                 {"ut88", 42.0f, 4.0f},
                                 {"homelab", 44.0f, 4.0f},
                                 {"orao", 44.0f, 4.0f},
                                 {"mpf2", 46.0f, 4.0f},
                                 {"tk2000", 40.0f, 4.0f},
                                 {"jr100", 46.0f, 6.0f},
                                 {"jr200", 42.0f, 4.0f},
                                 {"basicmaster", 44.0f, 4.0f},
                                 {"bml3", 42.0f, 4.0f},
                                 {"primo-a", 44.0f, 4.0f},
                                 {"primo-b", 44.0f, 4.0f},
                                 {"orion", 44.0f, 4.0f},
                                 {"ms7007", 42.0f, 4.0f},
                                 {"apricot", 38.0f, 4.0f},
                                 {"victor9000", 36.0f, 4.0f},
                                 {"z100", 38.0f, 4.0f},
                                 {"nimbus", 38.0f, 4.0f},
                                 {"octopus", 40.0f, 4.0f},
                                 {"mindset", 40.0f, 4.0f},
                                 {"compis", 36.0f, 4.0f},
                                 {"rc759", 38.0f, 4.0f},
                                 {"yes", 40.0f, 4.0f},
                                 {"pcw16", 38.0f, 4.0f},
                                 {"terminal", 44.0f, 4.0f},
                                 {"xerox820", 38.0f, 4.0f},
                                 {"zorba", 38.0f, 4.0f},
                                 {"attache", 42.0f, 4.0f},
                                 {"v1050", 38.0f, 4.0f},
                                 {"rc702", 42.0f, 4.0f},
                                 {"idpartner", 44.0f, 4.0f},
                                 {"bondwell", 38.0f, 4.0f},
                                 {"bondwell2", 42.0f, 4.0f},
                                 {"korvet", 38.0f, 4.0f},
                                 {"agat7", 40.0f, 4.0f},
                                 {"agat9", 40.0f, 4.0f},
                                 {"uknc", 38.0f, 4.0f},
                                 {"dvk", 36.0f, 4.0f},
                                 {"ie15", 36.0f, 4.0f}};

KeySize key_size(std::string_view shape) {
  for (const auto& k : kKeySizes) {
    if (shape == k.shape) {
      return k;
    }
  }
  return kKeySizes[0];
}
// The panel's padding and border around the keys (.osk in theme.rcss).
constexpr float kOskChromeDp = 22.0f;

// A machine in the start screen's list.
struct MachineRow {
  Rml::String id;
  Rml::String name;
  Rml::String year;
  Rml::String maker; // before the name, in the order of makers
  bool selected = false;
  ListedMachine listed;
  std::string haystack;  // lower-case text the search box matches: maker, system, year, description, models
};
// One of the list's columns, read downwards.
struct MachineColumn {
  std::vector<MachineRow> rows;
};

std::string lower(std::string text) {
  for (auto& c : text) {
    if (c >= 'A' && c <= 'Z') {
      c = static_cast<char>(c - 'A' + 'a');
    }
  }
  return text;
}

// True if every word of `query` is in the text.
bool matches(const std::string& haystack, const std::string& query) {
  std::istringstream words(lower(query));
  for (std::string word; words >> word;) {
    if (haystack.find(word) == std::string::npos) {
      return false;
    }
  }
  return true;
}

// A machine's photograph: the model's (ui/models/README.md), else any of the machine's, else empty.
std::filesystem::path model_picture(const std::filesystem::path& ui_dir, const std::string& core,
                                    const std::string& model) {
  const auto dir = ui_dir / "models" / core;
  std::error_code ec;
  for (const char* extension : {".webp", ".png"}) { // (a package's, and the source tree's)
    if (const auto own = dir / (model + extension); !model.empty() && std::filesystem::is_regular_file(own, ec)) {
      return own;
    }
  }
  std::vector<std::filesystem::path> others;
  for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
    if (const auto extension = entry.path().extension(); extension == ".webp" || extension == ".png") {
      others.push_back(entry.path());
    }
  }
  // (in the same order on every system)
  return others.empty() ? std::filesystem::path() : *std::min_element(others.begin(), others.end());
}

} // namespace

Rml::String rml_image_path(const std::filesystem::path& path);  // below

struct Ui::Impl {
  Impl(SDL_Window* w, SDL_GPUDevice* d) : window(w), system_interface(w), render_interface(d, w) {}

  SDL_Window* window;
  SystemInterface_SDL system_interface;
  RenderInterface_SDL_GPU render_interface;
  TextInputMethodEditor_SDL text_input;
  Callbacks callbacks;

  Rml::Context* context = nullptr;
  Rml::ElementDocument* launcher = nullptr;
  Rml::ElementDocument* overlay = nullptr;
  Rml::ElementDocument* hud = nullptr;
  Rml::ElementDocument* menubar = nullptr;
  Rml::String dropdown;  // the menu bar's open dropdown, or empty
  Rml::String anchor;    // the bar item the open screen drops down from ("media", "settings"...)
  bool paused = false;   // the bar's first item: Resume (paused) or Pause (running)
  bool bar_peek = false; // shown while running because the mouse moved

  // data models
  std::vector<MachineRow> machines;    // every machine, in the list's order
  std::vector<MachineColumn> columns;  // those the search matches
  std::size_t column_count = 3;
  std::size_t matched = 0;
  Rml::String query;    // the start screen's search box
  Rml::String machine;  // the selected machine's core id
  std::vector<ModelRow> models;
  Rml::String model;
  Rml::String machine_name, machine_made, machine_about, machine_photo;
  Rml::String machine_parts;
  Rml::String machine_screen;  // the picture on its screen, or empty
  Rml::String screen_note;     // instead of one, or under it
  std::function<void(const std::string& core, const std::string& model)> select_machine;

  // The game shelf, in the machines' place.
  struct ShelfRowView {
    Rml::String title, machine, year;
    int index = 0;
    bool selected = false;
  };
  struct ShelfChip {
    Rml::String label;
    int index = 0;
    bool selected = false;
  };
  bool shelf_open = false;
  bool shelf_recent = false;
  MachineOrder order = MachineOrder::Name;
  Rml::String order_name = "name";
  std::function<void(MachineOrder)> order_changed;
  Ui::ShelfCallbacks shelf;
  std::vector<ShelfRowView> shelf_rows;
  std::vector<ShelfChip> shelf_folders;
  std::vector<ShelfChip> game_machines;
  Rml::String shelf_note, game_title, game_about, game_art;
  Rml::String continue_title, continue_machine;
  std::function<void()> continue_last;
  int game_row = -1;
  bool game_playable = false;

  void open_shelf(bool games) {
    if (games == shelf_open) {
      return;
    }
    shelf_open = games;
    query.clear();
    launcher_model.DirtyVariable("shelf_open");
    if (games && shelf.search) {
      shelf.search("");
    }
    if (shelf.show) {
      shelf.show(games);
    }
    relist();
    scroll_to_machine = true;
    focus_search();
  }
  void searched() {
    if (shelf_open) {
      launcher_model.DirtyVariable("query");
      if (shelf.search) {
        shelf.search(query);
      }
    } else {
      relist();
    }
  }

  [[nodiscard]] std::vector<const MachineRow*> found() const {
    std::vector<const MachineRow*> rows;
    for (const auto& c : columns) {
      for (const auto& r : c.rows) {
        rows.push_back(&r);
      }
    }
    return rows;
  }

  // The list again, for the search, the selection or the window's width; a search that leaves out the selected
  // machine selects the first it finds.
  void relist() {
    std::vector<MachineRow> rows;
    for (const auto& m : machines) {
      if (matches(m.haystack, query)) {
        rows.push_back(m);
      }
    }
    matched = rows.size();
    if (!rows.empty() && std::none_of(rows.begin(), rows.end(), [this](const auto& r) { return r.id == machine; })) {
      machine = rows.front().id;
      if (select_machine) {
        select_machine(machine, "");
      }
    }
    // each column as long as with every machine showing, so a search doesn't spread a few over all of them
    const auto length = std::max<std::size_t>((machines.size() + column_count - 1) / column_count, 1);
    columns.assign(column_count, {});
    for (std::size_t i = 0; i < rows.size(); ++i) {
      rows[i].selected = rows[i].id == machine;
      columns[i / length].rows.push_back(std::move(rows[i]));
    }
    for (const auto* name : {"columns", "count", "no_match", "query"}) {
      launcher_model.DirtyVariable(name);
    }
  }

  void sort_machines(MachineOrder by) {
    order = by;
    order_name = std::string(to_string(by));
    std::ranges::sort(machines, [by](const auto& a, const auto& b) { return comes_before(a.listed, b.listed, by); });
    for (auto& m : machines) {
      const auto [maker, name] = by == MachineOrder::Maker ? maker_and_name(m.listed) : MakerAndName{{}, m.listed.name};
      m.maker = maker;
      m.name = name;
    }
    launcher_model.DirtyVariable("machine_order");
  }

  void select(const Rml::String& core) {
    if (core == machine) {
      return;
    }
    machine = core;
    if (select_machine) {
      select_machine(core, "");
    }
    relist();
    scroll_to_machine = true;
  }

  // Moves the selection by rows or columns, as the list reads.
  void move(int rows, int across) {
    if (shelf_open) {
      const auto to = std::clamp(game_row + rows, 0, std::max(static_cast<int>(shelf_rows.size()) - 1, 0));
      if (rows != 0 && !shelf_rows.empty() && to != game_row) {
        shelf.select(to);
        scroll_to_machine = true;
      }
      return;
    }
    for (std::size_t c = 0; c < columns.size(); ++c) {
      for (std::size_t r = 0; r < columns[c].rows.size(); ++r) {
        if (columns[c].rows[r].id != machine) {
          continue;
        }
        if (across != 0) {
          const auto to = static_cast<std::ptrdiff_t>(c) + across;
          if (to >= 0 && to < static_cast<std::ptrdiff_t>(columns.size()) && !columns[to].rows.empty()) {
            select(Rml::String(columns[to].rows[std::min(r, columns[to].rows.size() - 1)].id));
          }
          return;
        }
        const auto all = found();
        const auto at = std::find_if(all.begin(), all.end(), [this](const auto* m) { return m->id == machine; }) - all.begin();
        const auto to = std::clamp<std::ptrdiff_t>(at + rows, 0, static_cast<std::ptrdiff_t>(all.size()) - 1);
        select(Rml::String(all[static_cast<std::size_t>(to)]->id));
        return;
      }
    }
  }

  void start_machine() {
    if (shelf_open) {
      if (game_playable && shelf.play) {
        shelf.play();
      }
      return;
    }
    if (matched != 0 && !machine.empty()) {
      callbacks.start_machine(machine, model);
    }
  }

  // Back to the list; the machine selected may be able to start now.
  void leave_firmware() {
    firmware_open = false;
    launcher_model.DirtyVariable("firmware_open");
    if (select_machine) {
      select_machine(machine, model);
    }
  }

  void focus_search() {
    if (auto* field = launcher->GetElementById("find")) {
      field->Focus();
    }
  }
  bool scroll_to_machine = false;
  bool firmware_open = false;
  std::vector<FirmwareSystem> systems;
  std::vector<FirmwareLink> firmware_links;
  std::vector<FirmwareRow> firmware_rows;
  Rml::String firmware_query;
  bool firmware_all = true; // every machine's, or the selected one's alone
  Rml::String firmware_summary;
  Rml::String firmware_check;              // what is still being read, or empty
  Rml::String firmware_check_width = "0%";
  Rml::String firmware_message;
  Uint64 firmware_message_until = 0;
  Rml::String firmware_dump; // the SHA-1 of the one whose checksums are all shown
  Rml::String firmware_title;
  Rml::String firmware_maker;
  int firmware_index = -1;
  bool missing_only = false;

  void filter_firmware(int selected) {
    const auto query_text = lower(firmware_query);
    const int previous = firmware_index;
    firmware_index = -1;
    firmware_links.clear();
    firmware_rows.clear();
    int complete = 0;
    for (int i = 0; i < static_cast<int>(systems.size()); ++i) {
      const auto& system = systems[i];
      const bool entire_system = lower(system.maker + " " + system.system).find(query_text) != std::string::npos;
      int missing = 0;
      bool warning = false;
      std::vector<FirmwareRow> matches;
      for (const auto& row : system.rows) {
        if (row.state == "missing") {
          ++missing;
        }
        if (row.state == "warn") {
          warning = true;
        }
        if (missing_only && row.state != "missing") {
          continue;
        }
        const bool by_sum = query_text.size() >= 6 && std::ranges::any_of(row.dumps, [&](const FirmwareDump& dump) {
                              return dump.sha1.starts_with(query_text) || dump.crc32.starts_with(query_text) ||
                                     dump.md5.starts_with(query_text) || dump.sha256.starts_with(query_text);
                            });
        if (entire_system || by_sum ||
            lower(row.description + " " + row.id + " " + row.detail).find(query_text) != std::string::npos) {
          matches.push_back(row);
        }
      }
      // Counts refer to the whole machine even when the search only matches one of its files.
      if (missing == 0) {
        ++complete;
      }
      if (matches.empty()) {
        continue;
      }
      const auto summary = missing > 0 ? std::to_string(missing) + " missing" : warning ? "Check ROMs" : "Ready";
      firmware_links.push_back({i, system.system, summary, missing > 0 || warning, false});
      if (selected == i || firmware_index == -1) {
        firmware_index = i;
        firmware_title = system.system;
        firmware_maker = system.maker;
        firmware_rows = std::move(matches);
      }
    }
    firmware_summary = std::to_string(complete) + " of " + std::to_string(systems.size()) +
                       " machines have all required ROMs";
    if (!firmware_all) {
      firmware_summary.clear();
      if (systems.size() == 1 && !systems[0].rows.empty()) {
        const auto& rows = systems[0].rows;
        const auto have = std::ranges::count_if(rows, [](const FirmwareRow& r) { return r.state == "ok" || r.state == "warn"; });
        const auto missing = std::ranges::count_if(rows, [](const FirmwareRow& r) { return r.state == "missing"; });
        firmware_summary = std::to_string(have) + " of " + std::to_string(rows.size()) + " ROMs installed" +
                           (missing > 0 ? "  /  " + std::to_string(missing) + " required missing" : "  /  ready to start");
      }
    }
    for (auto& link : firmware_links) {
      link.selected = link.index == firmware_index;
    }
    if (selected == -1) {
      if (auto* list = launcher->GetElementById("fw-machines")) {
        list->SetScrollTop(0);
      }
    }
    if (selected == -1 || previous != firmware_index) {
      if (auto* list = launcher->GetElementById("fw-roms")) {
        list->SetScrollTop(0);
      }
    }
    for (const auto* variable : {"firmware_links", "firmware_rows", "firmware_summary", "firmware_title",
                                 "firmware_maker", "firmware_query", "missing_only", "firmware_empty"}) {
      launcher_model.DirtyVariable(variable);
    }
  }

  Rml::DataModelHandle launcher_model;
  Rml::String logo;  // the launcher's icon (ui/vitrine-icon.png), as an absolute path
  std::filesystem::path ui_dir;
  Rml::String version = version::full();
  Rml::String running_system;
  Rml::String running_name;
  bool toast_visible = false;
  Rml::String status;
  Rml::String notice;
  bool notice_visible = false;
  Rml::String offer;
  Rml::String offer_action;
  std::function<void()> offer_accept;
  Uint64 notice_until = 0;
  Rml::String info;
  Rml::String input_text;
  Rml::String menu_key = "F12";
  bool menu_button_visible = false;
  Uint64 menu_button_until = 0;
  bool movie_active = false;
  bool video_active = false;
  bool ffmpeg_missing = false;
  Rml::String key_priority;
  Rml::String key_priority_label;
  bool bar_visible = false;      // the menu bar is showing (the HUD's toast, status and badge go below it)
  bool movie_badge_wide = false; // the badge carries a sentence, not a counter
  Rml::String core_menu_title;
  std::vector<CoreMenuEntry> core_menu_items;
  std::vector<Ui::CoreMenuItem> core_menu_source;
  std::function<void(const std::string&)> core_menu_click;
  std::function<void(int)> keyboard_zoom;
  Rml::String osk_zoom = "100%";
  Rml::String movie_badge;
  Rml::String drive_light;
  std::vector<OskRow> osk_rows;
  bool osk_visible = false;
  Rml::String osk_side = "right";
  std::vector<BezelTextView> bezel_text;
  Rml::String osk_shape;  // emu::KeyboardStyle::shape: the keyboard's look (theme.rcss)
  Rml::String osk_margin = "0px";  // in from its edge, beside a docked panel
  Rml::String osk_transform;
  Rml::String osk_width;  // the widest row, in dp
  float osk_width_dp = 0;
  std::function<void(const std::string&)> osk_click;
  bool cassette_visible = false;
  bool cassette_playing = false;
  Rml::String cassette_label;
  Rml::String cassette_kind;
  Rml::String cassette_counter;
  Rml::String reel_left;
  Rml::String reel_right;
  Rml::String pack_left;
  Rml::String pack_right;
  // the packs in the window over a scan: "left;top;size" in dp, sized rather than scaled (RmlUi does
  // not clip a transformed element to its parent's overflow)
  Rml::String win_pack_left;
  Rml::String win_pack_right;
  Rml::String cassette_scan;  // an image path for RmlUi, or empty
  Rml::String disk_scan;      // likewise, for the disk in the drive
  bool disk_busy = false;
  Rml::String disk_width;     // the scan's width at the widget's height (RmlUi won't size around an image)
  Rml::String box_art;
  bool art_with_keyboard = true;
  bool art_floating = false;
  float osk_scale = 1.0f;
  // the floating windows: which float, where the user left them, and the one being dragged
  struct Floating {
    bool floating = false;
    std::optional<std::pair<float, float>> place;
    Rml::String left, top;  // as last set
  };
  std::map<std::string, Floating> windows;
  float strip_left = 0, strip_right = 0;
  std::string dragging;
  std::unique_ptr<Rml::EventListener> drag_listener;
  bool movie_recording = false;
  Uint64 toast_until = 0;
  Rml::DataModelHandle overlay_model;
  Rml::DataModelHandle hud_model;
  std::unique_ptr<SettingsScreen> settings;
  std::unique_ptr<StatesScreen> states;
  std::unique_ptr<MediaScreen> media;
  std::unique_ptr<PictureViewer> viewer;
  std::unique_ptr<TapePanel> tape;
  std::unique_ptr<DiskPanel> disk;
  std::unique_ptr<CartridgePanel> cartridge;
  std::unique_ptr<TapeDiskTool> tape_disk;
  std::unique_ptr<ReshootTool> reshoot;
  std::unique_ptr<MediaTool> media_tool;
  std::unique_ptr<AboutWindow> about;
  std::unique_ptr<TimelineStrip> timeline;
  std::unique_ptr<MusicBrowser> music;
  std::unique_ptr<NowPlaying> now_playing;
};

Ui::Ui(SDL_Window* window, SDL_GPUDevice* device, const std::filesystem::path& ui_dir, Callbacks callbacks)
    : impl_(std::make_unique<Impl>(window, device)) {
  auto& s = *impl_;
  s.callbacks = std::move(callbacks);

  Rml::SetSystemInterface(&s.system_interface);
  Rml::SetRenderInterface(&s.render_interface);
  Rml::SetTextInputHandler(&s.text_input);
  if (!Rml::Initialise()) {
    throw std::runtime_error("could not initialise RmlUi");
  }

  load_ui_fonts(ui_dir);

  int w = 0;
  int h = 0;
  SDL_GetWindowSizeInPixels(window, &w, &h);
  s.context = Rml::CreateContext("main", {w, h});
  if (s.context == nullptr) {
    throw std::runtime_error("could not create the RmlUi context");
  }
  s.context->SetDensityIndependentPixelRatio(SDL_GetWindowDisplayScale(window));

  // Launcher model: the compiled-in cores.
  for (const auto* factory : cores::all_cores()) {
    const auto& info = factory->info();
    if (!info.on_launcher) {
      continue;
    }
    // the search finds a machine by its maker, year, description and models too
    const std::string year = info.year != 0 ? std::to_string(info.year) : "";
    std::string haystack = info.maker + "\n" + info.system + "\n" + year + "\n" + info.description;
    if (const auto* field = host::model_field(*factory)) {
      for (const auto& o : field->options) {
        haystack += "\n" + o.label;
      }
    }
    for (const auto& row : factory->parts()) {
      haystack += "\n" + host::parts_text(row);
    }
    // (the list has room for the first name of several: "Commodore PET / CBM")
    const auto name = info.system.substr(0, std::min(info.system.find(" / "), info.system.find(" (")));
    s.machines.push_back({info.id, name, year, "", false, {name, info.maker, info.year}, lower(haystack)});
  }

  s.logo = rml_image_path(ui_dir / "vitrine-icon.png");
  s.ui_dir = ui_dir;
  if (auto ctor = s.context->CreateDataModel("launcher")) {
    if (auto row = ctor.RegisterStruct<MachineRow>()) {
      row.RegisterMember("id", &MachineRow::id);
      row.RegisterMember("name", &MachineRow::name);
      row.RegisterMember("year", &MachineRow::year);
      row.RegisterMember("maker", &MachineRow::maker);
      row.RegisterMember("selected", &MachineRow::selected);
    }
    ctor.RegisterArray<std::vector<MachineRow>>();
    if (auto column = ctor.RegisterStruct<MachineColumn>()) {
      column.RegisterMember("rows", &MachineColumn::rows);
    }
    ctor.RegisterArray<std::vector<MachineColumn>>();
    ctor.Bind("columns", &s.columns);
    ctor.Bind("query", &s.query);
    ctor.BindFunc("no_match", [&s](Rml::Variant& v) { v = s.matched == 0; });
    ctor.BindFunc("count", [&s](Rml::Variant& v) {
      // the jukebox isn't a machine
      const auto rows = s.found();
      const auto n = std::count_if(rows.begin(), rows.end(), [](const auto* r) { return !r->year.empty(); });
      v = std::to_string(n) + (n == 1 ? " machine" : " machines");
    });
    ctor.Bind("machine_name", &s.machine_name);
    ctor.Bind("machine_made", &s.machine_made);
    ctor.Bind("machine_about", &s.machine_about);
    ctor.Bind("machine_parts", &s.machine_parts);
    ctor.Bind("machine_photo", &s.machine_photo);
    ctor.Bind("machine_screen", &s.machine_screen);
    ctor.Bind("screen_note", &s.screen_note);
    // the search box: the list follows each keystroke; the arrows move the selection, Enter starts it, Esc clears
    ctor.BindEventCallback("search", [&s](Rml::DataModelHandle, Rml::Event& ev, const Rml::VariantList&) {
      s.query = ev.GetParameter<Rml::String>("value", s.query);
      s.searched();
    });
    ctor.BindEventCallback("search_key", [&s](Rml::DataModelHandle, Rml::Event& ev, const Rml::VariantList&) {
      const auto key = static_cast<Rml::Input::KeyIdentifier>(ev.GetParameter<int>("key_identifier", 0));
      switch (key) {
      case Rml::Input::KI_RETURN:
      case Rml::Input::KI_NUMPADENTER: s.start_machine(); break;
      case Rml::Input::KI_UP: s.move(-1, 0); break;
      case Rml::Input::KI_DOWN: s.move(1, 0); break;
      // (the text's own once there is some)
      case Rml::Input::KI_LEFT:
      case Rml::Input::KI_RIGHT:
        if (!s.query.empty()) {
          return;
        }
        s.move(0, key == Rml::Input::KI_LEFT ? -1 : 1);
        break;
      case Rml::Input::KI_ESCAPE:
        if (s.query.empty()) {
          return;
        }
        s.query.clear();
        s.searched();
        break;
      default: return;
      }
      ev.StopPropagation();
    });
    ctor.BindEventCallback("clear_search", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) {
      s.query.clear();
      s.searched();
      s.focus_search();
    });
    ctor.BindEventCallback("select", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& args) {
      if (!args.empty()) {
        s.select(args[0].Get<Rml::String>());
        s.focus_search();  // typing still searches
      }
    });
    ctor.BindEventCallback("pick", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& args) {
      if (!args.empty() && s.select_machine) {
        s.select_machine(s.machine, args[0].Get<Rml::String>());
      }
    });
    if (auto row = ctor.RegisterStruct<Impl::ShelfRowView>()) {
      row.RegisterMember("title", &Impl::ShelfRowView::title);
      row.RegisterMember("machine", &Impl::ShelfRowView::machine);
      row.RegisterMember("year", &Impl::ShelfRowView::year);
      row.RegisterMember("index", &Impl::ShelfRowView::index);
      row.RegisterMember("selected", &Impl::ShelfRowView::selected);
    }
    ctor.RegisterArray<std::vector<Impl::ShelfRowView>>();
    if (auto chip = ctor.RegisterStruct<Impl::ShelfChip>()) {
      chip.RegisterMember("label", &Impl::ShelfChip::label);
      chip.RegisterMember("index", &Impl::ShelfChip::index);
      chip.RegisterMember("selected", &Impl::ShelfChip::selected);
    }
    ctor.RegisterArray<std::vector<Impl::ShelfChip>>();
    ctor.Bind("shelf_open", &s.shelf_open);
    ctor.Bind("shelf_recent", &s.shelf_recent);
    ctor.Bind("machine_order", &s.order_name);
    ctor.BindEventCallback("order_machines", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& args) {
      if (!args.empty()) {
        s.sort_machines(machine_order(args[0].Get<Rml::String>()));
        s.relist();
        s.scroll_to_machine = true;
        if (s.order_changed) {
          s.order_changed(s.order);
        }
        s.focus_search();
      }
    });
    ctor.Bind("shelf_rows", &s.shelf_rows);
    ctor.Bind("shelf_folders", &s.shelf_folders);
    ctor.Bind("shelf_note", &s.shelf_note);
    ctor.Bind("continue_title", &s.continue_title);
    ctor.Bind("continue_machine", &s.continue_machine);
    ctor.BindEventCallback("continue_last", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) {
      if (const auto chosen = s.continue_last) { // (a copy: the card changes meanwhile)
        chosen();
      }
    });
    ctor.Bind("game_title", &s.game_title);
    ctor.Bind("game_art", &s.game_art);
    ctor.Bind("game_about", &s.game_about);
    ctor.Bind("game_machines", &s.game_machines);
    ctor.Bind("game_playable", &s.game_playable);
    const auto on_index = [&ctor, &s](const char* name, std::function<void(int)> Ui::ShelfCallbacks::*f) {
      ctor.BindEventCallback(name, [&s, f](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& args) {
        if (!args.empty() && s.shelf.*f) {
          (s.shelf.*f)(args[0].Get<int>());
          s.focus_search();
        }
      });
    };
    on_index("select_game", &Ui::ShelfCallbacks::select);
    on_index("game_machine", &Ui::ShelfCallbacks::pick_machine);
    on_index("remove_folder", &Ui::ShelfCallbacks::remove_folder);
    ctor.BindEventCallback("add_folder", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) { s.shelf.add_folder(); });
    ctor.BindEventCallback("scan_shelf", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) { s.shelf.scan(); });
    ctor.BindEventCallback("show_shelf", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& args) {
      s.open_shelf(!args.empty() && args[0].Get<bool>());
    });
    ctor.BindEventCallback("shelf_order", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& args) {
      if (!args.empty()) {
        s.shelf_recent = args[0].Get<bool>();
        s.launcher_model.DirtyVariable("shelf_recent");
        if (s.shelf.order) {
          s.shelf.order(s.shelf_recent);
        }
        s.focus_search();
      }
    });
    ctor.BindEventCallback("start", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) { s.start_machine(); });
    ctor.Bind("version", &s.version);
    ctor.Bind("logo", &s.logo);
    if (auto row = ctor.RegisterStruct<ModelRow>()) {
      row.RegisterMember("value", &ModelRow::value);
      row.RegisterMember("label", &ModelRow::label);
      row.RegisterMember("selected", &ModelRow::selected);
    }
    ctor.RegisterArray<std::vector<ModelRow>>();
    ctor.Bind("models", &s.models);
    if (auto dump = ctor.RegisterStruct<FirmwareDump>()) {
      dump.RegisterMember("sha1", &FirmwareDump::sha1);
      dump.RegisterMember("crc32", &FirmwareDump::crc32);
      dump.RegisterMember("md5", &FirmwareDump::md5);
      dump.RegisterMember("sha256", &FirmwareDump::sha256);
      dump.RegisterMember("size", &FirmwareDump::size);
      dump.RegisterMember("label", &FirmwareDump::label);
      dump.RegisterMember("status", &FirmwareDump::status);
      dump.RegisterMember("matched", &FirmwareDump::matched);
    }
    ctor.RegisterArray<std::vector<FirmwareDump>>();
    if (auto row = ctor.RegisterStruct<FirmwareRow>()) {
      row.RegisterMember("id", &FirmwareRow::id);
      row.RegisterMember("description", &FirmwareRow::description);
      row.RegisterMember("detail", &FirmwareRow::detail);
      row.RegisterMember("status", &FirmwareRow::status);
      row.RegisterMember("state", &FirmwareRow::state);
      row.RegisterMember("overridden", &FirmwareRow::overridden);
      row.RegisterMember("heading", &FirmwareRow::heading);
      row.RegisterMember("dumps", &FirmwareRow::dumps);
    }
    ctor.RegisterArray<std::vector<FirmwareRow>>();
    if (auto link = ctor.RegisterStruct<FirmwareLink>()) {
      link.RegisterMember("index", &FirmwareLink::index);
      link.RegisterMember("name", &FirmwareLink::name);
      link.RegisterMember("summary", &FirmwareLink::summary);
      link.RegisterMember("missing", &FirmwareLink::missing);
      link.RegisterMember("selected", &FirmwareLink::selected);
    }
    ctor.RegisterArray<std::vector<FirmwareLink>>();
    ctor.Bind("firmware_links", &s.firmware_links);
    ctor.Bind("firmware_rows", &s.firmware_rows);
    ctor.Bind("firmware_all", &s.firmware_all);
    ctor.Bind("firmware_summary", &s.firmware_summary);
    ctor.Bind("firmware_check", &s.firmware_check);
    ctor.Bind("firmware_check_width", &s.firmware_check_width);
    ctor.Bind("firmware_message", &s.firmware_message);
    ctor.Bind("firmware_title", &s.firmware_title);
    ctor.Bind("firmware_maker", &s.firmware_maker);
    ctor.Bind("firmware_query", &s.firmware_query);
    ctor.Bind("missing_only", &s.missing_only);
    ctor.BindFunc("firmware_empty", [&s](Rml::Variant& value) { value = s.firmware_links.empty(); });
    ctor.BindEventCallback("fw_search", [&s](Rml::DataModelHandle, Rml::Event& event, const Rml::VariantList&) {
      s.firmware_query = event.GetParameter<Rml::String>("value", "");
      s.filter_firmware(-1);
    });
    ctor.BindEventCallback("fw_filter", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& args) {
      s.missing_only = args[0].Get<bool>();
      s.filter_firmware(-1);
    });
    ctor.BindEventCallback("fw_select", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& args) {
      s.filter_firmware(args[0].Get<int>());
    });
    ctor.Bind("firmware_dump", &s.firmware_dump);
    ctor.BindEventCallback("fw_dump", [&s](Rml::DataModelHandle handle, Rml::Event&, const Rml::VariantList& args) {
      const auto sha1 = args.empty() ? Rml::String() : args[0].Get<Rml::String>();
      s.firmware_dump = s.firmware_dump == sha1 ? Rml::String() : sha1;
      handle.DirtyVariable("firmware_dump");
    });
    ctor.BindEventCallback("copy_sum", [this](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& args) {
      if (!args.empty()) {
        Rml::GetSystemInterface()->SetClipboardText(args[0].Get<Rml::String>());
        notify("Copied " + args[0].Get<Rml::String>());
      }
    });
    ctor.BindEventCallback("fw_choose", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& args) {
      s.callbacks.choose_firmware(args[0].Get<Rml::String>(), args[1].Get<bool>());
    });
    ctor.Bind("firmware_open", &s.firmware_open);
    ctor.BindEventCallback("open_firmware", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& args) {
      s.callbacks.open_firmware(!args.empty() && args[0].Get<bool>());
    });
    ctor.BindEventCallback(
        "open_about", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) { s.about->open(); });
    ctor.BindEventCallback("open_media_tool", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) {
      s.callbacks.open_media_tool();
    });
    ctor.BindEventCallback("close_firmware", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) {
      s.leave_firmware();
    });
    ctor.BindEventCallback("open_firmware_folder", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) {
      s.callbacks.open_firmware_folder();
    });
    s.launcher_model = ctor.GetModelHandle();
    s.sort_machines(s.order);
  }

  if (auto ctor = s.context->CreateDataModel("overlay")) {
    ctor.Bind("system", &s.running_system);
    ctor.Bind("movie_active", &s.movie_active);
    ctor.Bind("video_active", &s.video_active);
    ctor.Bind("ffmpeg_missing", &s.ffmpeg_missing);
    ctor.Bind("key_priority", &s.key_priority);
    ctor.Bind("key_priority_label", &s.key_priority_label);
    if (auto item = ctor.RegisterStruct<CoreMenuEntry>()) {
      item.RegisterMember("id", &CoreMenuEntry::id);
      item.RegisterMember("label", &CoreMenuEntry::label);
      item.RegisterMember("separator", &CoreMenuEntry::separator);
    }
    ctor.RegisterArray<std::vector<CoreMenuEntry>>();
    ctor.Bind("core_menu_title", &s.core_menu_title);
    ctor.Bind("core_menu_items", &s.core_menu_items);
    ctor.Bind("dropdown", &s.dropdown);
    ctor.Bind("paused", &s.paused);
    ctor.Bind("anchor", &s.anchor);
    // A bar action pauses first (the bar shows while running when the mouse moves). `anchor` names
    // the bar item a screen drops down from.
    const auto bind = [&ctor, &s](const char* name, const char* anchor, std::function<void()> action) {
      ctor.BindEventCallback(name, [&s, anchor, action = std::move(action)](Rml::DataModelHandle, Rml::Event&,
                                                                             const Rml::VariantList&) {
        if (!s.paused) {
          s.callbacks.open_menu();
        }
        // one dropdown at a time: the action reopens what it needs
        s.settings->close();
        s.states->close();
        s.media->close();
        if (anchor != nullptr) {
          s.anchor = anchor;
          s.overlay_model.DirtyVariable("anchor");
        }
        action();
      });
    };
    ctor.BindEventCallback("toggle", [&s](Rml::DataModelHandle model, Rml::Event&, const Rml::VariantList& args) {
      if (!args.empty()) {
        if (!s.paused) {
          s.callbacks.open_menu();
        }
        const auto name = args[0].Get<Rml::String>();
        s.dropdown = s.dropdown == name ? Rml::String() : name;
        model.DirtyVariable("dropdown");
      }
    });
    ctor.BindEventCallback("resume", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) { s.callbacks.resume(); });
    ctor.BindEventCallback("pause", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) { s.callbacks.open_menu(); });
    bind("debug", nullptr, [&s] { s.callbacks.toggle_debug(); });
    ctor.BindEventCallback("set_key_priority", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& args) {
      if (!args.empty()) {
        s.callbacks.set_key_priority(args[0].Get<Rml::String>());
      }
    });
    ctor.BindEventCallback("core_item", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& args) {
      if (!args.empty() && s.core_menu_click) {
        // one dropdown at a time; the machine's own sheets drop down from its name
        s.settings->close();
        s.states->close();
        s.media->close();
        s.anchor = "core";
        s.overlay_model.DirtyVariable("anchor");
        s.core_menu_click(args[0].Get<Rml::String>());
      }
    });
    bind("record_video", nullptr, [&s] { s.callbacks.record_video(); });
    bind("stop_video", nullptr, [&s] { s.callbacks.stop_video(); });
    bind("record_vgm", nullptr, [&s] { s.callbacks.record_vgm(); });
    bind("recording_settings", "settings", [&s] { s.callbacks.open_recording_settings(); });
    bind("get_ffmpeg", nullptr, [&s] { s.callbacks.get_ffmpeg(); });
    bind("media", "media", [&s] { s.callbacks.open_media(); });
    bind("record_power_on", nullptr, [&s] { s.callbacks.record_movie(true); });
    bind("record_here", nullptr, [&s] { s.callbacks.record_movie(false); });
    bind("play_movie", nullptr, [&s] { s.callbacks.play_movie(); });
    bind("open_reshoot", nullptr, [&s] { s.callbacks.open_reshoot(); });
    bind("open_media_tool", nullptr, [&s] { s.callbacks.open_media_tool(); });
    bind("open_about", nullptr, [&s] { s.about->open(); });
    bind("stop_movie", nullptr, [&s] { s.callbacks.stop_movie(); });
    bind("mark_chapter", nullptr, [&s] { s.callbacks.mark_chapter(); });
    bind("reset", nullptr, [&s] { s.callbacks.reset(); });
    bind("power_cycle", nullptr, [&s] { s.callbacks.power_cycle(); });
    bind("launcher", nullptr, [&s] { s.callbacks.quit_to_launcher(); });
    bind("quit", nullptr, [&s] { s.callbacks.quit(); });
    bind("settings", "settings", [&s] { s.callbacks.open_settings(); });
    bind("view", "view", [&s] { s.callbacks.open_view(); });
    bind("speed", "speed", [&s] { s.callbacks.open_speed(); });
    bind("save_state", "states", [&s] { s.callbacks.open_states(StatesScreen::Mode::Save); });
    bind("load_state", "states", [&s] { s.callbacks.open_states(StatesScreen::Mode::Load); });
    bind("toggle_timeline", nullptr, [&s] { s.callbacks.toggle_timeline(); });
    s.overlay_model = ctor.GetModelHandle();
  }

  if (auto ctor = s.context->CreateDataModel("hud")) {
    ctor.Bind("core", &s.running_name);
    ctor.Bind("toast_visible", &s.toast_visible);
    ctor.Bind("status", &s.status);
    ctor.Bind("notice", &s.notice);
    ctor.Bind("notice_visible", &s.notice_visible);
    ctor.Bind("offer", &s.offer);
    ctor.Bind("offer_action", &s.offer_action);
    ctor.BindEventCallback("offer_accept", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) {
      auto accept = std::move(s.offer_accept);
      s.offer.clear();
      s.offer_accept = nullptr;
      s.hud_model.DirtyVariable("offer");
      if (accept) {
        accept();
      }
    });
    ctor.BindEventCallback("offer_dismiss", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) {
      s.offer.clear();
      s.offer_accept = nullptr;
      s.hud_model.DirtyVariable("offer");
    });
    ctor.Bind("info", &s.info);
    ctor.Bind("input_text", &s.input_text);
    ctor.Bind("menu_key", &s.menu_key);
    ctor.Bind("menu_button_visible", &s.menu_button_visible);
    ctor.BindEventCallback("open_menu", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) {
      s.callbacks.open_menu();
    });
    ctor.BindEventCallback("open_box_art", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) {
      if (s.callbacks.open_box_art) {
        s.callbacks.open_box_art();
      }
    });
    ctor.Bind("art_with_keyboard", &s.art_with_keyboard);
    ctor.Bind("art_floating", &s.art_floating);
    ctor.Bind("osk_zoom", &s.osk_zoom);
    ctor.BindEventCallback("keyboard_zoom", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& args) {
      if (!args.empty() && s.keyboard_zoom) {
        s.keyboard_zoom(args[0].Get<int>());
      }
    });
    ctor.BindEventCallback("window_reset", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& args) {
      if (!args.empty()) {
        const auto id = args[0].Get<Rml::String>();
        s.windows[id].place.reset();
        if (s.callbacks.window_moved) {
          s.callbacks.window_moved(id, std::nullopt);
        }
      }
    });
    ctor.BindEventCallback("window_close", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& args) {
      if (!args.empty() && s.callbacks.window_closed) {
        s.callbacks.window_closed(args[0].Get<Rml::String>());
      }
    });
    ctor.BindEventCallback("toggle_tape", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) {
      if (s.callbacks.toggle_tape_panel) {
        s.callbacks.toggle_tape_panel();
      }
    });
    ctor.BindEventCallback("toggle_disk", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) {
      if (s.callbacks.toggle_disk_panel) {
        s.callbacks.toggle_disk_panel();
      }
    });
    ctor.Bind("movie_badge", &s.movie_badge);
    ctor.Bind("bar_visible", &s.bar_visible);
    ctor.Bind("movie_badge_wide", &s.movie_badge_wide);
    ctor.Bind("drive_light", &s.drive_light);
    if (auto legend = ctor.RegisterStruct<OskLegend>()) {
      legend.RegisterMember("place", &OskLegend::place);
      legend.RegisterMember("text", &OskLegend::text);
      legend.RegisterMember("color", &OskLegend::color);
      legend.RegisterMember("graphic", &OskLegend::graphic);
      legend.RegisterMember("q0", &OskLegend::q0);
      legend.RegisterMember("q1", &OskLegend::q1);
      legend.RegisterMember("q2", &OskLegend::q2);
      legend.RegisterMember("q3", &OskLegend::q3);
      legend.RegisterMember("boxed", &OskLegend::boxed);
    }
    ctor.RegisterArray<std::vector<OskLegend>>();
    if (auto key = ctor.RegisterStruct<OskKey>()) {
      key.RegisterMember("legends", &OskKey::legends);
      key.RegisterMember("plain", &OskKey::plain);
      key.RegisterMember("word", &OskKey::word);
      key.RegisterMember("modifier", &OskKey::modifier);
      key.RegisterMember("accent", &OskKey::accent);
      key.RegisterMember("spacer", &OskKey::spacer);
      key.RegisterMember("control", &OskKey::control);
      key.RegisterMember("label", &OskKey::label);
      key.RegisterMember("alt", &OskKey::alt);
      key.RegisterMember("width", &OskKey::width);
      key.RegisterMember("down", &OskKey::down);
      key.RegisterMember("lit", &OskKey::lit);
    }
    ctor.RegisterArray<std::vector<OskKey>>();
    if (auto row = ctor.RegisterStruct<OskRow>()) {
      row.RegisterMember("keys", &OskRow::keys);
      row.RegisterMember("indent", &OskRow::indent);
    }
    ctor.RegisterArray<std::vector<OskRow>>();
    ctor.Bind("osk_rows", &s.osk_rows);
    ctor.Bind("osk_visible", &s.osk_visible);
    ctor.Bind("osk_side", &s.osk_side);
    ctor.Bind("osk_shape", &s.osk_shape);
    ctor.Bind("osk_margin", &s.osk_margin);
    if (auto bz = ctor.RegisterStruct<BezelTextView>()) {
      bz.RegisterMember("text", &BezelTextView::text);
      bz.RegisterMember("left", &BezelTextView::left);
      bz.RegisterMember("top", &BezelTextView::top);
      bz.RegisterMember("width", &BezelTextView::width);
      bz.RegisterMember("size", &BezelTextView::size);
      bz.RegisterMember("color", &BezelTextView::color);
      bz.RegisterMember("style", &BezelTextView::style);
    }
    ctor.RegisterArray<std::vector<BezelTextView>>();
    ctor.Bind("bezel_text", &s.bezel_text);
    ctor.Bind("osk_transform", &s.osk_transform);
    ctor.Bind("osk_width", &s.osk_width);
    ctor.BindEventCallback("osk_press", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& args) {
      if (!args.empty() && s.osk_click) {
        s.osk_click(args[0].Get<Rml::String>());
      }
    });
    ctor.Bind("cassette_visible", &s.cassette_visible);
    ctor.Bind("cassette_playing", &s.cassette_playing);
    ctor.Bind("cassette_label", &s.cassette_label);
    ctor.Bind("cassette_kind", &s.cassette_kind);
    ctor.Bind("cassette_counter", &s.cassette_counter);
    ctor.Bind("reel_left", &s.reel_left);
    ctor.Bind("reel_right", &s.reel_right);
    ctor.Bind("pack_left", &s.pack_left);
    ctor.Bind("pack_right", &s.pack_right);
    ctor.Bind("win_pack_left", &s.win_pack_left);
    ctor.Bind("win_pack_right", &s.win_pack_right);
    ctor.Bind("cassette_scan", &s.cassette_scan);
    ctor.Bind("disk_scan", &s.disk_scan);
    ctor.Bind("disk_busy", &s.disk_busy);
    ctor.Bind("disk_width", &s.disk_width);
    ctor.Bind("box_art", &s.box_art);
    ctor.Bind("movie_recording", &s.movie_recording);
    s.hud_model = ctor.GetModelHandle();
  }

  auto load = [&](const char* file) {
    const auto path = (ui_dir / file).string();
    Rml::ElementDocument* doc = s.context->LoadDocument(path);
    if (doc == nullptr) {
      throw std::runtime_error("could not load UI document " + path);
    }
    return doc;
  };
  s.hud = load("hud.rml");
  s.launcher = load("launcher.rml");
  s.overlay = load("overlay.rml");
  s.menubar = load("menubar.rml");
  s.settings = std::make_unique<SettingsScreen>(s.context, ui_dir, s.callbacks.settings);
  s.states = std::make_unique<StatesScreen>(s.context, ui_dir, s.callbacks.states);
  s.media = std::make_unique<MediaScreen>(s.context, ui_dir, s.callbacks.media);
  s.tape = std::make_unique<TapePanel>(s.context, ui_dir, s.callbacks.tape);
  s.disk = std::make_unique<DiskPanel>(s.context, ui_dir, s.callbacks.disk);
  s.cartridge = std::make_unique<CartridgePanel>(s.context, ui_dir, s.callbacks.cartridge);
  s.tape_disk = std::make_unique<TapeDiskTool>(s.context, ui_dir, s.callbacks.tape_disk);
  s.reshoot = std::make_unique<ReshootTool>(s.context, ui_dir, s.callbacks.reshoot);
  s.media_tool = std::make_unique<MediaTool>(s.context, ui_dir, *s.callbacks.media_desk, MediaTool::Place::Over);
  s.about = std::make_unique<AboutWindow>(s.context, ui_dir, "Vitrine");
  s.timeline = std::make_unique<TimelineStrip>(s.context, ui_dir, s.callbacks.timeline);
  s.music = std::make_unique<MusicBrowser>(s.context, ui_dir, s.callbacks.music);
  s.now_playing = std::make_unique<NowPlaying>(s.context, ui_dir, s.callbacks.now_playing);
  s.viewer = std::make_unique<PictureViewer>(s.context, window, ui_dir, [&s] {
    if (s.callbacks.viewer_closed) {
      s.callbacks.viewer_closed();
    }
  });

  // Dragging a floating window by its bar (an RmlUi <handle>, which moves its move_target - an
  // element id, without a '#': RmlUi takes "#..." for its own names like "#parent"): while it is held
  // the layout leaves it alone; let go, it stays there.
  struct DragListener final : Rml::EventListener {
    Impl& s;
    explicit DragListener(Impl& impl) : s(impl) {}
    void ProcessEvent(Rml::Event& event) override {
      auto* handle = event.GetTargetElement();
      const auto target = handle != nullptr ? handle->GetAttribute<Rml::String>("move_target", "") : Rml::String();
      static const std::map<Rml::String, std::string> kIds{
          {"tape-window", "tape"}, {"disk-window", "disk"}, {"cart-window", "cartridge"},
          {"osk-window", "keyboard"}, {"art-window", "art"}};
      const auto id = kIds.find(target);
      if (id == kIds.end()) {
        return;
      }
      auto* moved = handle->GetOwnerDocument() != nullptr ? handle->GetOwnerDocument()->GetElementById(target) : nullptr;
      if (moved == nullptr) {
        SDL_Log("Vitrine: ui: the %s window's handle moves '%s', which isn't there", id->second.c_str(), target.c_str());
        return;
      }
      if (event.GetId() == Rml::EventId::Dragstart) {
        s.dragging = id->second;
        return;
      }
      s.dragging.clear();
      const auto dims = s.context->GetDimensions();
      const float dp = s.context->GetDensityIndependentPixelRatio();
      const WindowArea area{s.strip_left, 56.0f * dp, static_cast<float>(dims.x) - s.strip_right,
                            static_cast<float>(dims.y) - 8.0f * dp};
      const float scale = id->second == "keyboard" ? s.osk_scale : 1.0f;
      const auto place = to_fraction({moved->GetAbsoluteLeft(), moved->GetAbsoluteTop()},
                                     moved->GetOffsetWidth() * scale, moved->GetOffsetHeight() * scale, area);
      auto& w = s.windows[id->second];
      w.place = place;
      w.left.clear();  // placed again from the fraction next frame
      if (s.callbacks.window_moved) {
        s.callbacks.window_moved(id->second, place);
      }
    }
  };
  s.drag_listener = std::make_unique<DragListener>(s);
  s.context->GetRootElement()->AddEventListener(Rml::EventId::Dragstart, s.drag_listener.get());
  s.context->GetRootElement()->AddEventListener(Rml::EventId::Dragend, s.drag_listener.get());

  show(Screen::Launcher);
}

Ui::~Ui() {
  impl_->media.reset();
  impl_->states.reset();
  impl_->settings.reset();
  impl_->context = nullptr;
  Rml::Shutdown();
  impl_->render_interface.Shutdown();
}

bool Ui::process_event(SDL_Event& event) { return RmlSDL::InputEventHandler(impl_->context, impl_->window, event); }

void Ui::update() {
  auto& s = *impl_;
  if (s.launcher->IsVisible()) {
    const auto width = static_cast<float>(s.context->GetDimensions().x) / s.context->GetDensityIndependentPixelRatio();
    const std::size_t columns = width >= 1100.0f ? 3 : width >= 820.0f ? 2 : 1;
    if (columns != s.column_count) {
      s.column_count = columns;
      s.relist();
      s.scroll_to_machine = true;
    }
    if (std::exchange(s.scroll_to_machine, false)) {
      s.context->Update();  // the rows as they are now
      if (auto* row = s.launcher->QuerySelector(s.shelf_open ? ".shelf-row.selected" : ".machine.selected")) {
        row->ScrollIntoView(Rml::ScrollIntoViewOptions(Rml::ScrollAlignment::Nearest));
      }
    }
  }
  // While running, the bar hides a few seconds after the mouse stops, unless the pointer is on it.
  if (s.bar_peek) {
    const auto* hover = s.context->GetHoverElement();
    const bool over = hover != nullptr && hover->GetOwnerDocument() == s.menubar;
    if (over) {
      s.menu_button_until = SDL_GetTicks() + kMenuButtonMilliseconds;
    } else if (SDL_GetTicks() >= s.menu_button_until && s.dropdown.empty()) {
      s.bar_peek = false;
      s.menubar->Hide();
    }
  }
  if (s.tape->visible()) {
    s.tape->raise();  // over the HUD; the menus, the tool and the viewer follow, in front of it
  }
  if (s.disk->visible()) {
    s.disk->raise();
  }
  if (s.cartridge->visible()) {
    s.cartridge->raise();
  }
  place_windows();
  if (s.timeline->visible()) {
    s.timeline->raise();
  }
  // the paused screens (the menus' dropdowns and what they open) in front of the panels
  if (s.overlay->IsVisible()) {
    s.overlay->PullToFront();
  }
  for (auto* doc : {s.settings->document(), s.states->document(), s.media->document()}) {
    if (doc != nullptr && doc->IsVisible()) {
      doc->PullToFront();
    }
  }
  if (s.tape_disk->is_open()) {
    s.tape_disk->raise();  // a window over the panels
  }
  if (s.reshoot->is_open()) {
    s.reshoot->raise();
  }
  if (s.media_tool->is_open()) {
    s.media_tool->raise();
  }
  if (s.about->is_open()) {
    s.about->raise();
  }
  if (const bool bar = s.menubar != nullptr && s.menubar->IsVisible(); bar != s.bar_visible) {
    s.bar_visible = bar;
    s.hud_model.DirtyVariable("bar_visible");
  }
  // The menu bar stays in front of the screens it opens, which drop down from their item.
  if (s.menubar != nullptr && s.menubar->IsVisible()) {
    s.menubar->PullToFront();
    place_dropdowns();
  }
  if (s.viewer->is_open()) {
    s.viewer->raise();  // and the picture viewer in front of everything
  }
  if (s.toast_visible && SDL_GetTicks() >= s.toast_until) {
    s.toast_visible = false;
    s.hud_model.DirtyVariable("toast_visible");
  }
  if (s.menu_button_visible && SDL_GetTicks() >= s.menu_button_until) {
    s.menu_button_visible = false;
    s.hud_model.DirtyVariable("menu_button_visible");
  }
  if (!s.firmware_message.empty() && SDL_GetTicks() >= s.firmware_message_until) {
    s.firmware_message.clear();
    s.launcher_model.DirtyVariable("firmware_message");
  }
  if (s.notice_visible && SDL_GetTicks() >= s.notice_until) {
    s.notice_visible = false;
    s.hud_model.DirtyVariable("notice_visible");
  }
  s.context->Update();
}

void Ui::render(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* target, std::uint32_t width, std::uint32_t height) {
  auto& s = *impl_;
  const Rml::Vector2i size(static_cast<int>(width), static_cast<int>(height));
  if (s.context->GetDimensions() != size) {
    s.context->SetDimensions(size);
  }
  s.render_interface.BeginFrame(cmd, target, width, height);
  s.context->Render();
  s.render_interface.EndFrame();
}

void Ui::set_running_core(const std::string& system, const std::string& name) {
  auto& s = *impl_;
  s.running_system = system;
  s.running_name = name;
  s.overlay_model.DirtyVariable("system");
  s.hud_model.DirtyVariable("core");
}

SettingsScreen& Ui::settings() { return *impl_->settings; }

StatesScreen& Ui::states() { return *impl_->states; }

MediaScreen& Ui::media() { return *impl_->media; }

PictureViewer& Ui::viewer() { return *impl_->viewer; }

TapePanel& Ui::tape_panel() { return *impl_->tape; }
TimelineStrip& Ui::timeline_strip() { return *impl_->timeline; }

DiskPanel& Ui::disk_panel() { return *impl_->disk; }

CartridgePanel& Ui::cartridge_panel() { return *impl_->cartridge; }

ReshootTool& Ui::reshoot_tool() { return *impl_->reshoot; }
MediaTool& Ui::media_tool() { return *impl_->media_tool; }

AboutWindow& Ui::about() { return *impl_->about; }

TapeDiskTool& Ui::tape_disk_tool() { return *impl_->tape_disk; }

MusicBrowser& Ui::music_browser() { return *impl_->music; }

NowPlaying& Ui::now_playing() { return *impl_->now_playing; }

bool Ui::sub_screen_open() const {
  return impl_->settings->is_open() || impl_->states->is_open() || impl_->media->is_open();
}

void Ui::set_core_menu(const std::string& title, const std::vector<CoreMenuItem>& items) {
  auto& s = *impl_;
  const bool same = s.core_menu_title == title && s.core_menu_source.size() == items.size() &&
                    std::equal(items.begin(), items.end(), s.core_menu_source.begin(), [](const auto& a, const auto& b) {
                      return a.id == b.id && a.label == b.label;
                    });
  if (same) {
    return;
  }
  s.core_menu_source = items;
  s.core_menu_title = items.empty() ? Rml::String() : Rml::String(title);
  s.core_menu_items.clear();
  for (const auto& i : items) {
    s.core_menu_items.push_back({i.id, i.label, i.id.empty()});
  }
  s.overlay_model.DirtyVariable("core_menu_title");
  s.overlay_model.DirtyVariable("core_menu_items");
}

void Ui::on_core_menu(std::function<void(const std::string& id)> click) { impl_->core_menu_click = std::move(click); }

std::string Ui::simulate_key_click(const std::string& control) {
  auto& s = *impl_;
  int index = -1;
  int n = 0;
  for (const auto& row : s.osk_rows) {
    for (const auto& k : row.keys) {
      if (index < 0 && k.control == control) {
        index = n;
      }
      ++n;
    }
  }
  auto* window = s.hud->GetElementById("osk-window");
  if (index < 0 || window == nullptr) {
    return {};
  }
  s.context->Update();
  Rml::ElementList all;
  window->GetElementsByClassName(all, "osk-key");
  Rml::ElementList keys;  // (not the data-for templates, which are not displayed)
  for (auto* e : all) {
    if (e->GetComputedValues().display() != Rml::Style::Display::None) {
      keys.push_back(e);
    }
  }
  if (index >= static_cast<int>(keys.size())) {
    return {};
  }
  s.context->Update();
  auto* key = keys[static_cast<std::size_t>(index)];
  const auto centre = key->GetAbsoluteOffset(Rml::BoxArea::Border) + key->GetBox().GetSize(Rml::BoxArea::Border) * 0.5f;
  // the window is scaled by its transform: map the key's own centre back to the screen through three projected points
  Rml::Vector2f o(0, 0), ex(1000, 0), ey(0, 1000);
  if (!key->Project(o) || !key->Project(ex) || !key->Project(ey)) {
    return "unprojectable";
  }
  const float a = (ex.x - o.x) / 1000, b = (ey.x - o.x) / 1000, c = (ex.y - o.y) / 1000, d = (ey.y - o.y) / 1000;
  const float det = a * d - b * c;
  const float lx = centre.x - o.x, ly = centre.y - o.y;
  const Rml::Vector2f at((d * lx - b * ly) / det, (a * ly - c * lx) / det);
  s.context->ProcessMouseMove(static_cast<int>(at.x), static_cast<int>(at.y), 0);
  s.context->Update();
  auto* hit = s.context->GetHoverElement();
  std::string landed = hit == nullptr ? "nothing" : hit->GetAddress(false, false);
  for (auto* e = hit; e != nullptr; e = e->GetParentNode()) {
    if (const auto it = std::ranges::find(keys, e); it != keys.end()) {
      int i = static_cast<int>(it - keys.begin());
      for (const auto& row : s.osk_rows) {
        for (const auto& k : row.keys) {
          if (i-- == 0) {
            landed += " = " + k.control;
          }
        }
      }
      break;
    }
  }
  s.context->ProcessMouseButtonDown(0, 0);
  s.context->ProcessMouseButtonUp(0, 0);
  s.context->Update();
  return landed;
}

bool Ui::simulate_drag(const std::string& id, float dx, float dy) {
  auto& s = *impl_;
  Rml::Element* window = id == "tape" ? s.tape->window()
                         : id == "disk" ? s.disk->window()
                         : id == "cartridge" ? s.cartridge->window()
                         : id == "keyboard" ? s.hud->GetElementById("osk-window")
                                            : s.hud->GetElementById("art-window");
  if (window == nullptr) {
    return false;
  }
  Rml::ElementList handles;
  window->GetElementsByTagName(handles, "handle");
  if (handles.empty()) {
    return false;
  }
  auto* handle = handles.front();
  s.context->Update();  // the screen as it now is (paused: the overlay without its scrim)
  const auto at = handle->GetAbsoluteOffset(Rml::BoxArea::Border) + handle->GetBox().GetSize(Rml::BoxArea::Border) * 0.5f;
  s.context->ProcessMouseMove(static_cast<int>(at.x), static_cast<int>(at.y), 0);
  s.context->ProcessMouseButtonDown(0, 0);
  for (int i = 1; i <= 10; ++i) {
    s.context->ProcessMouseMove(static_cast<int>(at.x + dx * static_cast<float>(i) / 10.0f),
                                static_cast<int>(at.y + dy * static_cast<float>(i) / 10.0f), 0);
    s.context->Update();
  }
  s.context->ProcessMouseButtonUp(0, 0);
  s.context->Update();
  return true;
}

void Ui::simulate_tab(int times) {
  for (int i = 0; i < times; ++i) {
    impl_->context->ProcessKeyDown(Rml::Input::KI_TAB, 0);
    impl_->context->ProcessKeyUp(Rml::Input::KI_TAB, 0);
    impl_->context->Update();
  }
}

void Ui::on_keyboard_zoom(std::function<void(int step)> zoom) { impl_->keyboard_zoom = std::move(zoom); }

void Ui::set_keyboard_zoom(int percent) {
  auto& s = *impl_;
  if (const auto text = Rml::CreateString("%d%%", percent); s.osk_zoom != text) {
    s.osk_zoom = text;
    s.hud_model.DirtyVariable("osk_zoom");
  }
}

void Ui::open_dropdown(const std::string& name) {
  auto& s = *impl_;
  s.dropdown = name;
  s.overlay_model.DirtyVariable("dropdown");
}

void Ui::set_movie_active(bool active) {
  auto& s = *impl_;
  if (s.movie_active != active) {
    s.movie_active = active;
    s.overlay_model.DirtyVariable("movie_active");
  }
}

void Ui::set_key_priority(const std::string& id, const std::string& label) {
  auto& s = *impl_;
  s.key_priority = id;
  s.key_priority_label = label;
  s.overlay_model.DirtyVariable("key_priority");
  s.overlay_model.DirtyVariable("key_priority_label");
}

void Ui::set_ffmpeg_missing(bool missing) {
  auto& s = *impl_;
  missing = missing && host::ffmpeg_download_available();
  if (s.ffmpeg_missing != missing) {
    s.ffmpeg_missing = missing;
    s.overlay_model.DirtyVariable("ffmpeg_missing");
  }
}

void Ui::set_video_active(bool active) {
  auto& s = *impl_;
  if (s.video_active != active) {
    s.video_active = active;
    s.overlay_model.DirtyVariable("video_active");
  }
}

// An image path as RmlUi's default path joining wants it: absolute Windows paths pass as they are,
// but it strips one leading '/', so a POSIX absolute path gets another.
Rml::String rml_image_path(const std::filesystem::path& path) {
  if (path.empty()) {
    return {};
  }
  const auto u = path.generic_u8string();
  Rml::String s(u.begin(), u.end());
  return s.starts_with('/') ? "/" + s : s;
}

void Ui::show_game_art(const std::filesystem::path& image) {
  auto& s = *impl_;
  const auto src = rml_image_path(image);
  if (s.game_art != src) {
    s.game_art = src;
    s.launcher_model.DirtyVariable("game_art");
  }
}

void Ui::set_box_art(const std::filesystem::path& image) {
  auto& s = *impl_;
  const auto src = rml_image_path(image);
  if (s.box_art != src) {
    s.box_art = src;
    s.hud_model.DirtyVariable("box_art");
  }
}

void Ui::set_box_art_placement(const std::string& where) {
  auto& s = *impl_;
  const bool with_keyboard = where == "keyboard";
  const bool floating = where == "floating";
  if (s.art_with_keyboard != with_keyboard || s.art_floating != floating) {
    s.art_with_keyboard = with_keyboard;
    s.art_floating = floating;
    s.hud_model.DirtyVariable("art_with_keyboard");
    s.hud_model.DirtyVariable("art_floating");
  }
  s.windows["art"].floating = floating;
}

void Ui::set_floating(const std::string& id, bool floating, std::optional<std::pair<float, float>> place) {
  auto& w = impl_->windows[id];
  w.floating = floating;
  if (impl_->dragging != id) {
    w.place = place;
  }
}

void Ui::set_dock_strips(float left_px, float right_px) {
  impl_->strip_left = left_px;
  impl_->strip_right = right_px;
}

// The floating windows' places (window_layout.h), each frame: they stack clear of each other and of
// a docked keyboard, except where the user has dragged one.
void Ui::place_windows() {
  auto& s = *impl_;
  const auto dims = s.context->GetDimensions();
  const float dp = s.context->GetDensityIndependentPixelRatio();
  const WindowArea area{s.strip_left, 56.0f * dp, static_cast<float>(dims.x) - s.strip_right,
                        static_cast<float>(dims.y) - 8.0f * dp};
  struct Item {
    std::string id;
    Rml::Element* element;
    float scale;
  };
  std::vector<Item> items;
  const auto floating = [&](const char* id) { return s.windows.contains(id) && s.windows[id].floating; };
  // a window that has stopped floating goes back to where its stylesheet docks it
  for (auto& [id, w] : s.windows) {
    if (w.floating || w.left.empty()) {
      continue;
    }
    Rml::Element* e = id == "tape" ? s.tape->window() : id == "disk" ? s.disk->window()
                    : id == "cartridge" ? s.cartridge->window()
                    : id == "keyboard" ? s.hud->GetElementById("osk-window") : s.hud->GetElementById("art-window");
    if (e != nullptr) {
      for (const auto* side : {"left", "top", "right", "bottom"}) {
        e->RemoveProperty(side);
      }
    }
    w.left.clear();
    w.top.clear();
  }
  if (floating("tape") && s.tape->visible()) {
    items.push_back({"tape", s.tape->window(), 1.0f});
  }
  if (floating("disk") && s.disk->visible()) {
    items.push_back({"disk", s.disk->window(), 1.0f});
  }
  if (floating("cartridge") && s.cartridge->visible()) {
    items.push_back({"cartridge", s.cartridge->window(), 1.0f});
  }
  auto* osk = s.hud->GetElementById("osk-window");
  if (floating("keyboard") && osk != nullptr) {
    items.push_back({"keyboard", osk, s.osk_scale});
  }
  if (floating("art")) {
    if (auto* art = s.hud->GetElementById("art-window")) {
      items.push_back({"art", art, 1.0f});
    }
  }
  if (items.empty()) {
    return;
  }
  // a docked keyboard is in the way too: where theme.rcss and its transform put it
  std::vector<WindowRect> obstacles;
  if (osk != nullptr && !floating("keyboard")) {
    const float w = osk->GetOffsetWidth() * s.osk_scale;
    const float h = osk->GetOffsetHeight() * s.osk_scale;
    const float margin = 12.0f * dp;
    if (s.osk_side == "right") {
      obstacles.push_back({static_cast<float>(dims.x) - s.strip_right - margin - w, (static_cast<float>(dims.y) - h) / 2, w, h});
    } else if (s.osk_side == "left") {
      obstacles.push_back({s.strip_left + margin, (static_cast<float>(dims.y) - h) / 2, w, h});
    } else if (s.osk_side == "bottom") {
      obstacles.push_back({(static_cast<float>(dims.x) - w) / 2, static_cast<float>(dims.y) - 18.0f * dp - h, w, h});
    }
  }
  std::vector<FloatingWindow> windows;
  for (const auto& item : items) {
    const auto& w = s.windows[item.id];
    windows.push_back({item.id, item.element->GetOffsetWidth() * item.scale, item.element->GetOffsetHeight() * item.scale,
                       w.place ? std::optional(w.place->first) : std::nullopt,
                       w.place ? std::optional(w.place->second) : std::nullopt});
  }
  const auto places = stack_windows(windows, area, 10.0f * dp, obstacles);
  for (std::size_t i = 0; i < items.size(); ++i) {
    auto& w = s.windows[items[i].id];
    if (s.dragging == items[i].id) {
      continue;  // the user has it
    }
    const auto left = Rml::CreateString("%.0fpx", places[i].x);
    const auto top = Rml::CreateString("%.0fpx", places[i].y);
    auto* e = items[i].element;
    if (w.left != left || w.top != top || e->GetProperty("left") == nullptr) {
      e->SetProperty("left", left);
      e->SetProperty("top", top);
      e->SetProperty("right", "auto");
      e->SetProperty("bottom", "auto");
      w.left = left;
      w.top = top;
    }
  }
}

void Ui::set_cassette(const std::optional<Cassette>& cassette, const std::string& label, bool playing,
                      const std::filesystem::path& scan) {
  auto& s = *impl_;
  const auto set = [&s](auto& field, const auto& value, const char* name) {
    if (field != value) {
      field = value;
      s.hud_model.DirtyVariable(name);
    }
  };
  set(s.cassette_visible, cassette.has_value(), "cassette_visible");
  if (!cassette) {
    return;
  }
  const auto rotate = [](double degrees) { return Rml::CreateString("rotate(%.1fdeg)", degrees); };
  const auto scale = [](double factor) { return Rml::CreateString("scale(%.3f)", factor); };
  set(s.cassette_playing, playing, "cassette_playing");
  set(s.cassette_scan, rml_image_path(scan), "cassette_scan");
  set(s.cassette_label, Rml::String(label), "cassette_label");
  set(s.cassette_kind, Rml::CreateString("C%d", cassette->minutes), "cassette_kind");
  set(s.cassette_counter, Rml::CreateString("%03d", cassette->counter), "cassette_counter");
  set(s.reel_left, rotate(cassette->left_degrees), "reel_left");
  set(s.reel_right, rotate(cassette->right_degrees), "reel_right");
  set(s.pack_left, scale(cassette->left_scale), "pack_left");
  set(s.pack_right, scale(cassette->right_scale), "pack_right");
  // over a scan, in the window (theme.rcss .cassette-window: 74dp across, 41dp down from the face's
  // corner): a full pack is 52.8dp across, centred on its hub at 62dp or 148dp across, 57dp down
  const auto window_pack = [](double factor, double centre_x) {
    const double size = 52.8 * factor;
    return Rml::CreateString("left: %.2fdp; top: %.2fdp; width: %.2fdp; height: %.2fdp; border-radius: %.2fdp;",
                             centre_x - 74.0 - size / 2, 57.0 - 41.0 - size / 2, size, size, size / 2);
  };
  set(s.win_pack_left, window_pack(cassette->left_scale, 62.0), "win_pack_left");
  set(s.win_pack_right, window_pack(cassette->right_scale, 148.0), "win_pack_right");
}

void Ui::set_keyboard(const std::vector<emu::KeyboardRow>& rows, const emu::KeyboardStyle& style) {
  auto& s = *impl_;
  std::vector<OskRow> out;
  const auto size = key_size(style.shape);
  const auto dp = [&](float keys) {
    return Rml::CreateString("%.1fdp", keys * size.key_dp + (keys - 1.0f) * size.gap_dp);
  };
  using Place = emu::KeyLegend::Place;
  const auto place_name = [](Place p) {
    switch (p) {
    case Place::Above: return "above";
    case Place::Top: return "top";
    case Place::Middle: return "middle";
    case Place::Main: return "main";
    case Place::TopRight: return "topright";
    case Place::BottomRight: return "bottomright";
    case Place::Below: return "below";
    }
    return "main";
  };
  float widest = 0;
  for (const auto& row : rows) {
    float units = row.indent;
    for (const auto& k : row.keys) {
      units += k.width;
    }
    widest = std::max(widest, units * (size.key_dp + size.gap_dp));  // each key has its gap after it
    OskRow r;
    r.indent = Rml::CreateString("%.1fdp", row.indent * (size.key_dp + size.gap_dp));
    for (const auto& k : row.keys) {
      OskKey key{k.control, k.label, k.alt, dp(k.width), false, false, {}, k.legends.empty(), false};
      key.modifier = k.modifier;
      key.accent = k.accent;
      key.spacer = k.control.empty();
      // above: numbered so the last is nearest the key; elsewhere from the top
      std::map<Place, int> count;
      std::map<Place, int> seen;
      for (const auto& l : k.legends) {
        ++count[l.place];
      }
      for (const auto& l : k.legends) {
        const int n = ++seen[l.place];
        const int index = l.place == Place::Above ? 2 - (count[l.place] - n) : n;
        OskLegend v;
        v.place = Rml::CreateString("%s%d", place_name(l.place), index);
        v.text = l.text;
        v.color = l.color != 0 ? Rml::CreateString("#%06x", static_cast<unsigned>(l.color)) : Rml::String();
        v.graphic = l.graphic != 0;
        v.q0 = (l.graphic & 1) != 0;
        v.q1 = (l.graphic & 2) != 0;
        v.q2 = (l.graphic & 4) != 0;
        v.q3 = (l.graphic & 8) != 0;
        v.boxed = l.boxed;
        if (l.place == Place::Main) {
          // more than one character (counting UTF-8 sequences as one): a word, drawn smaller
          key.word = std::count_if(l.text.begin(), l.text.end(), [](char c) { return (c & 0xC0) != 0x80; }) > 1;
        }
        key.legends.push_back(std::move(v));
      }
      r.keys.push_back(std::move(key));
    }
    out.push_back(std::move(r));
  }
  if (const Rml::String shape = style.shape; s.osk_shape != shape) {
    s.osk_shape = shape;
    s.hud_model.DirtyVariable("osk_shape");
    s.osk_rows.clear();  // a new look: rebuild the keys
  }
  const bool visible = !out.empty();
  const bool same = visible == s.osk_visible && out.size() == s.osk_rows.size() &&
                    std::equal(out.begin(), out.end(), s.osk_rows.begin(), [](const OskRow& a, const OskRow& b) {
                      return a.keys.size() == b.keys.size() &&
                             std::equal(a.keys.begin(), a.keys.end(), b.keys.begin(),
                                        [](const OskKey& x, const OskKey& y) {
                                          return x.control == y.control && x.label == y.label &&
                                                 x.legends.size() == y.legends.size();
                                        });
                    });
  if (same) {
    return;
  }
  s.osk_rows = std::move(out);
  s.osk_visible = visible;
  s.osk_width_dp = widest;
  s.osk_width = Rml::CreateString("%.1fdp", widest);
  s.hud_model.DirtyVariable("osk_width");
  s.hud_model.DirtyVariable("osk_rows");
  s.hud_model.DirtyVariable("osk_visible");
}

void Ui::set_keyboard_down(const std::function<bool(const std::string&)>& down) {
  auto& s = *impl_;
  bool changed = false;
  for (auto& row : s.osk_rows) {
    for (auto& k : row.keys) {
      if (const bool d = down(k.control); d != k.down) {
        k.down = d;
        changed = true;
      }
    }
  }
  if (changed) {
    s.hud_model.DirtyVariable("osk_rows");
  }
}

void Ui::set_keyboard_lit(const std::function<bool(const std::string&)>& lit) {
  auto& s = *impl_;
  bool changed = false;
  for (auto& row : s.osk_rows) {
    for (auto& k : row.keys) {
      if (const bool l = lit(k.control); l != k.lit) {
        k.lit = l;
        changed = true;
      }
    }
  }
  if (changed) {
    s.hud_model.DirtyVariable("osk_rows");
  }
}

void Ui::set_keyboard_placement(const std::string& side, float scale, float offset_px) {
  auto& s = *impl_;
  s.osk_scale = scale;
  s.windows["keyboard"].floating = side == "floating";
  if (const auto margin = Rml::CreateString("%.1fpx", offset_px); s.osk_margin != margin) {
    s.osk_margin = margin;
    s.hud_model.DirtyVariable("osk_margin");
  }
  const Rml::String transform = side == "bottom" || side == "floating"
                                     ? Rml::CreateString("scale(%.3f)", scale)
                                     : Rml::CreateString("translateY(-50%%) scale(%.3f)", scale);
  if (s.osk_side != side) {
    s.osk_side = side;
    s.hud_model.DirtyVariable("osk_side");
  }
  if (s.osk_transform != transform) {
    s.osk_transform = transform;
    s.hud_model.DirtyVariable("osk_transform");
  }
}

float Ui::keyboard_width_dp() const { return impl_->osk_width_dp + kOskChromeDp; }

void Ui::on_keyboard_click(std::function<void(const std::string&)> click) { impl_->osk_click = std::move(click); }

void Ui::set_bezel_text(const std::vector<BezelText>& text) {
  auto& s = *impl_;
  std::vector<BezelTextView> views;
  for (const auto& t : text) {
    views.push_back({t.text, Rml::CreateString("%.1fpx", t.left), Rml::CreateString("%.1fpx", t.top),
                     t.width > 0 ? Rml::CreateString("%.1fpx", t.width) : Rml::String("auto"),
                     Rml::CreateString("%.1fpx", t.font_px),
                     Rml::CreateString("#%06x", static_cast<unsigned>(t.color)), t.style});
  }
  const auto same = [](const BezelTextView& a, const BezelTextView& b) {
    return a.text == b.text && a.left == b.left && a.top == b.top && a.size == b.size && a.style == b.style;
  };
  if (views.size() == s.bezel_text.size() && std::equal(views.begin(), views.end(), s.bezel_text.begin(), same)) {
    return;
  }
  s.bezel_text = std::move(views);
  s.hud_model.DirtyVariable("bezel_text");
}

void Ui::set_disk(const std::filesystem::path& scan, float aspect, bool busy) {
  auto& s = *impl_;
  constexpr float kDiskHeightDp = 150.0f;  // .disk-scan's height in theme.rcss
  if (const auto width = Rml::CreateString("%.1fdp", kDiskHeightDp * (aspect > 0 ? aspect : 0.8f));
      s.disk_width != width) {
    s.disk_width = width;
    s.hud_model.DirtyVariable("disk_width");
  }
  if (const auto src = rml_image_path(scan); s.disk_scan != src) {
    s.disk_scan = src;
    s.hud_model.DirtyVariable("disk_scan");
  }
  if (s.disk_busy != busy) {
    s.disk_busy = busy;
    s.hud_model.DirtyVariable("disk_busy");
  }
}

void Ui::set_drive_light(const std::string& label) {
  auto& s = *impl_;
  if (s.drive_light != label) {
    s.drive_light = label;
    s.hud_model.DirtyVariable("drive_light");
  }
}

void Ui::set_movie_badge(const std::string& text, bool recording, bool wide) {
  auto& s = *impl_;
  if (s.movie_badge != text || s.movie_recording != recording || s.movie_badge_wide != wide) {
    s.movie_badge = text;
    s.movie_recording = recording;
    s.movie_badge_wide = wide;
    s.hud_model.DirtyVariable("movie_badge");
    s.hud_model.DirtyVariable("movie_recording");
    s.hud_model.DirtyVariable("movie_badge_wide");
  }
}

void Ui::search_launcher(const std::string& text) {
  auto& s = *impl_;
  if (s.firmware_open) {
    s.firmware_query = text;
    s.filter_firmware(-1);
    return;
  }
  s.query = text;
  s.searched();
}

void Ui::on_shelf(ShelfCallbacks callbacks) { impl_->shelf = std::move(callbacks); }

void Ui::open_shelf(bool games) { impl_->open_shelf(games); }

void Ui::show_shelf(std::vector<ShelfRow> rows, std::vector<std::string> folders) {
  auto& s = *impl_;
  s.shelf_rows.clear();
  for (auto& r : rows) {
    s.shelf_rows.push_back({std::move(r.title), std::move(r.machine), std::move(r.year), static_cast<int>(s.shelf_rows.size()), false});
  }
  s.shelf_folders.clear();
  for (auto& f : folders) {
    s.shelf_folders.push_back({std::move(f), static_cast<int>(s.shelf_folders.size()), false});
  }
  s.launcher_model.DirtyVariable("shelf_rows");
  s.launcher_model.DirtyVariable("shelf_folders");
}

void Ui::list_machines_by(MachineOrder order, std::function<void(MachineOrder)> changed) {
  impl_->order_changed = std::move(changed);
  impl_->sort_machines(order);
  if (!impl_->columns.empty()) {
    impl_->relist();
  }
}

void Ui::show_shelf_order(bool recent) {
  impl_->shelf_recent = recent;
  impl_->launcher_model.DirtyVariable("shelf_recent");
}

void Ui::show_continue(const std::string& title, const std::string& machine, std::function<void()> chosen) {
  impl_->continue_title = title;
  impl_->continue_machine = machine;
  impl_->continue_last = std::move(chosen);
  impl_->launcher_model.DirtyVariable("continue_title");
  impl_->launcher_model.DirtyVariable("continue_machine");
}

void Ui::show_shelf_note(const std::string& note) {
  impl_->shelf_note = note;
  impl_->launcher_model.DirtyVariable("shelf_note");
}

void Ui::show_game(const Game& game) {
  auto& s = *impl_;
  s.game_title = game.title;
  s.game_about = game.about;
  s.game_row = game.row;
  s.game_playable = game.playable;
  s.game_machines.clear();
  if (game.machines.size() > 1) {
    for (const auto& m : game.machines) {
      const auto i = static_cast<int>(s.game_machines.size());
      s.game_machines.push_back({m, i, i == game.machine});
    }
  }
  for (std::size_t i = 0; i < s.shelf_rows.size(); ++i) {
    s.shelf_rows[i].selected = static_cast<int>(i) == game.row;
  }
  for (const auto* name : {"game_title", "game_about", "game_machines", "game_playable", "shelf_rows"}) {
    s.launcher_model.DirtyVariable(name);
  }
}

void Ui::on_select_machine(std::function<void(const std::string& core, const std::string& model)> f) {
  impl_->select_machine = std::move(f);
}

void Ui::show_machine(const Machine& m) {
  auto& s = *impl_;
  const bool moved = s.machine != m.core;
  s.machine = m.core;
  s.model = m.model;
  s.machine_name = m.name;
  s.machine_made = m.made;
  s.machine_about = m.about;
  s.machine_parts = m.parts;
  s.machine_photo = rml_image_path(model_picture(s.ui_dir, m.core, m.model));
  s.models.clear();
  for (const auto& choice : m.models) {
    s.models.push_back({choice.value, choice.label, choice.value == m.model});
  }
  for (const auto* name : {"machine_name", "machine_made", "machine_about", "machine_parts", "machine_photo", "models"}) {
    s.launcher_model.DirtyVariable(name);
  }
  if (moved || s.columns.empty()) {
    s.relist();
    s.scroll_to_machine = true;
  }
}

void Ui::show_machine_screen(const std::filesystem::path& picture, const std::string& note) {
  auto& s = *impl_;
  s.machine_screen = rml_image_path(picture);
  s.screen_note = note;
  if (!s.machine_screen.empty()) {
    Rml::ReleaseTexture(s.machine_screen);  // the file may be a newer picture
  }
  s.launcher_model.DirtyVariable("machine_screen");
  s.launcher_model.DirtyVariable("screen_note");
}

void Ui::show_firmware_check(int files, int total) {
  auto& s = *impl_;
  const Rml::String text = total == 0 ? "Looking for ROM files…"
                                      : "Checking ROM files: " + std::to_string(files) + " of " + std::to_string(total);
  if (text == s.firmware_check) {
    return;
  }
  s.firmware_check = text;
  s.firmware_check_width = std::to_string(total == 0 ? 0 : files * 100 / total) + "%";
  s.launcher_model.DirtyVariable("firmware_check");
  s.launcher_model.DirtyVariable("firmware_check_width");
}

void Ui::show_firmware(std::vector<FirmwareSystem> systems, bool all) {
  auto& s = *impl_;
  if (s.firmware_all != all) {
    s.firmware_all = all;
    s.firmware_query.clear();
    s.missing_only = false;
    s.firmware_index = -1;
    s.launcher_model.DirtyVariable("firmware_all");
  }
  s.firmware_check.clear();
  s.launcher_model.DirtyVariable("firmware_check");
  std::sort(systems.begin(), systems.end(), [](const FirmwareSystem& left, const FirmwareSystem& right) {
    return lower(left.system) < lower(right.system);
  });
  s.systems = std::move(systems);
  if (!s.firmware_open) {
    s.firmware_message.clear();
    s.launcher_model.DirtyVariable("firmware_message");
    s.firmware_query.clear();
    s.missing_only = false;
    s.firmware_index = -1;
  }
  s.firmware_open = true;
  s.filter_firmware(s.firmware_index);
  s.launcher_model.DirtyVariable("firmware_open");
}

void Ui::show_missing_firmware() {
  impl_->missing_only = true;
  impl_->filter_firmware(-1);
}

void Ui::scroll_firmware_to_end() {
  auto& s = *impl_;
  if (s.firmware_links.empty()) {
    return;
  }
  s.filter_firmware(s.firmware_links.back().index);
  s.context->Update();
  for (const auto* id : {"fw-machines", "fw-roms"}) {
    if (auto* list = s.launcher->GetElementById(id)) {
      list->SetScrollTop(list->GetScrollHeight());
    }
  }
}

void Ui::hide_firmware() {
  auto& s = *impl_;
  if (s.firmware_open) {
    s.leave_firmware();
  }
}

bool Ui::firmware_open() const { return impl_->firmware_open; }

void Ui::set_menu_key(const std::string& key) {
  auto& s = *impl_;
  s.menu_key = key;
  s.hud_model.DirtyVariable("menu_key");
}

// While running, the mouse moving brings the menu bar down for a few seconds.
// Each open screen hangs from its bar item: left-aligned under it, kept inside the window, and no
// taller than the room below the bar.
void Ui::place_dropdowns() {
  auto& s = *impl_;
  const auto size = s.context->GetDimensions();
  const float dp = s.context->GetDensityIndependentPixelRatio();
  const float top = 44.0f * dp;
  const float margin = 10.0f * dp;
  const struct {
    Rml::ElementDocument* doc;
    const char* fallback;  // when opened without the bar (a hotkey)
    float height_dp;       // a fixed height, or 0 to size to the content
  } screens[] = {{s.settings->document(), "settings", 720.0f}, {s.states->document(), "states", 0.0f},
                 {s.media->document(), "media", 0.0f}};
  for (const auto& screen : screens) {
    if (screen.doc == nullptr || !screen.doc->IsVisible()) {
      continue;
    }
    Rml::Element* sheet = screen.doc->GetElementById("sheet");
    if (sheet == nullptr) {
      continue;
    }
    const Rml::String id = "mb-" + (s.anchor.empty() ? Rml::String(screen.fallback) : s.anchor);
    Rml::Element* item = s.menubar->GetElementById(id);
    const float width = sheet->GetOffsetWidth();
    float left = item != nullptr ? item->GetAbsoluteLeft() : margin;
    left = std::max(margin, std::min(left, static_cast<float>(size.x) - width - margin));
    sheet->SetProperty("left", Rml::CreateString("%.1fpx", left));
    const float room = static_cast<float>(size.y) - top - margin;
    if (screen.height_dp > 0) {
      sheet->SetProperty("height", Rml::CreateString("%.1fpx", std::min(screen.height_dp * dp, room)));
    } else {
      sheet->SetProperty("max-height", Rml::CreateString("%.1fpx", room));
    }
  }
}

void Ui::reveal_menu_button() {
  auto& s = *impl_;
  s.menu_button_until = SDL_GetTicks() + kMenuButtonMilliseconds;
  if (!s.paused && !s.menubar->IsVisible() && !s.launcher->IsVisible()) {
    s.bar_peek = true;
    s.menubar->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
  }
}

void Ui::set_input_display(const std::string& text) {
  auto& s = *impl_;
  if (s.input_text != text) {
    s.input_text = text;
    s.hud_model.DirtyVariable("input_text");
  }
}

void Ui::show_toast() {
  auto& s = *impl_;
  s.toast_visible = true;
  s.toast_until = SDL_GetTicks() + kToastMilliseconds;
  s.hud_model.DirtyVariable("toast_visible");
}

void Ui::notify(const std::string& text) {
  auto& s = *impl_;
  if (s.firmware_open && s.launcher->IsVisible()) {
    s.firmware_message = text;
    s.firmware_message_until = SDL_GetTicks() + kNoticeMilliseconds;
    s.launcher_model.DirtyVariable("firmware_message");
    return;
  }
  s.notice = text;
  s.notice_visible = true;
  s.notice_until = SDL_GetTicks() + kNoticeMilliseconds;
  s.hud_model.DirtyVariable("notice");
  s.hud_model.DirtyVariable("notice_visible");
}

void Ui::offer(const std::string& text, const std::string& action, std::function<void()> accept) {
  auto& s = *impl_;
  s.offer = text;
  s.offer_action = action;
  s.offer_accept = std::move(accept);
  s.hud_model.DirtyVariable("offer");
  s.hud_model.DirtyVariable("offer_action");
}

void Ui::clear_offer() {
  auto& s = *impl_;
  s.offer.clear();
  s.offer_accept = nullptr;
  s.hud_model.DirtyVariable("offer");
}

void Ui::set_info(const std::string& text) {
  auto& s = *impl_;
  if (s.info != text) {
    s.info = text;
    s.hud_model.DirtyVariable("info");
  }
}

void Ui::set_status(const std::string& text) {
  auto& s = *impl_;
  if (s.status != text) {
    s.status = text;
    s.hud_model.DirtyVariable("status");
  }
}

void Ui::show(Screen screen) {
  auto& s = *impl_;
  switch (screen) {
  case Screen::Launcher:
    s.settings->close();
    s.states->close();
    s.media->close();
    s.overlay->Hide();
    s.menubar->Hide();
    s.bar_peek = false;
    s.launcher->Show();
    s.hud->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
    s.hud->PullToFront();
    break;
  case Screen::Running:
    s.settings->close();
    s.states->close();
    s.media->close();
    s.launcher->Hide();
    s.overlay->Hide();
    s.menubar->Hide();
    s.bar_peek = false;
    s.paused = false;
    s.anchor.clear();
    s.overlay_model.DirtyVariable("paused");
    s.overlay_model.DirtyVariable("anchor");
    s.hud->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
    s.hud->PullToFront();
    break;
  case Screen::Paused:
    s.settings->close();
    s.states->close();
    s.media->close();
    s.menu_button_visible = false;
    s.hud_model.DirtyVariable("menu_button_visible");
    s.toast_visible = false;
    s.hud_model.DirtyVariable("toast_visible");
    s.dropdown.clear();
    s.overlay_model.DirtyVariable("dropdown");
    s.bar_peek = false;
    s.paused = true;
    s.anchor.clear();
    s.overlay_model.DirtyVariable("paused");
    s.overlay_model.DirtyVariable("anchor");
    // Not modal: the bar, in its own document, must take clicks over every screen it opens.
    s.overlay->Show(Rml::ModalFlag::None);
    s.menubar->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
    s.menubar->PullToFront();
    break;
  }
}

} // namespace vitrine::frontend
