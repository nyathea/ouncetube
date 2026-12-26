// How OunceTube and its overlay reach the background player.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include <switch.h>

#include "../protocol.h"

class BackgroundClient {
 public:
  ~BackgroundClient() { Close(); }
  bool Open();  // False: it does not run.
  void Close();
  bool IsOpen() const { return open_; }
  // False when the player has gone: then this is closed.
  bool Send(uint32_t command, const void* input, size_t input_size, void* output, size_t output_size);
  bool State(BackgroundState* state) { return Send(kBackgroundState, nullptr, 0, state, sizeof(*state)); }
  // `state` is as it was before.
  bool Control(BackgroundAction action, uint32_t value, BackgroundState* state) {
    const BackgroundControl control = {action, value};
    return Send(kBackgroundControl, &control, sizeof(control), state, sizeof(*state));
  }
  // One period or nullptr.
  bool Sound(const int16_t* samples, BackgroundSoundKind kind, BackgroundSoundState* state);
  // At most 64 bytes of a text or of the picture.
  bool Read(BackgroundText text, size_t offset, char* data, size_t size);

 private:
  template <typename Request>
  bool Try(Request request);
  bool open_ = false;
  Service service_ = {};
};
