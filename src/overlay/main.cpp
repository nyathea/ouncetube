// SPDX-License-Identifier: GPL-2.0-or-later
// An overlay for Ultrahand: what the background player plays, and its controls.
#define TESLA_INIT_IMPL
#include <tesla.hpp>

#include <string>
#include <vector>

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#include "stb_image.h"

#include "icons.h"
#include "switch/client.h"

namespace {
constexpr s32 kLeft = 35, kWidth = 368;  // The frame's own margins.
constexpr s32 kPictureTop = 104, kPictureHeight = 207;
constexpr s32 kTitleTop = kPictureTop + kPictureHeight + 32, kTitleSize = 21, kTitleLine = 27;
constexpr s32 kBarTop = 432, kButtonsTop = 528, kButtonWidth = 74, kButtonHeight = 66, kIcon = 40;
constexpr u64 kSecond = 1'000'000'000;
const tsl::Color kRed = {0xF, 0x2, 0x3, 0xF}, kWhite = {0xF, 0xF, 0xF, 0xF}, kGrey = {0xA, 0xA, 0xA, 0xF}, kDark = {0x5, 0x5, 0x5, 0xF};

// In the pixels that the renderer draws.
s32 Physical(s32 length) {
  return static_cast<s32>(tsl::gfx::Renderer::physLength(static_cast<u32>(length)));
}

std::string Time(u32 ms) {
  const u32 seconds = ms / 1000;
  char text[32];
  if (seconds >= 3600) {
    snprintf(text, sizeof(text), "%u:%02u:%02u", seconds / 3600, seconds / 60 % 60, seconds % 60);
  } else {
    snprintf(text, sizeof(text), "%u:%02u", seconds / 60, seconds % 60);
  }
  return text;
}

// What the player says, asked a few times a second while the overlay shows.
class Model {
 public:
  void Update() {
    const u64 now = armTicksToNs(armGetSystemTick());
    if (!client_.IsOpen()) {
      if (now < next_open_) return;
      next_open_ = now + kSecond;
      if (!client_.Open()) return Forget();
      next_state_ = 0;
      loaded_ = 0;
    }
    if (now >= next_state_) {
      next_state_ = now + kSecond / 5;
      BackgroundState state;
      if (!client_.State(&state)) return Forget();
      state_ = state;
      state_time_ = now;
      if (state.version != kBackgroundVersion) return;
      if (state.change != change_ || !loaded_) {
        change_ = state.change;
        loaded_ = 1;
        LoadTexts();
      }
    }
    LoadPicture();
  }

  void Control(BackgroundAction action, u32 value = 0) {
    BackgroundState before;
    if (!client_.Control(action, value, &before)) return Forget();
    next_state_ = 0;
  }

  void Close() { client_.Close(); }

  bool Runs() const { return loaded_ != 0; }
  bool OtherVersion() const { return Runs() && state_.version != kBackgroundVersion; }
  bool Controls() const { return Runs() && !OtherVersion() && state_.mode != kModeIdle; }
  const BackgroundState& state() const { return state_; }
  const std::string& title() const { return title_; }
  const std::string& author() const { return author_; }
  const std::string& error() const { return error_; }
  u32 Position() const {
    u64 position = state_.position_ms;
    if (state_.mode == kModePlaying || (state_.mode == kModeApp && !state_.paused)) position += (armTicksToNs(armGetSystemTick()) - state_time_) / 1'000'000;
    return state_.duration_ms ? std::min<u64>(position, state_.duration_ms) : position;
  }
  // kWidth by kPictureHeight in the renderer's pixels, or nullptr.
  const u8* Picture() const { return picture_.empty() ? nullptr : picture_.data(); }

 private:
  void Forget() {
    state_ = {};
    loaded_ = 0;
    title_.clear();
    author_.clear();
    error_.clear();
    picture_.clear();
    jpeg_.clear();
  }

  void LoadTexts() {
    title_ = Text(kTextTitle);
    author_ = Text(kTextAuthor);
    error_ = Text(kTextError);
    const std::string video = Text(kTextVideo);
    if (video != video_) picture_.clear();
    video_ = video;
    jpeg_.clear();
    jpeg_size_ = picture_.empty() ? state_.sizes[kTextPicture] : 0;
  }

