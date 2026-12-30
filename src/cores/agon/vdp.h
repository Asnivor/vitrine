// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023-2025 the Agon VDP's authors, for the behaviour (MIT, licenses/MIT-agon-vdp.txt)
//
// Derived from: agon-vdp v2.16.0 video/ (vdu*.h, context/*.h, agon_screen.h, agon_ps2.h, buffers.h, sprites.h,
//               vdp_variables.h)

#pragma once

#include "cores/agon/vdp_audio.h"
#include "cores/agon/vdp_canvas.h"
#include "cores/agon/vdp_context.h"
#include "cores/agon/vdp_keyboard.h"
#include "cores/agon/vdp_teletext.h"
#include "cores/agon/vdp_variables.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <set>
#include <span>
#include <vector>

namespace vitrine::agon {

// The Agon's second processor, an ESP32 that is given over to the picture, the sound, the keyboard and the mouse. The
// main processor sees nothing of it but a serial line, over which it sends the BBC Micro's VDU codes and many more,
// and gets packets back. What runs on it is a program that is replaced often, so this does what that program does, at
// the level of its commands, instead of running it.
//
// A command from the line is carried out when all of it has come. A program in a buffer runs command by command
// between the others, so that one that never ends takes the processor's time and nothing else.
class Vdp {
public:
  static constexpr std::uint32_t kClock = 18'432'000; // the time here is counted in the main processor's cycles

  Vdp(); // as it is when the power comes on
  Vdp(const Vdp&) = delete;
  Vdp& operator=(const Vdp&) = delete;

  void run(std::uint32_t cycles);

  // The serial line
  [[nodiscard]] bool ready() const { return pending_.size() < need_ + kReceiveBuffer; } // its RTS
  void receive(std::uint8_t value) {
    pending_.push_back(value);
    waiting_since_ = now_;
  }
  [[nodiscard]] bool has_output() const { return sent_ < output_.size(); }
  [[nodiscard]] std::uint8_t take_output();
  [[nodiscard]] bool full_duplex() const { return full_duplex_; } // it heeds the main processor's RTS too

  // The picture as it was at the last vertical sync
  [[nodiscard]] std::span<const std::uint8_t> frame() const { return frame_; } // colours, 00RRGGBB
  [[nodiscard]] int frame_width() const { return frame_width_; }
  [[nodiscard]] int frame_height() const { return frame_height_; }
  [[nodiscard]] std::uint32_t frames() const { return frames_; } // how many there have been
  [[nodiscard]] std::uint32_t frame_cycles() const { return frame_cycles_; }
  [[nodiscard]] bool vsync() const { return since_sync_ < kSyncCycles; } // the wire to the main processor's port B

  Keyboard keyboard;
  void move_mouse(int dx, int dy, int wheel, std::uint8_t buttons); // left, right, middle
  AudioProcessor audio;

  [[nodiscard]] const Canvas& canvas() const { return canvas_; }

  void sync_state(emu::StateArchive& ar);

private:
  static constexpr std::size_t kReceiveBuffer = 192;
  static constexpr std::uint32_t kSyncCycles = 1200; // about two lines
  static constexpr std::uint32_t kMillisecond = kClock / 1000;
  static constexpr std::uint32_t kTimeout = 200 * kMillisecond;    // for the rest of a command
  static constexpr std::uint32_t kPeekTimeout = 10 * kMillisecond; // for what may follow one
  static constexpr std::uint32_t kCommandCycles = 40;              // a command's own time, about 2 microseconds
  static constexpr std::size_t kDeepest = 48;                      // programs that call one another
  static constexpr std::uint16_t kNone = 0xFFFF;
  static constexpr std::uint32_t kNowhere = 0xFFFFFFFF; // an offset that couldn't be read
  static constexpr std::uint16_t kFirstBitmap = 0xFA00;
  static constexpr std::size_t kMemory = 4U << 20; // what the program can reach of its slow memory

  enum Packet : std::uint8_t {
    PacketPoll,
    PacketKey,
    PacketCursor,
    PacketCharacter,
    PacketPixel,
    PacketAudio,
    PacketMode,
    PacketClock,
    PacketKeyState,
    PacketMouse,
    PacketEcho,
    PacketEchoEnd,
  };
  enum Callback : std::uint16_t {
    CallbackSync,
    CallbackMode,
    CallbackKey,
    CallbackMouse,
    CallbackPalette,
    CallbackPixel,
    CallbackSending = 0x100,
    CallbackSent = 0x180,
  };

