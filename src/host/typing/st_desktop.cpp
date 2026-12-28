// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/typing/st_desktop.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdlib>
#include <format>
#include <optional>
#include <vector>

namespace vitrine::host {
namespace {

using Files = std::vector<media::FileEntry>;

std::string upper(std::string_view text) {
  std::string out(text);
  std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
  return out;
}

std::string_view extension(std::string_view name) {
  const auto dot = name.rfind('.');
  return dot == std::string_view::npos ? std::string_view{} : name.substr(dot + 1);
}

bool is_program(const media::FileEntry& file) {
  const auto kind = extension(file.name);
  return !file.folder && (kind == "PRG" || kind == "TOS" || kind == "APP");
}

// Pixels, as each desktop lays out a window's icons: measured on the screen.
struct Layout {
  int width = 320, height = 200;
  int cell = 8;                            // a character's height; its width is always 8
  int icon_x = 36, icon_y = 40;            // the middle of the first icon, from the window's corner
  int pitch_x = 72, pitch_y = 44;          // from one to the next
  int line_x = 40, line_y = 26, line = 10; // the same for a window of text
  int open_x = 297, open_y = 61;           // the full box of the window that a disk opens without a DESKTOP.INF
  int speed = 20;                          // the steps the mouse makes in a frame
  [[nodiscard]] int menu() const { return cell + 3; }
  [[nodiscard]] int columns() const { return (width - 16) / pitch_x; }
};

Layout layout(const StDesk& desk, bool medium) {
  Layout l;
  if (desk.desktop == StDesktop::Tos1) {
    l.open_x = 289, l.open_y = 29;
  } else if (desk.desktop == StDesktop::Tos2) {
    l.icon_x = 41, l.pitch_x = 76;
  } else if (desk.desktop == StDesktop::EmuTos) {
    l.icon_x = 41, l.pitch_x = 76, l.pitch_y = 42;
    l.open_x = 314, l.open_y = 54;
  }
  if (medium) {
    l.width = 640;
  }
  if (desk.mono) {
    l.width = 640, l.height = 400, l.cell = 16;
    l.icon_x = 45, l.icon_y = 56, l.pitch_x = 80;
    l.line_x = 60, l.line_y = 46, l.line = 18;
    l.speed = 13;
    l.open_x = 599, l.open_y = 122;
    if (desk.desktop == StDesktop::Tos1) {
      l.open_x = 561, l.open_y = 58;
    } else if (desk.desktop == StDesktop::Tos2) {
      l.pitch_y = 48;
    } else if (desk.desktop == StDesktop::EmuTos) {
      l.open_x = 311, l.open_y = 106;
    }
  }
  return l;
}

// The mouse, moved from place to place: from the top left corner, where it can't go past.
class Pointer {
public:
  Pointer(const Layout& l, std::string wait) : speed_(l.speed), script_(std::move(wait)) {
    move("X", -(l.width + 2 * speed_));
    move("Y", -(l.height + 2 * speed_));
    script_ += "~5";
  }
  void click(int x, int y, bool twice, int wait) {
    move("Y", y - y_); // down first: the menus open as the pointer crosses them
    move("X", x - x_);
    x_ = x;
    y_ = y;
    script_ += twice ? "~6{Mouse Left*2}~1{Mouse Left*2}" : "~6{Mouse Left*2}";
    script_ += std::format("~{}", wait);
  }
  [[nodiscard]] std::string script() const { return script_; }

private:
  void move(std::string_view axis, int distance) {
    const int step = distance < 0 ? -speed_ : speed_;
    if (const int frames = distance / step; frames > 0) {
      script_ += std::format("{{Mouse {}={}*{}}}", axis, step, frames);
    }
    if (const int rest = distance % speed_; rest != 0) {
      script_ += std::format("{{Mouse {}={}}}", axis, rest);
    }
  }

