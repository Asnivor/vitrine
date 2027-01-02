// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"
#include "frontend/monitors.h"
#include "frontend/cassette.h"
#include "frontend/machine_order.h"
#include "frontend/media_screen.h"
#include "frontend/picture_viewer.h"
#include "frontend/cartridge_panel.h"
#include "frontend/disk_panel.h"
#include "window/about_window.h"
#include "window/media_tool.h"
#include "frontend/music_browser.h"
#include "frontend/now_playing.h"
#include "frontend/reshoot_tool.h"
#include "frontend/tape_disk_tool.h"
#include "frontend/tape_panel.h"
#include "frontend/timeline_strip.h"
#include "frontend/settings_screen.h"
#include "frontend/states_screen.h"

#include <SDL3/SDL.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace vitrine::frontend {

// The RmlUi shell (plan §9.1): the launcher, the in-game overlay and the HUD. Owns RmlUi and its
// SDL/SDL_GPU backends. It only presents and reports intent through Callbacks; it never touches
// the emulator itself.
class Ui {
public:
  struct Callbacks {
    // The start screen's Start: a machine, and the model of it chosen there (empty for one without models).
    std::function<void(const std::string& core_id, const std::string& model)> start_machine;
    std::function<void(bool all)> open_firmware;  // every machine's, or the selected one's
    std::function<void(const std::string& id, bool clear)> choose_firmware;
    std::function<void()> open_firmware_folder;
    std::function<void()> resume;
    std::function<void()> reset;        // the machine's reset button
    std::function<void()> power_cycle;  // off and on again
    std::function<void()> quit_to_launcher;
    std::function<void()> quit;
    std::function<void()> open_settings;
    std::function<void()> open_menu;
    std::function<void()> open_view;
    std::function<void()> open_speed;
    std::function<void(StatesScreen::Mode)> open_states;
    std::function<void()> open_media;
    std::function<void(bool from_power_on)> record_movie;
    std::function<void()> play_movie;
    std::function<void()> stop_movie;
    std::function<void()> mark_chapter;
    std::function<void()> record_video;
    std::function<void()> stop_video;  // (a VGM recording too)
    std::function<void()> record_vgm;
    std::function<void()> open_recording_settings;
    std::function<void()> get_ffmpeg;
    std::function<void()> toggle_debug;
    std::function<void()> open_box_art;   // the box art was clicked: show it big
    std::function<void()> viewer_closed;  // the picture viewer closed
    // A floating window ("tape", "disk", "keyboard", "art") was dragged to a place (fractions of the
    // free area), or sent back to the automatic stack (nullopt); or its close button was clicked.
    std::function<void(const std::string& id, std::optional<std::pair<float, float>> place)> window_moved;
    std::function<void(const std::string& id)> window_closed;
    std::function<void()> toggle_tape_panel;  // the datacorder in the HUD was clicked
    std::function<void()> toggle_disk_panel;  // the disk in the HUD was clicked
    SettingsScreen::Callbacks settings;
    StatesScreen::Callbacks states;
    MediaScreen::Callbacks media;
    TapePanel::Callbacks tape;
    DiskPanel::Callbacks disk;
    CartridgePanel::Callbacks cartridge;
    TapeDiskTool::Callbacks tape_disk;
    TimelineStrip::Callbacks timeline;
    ReshootTool::Callbacks reshoot;
    std::function<void()> open_reshoot;
    host::MediaDesk* media_desk;
    std::function<void()> open_media_tool;
    std::function<void()> toggle_timeline;
    std::function<void(const std::string& id)> set_key_priority;
    MusicBrowser::Callbacks music;
    NowPlaying::Callbacks now_playing;
  };

  Ui(SDL_Window* window, SDL_GPUDevice* device, const std::filesystem::path& ui_dir, Callbacks callbacks);
  ~Ui();
  Ui(const Ui&) = delete;
  Ui& operator=(const Ui&) = delete;

  // Feeds an SDL event to RmlUi.
  // False when a part of the interface took it (a click on a window, a button).
  bool process_event(SDL_Event& event);
  void update();
  // Draws the UI over whatever is already in `target`.
  void render(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* target, std::uint32_t width, std::uint32_t height);