  struct Output {
    bool line = true; // to the main processor, or else to the block, if there is one
    BlockPtr block;
  };
  struct Offset {
    std::uint32_t byte = 0;
    std::uint32_t block = 0;
  };
  // A buffer whose commands are being carried out
  struct Program {
    std::uint16_t id = kNone;
    Buffer blocks;
    Offset at;
    Output output; // the caller's
    Output original;
  };

  // vdp.cpp: the streams, the VDU codes and the system commands
  bool step();
  void run_live();
  void run_program();
  void command(std::uint8_t code);
  void system_command();
  void video_command();
  void set_mode(std::uint8_t number);
  bool change_mode(std::uint8_t number);
  void reset_contexts();
  void vertical_sync();
  void compose_frame();
  void handle_input();
  void send_events();
  void spend(std::uint32_t cycles) { busy_until_ += cycles; }
  void wait_for_sync();

  int read();
  int read16();
  int read24();
  int peek(bool wait);
  bool read_bytes(std::uint8_t* target, std::size_t count);
  [[nodiscard]] bool available();
  [[nodiscard]] std::uint16_t program_id() const { return programs_.empty() ? kNone : programs_.back().id; }

  void write(std::uint8_t value);
  void send(Packet code, std::span<const std::uint8_t> data);
  void send(Packet code, std::initializer_list<int> data);
  void queue_event(Packet code);
  void set_echo(bool on);
  void clear_echo();
  void flush_echo();
  void push_echo(std::uint8_t value) {
    if (echoing_) {
      echo_bytes_.push_back(value);
    }
  }
  void send_mode();
  void send_character(std::uint8_t character);
  void send_pixel();
  void read_pixel(int x, int y);
  void read_colour(std::uint8_t number);
  void set_colour_variables(Colour colour, int number, int x, int y);
  void tell_palette(std::uint8_t number, Colour colour);
  void reset_characters();
  void clock_command();
  void mouse_command();
  void context_command();
  void font_command();
  void udg(std::uint8_t character);

  // vdp_variables.cpp
  [[nodiscard]] bool has_variable(std::uint16_t number);
  [[nodiscard]] std::uint16_t variable(std::uint16_t number);
  void set_variable(std::uint16_t number, std::uint16_t value);
  void clear_variable(std::uint16_t number);
  [[nodiscard]] int context_variable(std::uint16_t number); // -1: none
  void set_context_variable(std::uint16_t number, std::uint16_t value);
  [[nodiscard]] int clock_part(std::uint16_t number) const;
  void set_clock(int year, int month, int day, int hour, int minute, int second);
  void set_keyboard_state(int delay, int rate, int leds);
  void set_mouse_enabled(bool on);
  bool set_mouse_rate(int rate);
  bool set_mouse_resolution(int resolution);
  bool set_mouse_scaling(int scaling);
  void set_mouse_variables(int dx, int dy);
  void clear_mouse_deltas();

