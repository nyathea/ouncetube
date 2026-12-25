#include "application.h"

#include <math.h>

#include <mutex>

#include "exit.h"
#include "input.h"
#include "platform.h"
#include "platform_media.h"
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

void WindowResized(int width, int height, bool docked) {
  std::lock_guard<std::mutex> lock(g_mutex);
  VideoSetDocked(docked);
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
  static ExitState exit;
  switch (exit.Update(held & kInputPlus, starboard::CurrentMonotonicTime(), ExitCanAsk(), ExitShown())) {
    case ExitStep::kNothing: break;
    case ExitStep::kAsk:
      ExitAsking();
      g_application->SendKey(window, kSbKeyYellow, true);
      g_application->SendKey(window, kSbKeyYellow, false);
      break;
    case ExitStep::kClose:
      SB_LOG(INFO) << "Closing: + was pressed, and the page did not ask";
      SbSystemRequestStop(0);
  }
  const int count = state.Update(held, starboard::CurrentMonotonicTime(), events);
  for (int i = 0; i < count; ++i) {
    g_application->SendKey(window, events[i].key, events[i].press);
    // Enough to see that the controller works, and not what is typed later.
    if (events[i].press && ++logged <= 5) SB_LOG(INFO) << "Key 0x" << std::hex << events[i].key;
  }
}
