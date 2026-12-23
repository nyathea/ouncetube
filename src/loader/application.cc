#include "application.h"

#include <math.h>

#include <mutex>

#include "input.h"
#include "platform.h"
#include "platform_window.h"
#include "starboard/common/log.h"
#include "starboard/common/time.h"
#include "starboard/input.h"
#include "starboard/shared/starboard/audio_sink/audio_sink_internal.h"
#include "starboard/system.h"

namespace {
std::mutex g_mutex;  // The controller is read on another thread.
CobaltApplication* g_application;
}  // namespace

CobaltApplication::CobaltApplication(SbEventHandleCallback callback) : ApplicationStub(callback) {
  SbAudioSinkPrivate::Initialize();
  std::lock_guard<std::mutex> lock(g_mutex);
  g_application = this;
}

CobaltApplication::~CobaltApplication() {
  SbAudioSinkPrivate::TearDown();
  std::lock_guard<std::mutex> lock(g_mutex);
  g_application = nullptr;
}

void CobaltApplication::SendKey(SbWindow window, int key, bool press) {
  SbInputData* data = new SbInputData();
  data->window = window;
  data->type = press ? kSbInputEventTypePress : kSbInputEventTypeUnpress;
  data->device_type = kSbInputDeviceTypeGamepad;
  data->device_id = 1;
  data->key = static_cast<SbKey>(key);
  data->pressure = NAN;
  data->size = {NAN, NAN};
  data->tilt = {NAN, NAN};
  Inject(new Event(kSbEventTypeInput, data, &DeleteDestructor<SbInputData>));
}

void CobaltApplication::SendTouch(SbWindow window, bool press, float x, float y) {
  SbInputData* data = new SbInputData();
  data->window = window;
  data->type = press ? kSbInputEventTypePress : kSbInputEventTypeUnpress;
  data->device_type = kSbInputDeviceTypeTouchScreen;
  data->device_id = 2;
  data->key = kSbKeyMouse1;
  data->position = {x, y};
  data->pressure = NAN;
  data->size = {NAN, NAN};
  data->tilt = {NAN, NAN};
  Inject(new Event(kSbEventTypeInput, data, &DeleteDestructor<SbInputData>));
}

void CobaltApplication::SendWindowSize(SbWindow window) {
  SbEventWindowSizeChangedData* data = new SbEventWindowSizeChangedData();
  data->window = window;
  SbWindowGetSize(window, &data->size);
  Inject(new Event(kSbEventTypeWindowSizeChanged, data, &DeleteDestructor<SbEventWindowSizeChangedData>));
}

void WindowResized(int width, int height) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_application && WindowSetSize(width, height)) g_application->SendWindowSize(CurrentWindow());
}

void InputTap(float x, float y) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const SbWindow window = CurrentWindow();
  SbWindowSize size;
  if (!g_application || !SbWindowIsValid(window) || !SbWindowGetSize(window, &size)) return;
  g_application->SendTouch(window, true, x * size.width, y * size.height);
  g_application->SendTouch(window, false, x * size.width, y * size.height);
}

void InputUpdate(uint32_t held) {
  static InputState state;
  static int logged;
  InputKeyEvent events[InputState::kMaxEvents];
  std::lock_guard<std::mutex> lock(g_mutex);
  const SbWindow window = CurrentWindow();
  if (!g_application || !SbWindowIsValid(window)) return;
  // As in other homebrew. A press that began before the window does not count.
  static uint32_t before = kInputPlus;
  if (held & ~before & kInputPlus) {
    SB_LOG(INFO) << "Closing: + was pressed";
    SbSystemRequestStop(0);
  }
  before = held;
  const int count = state.Update(held, starboard::CurrentMonotonicTime(), events);
  for (int i = 0; i < count; ++i) {
    g_application->SendKey(window, events[i].key, events[i].press);
    // Enough to see that the controller works, and not what is typed later.
    if (events[i].press && ++logged <= 5) SB_LOG(INFO) << "Key 0x" << std::hex << events[i].key;
  }
}