  int speed_ = 20;
  int x_ = 0;
  int y_ = 0;
  std::string script_;
};

struct Window {
  int first_column = 0, first_row = 0;     // scrolled to
  int x = 0, y = 0, width = 0, height = 0; // pixels
  std::string mask;                        // "*.PRG"
};

// What a DESKTOP.INF says: "#E 98 11", the view and the screen's mode, and "#W 00 00 04 03 20 11 08 A:\*.*@" for each
// window, its scroll bars' places and then its own in characters.
struct Saved {
  bool text = false;
  int sort = 0;
  bool medium = false;
  bool automatic = false; // a program that it starts itself
  std::vector<Window> windows;
  std::optional<Window> next;          // where the first window to be opened goes
  int drive_column = 0, drive_row = 0; // drive A's icon: "#M 00 01 00 FF A FLOPPY DISK@ @"
};

Saved read_saved(std::string_view text, int cell) {
  Saved saved;
  const auto hex = [](std::string_view line, int index) {
    int value = 0;
    const std::size_t at = 3 + static_cast<std::size_t>(index) * 3;
    if (at + 2 <= line.size()) {
      std::from_chars(line.data() + at, line.data() + at + 2, value, 16);
    }
    return value;
  };
  while (!text.empty()) {
    const auto end = text.find_first_of("\r\n");
    const auto line = text.substr(0, end);
    text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
    if (line.starts_with("#E")) {
      const int view = hex(line, 0);
      saved.text = (view & 0x80) != 0;
      saved.sort = (view >> 5) & 3;
      saved.medium = (hex(line, 1) & 15) == 2;
    } else if (line.starts_with("#Z")) {
      saved.automatic = true;
    } else if (line.starts_with("#M") && line.size() > 15 && line[15] == 'A') {
      saved.drive_column = hex(line, 0);
      saved.drive_row = hex(line, 1);
    } else if (line.starts_with("#W")) {
      constexpr std::size_t kPath = 24;
      const auto path = line.size() > kPath ? line.substr(kPath, line.find('@', kPath) - kPath) : std::string_view{};
      Window window{hex(line, 0),
                    hex(line, 1),
                    hex(line, 2) * 8,
                    std::max(hex(line, 3) * cell, cell + 3),
                    hex(line, 4) * 8,
                    hex(line, 5) * cell,
                    {}};
      if (path.starts_with("A:\\") && path.find('\\', 3) == std::string_view::npos) { // the root's
        window.mask = upper(path.substr(3));
        saved.windows.push_back(window);
      } else if (path.empty() && !saved.next) {
        saved.next = window;
      }
    }
  }
  return saved;
}

// The files as the desktop shows them: folders first, by name, or the newest, the largest or by kind and then name.
Files shown(const Files& all, int sort, std::string_view mask) {
  Files files;
  for (const auto& file : all) {
    const bool hidden =
        file.attributes.find("hidden") != std::string::npos || file.attributes.find("system") != std::string::npos;
    const bool fits = mask.empty() || !mask.starts_with("*.") || mask == "*.*" || file.folder ||
                      extension(file.name) == mask.substr(2);
    if (!hidden && fits) {
      files.push_back(file);
    }
  }
  std::ranges::stable_sort(files, [sort](const media::FileEntry& a, const media::FileEntry& b) {
    if (a.folder != b.folder) {
      return a.folder;
    }
    if (sort == 1 && a.date != b.date) {
      return a.date > b.date;
    }
    if (sort == 2 && a.size != b.size) {
      return a.size > b.size;
    }
    if (sort == 3 && extension(a.name) != extension(b.name)) {
      return extension(a.name) < extension(b.name);
    }
    return a.name < b.name;
  });
  return files;
}

struct Place {
  int x = 0, y = 0;
};

// Where the file with this number is in a window, if enough of it shows to be clicked.
std::optional<Place> place(int index, const Window& window, const Layout& l, bool text) {
  constexpr int kScrollBar = 18;
  constexpr int kHalf = 12; // of an icon
  const int columns = text ? 1 : l.columns();
  const int column = index % columns - window.first_column;
  const int row = index / columns - window.first_row;
  const Place at{window.x + (text ? l.line_x : l.icon_x) + column * l.pitch_x,
                 window.y + (text ? l.line_y : l.icon_y) + row * (text ? l.line : l.pitch_y)};
  const int half = text ? l.line / 2 : kHalf;
  const bool seen = column >= 0 && row >= 0 && at.x + half < std::min(window.x + window.width, l.width) - kScrollBar &&
                    at.y + half < std::min(window.y + window.height, l.height) - l.cell - 4;
  return seen ? std::optional(at) : std::nullopt;
}

constexpr int kOpening = 400; // frames for a disk's folder to be read and shown
constexpr int kDrawing = 60;
constexpr int kScrolling = 30;

// Out of the window on top: made as large as the screen and scrolled down to the program or the folder.
void open_from_full(Pointer& pointer, const Layout& l, bool text, int index, int count, int first_row, int wait) {
  Window full{0, first_row, 0, l.menu(), l.width, l.height - l.menu(), {}};
  const int columns = text ? 1 : l.columns();
  const int rows = (count + columns - 1) / columns;
  const int step = text ? l.line : l.pitch_y;
  const int inside = full.height - 3 * l.cell - 12;
  full.first_row = std::clamp(first_row, 0, std::max(0, rows - inside / step));
  const int across = l.width - 6;
  auto at = place(index, full, l, text);
  for (int tries = 0; !at && tries < count; ++tries) {
    const bool down = index / columns > full.first_row;
    full.first_row += down ? 1 : -1;
    pointer.click(across, down ? l.height - 2 * l.cell + 1 : l.menu() + 3 * l.cell, false, kScrolling);
    at = place(index, full, l, text);
  }
  if (at) {
    pointer.click(at->x, at->y, true, wait);
  }
}

// What is opened: a program in the root, or a folder there and then the program in it, which the same window shows.
struct Wanted {
  std::string name; // in the root
  std::string inner;
  Files files; // the folder's