  enum class Screen { Launcher, Running, Paused };
  void show(Screen screen);
  // Shown in the HUD toast and the overlay header.
  void set_running_core(const std::string& system, const std::string& name);
  // The start screen's right-hand side: the machine selected in its list.
  struct ModelChoice {
    std::string value;
    std::string label;
  };
  struct Machine {
    std::string core;
    std::string name;
    std::string made;   // "Sinclair, 1982"
    std::string about;
    std::string parts;  // the model's processor, chips, memory and media
    std::vector<ModelChoice> models;
    std::string model;  // the one chosen
  };
  void show_machine(const Machine& machine);
  // What is on that machine's screen: a picture, a note, or both.
  void show_machine_screen(const std::filesystem::path& picture, const std::string& note);
  // Called as a machine is selected in the list (`model` empty: the one last used) or a model of it is.
  void on_select_machine(std::function<void(const std::string& core, const std::string& model)> f);
  // The start screen's other list: the game shelf (docs/game-shelf.md).
  struct ShelfRow {
    std::string title;
    std::string machine;  // "ZX Spectrum", with a "?" while that is a guess
    std::string year;
  };
  struct Game {
    std::string title;  // empty: none selected
    std::string about;  // "Firebird, 1985  ·  2 disks or sides"
    std::vector<std::string> machines;  // that it may be for
    int machine = 0;                    // the one it starts on
    int row = -1;
    bool playable = false;
  };
  struct ShelfCallbacks {
    std::function<void(const std::string&)> search;
    std::function<void(int row)> select;
    std::function<void(int machine)> pick_machine;
    std::function<void(bool recent)> order;
    std::function<void()> play;
    std::function<void()> add_folder;
    std::function<void(int folder)> remove_folder;
    std::function<void()> scan;
    std::function<void(bool games)> show;  // the list was changed to the games, or back to the machines
  };
  void on_shelf(ShelfCallbacks callbacks);
  void show_shelf(std::vector<ShelfRow> rows, std::vector<std::string> folders);
  void show_shelf_order(bool recent);
  // The order of the machines' list, and what to call when the user chooses another.
  void list_machines_by(MachineOrder order, std::function<void(MachineOrder)> changed);
  void show_shelf_note(const std::string& note);
  // The card of what was played last, and what a click on it does; an empty title hides it.
  void show_continue(const std::string& title, const std::string& machine, std::function<void()> chosen);
  void show_game(const Game& game);
  void open_shelf(bool games);
  // The launcher's search box set to `text`, as if typed (a dev option, for screenshots).
  void search_launcher(const std::string& text);
  // The launcher's firmware page.
  // One dump a ROM accepts (emu::KnownDump), as shown under it.
  struct FirmwareDump {
    std::string sha1;
    std::string crc32; // empty if not known, as the next two
    std::string md5;
    std::string sha256;
    std::string size;    // "16K", or bytes when not a whole number of K
    std::string label;
    std::string status;    // Ideal / Acceptable / Bad / Unknown
    bool matched = false;  // the dump the installed file is
  };
  struct FirmwareRow {
    std::string heading; // over it, where something else than ROMs begins
    std::string id;
    std::string description;
    std::string detail;
    std::string status;
    std::string state;  // ok / warn / missing / optional
    bool overridden = false;
    std::vector<FirmwareDump> dumps;  // the accepted dumps, best first as declared
  };
  struct FirmwareSystem {
    std::string maker;
    std::string system;
    std::vector<FirmwareRow> rows;
  };
  // `all`: every machine's, with their list down the side; else the one machine given.
  void show_firmware(std::vector<FirmwareSystem> systems, bool all);
  // The same page while the files are still being read: how many of how many (0: not known yet).
  void show_firmware_check(int files, int total);
  void show_missing_firmware();   // its Missing required tab
  void scroll_firmware_to_end();  // dev capture after layout
  void hide_firmware();
  [[nodiscard]] bool firmware_open() const;
  // Briefly shows the "<core> · F12 menu" hint.
  void show_toast();
  // The key shown in that hint.
  void set_menu_key(const std::string& key);
  // Fades in the clickable menu button for a few seconds (on mouse movement).
  void reveal_menu_button();
  [[nodiscard]] SettingsScreen& settings();
  [[nodiscard]] StatesScreen& states();
  [[nodiscard]] MediaScreen& media();
  [[nodiscard]] PictureViewer& viewer();
  [[nodiscard]] TapePanel& tape_panel();
  [[nodiscard]] TimelineStrip& timeline_strip();
  [[nodiscard]] DiskPanel& disk_panel();
  [[nodiscard]] CartridgePanel& cartridge_panel();
  [[nodiscard]] TapeDiskTool& tape_disk_tool();
  [[nodiscard]] ReshootTool& reshoot_tool();
  [[nodiscard]] MediaTool& media_tool();
  [[nodiscard]] AboutWindow& about();
  [[nodiscard]] MusicBrowser& music_browser();
  [[nodiscard]] NowPlaying& now_playing();
  // Movie items in the pause menu, and the REC / PLAY badge in the HUD (empty text hides it).
  void set_movie_active(bool active);
  // wide: a sentence rather than a counter
  void set_movie_badge(const std::string& text, bool recording, bool wide = false);
  // The video-recording items in the pause menu.
  void set_video_active(bool active);
  // Who gets a key that Vitrine and the machine share, in the menu bar.
  void set_key_priority(const std::string& id, const std::string& label);
  // Whether to offer a download of ffmpeg in the Video menu.
  void set_ffmpeg_missing(bool missing);
  // True while a screen over the pause menu (settings, states) is open.
  [[nodiscard]] bool sub_screen_open() const;