  std::string Text(BackgroundText text) {
    std::string value(std::min<u32>(state_.sizes[text], 1024), 0);
    for (size_t at = 0; at < value.size(); at += 64)
      if (!client_.Read(text, at, &value[at], std::min<size_t>(value.size() - at, 64))) return "";
    return value;
  }

  void LoadPicture() {
    if (jpeg_.size() >= jpeg_size_) return;
    // The rest in the next frames.
    for (int i = 0; i < 40 && jpeg_.size() < jpeg_size_; ++i) {
      const size_t at = jpeg_.size(), size = std::min<size_t>(jpeg_size_ - at, 64);
      jpeg_.resize(at + size);
      if (!client_.Read(kTextPicture, at, &jpeg_[at], size)) return Forget();
    }
    if (jpeg_.size() < jpeg_size_) return;
    int width = 0, height = 0, channels = 0;
    stbi_uc* const pixels = stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(jpeg_.data()), static_cast<int>(jpeg_.size()), &width, &height, &channels, 4);
    if (pixels && width > 1 && height > 1) Scale(pixels, width, height);
    stbi_image_free(pixels);
    jpeg_.clear();
    jpeg_size_ = 0;
  }

  void Scale(const u8* in, int width, int height) {
    const s32 w = Physical(kWidth), h = Physical(kPictureHeight);
    picture_.resize(static_cast<size_t>(w) * h * 4);
    const float step = std::min(static_cast<float>(width) / w, static_cast<float>(height) / h);
    const float left = (width - step * w) / 2, top = (height - step * h) / 2;
    for (s32 y = 0; y < h; ++y) {
      const float fy = std::clamp(top + (y + 0.5f) * step - 0.5f, 0.0f, height - 1.001f);
      const int y0 = static_cast<int>(fy);
      for (s32 x = 0; x < w; ++x) {
        const float fx = std::clamp(left + (x + 0.5f) * step - 0.5f, 0.0f, width - 1.001f);
        const int x0 = static_cast<int>(fx);
        const u8* const a = in + (y0 * width + x0) * 4;
        const u8* const b = a + width * 4;
        u8* const out = &picture_[(static_cast<size_t>(y) * w + x) * 4];
        for (int c = 0; c < 3; ++c) {
          const float above = a[c] + (a[c + 4] - a[c]) * (fx - x0), below = b[c] + (b[c + 4] - b[c]) * (fx - x0);
          out[c] = static_cast<u8>(above + (below - above) * (fy - y0) + 0.5f);
        }
        out[3] = 255;
      }
    }
  }

  BackgroundClient client_;
  BackgroundState state_ = {};
  u64 next_open_ = 0, next_state_ = 0, state_time_ = 0;
  u32 change_ = 0;
  int loaded_ = 0;
  std::string video_, title_, author_, error_, jpeg_;
  size_t jpeg_size_ = 0;
  std::vector<u8> picture_;
};
Model g_model;

class Button : public tsl::elm::Element {
 public:
  enum Kind { kPrevious, kPlay, kNext, kRepeat };
  explicit Button(Kind kind) : kind_(kind) {}

  Element* requestFocus(Element*, tsl::FocusDirection) override { return this; }
  void layout(u16, u16, u16, u16) override {}

  void draw(tsl::gfx::Renderer* renderer) override {
    const BackgroundState& state = g_model.state();
    IconShape shape = kIconPrevious;
    tsl::Color color = g_model.Controls() ? kWhite : kDark;
    switch (kind_) {
      case kPrevious: break;
      case kPlay: shape = state.paused || state.mode == kModeFailed ? kIconPlay : kIconPause; break;
      case kNext: shape = kIconNext; break;
      case kRepeat:
        shape = state.repeat == kRepeatOne ? kIconRepeatOne : kIconRepeat;
        if (g_model.Controls()) color = state.repeat == kRepeatOff ? kGrey : kRed;
        break;
    }
    const s32 size = Physical(kIcon);
    if (icon_.empty() || shape != shape_ || color.rgba != color_.rgba) {
      shape_ = shape;
      color_ = color;
      icon_ = DrawIcon(shape, size, color.r * 17, color.g * 17, color.b * 17);
    }
    renderer->drawBitmapNative(getX() + (getWidth() - kIcon) / 2, getY() + (getHeight() - kIcon) / 2, size, size, icon_.data());
  }