  // After the double click on `name`, in a window as large as the screen.
  void open_inner(Pointer& pointer, const Layout& l, bool text) const {
    if (const auto at = std::ranges::find(files, inner, &media::FileEntry::name); at != files.end()) {
      open_from_full(pointer, l, text, static_cast<int>(at - files.begin()), static_cast<int>(files.size()), 0, 0);
    }
  }
  [[nodiscard]] int wait() const { return inner.empty() ? 0 : kOpening; }
};

void click_full_box(Pointer& pointer, const Layout& l, const Window& window) {
  pointer.click(std::min(window.x + window.width, l.width) - 7, window.y + l.cell / 2 + 1, false, kDrawing);
}

} // namespace

std::string st_desktop_script(const media::FilingSystem& disk, std::string_view program, const StDesk& desk) {
  auto all = disk.list();
  const media::FileEntry* saved_file = nullptr;
  for (auto& file : all) {
    file.name = upper(file.name);
    if (file.folder && file.name == "AUTO" &&
        std::ranges::any_of(disk.list(&file), [](const auto& f) { return upper(extension(f.name)) == "PRG"; })) {
      return {}; // TOS runs that itself
    }
    if (file.name == "DESKTOP.INF" && (desk.desktop == StDesktop::Tos1 || desk.desktop == StDesktop::Tos14)) {
      saved_file = &file;
    } else if (file.name == (desk.desktop == StDesktop::Tos2 ? "NEWDESK.INF" : "EMUDESK.INF") &&
               desk.desktop >= StDesktop::Tos2) {
      return {}; // a desktop of its own, whose layout isn't known here
    }
  }
  Saved saved;
  if (saved_file != nullptr) {
    const auto bytes = disk.read(*saved_file).bytes;
    saved = read_saved({reinterpret_cast<const char*>(bytes.data()), bytes.size()}, desk.mono ? 16 : 8);
    if (saved.automatic && desk.desktop == StDesktop::Tos14) {
      return {};
    }
  }
  const auto l = layout(desk, saved.medium && !desk.mono);
  const std::string wait = desk.memory_test ? "~200{Key Space*5}~100{Key Space*5}~500" : "~800";
  Wanted wanted{upper(program), {}, {}};
  if (const auto slash = wanted.name.find('\\'); slash != std::string::npos) {
    wanted.inner = wanted.name.substr(slash + 1);
    wanted.name.resize(slash);
    const auto folder = std::ranges::find(all, wanted.name, &media::FileEntry::name);
    if (folder == all.end()) {
      return {};
    }
    auto files = disk.list(&*folder);
    for (auto& file : files) {
      file.name = upper(file.name);
    }
    wanted.files = shown(files, saved.sort, "");
  }
  const auto index_of = [&wanted](const Files& files) {
    const auto at = std::ranges::find(files, wanted.name, &media::FileEntry::name);
    return at == files.end() ? -1 : static_cast<int>(at - files.begin());
  };

  const Window* covered = nullptr;
  int covered_index = 0;
  int covered_count = 0;
  for (const auto& window : saved.windows) {
    const auto files = shown(all, saved.sort, window.mask);
    int index = index_of(files);
    if (wanted.name.empty()) { // several programs: the one that the window was made to show, if it shows no other
      int seen = 0;
      for (int i = 0; i < static_cast<int>(files.size()); ++i) {
        if (place(i, window, l, saved.text)) {
          ++seen;
          index = i;
        }
      }
      if (seen != 1 || !is_program(files[static_cast<std::size_t>(index)])) {
        continue;
      }
    }
    if (index < 0) {
      continue;
    }
    if (const auto at = place(index, window, l, saved.text)) {
      Pointer pointer(l, wait);
      if (saved.windows.size() > 1) {
        pointer.click(at->x, at->y, false, kDrawing); // to the top
      }
      pointer.click(at->x, at->y, true, wanted.wait());
      if (!wanted.inner.empty()) {
        click_full_box(pointer, l, window);
        wanted.open_inner(pointer, l, saved.text);
      }
      return pointer.script();
    }
    covered = &window;
    covered_index = index;
    covered_count = static_cast<int>(files.size());
  }
  if (wanted.name.empty()) {
    return {};
  }
  Pointer pointer(l, wait);
  if (covered != nullptr) {
    click_full_box(pointer, l, *covered);
    open_from_full(pointer, l, saved.text, covered_index, covered_count, covered->first_row, wanted.wait());
    wanted.open_inner(pointer, l, saved.text);
    return pointer.script();
  }
  if (!saved.windows.empty() || saved.medium) {
    return {};
  }
  const auto files = shown(all, saved.sort, "");
  const int index = index_of(files);
  if (index < 0) {
    return {};
  }
  constexpr int kIconColumn = 80;
  constexpr int kIconRow = 47;
  pointer.click(36 + saved.drive_column * kIconColumn, (desk.mono ? 34 : 28) + saved.drive_row * kIconRow, true,
                kOpening);
  if (saved.next) {
    click_full_box(pointer, l, *saved.next);
  } else {
    pointer.click(l.open_x, l.open_y, false, kDrawing);
  }
  open_from_full(pointer, l, saved.text, index, static_cast<int>(files.size()), 0, wanted.wait());
  wanted.open_inner(pointer, l, saved.text);
  return pointer.script();
}

} // namespace vitrine::host
