// Linux test bed: runs the same image and Starboard code as the console.
#include "platform.h"

#include <dirent.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <string>

#include "background.h"
#include "crash.h"
#include "image.h"
#include "keys.h"
#include "leave.h"
#include "starboard/common/log.h"
#include "update.h"

bool PlatformInitialize() {
  signal(SIGPIPE, SIG_IGN);
  UpdateInstall(std::string(PlatformRoot()) + "/update");
  StartKeys();
  return true;
}
// What the console's loader would find when we return to it.
void PlatformFinish() {
  BackgroundLeave(!UpdateRestart());
  SB_LOG(INFO) << LeaveEndThreads(1'000'000) << " of Cobalt's threads did not end";
  int count = 0;
  if (DIR* tasks = opendir("/proc/self/task")) {
    while (const dirent* task = readdir(tasks)) {
      const int id = atoi(task->d_name);
      if (!id || id == getpid()) continue;
      char name[64] = "";
      if (FILE* f = fopen((std::string("/proc/self/task/") + task->d_name + "/comm").c_str(), "r")) {
        if (!fgets(name, sizeof(name), f)) name[0] = 0;
        fclose(f);
      }
      name[strcspn(name, "\n")] = 0;
      SB_LOG(INFO) << "Thread left: " << name;
      ++count;
    }
    closedir(tasks);
  }
  SB_LOG(INFO) << count << " threads left";
  if (UpdateInstall(std::string(PlatformRoot()) + "/update") && UpdateRestart()) SB_LOG(INFO) << "Starting the new version";
}
void PlatformThreadStarted(int) {}
void PlatformThreadEnd() {
  for (;;) syscall(SYS_exit, 0);
}
void PlatformCreatingContext(bool) {}
const char* PlatformRoot() {
  const char* root = getenv("COBALT_ROOT");
  return root ? root : "/cobalt";
}
const char* PlatformRomFiles() {
  const char* files = getenv("COBALT_ROM_FILES");
  return files ? files : "/romfs";
}
void PlatformLog(const char* text) {
  if (write(2, text, strlen(text)) < 0) return;
}
void* PlatformAllocateImage(size_t size) {
  void* p = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  return p == MAP_FAILED ? nullptr : p;
}
uint8_t* PlatformMapImage(uint8_t* memory, size_t file_size, size_t bss_size, size_t text_size) {
  const size_t size = file_size + bss_size;
  if (mprotect(memory, text_size, PROT_READ | PROT_EXEC)) return nullptr;
  InstallCrashReport(memory, size);
  __builtin___clear_cache(reinterpret_cast<char*>(memory), reinterpret_cast<char*>(memory + text_size));
  return memory;
}

int CobaltMain(int argc, char** argv);
int main(int argc, char** argv) { return CobaltMain(argc, argv); }