  bool onClick(u64 keys) override {
    if (!(keys & HidNpadButton_A)) return false;
    Press();
    return true;
  }

  bool onTouch(tsl::elm::TouchEvent event, s32 x, s32 y, s32, s32, s32, s32) override {
    if (event == tsl::elm::TouchEvent::Touch) touched_ = inBounds(x, y);
    if (!touched_) return false;
    if (!inBounds(x, y)) return touched_ = false;
    if (event == tsl::elm::TouchEvent::Release) {
      touched_ = false;
      tsl::shiftItemFocus(this);
      Press();
    }
    return true;
  }

 private:
  void Press() {
    if (!g_model.Controls()) return;
    triggerClickAnimation();
    triggerRumbleClickFeedback();
    const BackgroundState& state = g_model.state();
    switch (kind_) {
      case kPrevious: g_model.Control(kActionPrevious); break;
      case kPlay: g_model.Control(kActionToggle); break;
      case kNext: g_model.Control(kActionNext); break;
      case kRepeat:
        // The app cannot repeat a list.
        g_model.Control(kActionRepeat, state.repeat == kRepeatOff ? (state.has_list && state.mode != kModeApp ? kRepeatAll : kRepeatOne) : state.repeat == kRepeatAll ? kRepeatOne : kRepeatOff);
        break;
    }
  }

  const Kind kind_;
  IconShape shape_ = kIconPlay;
  tsl::Color color_ = {};
  std::vector<u8> icon_;
  bool touched_ = false;
};

class SeekBar : public tsl::elm::Element {
 public:
  Element* requestFocus(Element*, tsl::FocusDirection) override { return this; }
  void layout(u16, u16, u16, u16) override {}
  bool Works() const { return g_model.Controls() && g_model.state().duration_ms > 0; }

  void draw(tsl::gfx::Renderer* renderer) override {
    const BackgroundState& state = g_model.state();
    const s32 left = getX() + kEdge, width = getWidth() - 2 * kEdge, middle = getY() + 18;
    const u32 position = seeking_ ? target_ : g_model.Position();
    const s32 done = state.live ? width : state.duration_ms ? static_cast<s32>(static_cast<u64>(position) * width / state.duration_ms) : 0;
    renderer->drawRoundedRect(left, middle - 3, width, 6, 3, renderer->a(kDark));
    if (done > 5) renderer->drawRoundedRect(left, middle - 3, done, 6, 3, renderer->a(kRed));
    if (Works()) renderer->drawCircle(left + done, middle, hasFocus() || seeking_ ? 10 : 7, true, renderer->a(kRed));

    const s32 text = getY() + 50;
    std::string middle_text;
    if (seeking_) {
      middle_text = "";
    } else if (state.mode == kModeLoading) {
      middle_text = "Loading…";
    } else if (state.mode == kModePaused || (state.mode == kModeApp && state.paused)) {
      middle_text = "Paused";
    } else if (state.live) {
      middle_text = "Live";
    }
    if (!state.live && g_model.Controls()) {
      renderer->drawString(Time(position), false, left, text, 17, renderer->a(seeking_ ? kWhite : kGrey));
      const std::string end = state.duration_ms ? Time(state.duration_ms) : "";
      renderer->drawString(end, false, left + width - renderer->getTextDimensions(end, false, 17).first, text, 17, renderer->a(kGrey));
    }
    renderer->drawString(middle_text, false, left + (width - renderer->getTextDimensions(middle_text, false, 17).first) / 2, text, 17, renderer->a(kGrey));
  }

  // Left and right move the mark. The player goes there a moment after the last step.
  bool handleInput(u64 down, u64 held, const HidTouchState&, HidAnalogStickState, HidAnalogStickState) override {
    const s64 way = held & KEY_LEFT ? -1 : held & KEY_RIGHT ? 1 : 0;
    if (!way) return false;
    Step(way, down & (KEY_LEFT | KEY_RIGHT));
    return true;
  }

