// Where the mixed sound goes: through the background player while that is on, as
// it has the only sound output then and goes on alone when the console suspends
// the app. Otherwise, or if that fails, to an output of our own.
// One thread uses this.
#pragma once
#include <stdint.h>

bool AudioOutputOpen();
void AudioOutputClose();
// Queues kAudioPeriod frames. `sounds`: something plays, though it may be silent. `runs_short`: soon there may be no more.
// False: not now, try again after a wait.
bool AudioOutputPlay(const int16_t* samples, bool sounds, bool runs_short = false);
// How many it takes at most.
int AudioOutputPeriods();
// Waits until periods were played, at most 100 ms. Returns how many.
int AudioOutputWait();
// Whether the background player plays by itself, so that the app's picture is not what is heard. kUnknown, for a moment,
// if it was not asked at `since` or later. Any thread.
enum class OutputAway { kNo, kUnknown, kYes };
OutputAway AudioOutputAway(int64_t since);
// No sound for now. Everything has been played.
void AudioOutputRest();