  // vdp_text.cpp
  [[nodiscard]] Context& context() { return contexts_[context_id_].back(); }
  [[nodiscard]] const Font& font() {
    static const Font kPage{Teletext::kWidth, Teletext::kHeight, Teletext::kHeight};
    return context().font != nullptr ? *context().font : teletext_mode_ ? kPage : *system_font_;
  }
  [[nodiscard]] Point& cursor() { return context().text_active ? context().text_cursor : context().p1; }
  [[nodiscard]] Rect& view(View which);
  [[nodiscard]] Rect& active_view() { return view(View::Active); }
  [[nodiscard]] int spare_width();
  [[nodiscard]] int spare_height();
  [[nodiscard]] Point plain_cursor();
  [[nodiscard]] Point plain_view();
  [[nodiscard]] bool off_right() { return plain_cursor().x >= plain_view().x; }
  [[nodiscard]] bool off_left() { return plain_cursor().x < 0; }
  [[nodiscard]] bool off_top() { return plain_cursor().y < 0; }
  [[nodiscard]] bool off_bottom() { return plain_cursor().y >= plain_view().y; }
  [[nodiscard]] bool on_bottom_row();
  [[nodiscard]] int view_columns();
  [[nodiscard]] int view_rows();
  [[nodiscard]] Point cursor_cell();
  void cursor_start(Point& at, const Rect& in);
  void cursor_end();
  void cursor_top(Point& at, const Rect& in);
  void cursor_bottom();
  void cursor_home(Point& at, const Rect& in);
  void cursor_up(bool move_only = false);
  void cursor_down(bool move_only = false);
  void cursor_left();
  void cursor_right();
  void cursor_tab(int x, int y);
  void cursor_move(int x, int y);
  bool scroll_or_wrap();
  bool auto_newline();
  void keep_cursor_in(const Rect& in);
  void place_shape();
  void show_shape();
  void update_shape();
  void hide_cursor();
  void show_cursor();
  void flash_cursor();
  void enable_cursor(std::uint8_t how);
  void set_cursor_appearance(int appearance);
  void set_active_cursor(bool text);
  void reset_text_cursor();
  void set_paged(PagedMode mode);
  void count_page_rows();
  void check_paged();
  void set_pause(Pause pause);
  void wait_frames(std::uint8_t frames);
  bool set_text_view(Rect rect);
  bool set_text_view(int x1, int y1, int x2, int y2);
  bool set_graphics_view(Point from, Point to);
  void reset_views();
  void change_font(const FontPtr& font, std::uint8_t flags);
  void change_font(std::uint16_t id, std::uint8_t flags);
  void reset_context_fonts();
  void reset_fonts() { fonts_.clear(); }
  void clear_font(std::uint16_t id) { fonts_.erase(id); }
  [[nodiscard]] std::span<const std::uint8_t> glyph(const Font& font, std::uint8_t character) const;
  [[nodiscard]] std::uint8_t character_at(Point at);
  void print(std::uint8_t character);
  void print_buffer(std::uint16_t id);
  void backspace();
  void cls();
  void clg();
  void scroll(Rect region, int direction, int distance);
  FontPtr make_font(std::uint16_t id, int width, int height, int ascent, int flags);
  void reset_context();
  void reset_text_painting();
  [[nodiscard]] static Context copy_context(const Context& from);
  bool reset_context(std::uint8_t what);
  void activate_context();
  void select_context(std::uint8_t id);

  // vdp_plot.cpp
  [[nodiscard]] Point scale(int x, int y);
  [[nodiscard]] Point to_program(int x, int y);
  [[nodiscard]] Point to_screen(int x, int y);
  void set_origin(int x, int y);
  void shift_origin();
  void set_logical(bool on);
  void push_point(Point point);
  void push_program_point(int x, int y);
  [[nodiscard]] Rect graphics_rect();
  [[nodiscard]] Colour colour_number(std::uint8_t number) const {
    return palette_[number % static_cast<unsigned>(canvas_.colours())];
  }
  void set_text_colour(std::uint8_t colour);
  void set_graphics_colour(std::uint8_t mode, std::uint8_t colour);
  void set_palette(std::uint8_t number, Colour colour);
  void restore_palette();
  void update_colours(std::uint8_t number, Colour colour);
  [[nodiscard]] std::uint8_t number_of(Colour colour) const;
  void palette_command();
  bool plot(int x, int y, std::uint8_t code); // whether a path goes on
  void finish_path(std::uint8_t mode);
  void graphics_options(std::uint8_t mode);
  void graphics_fill(std::uint8_t mode);
  void copy_or_move(std::uint8_t mode);
  void draw_bitmap(int x, int y, bool from_below, bool force_set);
  void reset_painting();
  void reset_options();
  void reset_positions();
  void set_line_pattern(std::span<const std::uint8_t, 8> pattern);
  void set_line_pattern_length(std::uint8_t length);

  // vdp_sprites.cpp
  void sprite_command();
  [[nodiscard]] const Bitmap* bitmap(std::uint16_t id) const;
  void make_bitmap(std::uint16_t id, int format, int width, int height);
  void bitmap_from_screen(std::uint16_t id);
  void clear_bitmap(std::uint16_t id);
  void clear_sprite(std::uint8_t number);
  void refresh_sprites();
  void draw_sprites(std::span<std::uint8_t> target, std::span<const Sprite> sprites, bool hardware) const;
  void set_sprite_frame(std::uint16_t bitmap_id, bool replace);
  void activate_sprites(std::uint8_t count);
  void reset_sprites();
  void reset_bitmaps();
  void unmap_characters(std::uint16_t bitmap_id);
  [[nodiscard]] std::uint8_t bitmap_pixel(const Bitmap& bitmap, int x, int y) const; // as RGBA2222