  // A short message that fades out after a few seconds (replaces any current one).
  void notify(const std::string& text);
  // A question in the HUD with one action and "Not now", kept until answered (or replaced by another offer).
  void offer(const std::string& text, const std::string& action, std::function<void()> accept);
  void clear_offer();
  // The optional readout in the corner (FPS, frame counter). Empty hides it.
  void set_info(const std::string& text);
  // The datacorder: a cassette whose reels show the tape's progress, labelled with the tape's name.
  // Empty hides it.
  // `scan`: a photo of the actual cassette (empty for none): shown as the cassette's face, the reels
  // turning over its hub holes.
  void set_cassette(const std::optional<Cassette>& cassette, const std::string& label, bool playing,
                    const std::filesystem::path& scan = {});
  // The disk in the drive: a scan of the actual disk (empty hides it) whose width is `aspect` times
  // its height, its light lit while `busy`.
  void set_disk(const std::filesystem::path& scan, float aspect, bool busy);
  // The lettering on the TV or monitor drawn around the picture (Presenter's bezel), in window pixels.
  void set_bezel_text(const std::vector<BezelText>& text);
  // The box art beside the game shelf's selected game (empty hides it).
  void show_game_art(const std::filesystem::path& image);
  // Box art over the on-screen keyboard (empty hides it).
  void set_box_art(const std::filesystem::path& image);
  // Where the box art goes: "keyboard" (over the keys), "floating" (a window of its own) or "off".
  void set_box_art_placement(const std::string& where);
  // The floating windows (window_layout.h): which float, and where the user left each (fractions of
  // the free area; nullopt: stacked automatically). The strips docked panels take at the window's
  // sides, which floating windows keep out of.
  void set_floating(const std::string& id, bool floating, std::optional<std::pair<float, float>> place);
  void set_dock_strips(float left_px, float right_px);
  // The on-screen keyboard: the machine's keys (empty hides it), which are down, and what a click
  // on a key does (its control name).
  void set_keyboard(const std::vector<emu::KeyboardRow>& rows, const emu::KeyboardStyle& style = {});
  void set_keyboard_down(const std::function<bool(const std::string& control)>& down);
  void set_keyboard_lit(const std::function<bool(const std::string& control)>& lit);
  void on_keyboard_click(std::function<void(const std::string& control)> click);
  // The running core's own menu, opened from the system's name at the left of the menu bar: what
  // only this system has (its RZX recordings, say). No items: no menu. A click gives the item's id.
  struct CoreMenuItem {
    std::string id;     // empty: a separator
    std::string label;
  };
  void set_core_menu(const std::string& title, const std::vector<CoreMenuItem>& items);
  void on_core_menu(std::function<void(const std::string& id)> click);
  // The on-screen keyboard's zoom buttons: -1 or +1 a step; and the zoom shown between them (percent).
  void on_keyboard_zoom(std::function<void(int step)> zoom);
  void set_keyboard_zoom(int percent);
  // Opens a menu bar dropdown ("machine", "states", "movie", "video", "core"), as a click on it would.
  void open_dropdown(const std::string& name);
  // Drags a floating window ("tape", "disk", "keyboard", "art") by its bar, as a mouse would: a dev
  // option's test of dragging, fed to the UI's own input, never the system's. False if it isn't there.
  bool simulate_drag(const std::string& id, float dx, float dy);
  // Presses Tab so often, in the same way: what has the focus then, for screenshots of its mark.
  void simulate_tab(int times);
  // A click on that on-screen key through RmlUi's own input (never the system's), for the --click-keys test.
  // Returns what the click landed on (empty: no such key).
  std::string simulate_key_click(const std::string& control);
  // Where it sits ("right", "left", "bottom", "floating") and how much it is scaled to fit there.
  // `offset_px`: how far in from its edge (beside a panel docked on the same side).
  void set_keyboard_placement(const std::string& side, float scale, float offset_px = 0);
  // The keyboard panel's width at scale 1 (dp), for the current layout.
  [[nodiscard]] float keyboard_width_dp() const;
  // The activity light ("Tape", "Disk"). Empty hides it.
  void set_drive_light(const std::string& label);
  // The input display: the controls currently pressed. Empty hides it.
  void set_input_display(const std::string& text);

  // A persistent status pill in the HUD ("Paused", "Fast forward"). Empty hides it.
  void set_status(const std::string& text);

private:
  void place_dropdowns();
  void place_windows();
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace vitrine::frontend