  void Step(s64 way, bool first) {
    if (!Works()) return;
    const u64 now = armTicksToNs(armGetSystemTick());
    if (first) {
      next_step_ = now + kSecond * 4 / 10;
      steps_ = 0;
    } else if (now < next_step_) {
      last_step_ = now;
      return;
    } else {
      next_step_ = now + kSecond / 10;
      ++steps_;
    }
    if (!seeking_) target_ = g_model.Position();
    seeking_ = true;
    last_step_ = now;
    // Faster in long videos, once the button has been held for a while.
    const s64 step = steps_ < 15 ? 10'000 : std::max<s64>(10'000, g_model.state().duration_ms / 50);
    target_ = static_cast<u32>(std::clamp<s64>(target_ + way * step, 0, g_model.state().duration_ms));
    triggerNavigationFeedback();
  }

  void Update() {
    if (!seeking_ || touched_) return;
    if (!Works()) {
      seeking_ = false;
    } else if (armTicksToNs(armGetSystemTick()) - last_step_ > kSecond * 6 / 10) {
      g_model.Control(kActionSeek, target_);
      g_model.Update();  // So that the mark does not jump back.
      seeking_ = false;
    }
  }

  bool onTouch(tsl::elm::TouchEvent event, s32 x, s32 y, s32, s32, s32, s32) override {
    if (event == tsl::elm::TouchEvent::Touch) touched_ = Works() && inBounds(x, y);
    if (!touched_) return false;
    if (!Works()) return touched_ = seeking_ = false;
    if (event == tsl::elm::TouchEvent::Release) {
      touched_ = false;
      last_step_ = 0;  // At once.
      tsl::shiftItemFocus(this);
      return true;
    }
    const s32 left = getX() + kEdge + static_cast<s32>(ult::layerEdge), width = getWidth() - 2 * kEdge;
    target_ = static_cast<u32>(static_cast<u64>(std::clamp(x - left, 0, width)) * g_model.state().duration_ms / width);
    seeking_ = true;
    return true;
  }

 private:
  static constexpr s32 kEdge = 12;
  bool seeking_ = false, touched_ = false;
  u32 target_ = 0;
  int steps_ = 0;
  u64 next_step_ = 0, last_step_ = 0;
};

class Panel : public tsl::elm::Element {
 public:
  Panel() {
    m_isItem = false;
    bar_.setParent(this);
    for (Button& button : buttons_) button.setParent(this);
  }

  void layout(u16, u16, u16, u16) override {
    bar_.setBoundaries(kLeft, kBarTop, kWidth, 62);
    for (s32 i = 0; i < 4; ++i) buttons_[i].setBoundaries(kLeft + 4 + i * (kWidth - 8 - kButtonWidth) / 3, kButtonsTop, kButtonWidth, kButtonHeight);
  }

  Element* requestFocus(Element* old, tsl::FocusDirection direction) override {
    if (!g_model.Controls()) return nullptr;
    if (old == &bar_) {
      if (direction == tsl::FocusDirection::Down) return &buttons_[last_];
      return old;
    }
    for (int i = 0; i < 4; ++i) {
      if (old != &buttons_[i]) continue;
      if (direction == tsl::FocusDirection::Up && bar_.Works()) return &bar_;
      if (direction == tsl::FocusDirection::Left && i > 0) --i;
      else if (direction == tsl::FocusDirection::Right && i < 3) ++i;
      last_ = i;
      return &buttons_[i];
    }
    return &buttons_[last_];
  }

  bool onTouch(tsl::elm::TouchEvent event, s32 x, s32 y, s32 px, s32 py, s32 ix, s32 iy) override {
    bool any = bar_.onTouch(event, x, y, px, py, ix, iy);
    for (int i = 0; i < 4; ++i) {
      if (!buttons_[i].onTouch(event, x, y, px, py, ix, iy)) continue;
      last_ = i;
      any = true;
    }
    return any;
  }

  void Update() { bar_.Update(); }
  void Skip(s64 way) { bar_.Step(way, true); }

  void draw(tsl::gfx::Renderer* renderer) override {
    const BackgroundState& state = g_model.state();
    if (g_model.OtherVersion()) return Say(renderer, "Another version is playing", "Open OunceTube once, so that it updates its background player and this overlay.");
    if (!g_model.Runs() || state.mode == kModeIdle)
      return Say(renderer, "Nothing is playing", "Turn on Background play in OunceTube's settings, and play a video there.");
    if (const u8* const picture = g_model.Picture()) {
      renderer->drawBitmapNative(kLeft, kPictureTop, Physical(kWidth), Physical(kPictureHeight), picture);
    } else {
      renderer->drawRect(kLeft, kPictureTop, kWidth, kPictureHeight, renderer->a(tsl::Color{0x2, 0x2, 0x2, 0xF}));
    }
    s32 y = kTitleTop;
    for (const std::string& line : Wrap(renderer, g_model.title(), kTitleSize, 2)) {
      renderer->drawString(line, false, kLeft, y, kTitleSize, renderer->a(kWhite));
      y += kTitleLine;
    }
    renderer->drawString(renderer->limitStringLength(g_model.author(), false, 17, kWidth), false, kLeft, y - 1, 17, renderer->a(kGrey));
    bar_.frame(renderer);
    for (Button& button : buttons_) button.frame(renderer);
    if (state.mode == kModeFailed) Message(renderer, g_model.error(), kButtonsTop + kButtonHeight + 24);
  }

