// Put before Cobalt's player sources: its threads get a stack that fits Opus
// (the console's default is 128 KiB), every core, and precedence over
// JavaScript.
#pragma once
#ifdef __cplusplus
#include <pthread.h>
int PlayerThreadCreate(pthread_t* thread, const pthread_attr_t* attributes, void* (*entry)(void*), void* context);
#ifdef PLAYER_THREADS
#define pthread_create PlayerThreadCreate
#endif
#endif
