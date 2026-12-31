// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023 Paul Scott Robson and the other authors of the Neo6502 firmware (MIT)
//
// Derived from: neo6502-firmware core/firmware/common/sources/interface/{dispatch,mos,pininterface,serialmanager,
//               memory}.cpp and core/firmware/common/config, v1.3.0

#include "cores/neo6502/board.h"

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <utility>

#include "common/least.h"

namespace vitrine::neo6502 {

namespace {

constexpr int kKernelAt = 0xFC00;
constexpr int kBasicAt = 0x0800;
constexpr std::array<int, 3> kVersion = {1, 3, 0};

constexpr std::uint8_t kInputPin = 1;
constexpr std::uint8_t kOutputPin = 2;
constexpr std::uint8_t kAnaloguePin = 3;

// USB at full speed gets some megabyte a second from a stick, after about a millisecond.
constexpr std::uint32_t kStickDelay = 1000;
constexpr std::uint32_t kStickSearch = 2'000'000; // how long the firmware looks for one
constexpr std::uint32_t kStickFound = 1'000'000;
constexpr std::uint32_t kSerialTimeOut = 5'000'000;

std::vector<std::string> words_of(std::string_view line) {
  constexpr std::size_t kMost = 4;
  std::vector<std::string> words;
  line.remove_prefix(std::min(line.find_first_not_of('*'), line.size()));
  while (words.size() < kMost) {
    line.remove_prefix(std::min(line.find_first_not_of(' '), line.size()));
    if (line.empty()) {
      break;
    }
    char end = ' ';
    if (line[0] == '\'' || line[0] == '"') {
      end = line[0];
      line.remove_prefix(1);
    }
    const std::size_t length = std::min(line.find(end), line.size());
    words.emplace_back(line.substr(0, length));
    line.remove_prefix(std::min(length + 1, line.size()));
  }
  return words;
}

} // namespace

Board::Board(std::vector<std::uint8_t> kernel, std::vector<std::uint8_t> basic)
    : kernel_(std::move(kernel)), basic_(std::move(basic)) {
  if (kernel_.size() != 0x10000 - kKernelAt || basic_.empty() || kBasicAt + basic_.size() > kControlPort) {
    throw std::runtime_error("The Neo6502's kernel is of 1024 bytes and its BASIC of less than 62K.");
  }
}

void Board::start() {
  memory_ = {};
  maths_.reset();
  input_.set_locale(0, 0);
  for (int key = 1; key <= 10; ++key) {
    static_cast<void>(input_.set_hot_key(key, ""));
  }
  files_.reset();
  listening_ = false;
  restart_ = false;
  wait_ = 0;
  reset();
}

void Board::load_basic() { std::ranges::copy(basic_, memory_.ram.begin() + kBasicAt); }

void Board::reset() {
  std::ranges::copy(kernel_, memory_.ram.begin() + kKernelAt);
  load_basic();
  memory_.write(kControlPort, 0);
  display_.reset();
  display_.write(0x83);
  for (int i = 0; i < 19; ++i) {
    display_.write(kDown);
  }
  display_.print("Morpheus Firmware: v1.3.0\r");
  input_.reset();
  sound_.reset();
  sound_.start_beep();
  display_.write(0x86);
  display_.print("USB Storage\r");
  if (files_.present()) {
    display_.print("USB Key found 0781 5567\r");
  }
  wait_ += files_.present() ? kStickFound : kStickSearch;
  display_.write(0x82);
  pins(1);
}

void Board::sync_state(emu::StateArchive& s) {
  s.section("board", 1, [&] {
    s.sync_array("ram", std::span(memory_.ram));
    s.sync_array("objects", std::span(memory_.objects));
    s.sync_array("picture", std::span(memory_.picture));
    display_.sync_state(s);
    input_.sync_state(s);
    sound_.sync_state(s);
    maths_.sync_state(s);
    editor_.sync_state(s);
    files_.sync_state(s);
    for (Pin& pin : pins_) {
      s.sync("direction", pin.direction);
      s.sync("high", pin.high);
      s.sync("taken", pin.taken);
    }
    s.sync("wait", wait_);
    s.sync("restart", restart_);
    s.sync("listening", listening_);
  });
}

std::string Board::text_at(int number, int most) const {
  const int at = word(number);
  const int length = least(static_cast<int>(memory_.read(at)), most, 0xFFFF - at);
  std::string text;
  for (int i = 1; i <= length; ++i) {
    text += static_cast<char>(memory_.read(at + i));
  }
  return text;
}

void Board::command(const Moment& now) {
  const int group = memory_.read(kControlPort);
  const int function = memory_.read(kControlPort + 1);
  fail(0);
  memory_.write(kControlPort, 0);
  switch (group) {
  case 1:
    system(function, now);
    break;
  case 2:
    console(function);
    break;
  case 3:
    file(function);
    wait_ += kStickDelay + files_.take_bytes();
    break;
  case 4:
    if (const std::uint8_t error = maths_.call(function, kParameters); error != 0) {
      fail(error);
    }
    break;
  case 5:
    graphics(function, now);
    break;
  case 6:
    sprites(function);
    break;
  case 7:
    controller(function);
    break;
  case 8:
    play(function);
    break;
  case 9:
    turtle(function);
    break;
  case 10:
    pins(function);
    break;
  case 11:
    mouse(function);
    break;
  case 12:
    blit(function);
    break;
  case 13:
    edit(function);
    break;
  default:
    break;
  }
}

bool Board::listening() {
  if (listening_ && (memory_.read(kControlPort + 3) & 0x80) != 0) {
    listening_ = false;
    display_.print("Serial link disabled.\r");
  }
  return listening_;
}

void Board::system(int function, const Moment& now) {
  switch (function) {
  case 0:
    reset();
    break;
  case 1:
    put_long(0, now.centiseconds);
    break;
  case 2:
    put(0, input_.key(byte(0)));
    put(1, input_.modifiers());
    break;
  case 3:
    load_basic();
    memory_.write_word(0, kBasicAt);
    break;
  case 4:
    display_.print("\nThanks to : Bill Auger,Wojciech Bocianski,Chris Garrett,David Given,Pete Gollan,Rien Matthijse,"
                   "Andy McCall,Paul Robson,Oliver Schmidt,Sascha Schneider,Veselin Sladkov,Tsvetan Usunov\n\n");
    break;
  case 5:
    display_.print("Serial link enabled.\r");
    listening_ = true;
    break;
  case 6:
    input_.set_locale(byte(0), byte(1));
    break;
  case 7:
    restart_ = true;
    break;
  case 8:
    fail(run_line(word(0)));
    wait_ += files_.take_bytes();
    break;
  case 11:
    for (std::size_t i = 0; i < kVersion.size(); ++i) {
      put(static_cast<int>(i), kVersion[i]);
    }
    break;
  default:
    break;
  }
}

void Board::list_files(std::string_view wanted) {
  constexpr std::size_t kNameColumns = 32;
  files_.list([&](const std::string& name, const Files::Details& details) {
    if (name.starts_with('.') || name.find(wanted) == std::string::npos) {
      return;
    }
    display_.print(name);
    for (std::size_t i = name.size(); i < kNameColumns; ++i) {
      display_.write(' ');
    }
    display_.print((details.attributes & Files::kFolder) != 0 ? "<Dir>" : std::to_string(details.bytes) + " bytes.");
    display_.write(kEnter);
  });
}

// A line that BASIC took for a command of the system's, from its "*".
std::uint8_t Board::run_line(int address) {
  constexpr std::uint8_t kNoCommand = 0xFF;
  std::string line;
  for (int i = 1; i <= memory_.read(address); ++i) {
    line += static_cast<char>(memory_.read(address + i));
  }
  const std::vector<std::string> words = words_of(line);
  if (words.empty()) {
    return 0;
  }
  const std::string& name = words[0];
  if (name == "." || name == "cat") {
    list_files(words.size() > 1 ? words[1] : "");
    return 0;
  }
  if (words.size() == 2) {
    if (name == "del") {
      return files_.remove(words[1]);
    }
    if (name == "file") {
      const std::uint8_t error = files_.open(0, words[1], 0);
      if (error == 0) {
        files_.close(0);
      }
      return error;
    }
    if (name == "md") {
      return files_.make_folder(words[1]);
    }
    if (name == "cd") {
      return files_.change_folder(words[1]);
    }
  } else if (words.size() == 3) {
    if (name == "copy") {
      return files_.copy(words[1], words[2]);
    }
    if (name == "ren") {
      return files_.rename(words[1], words[2]);
    }
  }
  return kNoCommand;
}

void Board::console(int function) {
  switch (function) {
  case 0:
  case 6:
    display_.write(byte(0));
    break;
  case 1:
    put(0, input_.take());
    break;
  case 2:
    put(0, input_.waiting() ? 0xFF : 0);
    break;
  case 3:
    display_.read_line(word(0));
    break;
  case 4: {
    constexpr int kLongest = 80;
    fail(input_.set_hot_key(byte(0), text_at(2, kLongest).c_str()));
    break;
  }
  case 5:
    fail(display_.define_character(kParameters));
    break;
  case 7:
    fail(display_.set_cursor(byte(0), byte(1)));
    break;
  case 8:
    input_.list_hot_keys();
    break;
  case 9:
    put(0, Display::kColumns);
    put(1, Display::kRows);
    break;
  case 10:
    display_.insert_line(byte(0));
    break;
  case 11:
    display_.delete_line(byte(0));
    break;
  case 12:
    display_.clear_screen();
    break;
  case 13:
    put(0, display_.cursor_x());
    put(1, display_.cursor_y());
    break;
  case 14:
    display_.clear_area(byte(0), byte(1), byte(2), byte(3));
    break;
  case 15:
    display_.set_text_colours(byte(0), byte(1));
    break;
  case 16:
    display_.reverse_cursor();
    break;
  case 17:
    while (display_.cursor_x() < byte(0)) {
      const int before = display_.cursor_x();
      display_.write(' ');
      if (display_.cursor_x() <= before) {
        break;
      }
    }
    break;
  case 18:
    put(0, display_.foreground());
    put(1, display_.background());
    break;
  case 19:
    display_.show_cursor(byte(0) != 0);
    break;
  default:
    break;
  }
}

void Board::file(int function) {
  std::uint32_t number = 0;
  switch (function) {
  case 1:
    list_files("");
    break;
  case 2: {
    // The answer has an instruction to go on with: RTS, or a jump to the program.
    constexpr std::uint8_t kReturn = 0x60;
    constexpr std::uint8_t kJump = 0x4C;
    constexpr int kInstruction = 4;
    std::optional<std::uint16_t> start;
    const std::uint8_t error = files_.load(text_at(0), word(2), start);
    put(kInstruction, start ? kJump : kReturn);
    if (start) {
      put_word(kInstruction + 1, *start);
    }
    fail(error);
    break;
  }
  case 3:
    fail(files_.save(text_at(0), word(2), word(4)));
    break;
  case 4:
    fail(files_.open(byte(0), text_at(1), byte(3)));
    break;
  case 5:
    fail(files_.close(byte(0)));
    break;
  case 6:
    fail(files_.seek(byte(0), long_word(1)));
    break;
  case 7:
    fail(files_.tell(byte(0), number));
    put_long(1, number);
    break;
  case 8: {
    auto count = static_cast<std::uint16_t>(word(3));
    fail(files_.read(byte(0), word(1), count));
    put_word(3, count);
    break;
  }
  case 9: {
    auto count = static_cast<std::uint16_t>(word(3));
    fail(files_.write(byte(0), word(1), count));
    put_word(3, count);
    break;
  }
  case 10:
    fail(files_.size(byte(0), number));
    put_long(1, number);
    break;
  case 11:
    fail(files_.set_size(byte(0), long_word(1)));
    break;
  case 12:
    fail(files_.rename(text_at(0), text_at(2)));
    break;
  case 13:
    fail(files_.remove(text_at(0)));
    break;
  case 14:
    fail(files_.make_folder(text_at(0)));
    break;
  case 15:
    fail(files_.change_folder(text_at(0)));
    break;
  case 16: {
    Files::Details details;
    fail(files_.stat(text_at(0), details));
    put_long(0, details.bytes);
    put(4, details.attributes);
    break;
  }
  case 17:
    fail(files_.open_folder(text_at(0)));
    break;
  case 18: {
    std::string name;
    Files::Details details;
    fail(files_.next_entry(name, details));
    const int to = word(0);
    const std::size_t length = std::min<std::size_t>(memory_.read(to), name.size());
    memory_.write(to, static_cast<std::uint8_t>(length));
    for (std::size_t i = 0; i < length; ++i) {
      memory_.write(to + 1 + static_cast<int>(i), static_cast<std::uint8_t>(name[i]));
    }
    put_long(2, details.bytes);
    put(6, details.attributes);
    break;
  }
  case 19:
    fail(files_.close_folder());
    break;
  case 20:
    fail(files_.copy(text_at(0), text_at(2)));
    break;
  case 21:
    fail(Files::kNotSupported);
    break;
  case 22: {
    bool end = false;
    fail(files_.at_end(byte(0), end));
    put(0, end ? 0xFF : 0);
    break;
  }
  case 23: {
    std::string name;
    fail(files_.current_folder(name, byte(2)));
    int to = word(0);
    memory_.write(to++, static_cast<std::uint8_t>(name.size()));
    for (const char letter : name) {
      memory_.write(to++, static_cast<std::uint8_t>(letter));
    }
    break;
  }
  case 32: {
    constexpr int kLongest = 80;
    list_files(text_at(0, kLongest));
    break;
  }
  default:
    break;
  }
}

void Board::graphics(int function, const Moment& now) {
  Display::Paint& paint = display_.paint();
  const int x1 = signed_word(0);
  const int y1 = signed_word(2);
  const int x2 = signed_word(4);
  const int y2 = signed_word(6);
  const auto pixel = [&] { return memory_.picture[static_cast<std::size_t>(x1 + y1 * kWidth)]; };
  const auto colour = [&](std::uint8_t value) {
    paint.keep = 0;
    paint.flip = value;
  };
  switch (function) {
  case 1:
    paint = {byte(0), byte(1), byte(2), byte(3), byte(4)};
    break;
  case 2:
    display_.line(x1, y1, x2, y2);
    break;
  case 3:
    display_.rectangle(x1, y1, x2, y2, paint.solid != 0);
    break;
  case 4:
    display_.ellipse(x1, y1, x2, y2);
    break;
  case 5:
    display_.plot(x1, y1);
    break;
  case 6: {
    constexpr int kLongest = 80;
    display_.text(x1, y1, text_at(4, kLongest).c_str());
    break;
  }
  case 7:
    display_.image(x1, y1, byte(4));
    break;
  case 8:
    fail(display_.draw_tilemap(x1, y1, x2, y2));
    break;
  case 32:
    display_.set_palette(byte(0), byte(1), byte(2), byte(3));
    break;
  case 33:
    if (!Display::on_screen(x1, y1)) {
      fail(1);
    } else {
      put(0, display_.sprites_in_use() ? pixel() & 0x0F : pixel());
    }
    break;
  case 34:
    display_.default_palette();
    break;
  case 35:
    display_.set_tilemap(word(0), word(2), word(4));
    break;
  case 36: {
    const bool good = Display::on_screen(x1, y1);
    fail(good ? 0 : 1);
    put(0, good && display_.sprites_in_use() ? pixel() >> 4 : 0);
    break;
  }
  case 37:
    put_long(0, now.frames);
    break;
  case 38: {
    const auto mix = display_.palette(byte(0));
    for (int i = 0; i < 3; ++i) {
      put(i + 1, mix[static_cast<std::size_t>(i)]);
    }
    break;
  }
  case 39:
    colour(byte(4));
    display_.plot(x1, y1);
    break;
  case 64:
    colour(byte(0));
    break;
  case 65:
    paint.solid = byte(0);
    break;
  case 66:
    paint.size = byte(0);
    break;
  case 67:
    paint.mirror = byte(0);
    break;
  default:
    break;
  }
}

void Board::sprites(int function) {
  switch (function) {
  case 1:
    display_.reset_sprites();
    break;
  case 2:
    fail(display_.update_sprite(std::span<const std::uint8_t>(memory_.ram).subspan<kParameters, 8>()));
    break;
  case 3:
    display_.hide_sprite(byte(0));
    break;
  case 4: {
    std::uint8_t error = 0;
    put(0, display_.sprites_touch(byte(0), byte(1), byte(2), error) ? 1 : 0);
    fail(error);
    break;
  }
  case 5:
    fail(display_.sprite_position(kParameters));
    break;
  default:
    break;
  }
}

void Board::controller(int function) {
  const Input::Pads& pads = input_.pads();
  switch (function) {
  case 1: {
    int held = input_.as_controller();
    for (int pad = 0; pad < pads.count; ++pad) {
      held |= pads.buttons[static_cast<std::size_t>(pad)];
    }
    put(0, held);
    break;
  }
  case 2:
    put(0, pads.count);
    break;
  case 3:
    if (const int which = byte(0); which > pads.count) {
      fail(1);
    } else {
      put_long(0, which == 0 ? input_.as_controller() : pads.buttons[static_cast<std::size_t>(which - 1)]);
    }
    break;
  default:
    break;
  }
}

void Board::play(int function) {
  constexpr int kUsualVolume = 100;
  constexpr int kLoudest = 127;
  switch (function) {
  case 1:
    for (int channel = 0; channel < Sound::kChannels; ++channel) {
      sound_.reset_channel(channel);
    }
    break;
  case 2:
    fail(sound_.reset_channel(byte(0)));
    break;
  case 3:
    sound_.start_beep();
    break;
  case 4:
    fail(sound_.play(byte(0), word(1), word(3), word(5), 0, kUsualVolume));
    break;
  case 5:
    fail(sound_.play_effect(byte(0), byte(1)));
    break;
  case 6: {
    const int notes = sound_.notes(byte(0));
    put(0, notes);
    fail(notes < 0 ? 1 : 0);
    break;
  }
  case 7:
    fail(sound_.play(byte(0), word(1), word(3), word(5), byte(7), byte(8) * kLoudest / 100));
    break;
  case 8:
    put(0, Sound::kChannels);
    break;
  default:
    break;
  }
}

void Board::turtle(int function) {
  switch (function) {
  case 1:
    display_.start_turtle(byte(0));
    break;
  case 2:
    display_.turn_turtle(signed_word(0));
    break;
  case 3:
    display_.move_turtle(signed_word(0), byte(2), byte(3) != 0);
    break;
  case 4:
    display_.show_turtle(false);
    break;
  case 5:
    display_.home_turtle();
    break;
  case 6:
    display_.show_turtle(true);
    break;
  default:
    break;
  }
}

// The UEXT connector, with nothing on it: pins 3 and 4 serial, 5 and 6 I2C, 7 to 10 SPI, unless they are used alone.
void Board::pins(int function) {
  constexpr int kFirst = 3;
  const auto take = [&](int first, int last) {
    for (int pin = first; pin <= last; ++pin) {
      pins_[static_cast<std::size_t>(pin)].taken = true;
    }
  };
  const int number = byte(0);
  Pin* pin = function != 1 && number >= kFirst && number < kPins ? &pins_[static_cast<std::size_t>(number)] : nullptr;
  if (pin != nullptr && pin->taken) {
    pin = nullptr;
  }
  const bool analogue = pin != nullptr && (number == 3 || number == 4 || number == 8 || number == 9);
  switch (function) {
  case 1:
    pins_.fill({kInputPin, false, false});
    break;
  case 2:
    fail(pin == nullptr ? 1 : 0);
    if (pin != nullptr) {
      pin->high = byte(1) != 0;
    }
    break;
  case 3:
    fail(pin == nullptr ? 1 : 0);
    put(0, pin != nullptr && pin->direction != kInputPin && pin->high ? 0xFF : 0);
    break;
  case 4:
    fail(pin == nullptr || (byte(1) == kAnaloguePin && !analogue) ? 1 : 0);
    if (pin != nullptr && (byte(1) != kAnaloguePin || analogue)) {
      pin->direction = byte(1) == kOutputPin ? kOutputPin : byte(1);
    }
    break;
  case 5: // nothing answers on the I2C bus
  case 6:
  case 9:
  case 10:
    take(5, 6);
    fail(1);
    break;
  case 7:
    fail(!analogue ? 1 : pin->direction != kAnaloguePin ? 2 : 0);
    put_word(0, 0);
    break;
  case 8:
    take(5, 6);
    put(0, 0);
    break;
  case 11: {
    take(7, 10);
    const int to = word(1);
    for (int i = 0; i < std::min(word(3), 0x10000 - to); ++i) {
      {
        memory_.write(to + i, 0);
      }
    }
    break;
  }
  case 12:
    take(7, 10);
    break;
  case 13:
    if (word(3) != 0) {
      wait_ += kSerialTimeOut;
      fail(1);
    }
    break;
  case 15:
    take(3, 4);
    break;
  case 17:
    fail(1);
    break;
  case 18:
    put(0, 0);
    break;
  default:
    break;
  }
}

void Board::mouse(int function) {
  Display::Pointer& pointer = display_.pointer();
  switch (function) {
  case 1:
    pointer.x = static_cast<std::uint16_t>(word(0));
    pointer.y = static_cast<std::uint16_t>(word(2));
    break;
  case 2:
    pointer.shown = byte(0) != 0;
    break;
  case 3: {
    const Input::Mouse& state = input_.mouse();
    put_word(0, state.present ? pointer.x : 0);
    put_word(2, state.present ? pointer.y : 0);
    put(4, state.present ? state.buttons : 0);
    put(5, state.present ? state.wheel : 0);
    break;
  }
  case 4:
    put(0, input_.mouse().present ? 1 : 0);
    break;
  case 5:
    fail(display_.set_pointer(byte(0)) ? 0 : 1);
    break;
  default:
    break;
  }
}

void Board::blit(int function) {
  switch (function) {
  case 1:
    put(0, 0);
    break;
  case 2:
    fail(neo6502::blit(memory_, byte(0), word(1), byte(3), word(4), word(6)));
    break;
  case 3:
    fail(blit_area(memory_, byte(0), word(1), word(3)));
    break;
  case 4:
    fail(blit_image(memory_, byte(0), word(1), signed_word(3), signed_word(5), byte(7)));
    break;
  default:
    break;
  }
}

void Board::edit(int function) {
  if (function == 1) {
    put(0, editor_.start());
  } else if (function == 2) {
    put(0, editor_.resume());
  }
}

} // namespace vitrine::neo6502