  // The mouse pointer
  void show_pointer();
  void set_pointer(std::uint16_t number);
  void place_pointer(int x, int y);
  void forget_pointer(std::uint16_t number);
  void draw_pointer(std::span<std::uint8_t> target) const;

  // vdp_buffers.cpp
  void buffer_command();
  [[nodiscard]] Buffer* buffer(std::uint16_t id);
  [[nodiscard]] int resolve(int id) const; // 65535 is the program's own
  [[nodiscard]] Offset read_offset(bool advanced);
  std::vector<std::uint16_t> read_ids();
  [[nodiscard]] static std::span<std::uint8_t> bytes_at(const Buffer& buffer, Offset& offset, std::size_t count = 1);
  bool copy_bytes(std::uint16_t id, Offset& offset, std::uint8_t* target, std::size_t count);
  [[nodiscard]] static Offset seek(const Buffer& blocks, Offset at);
  [[nodiscard]] std::size_t count_memory() const;
  BlockPtr new_block(std::size_t size);
  BlockPtr join(const Buffer& buffer);
  Buffer split(const Block& block, std::size_t length);
  BlockPtr create_buffer(std::uint16_t id, std::size_t size);
  void set_buffer(std::uint16_t id, BlockPtr block);
  void clear_buffer(std::uint16_t id);
  void remove_users(std::uint16_t id);
  void call(std::uint16_t id, Offset at);
  void jump(std::uint16_t id, Offset at);
  void finish_program();
  void set_output(std::uint16_t id);
  void adjust(std::uint16_t id);
  bool condition();
  void split_into(std::uint16_t id, std::size_t length, std::vector<std::uint16_t> targets, bool count_up);
  void split_by(std::uint16_t id, std::size_t width, std::size_t chunks, std::vector<std::uint16_t> targets,
                bool count_up);
  void spread(std::uint16_t id, std::vector<std::uint16_t> targets, bool count_up);
  void reverse(std::uint16_t id);
  void copy(std::uint16_t id, const std::vector<std::uint16_t>& sources, bool share);
  void copy_joined(std::uint16_t id, const std::vector<std::uint16_t>& sources);
  void read_variable(std::uint16_t id);
  void compress(std::uint16_t id, std::uint16_t source);
  void decompress(std::uint16_t id, std::uint16_t source);
  void expand_bitmap(std::uint16_t id);
  void add_callback(std::uint16_t id, std::uint16_t type) { callbacks_[type].insert(id); }
  void remove_callback(std::uint16_t id, std::uint16_t type);
  void run_callbacks(std::uint16_t type);

  // vdp_matrix.cpp
  struct MatrixSize {
    std::uint8_t rows = 0;
    std::uint8_t columns = 0;
    [[nodiscard]] std::size_t count() const { return std::size_t{rows} * columns; }
    bool operator==(const MatrixSize&) const = default;
  };
  struct NumberFormat {
    bool fixed = false;
    bool half = false; // 16 bits
    int shift = 0;
    [[nodiscard]] std::size_t bytes() const { return half ? 2 : 4; }
  };
  [[nodiscard]] static NumberFormat number_format(std::uint8_t code);
  [[nodiscard]] static float to_float(std::uint32_t raw, NumberFormat format);
  [[nodiscard]] static std::uint32_t from_float(float value, NumberFormat format);
  bool read_floats(std::span<float> values, bool from_buffer, bool advanced, bool each_has_format);
  [[nodiscard]] MatrixSize matrix_size(std::uint16_t id) const;
  bool load_matrix(std::uint16_t id, std::span<float> matrix, MatrixSize size, bool part = true);
  void store_matrix(std::uint16_t id, std::span<const float> matrix, MatrixSize size);
  [[nodiscard]] bool transform_of(std::uint16_t id, Matrix& matrix, Matrix& inverse);
  void affine_transform(std::uint16_t id, bool three_dimensions);
  void matrix_command(std::uint16_t id);
  void transform_bitmap(std::uint16_t id);
  void transform_data(std::uint16_t id);

