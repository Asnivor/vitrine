// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/look/disk_map.h"
#include "media/preview/picture.h"

namespace vitrine::media {

// A side of a disk drawn round, as it is: the outermost track first, each track's start at the top and on clockwise,
// its sectors in colour and its surface in the shade of the bits recorded there, where the image has them. The second
// side is drawn the way its head sees it too. `track` and `sector`: the picked one, by its place in the map; -1: none.
[[nodiscard]] Picture disk_picture(const DiskMap& map, int side, int size, int track = -1, int sector = -1);

struct DiskPlace {
  int track = -1, sector = -1; // by their places in the map; -1: none there
};
// What is at a place on that picture, from 0 to 1 across and down. Between two sectors it is the one before.
[[nodiscard]] DiskPlace disk_place(const DiskMap& map, int side, double x, double y);

} // namespace vitrine::media
