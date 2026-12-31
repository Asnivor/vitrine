// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/video/film_look.h"

#include <array>
#include <cstdint>

namespace vitrine::host {

const emu::SettingsSchema& film_schema() {
  static const emu::SettingsSchema schema = [] {
    const FilmLook d;
    emu::SettingsSchema s;
    s.add_bool("filmed", "Film it", "Off: the machine's own picture, pixel for pixel, as a video dump writes it.",
               d.filmed);
    s.add_int("width", "Width", "The video's width.", d.width, 160, 7680);
    s.add_int("height", "Height", "The video's height.", d.height, 120, 7680);
    s.add_enum("monitor", "Monitor", "What is drawn round the picture.", d.monitor,
               {{"machine", "The machine's own"}, {"none", "None"}});
    s.add_enum("fit", "Monitor fit", "How much of the monitor is in the frame.", d.fit,
               {{"picture", "Picture first"}, {"chin", "Picture and chin"}, {"case", "Whole case"}});
    s.add_enum("style", "Picture style", "How the picture itself is drawn.", d.style,
               {{"sharp", "Sharp"}, {"rounded", "Rounded corners"}, {"crt", "CRT"}});
    s.add_bool("tube_mask", "Phosphor mask", "The tube's own pattern of dots or stripes, in the CRT style.",
               d.tube_mask);
    s.add_bool("integer_scaling", "Whole-number scaling",
               "Every pixel the same size, with wider borders where that leaves room.", d.integer_scaling);
    s.add_bool("crop", "Crop the borders",
               "Without a monitor: leaves out the machine's borders, where its own Borders setting is on Crop, but "
               "nothing that it displays. Off: everything the machine sends. On a monitor the picture is cropped as "
               "in the window.",
               d.crop);
    return s;
  }();
  return schema;
}

FilmLook film_look(const emu::SettingsValues& v) {
  FilmLook look;
  look.filmed = v.get_bool("filmed");
  // even: 4:2:0 video needs it
  look.width = static_cast<int>(v.get_int("width")) & ~1;
  look.height = static_cast<int>(v.get_int("height")) & ~1;
  look.monitor = v.get_string("monitor");
  look.fit = v.get_string("fit");
  look.style = v.get_string("style");
  look.tube_mask = v.get_bool("tube_mask");
  look.integer_scaling = v.get_bool("integer_scaling");
  look.crop = v.get_bool("crop");
  return look;
}

emu::SettingsValues film_values(const FilmLook& look) {
  emu::SettingsValues v(film_schema());
  v.set("filmed", look.filmed);
  v.set("width", std::int64_t{look.width});
  v.set("height", std::int64_t{look.height});
  v.set("monitor", look.monitor);
  v.set("fit", look.fit);
  v.set("style", look.style);
  v.set("tube_mask", look.tube_mask);
  v.set("integer_scaling", look.integer_scaling);
  v.set("crop", look.crop);
  return v;
}

std::span<const FilmPreset> film_presets() {
  static const std::array<FilmPreset, 6> presets{{
      {"clean", "Clean pixels", "The machine's own picture at its own size, for an archive copy", {.filmed = false}},
      {"monitor", "On its monitor", "1080p, the picture filling the frame inside the machine's monitor", {}},
      {"monitor4k", "On its monitor, 4K", "2160p, where the phosphor mask shows best", {.width = 3840, .height = 2160}},
      {"case", "The whole monitor", "1080p, with all of the monitor in the frame", {.fit = "case"}},
      {"sharp4k",
       "Large and sharp, 4K",
       "2160p clean pixels, for a video site",
       {.width = 3840, .height = 2160, .monitor = "none", .style = "sharp"}},
      {"vertical",
       "Vertical, for phones",
       "1080 x 1920, with all of the monitor in the frame",
       {.width = 1080, .height = 1920, .fit = "case"}},
  }};
  return presets;
}

const FilmPreset* find_film_preset(std::string_view id) {
  for (const auto& p : film_presets()) {
    if (p.id == id) {
      return &p;
    }
  }
  return nullptr;
}

} // namespace vitrine::host