  // vdp_sound.cpp
  void audio_command();
  [[nodiscard]] int sample_command(int channel);
  [[nodiscard]] int volume_envelope(int channel, int type);
  [[nodiscard]] int frequency_envelope(int channel, int type);

  void sync_output(emu::StateArchive& ar, SharedState& shared, Output& output);

  Canvas canvas_;
  Teletext teletext_{canvas_};
  bool teletext_mode_ = false;
  std::array<std::uint8_t, 64> palette_{}; // the colour behind each number
  std::uint8_t mode_ = 0;
  bool legacy_modes_ = false;
  std::vector<std::uint8_t> frame_;
  int frame_width_ = 640;
  int frame_height_ = 480;

  // Time, all in cycles but for the frames
  std::uint64_t now_ = 0;
  std::uint64_t busy_until_ = 0;
  std::uint64_t waiting_since_ = 0; // for the rest of a command
  std::uint32_t frame_cycles_ = 307'505;
  std::uint32_t since_sync_ = kSyncCycles;
  std::uint32_t since_millisecond_ = 0;
  std::uint32_t milliseconds_ = 0;
  std::uint32_t frames_ = 0;
  std::uint32_t frame_counter_ = 0; // the one that programs can set
  bool wait_sync_ = false;
  bool swap_ = false;
  bool sync_due_ = false;  // that the program hasn't seen yet
  std::int64_t clock_ = 0; // seconds since 1970 when now_ was 0

  // The streams
  std::vector<std::uint8_t> pending_;
  std::size_t position_ = 0; // in pending_, while a command is read
  std::size_t need_ = 1;     // how much there must be before it's worth trying
  bool starved_ = false;     // a command ran out of bytes
  bool peeking_ = false;     // only for what may follow
  bool peek_expired_ = false;
  bool timed_out_ = false;
  bool path_open_ = false;
  std::vector<Program> programs_;
  int in_callbacks_ = 0;
  Output output_to_;
  Output output_original_;
  std::vector<std::uint8_t> output_;
  std::size_t sent_ = 0;
  bool full_duplex_ = false;
  bool initialised_ = false; // the main processor has been heard
  bool commands_on_ = true;
  bool control_keys_ = true;
  bool echo_ = false;
  bool echoing_ = false; // the command that is being read
  std::vector<std::uint8_t> echo_bytes_;
  std::vector<Packet> events_; // that wait to be sent

  std::map<std::uint8_t, std::vector<Context>> contexts_;
  std::uint8_t context_id_ = 0;
  std::map<std::uint16_t, std::uint16_t> variables_;
  std::map<std::uint16_t, Buffer> buffers_;
  std::size_t memory_used_ = 0; // at most: counted when it seems too much
  std::map<std::uint16_t, MatrixSize> matrices_;
  std::map<std::uint16_t, FontPtr> fonts_;
  std::map<std::uint16_t, Bitmap> bitmaps_;
  std::map<std::uint16_t, std::set<std::uint16_t>> callbacks_;
  FontPtr system_font_;

  std::array<Sprite, 256> sprites_;
  std::uint8_t sprite_ = 0;
  std::uint8_t active_sprites_ = 0;
  std::vector<Sprite> shown_sprites_; // as they were when the picture was last refreshed
  bool drawn_ = false;

  struct Pointer {
    std::uint16_t bitmap = 0;
    int hot_x = 0;
    int hot_y = 0;
  };
  std::map<std::uint16_t, Pointer> pointers_;
  std::uint16_t pointer_ = 0;
  bool pointer_visible_ = false;
  bool mouse_enabled_ = false;
  int mouse_x_ = 0;
  int mouse_y_ = 0;
  int mouse_dx_ = 0; // that the program hasn't taken yet
  int mouse_dy_ = 0;
  int mouse_wheel_ = 0;
  std::uint8_t mouse_buttons_ = 0;
  std::uint8_t mouse_buttons_told_ = 0;
  int mouse_wheel_told_ = 0;
  std::uint64_t mouse_told_at_ = 0;
  std::uint8_t key_code_ = 0; // of the last key that went down
  std::uint8_t mouse_rate_ = 60;
  std::uint8_t mouse_resolution_ = 2;
  std::uint8_t mouse_scaling_ = 1;
  std::uint16_t mouse_acceleration_ = 180;
  std::uint32_t wheel_acceleration_ = 60000;
};

} // namespace vitrine::agon
