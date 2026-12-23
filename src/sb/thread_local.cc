// Starboard's thread-local keys on one pthread key: libounce has 12 in all.
#include <pthread.h>
#include <stdlib.h>

#include <atomic>

#include "starboard/thread.h"

struct SbThreadLocalKeyPrivate {
  std::atomic<uint32_t> generation;  // Odd while the key is in use.
  SbThreadLocalDestructor destructor;
};

namespace {
constexpr int kKeys = 512;
SbThreadLocalKeyPrivate g_keys[kKeys];
pthread_mutex_t g_mutex = PTHREAD_MUTEX_INITIALIZER;
pthread_key_t g_slot;
pthread_once_t g_once = PTHREAD_ONCE_INIT;

struct Table {
  struct { uint32_t generation; void* value; } entries[kKeys];
};

void DestroyTable(void* argument) {
  Table* table = static_cast<Table*>(argument);
  pthread_setspecific(g_slot, table);  // Destructors may use other keys.
  bool again = true;
  for (int pass = 0; pass < 4 && again; ++pass) {
    again = false;
    for (int i = 0; i < kKeys; ++i) {
      void* value = table->entries[i].value;
      table->entries[i].value = nullptr;
      if (!value || table->entries[i].generation != g_keys[i].generation) continue;
      if (SbThreadLocalDestructor destructor = g_keys[i].destructor) {
        destructor(value);
        again = true;
      }
    }
  }
  pthread_setspecific(g_slot, nullptr);
  free(table);
}

void CreateSlot() {
  if (pthread_key_create(&g_slot, DestroyTable)) abort();
}
}  // namespace

SbThreadLocalKey SbThreadCreateLocalKey(SbThreadLocalDestructor destructor) {
  pthread_once(&g_once, CreateSlot);
  pthread_mutex_lock(&g_mutex);
  SbThreadLocalKey key = kSbThreadLocalKeyInvalid;
  for (int i = 0; i < kKeys && !key; ++i) {
    if (g_keys[i].generation & 1) continue;
    key = &g_keys[i];
    key->destructor = destructor;
    ++key->generation;
  }
  pthread_mutex_unlock(&g_mutex);
  return key;
}

void SbThreadDestroyLocalKey(SbThreadLocalKey key) {
  if (!SbThreadIsValidLocalKey(key)) return;
  pthread_mutex_lock(&g_mutex);
  if (key->generation & 1) ++key->generation;
  key->destructor = nullptr;
  pthread_mutex_unlock(&g_mutex);
}

void* SbThreadGetLocalValue(SbThreadLocalKey key) {
  if (!SbThreadIsValidLocalKey(key)) return nullptr;
  const Table* table = static_cast<Table*>(pthread_getspecific(g_slot));
  if (!table) return nullptr;
  const auto& entry = table->entries[key - g_keys];
  return entry.generation == key->generation ? entry.value : nullptr;
}

bool SbThreadSetLocalValue(SbThreadLocalKey key, void* value) {
  if (!SbThreadIsValidLocalKey(key)) return false;
  Table* table = static_cast<Table*>(pthread_getspecific(g_slot));
  if (!table) {
    if (!value) return true;
    table = static_cast<Table*>(calloc(1, sizeof(Table)));
    if (!table || pthread_setspecific(g_slot, table)) {
      free(table);
      return false;
    }
  }
  table->entries[key - g_keys] = {key->generation, value};
  return true;
}
