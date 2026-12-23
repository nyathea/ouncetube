// Starboard's queue of events, with a way in for the controller.
#pragma once
#include "starboard/stub/application_stub.h"

class CobaltApplication : public starboard::stub::ApplicationStub {
 public:
  explicit CobaltApplication(SbEventHandleCallback callback);
  ~CobaltApplication() override;
  void SendKey(SbWindow window, int key, bool press);
  void SendTouch(SbWindow window, bool press, float x, float y);
  void SendWindowSize(SbWindow window);
};