 private:
  using Renderer = tsl::gfx::Renderer;

  static std::vector<std::string> Wrap(Renderer* renderer, const std::string& text, u32 size, size_t lines) {
    static std::string last_text;
    static u32 last_size;
    static std::vector<std::string> last;  // Measuring takes a while, and this is asked for each frame.
    if (text == last_text && size == last_size) return last;
    last_text = text;
    last_size = size;
    last.clear();
    const auto fits = [&](const std::string& line) { return renderer->getTextDimensions(line, false, size).first <= kWidth; };
    std::string rest = text;
    while (!rest.empty() && last.size() + 1 < lines && !fits(rest)) {
      size_t end = 0;
      for (size_t at = rest.find(' '); at != std::string::npos && fits(rest.substr(0, at)); at = rest.find(' ', at + 1)) end = at;
      if (!end) {  // One long word, or a language without spaces: anywhere, but not within a letter.
        for (size_t at = 1; at < rest.size(); ++at) {
          if ((rest[at] & 0xC0) == 0x80) continue;
          if (!fits(rest.substr(0, at))) break;
          end = at;
        }
      }
      if (!end) break;
      last.push_back(rest.substr(0, end));
      rest.erase(0, rest[end] == ' ' ? end + 1 : end);
    }
    if (!rest.empty()) last.push_back(renderer->limitStringLength(rest, false, size, kWidth));
    return last;
  }

  static void Message(Renderer* renderer, const std::string& text, s32 y) {
    // A cache of its own, as Wrap() has only one.
    static std::string last_text;
    static std::vector<std::string> lines;
    if (text != last_text) {
      last_text = text;
      lines = Wrap(renderer, text, 17, 4);
    }
    for (const std::string& line : lines) {
      renderer->drawString(line, false, kLeft + (kWidth - renderer->getTextDimensions(line, false, 17).first) / 2, y, 17, renderer->a(kGrey));
      y += 23;
    }
  }

  static void Say(Renderer* renderer, const std::string& what, const std::string& why) {
    renderer->drawString(what, false, kLeft + (kWidth - renderer->getTextDimensions(what, false, 24).first) / 2, 300, 24, renderer->a(kWhite));
    Message(renderer, why, 340);
  }

  SeekBar bar_;
  Button buttons_[4] = {Button(Button::kPrevious), Button(Button::kPlay), Button(Button::kNext), Button(Button::kRepeat)};
  int last_ = 1;
};

class PlayerGui : public tsl::Gui {
 public:
  tsl::elm::Element* createUI() override {
    auto* const frame = new tsl::elm::OverlayFrame("OunceTube", "Background player " VERSION);
    panel_ = new Panel();
    frame->setContent(panel_);
    return frame;
  }

  void update() override {
    g_model.Update();
    panel_->Update();
    if (!g_model.Controls() && getFocusedElement()) removeFocus();
  }

  bool handleInput(u64 down, u64, const HidTouchState&, HidAnalogStickState, HidAnalogStickState) override {
    if (!(down & (HidNpadButton_L | HidNpadButton_R))) return false;
    panel_->Skip(down & HidNpadButton_L ? -1 : 1);
    return true;
  }

 private:
  Panel* panel_ = nullptr;
};

class PlayerOverlay : public tsl::Overlay {
 public:
  std::unique_ptr<tsl::Gui> loadInitialGui() override { return initially<PlayerGui>(); }
  // Destructors of globals do not run here, and the process goes on with the next overlay.
  void exitServices() override { g_model.Close(); }
};
}  // namespace

int main(int argc, char** argv) { return tsl::loop<PlayerOverlay>(argc, argv); }
