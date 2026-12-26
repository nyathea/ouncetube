// Switch 2: heap, log, crash report, code mapping, and the screen thread.
#include "platform.h"
#include "platform_background.h"
#include "platform_window.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <switch.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <string>
#include <vector>

#include "background.h"
#include "find_root.h"
#include "forwarder.h"
#include "image.h"
#include "input.h"
#include "keyboard.h"
#include "leave.h"
#include "memory.h"
#include "platform_media.h"
#include "settings.h"
#include "show_keyboard.h"
#include "starboard/common/log.h"
#include "starboard/thread.h"
#include "update.h"

#define ROOT "/switch/ouncetube"
#define OLD_ROOT "/switch/cobalt-ounce"  // Until 0.11.

int CobaltMain(int argc, char** argv);

namespace {
constexpr u64 kHeapKeep = 3ULL << 30;
u64 g_whole_heap;  // The size before we returned most of it.
std::string g_root = ROOT;
FILE* g_log;
std::mutex g_log_mutex;
bool g_unsaved;
int g_lines;
std::string g_screen;  // Text that the main thread has yet to print.
std::atomic<bool> g_finished;
// The text console and EGL cannot have the screen at the same time. Cobalt
// asks for it, and the main thread, which prints, lets go.
enum { kText, kWanted, kGiven };
std::atomic<int> g_display{kText};
std::atomic<u64> g_image_base, g_image_end;
int g_argc;
char** g_argv;

void SaveLog() {  // With g_log_mutex.
  if (!g_log || !g_unsaved) return;
  fflush(g_log);
  fsync(fileno(g_log));
  g_unsaved = false;
}

void* RunCobalt(void*) {
  PlatformThreadStarted(kSbThreadPriorityNormal);
  CobaltMain(g_argc, g_argv);
  g_finished = true;
  return nullptr;
}

void LogAddress(const char* name, u64 address) {
  const u64 base = g_image_base;
  if (base && address >= base && address < g_image_end) {
    fprintf(g_log, "  %-4s libcobalt+0x%lx\n", name, address - base);
  } else {
    fprintf(g_log, "  %-4s 0x%lx (loader main at 0x%lx)\n", name, address, reinterpret_cast<u64>(&CobaltMain));
  }
}

// For bug reports.
void LogConsole() {
  // On Switch 2 hosversionGet() always says 20.0.0.
  SetSysFirmwareVersion firmware = {};
  Result rc = setsysInitialize();
  if (R_SUCCEEDED(rc)) {
    rc = setsysGetFirmwareVersion(&firmware);
    setsysExit();
  }
  char version[32] = "unknown";
  if (R_SUCCEEDED(rc)) snprintf(version, sizeof(version), "%u.%u.%u", firmware.major, firmware.minor, firmware.micro);
  std::string loader;
  if (const char* info = envGetLoaderInfo()) loader.assign(info, strnlen(info, std::min<u64>(envGetLoaderInfoSize(), 64)));
  SB_LOG(INFO) << "Firmware " << version
               << ", " << (hosversionIsKaiHEN() ? "kaiHEN" : "not kaiHEN") << ", loader: "
               << (loader.empty() ? "no name" : loader);
}

// The console suspends the app behind the HOME Menu, and while it sleeps. With
// background play on, the plugin has the sound then.
void LogSuspended() {
  static u64 last;
  const u64 now = armGetSystemTick(), ms = armTicksToNs(now - last) / 1'000'000;
  if (last && ms > 1000) SB_LOG(INFO) << "Stood still for " << ms << " ms: the HOME Menu, sleep or the keyboard";
  last = now;
}

uint32_t ReadController(PadState* pad) {
  static uint32_t stick;
  static const struct { u64 from; uint32_t to; } kButtons[] = {
      {HidNpadButton_Up, kInputUp}, {HidNpadButton_Down, kInputDown}, {HidNpadButton_Left, kInputLeft},
      {HidNpadButton_Right, kInputRight}, {HidNpadButton_A, kInputA}, {HidNpadButton_B, kInputB},
      {HidNpadButton_X, kInputX}, {HidNpadButton_Y, kInputY}, {HidNpadButton_L, kInputL}, {HidNpadButton_R, kInputR},
      {HidNpadButton_ZL, kInputZL}, {HidNpadButton_ZR, kInputZR}, {HidNpadButton_Plus, kInputPlus},
      {HidNpadButton_Minus, kInputMinus}, {HidNpadButton_StickL, kInputStickL}, {HidNpadButton_StickR, kInputStickR}};
  padUpdate(pad);
  const u64 buttons = padGetButtons(pad);
  uint32_t held = 0;
  for (const auto& b : kButtons)
    if (buttons & b.from) held |= b.to;
  // Either stick moves. The left one counts first.
  const uint32_t previous = stick;
  stick = 0;
  for (unsigned i = 0; i < 2 && !stick; ++i) {
    const HidAnalogStickState s = padGetStickPos(pad, i);
    stick = InputStickDirection(s.x / 32767.0f, s.y / 32767.0f, previous);
  }
  return held | stick;
}

// `ignore` stays true until no finger is left.
void ReadTouch(bool* ignore) {
  static InputTapState taps;
  HidTouchScreenState state{};
  InputFinger fingers[16];
  int count = 0;
  if (hidGetTouchScreenStates(&state, 1))
    for (; count < state.count && count < 16; ++count)
      fingers[count] = {state.touches[count].finger_id, state.touches[count].x, state.touches[count].y};
  if (!count) *ignore = false;
  if (*ignore) return;
  float x, y;
  if (taps.Update(fingers, count, &x, &y)) InputTap(x, y);
}
}  // namespace

extern "C" {
// hbloader gives nearly all memory to the heap. Return most of it, for
// svcMapPhysicalMemory. Leave() takes it back.
void __libnx_initheap(void) {
  extern char *fake_heap_start, *fake_heap_end;
  void* address = nullptr;
  if (!envHasHeapOverride()) {
    if (R_FAILED(svcSetHeapSize(&address, kHeapKeep)))
      diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_HeapAllocFailed));
    fake_heap_start = static_cast<char*>(address);
    fake_heap_end = fake_heap_start + kHeapKeep;
    return;
  }
  const u64 start = reinterpret_cast<u64>(envGetHeapOverrideAddr());
  u64 end = start + envGetHeapOverrideSize(), base = 0;
  svcGetInfo(&base, InfoType_HeapRegionAddress, CUR_PROCESS_HANDLE, 0);
  MemoryInfo m;
  u32 page;
  u64 top = end;
  while (R_SUCCEEDED(svcQueryMemory(&m, &page, top)) && m.type == MemType_Heap) top = m.addr + m.size;
  const u64 keep = (start - base + kHeapKeep + 0x1FFFFF) & ~0x1FFFFFULL;
  if (base && start >= base && top == end && base + keep < end && R_SUCCEEDED(svcSetHeapSize(&address, keep))) {
    g_whole_heap = end - base;
    end = base + keep;
  }
  fake_heap_start = reinterpret_cast<char*>(start);
  fake_heap_end = reinterpret_cast<char*>(end);
}

alignas(16) u8 __nx_exception_stack[0x8000];
u64 __nx_exception_stack_size = sizeof(__nx_exception_stack);

void __libnx_exception_handler(ThreadExceptionDump* dump) {
  if (g_log) {
    fprintf(g_log, "\nCRASH: error 0x%x, fault address 0x%lx\n", dump->error_desc, dump->far.x);
    LogAddress("pc", dump->pc.x);
    LogAddress("lr", dump->lr.x);
    u64 frame = dump->fp.x;
    for (int i = 0; i < 24 && frame && !(frame & 7); ++i) {
      MemoryInfo m;
      u32 page;
      if (R_FAILED(svcQueryMemory(&m, &page, frame)) || !(m.perm & Perm_R) || frame + 16 > m.addr + m.size) break;
      const u64* pair = reinterpret_cast<const u64*>(frame);
      LogAddress("from", pair[1]);
      if (pair[0] <= frame) break;
      frame = pair[0];
    }
    fflush(g_log);
    fsync(fileno(g_log));
  }
  svcExitProcess();
}
}  // extern "C"

void PlatformLog(const char* text) {
  std::lock_guard<std::mutex> lock(g_log_mutex);
  if (g_log) {
    fputs(text, g_log);
    g_unsaved = true;
    // Every early line may be the last one. Later the main thread saves.
    if (++g_lines <= 100) SaveLog();
  }
  if (g_screen.size() < 16384) g_screen += text;
}

const char* PlatformRoot() { return g_root.c_str(); }
const char* PlatformRomFiles() { return "romfs:"; }
std::string PlatformAppFile() {
  std::string path = g_argc > 0 && g_argv[0] ? g_argv[0] : "";
  if (path.compare(0, 5, "sdmc:") == 0) path.erase(0, 5);
  return path[0] == '/' ? path : "";
}

bool PlatformInitialize() {
  // Next to the NRO first, wherever that is. Cobalt needs paths that start
  // with a slash; without a device name they are on the SD card.
  std::vector<std::string> directories;
  const std::string app = PlatformAppFile();
  SB_LOG(INFO) << "Started as " << app;
  if (!app.empty()) directories.push_back(app.substr(0, app.rfind('/')));
  for (const char* other : {ROOT, ROOT "/ouncetube", "/switch", OLD_ROOT})
    if (directories.empty() || directories[0] != other) directories.push_back(other);
  const Result rc = romfsMountSelf("romfs");
  if (R_FAILED(rc)) {
    SB_LOG(ERROR) << "Cannot read the files inside ouncetube.nro. Copy it again: " << 2000 + R_MODULE(rc) << "-" << R_DESCRIPTION(rc);
    return false;
  }
  const std::string root = FindRoot(directories);
  if (root.empty()) return false;
  g_root = root;
  MoveSavedData(OLD_ROOT, root);
  return true;
}
void PlatformFinish() {}
void PlatformThreadEnd() { svcExitThread(); }

namespace {
// Before JavaScript, layout and decoding of pictures, after sound and video.
void RaiseForDrawing(const char* name) {
  const Result rc = svcSetThreadPriority(CUR_THREAD_HANDLE, 0x30);
  SB_LOG(INFO) << "Drawing first: " << name << (R_SUCCEEDED(rc) ? "" : ", refused");
}

// The thread that the driver starts with a context does the drawing thread's
// OpenGL work, which that one waits for.
thread_local bool t_creating_context;
struct DriverThread {
  void* (*entry)(void*);
  void* argument;
};
void* RunDriverThread(void* context) {
  const DriverThread thread = *static_cast<DriverThread*>(context);
  delete static_cast<DriverThread*>(context);
  RaiseForDrawing("driver");
  return thread.entry(thread.argument);
}
}  // namespace

extern "C" int __real_pthread_create(pthread_t*, const pthread_attr_t*, void* (*)(void*), void*);
extern "C" int __wrap_pthread_create(pthread_t* thread, const pthread_attr_t* attributes, void* (*entry)(void*),
                                     void* argument) {
  if (!t_creating_context) return __real_pthread_create(thread, attributes, entry, argument);
  auto* start = new DriverThread{entry, argument};
  const int result = __real_pthread_create(thread, attributes, &RunDriverThread, start);
  if (result) delete start;
  return result;
}
void PlatformCreatingContext(bool creating) { t_creating_context = creating; }

void PlatformThreadStarted(int priority) {
  // One priority for nearly all: only 0x3B is time-sliced by the kernel.
  // Cobalt asks for the highest for the thread that draws, which waits for
  // the screen most of the time. Threads start on the default core; allow
  // every core the process may use.
  if (priority == kSbThreadPriorityRealTime) RaiseForDrawing("Cobalt");
  static std::atomic<unsigned> next;
  u64 allowed = 0;
  if (R_FAILED(svcGetInfo(&allowed, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0)) || !allowed) return;
  unsigned core;
  do core = next++ % 64; while (!(allowed >> core & 1));
  svcSetThreadCoreMask(CUR_THREAD_HANDLE, core, static_cast<u32>(allowed));
}

void* PlatformAllocateImage(size_t size) { return aligned_alloc(0x1000, size); }

uint8_t* PlatformMapImage(uint8_t* memory, size_t file_size, size_t bss_size, size_t) {
  Result rc = ldrRoInitialize();
  u64 base = 0;
  if (R_SUCCEEDED(rc)) {
    const u64 address = reinterpret_cast<u64>(memory);
    rc = ldrRoLoadNro(&base, address, file_size, bss_size ? address + file_size : 0, bss_size);
  }
  if (R_FAILED(rc)) {
    SB_LOG(ERROR) << "ldr:ro refused the image: " << 2000 + R_MODULE(rc) << "-" << R_DESCRIPTION(rc);
    return nullptr;
  }
  g_image_end = base + file_size + bss_size;
  g_image_base = base;
  return reinterpret_cast<uint8_t*>(base);
}

constexpr int kHandheldWidth = 1920, kHandheldHeight = 1080;

// Follows the dock and the TV settings.
static bool ScreenSize(int* width, int* height) {
  u32 w = 0, h = 0;
  if (R_FAILED(nwindowGetDimensions(nwindowGetDefault(), &w, &h)) || !w || !h) return false;
  *width = w;
  *height = h;
  return true;
}

void* PlatformOpenWindow(int* width, int* height) {
  int text = kText;
  if (g_display.compare_exchange_strong(text, kWanted)) {
    while (g_display != kGiven) svcSleepThread(1'000'000);
    // Docked: what the console's TV settings say, up to 3840x2160.
    Result rc = nwindowSetModeDimensions(nwindowGetDefault(), kHandheldWidth, kHandheldHeight, 0, 0);
    if (R_FAILED(rc)) {
      SB_LOG(ERROR) << "nwindowSetModeDimensions: " << 2000 + R_MODULE(rc) << "-" << R_DESCRIPTION(rc);
      nwindowSetDimensions(nwindowGetDefault(), kHandheldWidth, kHandheldHeight);
    }
    if (HighRefreshRate()) {  // Each refresh gets a frame, at the highest rate that there is.
      rc = nwindowSetFrameRates(nwindowGetDefault(), 0, 0, true);
      if (R_FAILED(rc)) SB_LOG(ERROR) << "nwindowSetFrameRates: " << 2000 + R_MODULE(rc) << "-" << R_DESCRIPTION(rc);
    }
  }
  const bool docked = appletGetOperationMode() == AppletOperationMode_Console;
  SB_LOG(INFO) << (docked ? "Docked" : "Handheld");
  VideoSetDocked(docked);
  if (!ScreenSize(width, height)) {
    *width = kHandheldWidth;
    *height = kHandheldHeight;
  }
  return nwindowGetDefault();
}

// Back to hbloader, which opens the homebrew menu, or to the HOME Menu if a
// forwarder started the app. hbloader expects its memory and an
// app without threads; it pauses those that are left. If anything here hangs or
// crashes, the app closes and the HOME Menu comes instead.
static Thread g_watchdog;
static UEvent g_left;
static bool g_watched;
static u64 g_patience = 5'000'000'000;
static void Watch(void*) {
  if (R_FAILED(waitSingle(waiterForUEvent(&g_left), g_patience))) svcExitProcess();
}
extern "C" void __real___nx_win_exit(void);
extern "C" void __wrap___nx_win_exit(void) {  // The last step that could hang.
  __real___nx_win_exit();
  if (!g_watched) return;
  ueventSignal(&g_left);
  threadWaitForExit(&g_watchdog);
  threadClose(&g_watchdog);
}

// hbloader then starts it in place of the menu.
static void StartAgain() {
  const std::string path = "sdmc:" + PlatformAppFile();
  const bool can = envHasNextLoad() && R_SUCCEEDED(envSetNextLoad(path.c_str(), ("\"" + path + "\"").c_str()));
  SB_LOG(INFO) << (can ? "Starting " : "The loader cannot start ") << path;
}

extern "C" u32 __nx_applet_exit_mode;

// Whether the loader ends the process when we return, instead of opening the menu.
static bool LoaderEnds() {
  const std::string app = PlatformAppFile();
  MemoryInfo info;
  u32 page;
  for (u64 at = 0; R_SUCCEEDED(svcQueryMemory(&info, &page, at)); at = info.addr + info.size) {
    // The data of the process's program. Ours is that of a module.
    if (info.type == MemType_CodeMutable && (info.perm & Perm_R) && ForwarderEnds(reinterpret_cast<void*>(info.addr), info.size, app)) return true;
    if (info.addr + info.size <= at) break;
  }
  return false;
}

[[noreturn]] static void Leave(pthread_t cobalt) {
  ueventCreate(&g_left, false);
  if (!access((g_root + "/update/ready").c_str(), F_OK)) g_patience = 60'000'000'000;
  g_watched = R_SUCCEEDED(threadCreate(&g_watchdog, Watch, nullptr, nullptr, 0x4000, 0x2B, -2)) &&
              R_SUCCEEDED(threadStart(&g_watchdog));
  pthread_join(cobalt, nullptr);
  BackgroundLeave(!UpdateRestart());
  const int left = LeaveEndThreads(1'000'000);
  PlatformPluginClose();  // The menu runs in this process, and would keep them.
  const bool home = LoaderEnds() && !UpdateRestart();
  SB_LOG(INFO) << "Back to the " << (home ? "HOME Menu, " : "homebrew menu, ") << left << " threads left";
  MemoryReleaseAll();
  PlatformVideoPlaying(false);
  PlatformMicrophoneClose();
  void* address = nullptr;
  const Result rc = g_whole_heap ? svcSetHeapSize(&address, g_whole_heap) : 0;
  if (R_FAILED(rc)) SB_LOG(ERROR) << "The heap stays small: " << 2000 + R_MODULE(rc) << "-" << R_DESCRIPTION(rc);
  {
    std::lock_guard<std::mutex> lock(g_log_mutex);
    SaveLog();
    if (g_log) fclose(g_log);
    g_log = nullptr;
  }
  if (R_FAILED(rc)) svcExitProcess();  // The menu would use memory that is not there.
  if (g_display == kText) consoleExit(nullptr);
  // The process goes on, and with it any open file, which could not be opened
  // again for writing.
  fclose(stderr);
  for (int file = 3; file < 1024; ++file) close(file);
  romfsUnmount("romfs");
  // Now that ouncetube.nro is closed.
  g_log = fopen("sdmc:" ROOT "/cobalt.log", "a");
  UpdateInstall(g_root + "/update");
  if (UpdateRestart()) StartAgain();
  if (g_log) fclose(g_log);
  g_log = nullptr;
  socketExit();
  nifmExit();
  if (home) __nx_applet_exit_mode = 1;  // Asks the console to close the app, so that it is no crash.
  _exit(0);  // Without the destructors of globals, as Cobalt's are not run either.
}

int main(int argc, char** argv) {
  g_argc = argc;
  g_argv = argv;
  consoleInit(nullptr);
  mkdir("sdmc:/switch", 0777);
  mkdir("sdmc:" ROOT, 0777);
  unlink("sdmc:" ROOT "/cobalt-previous.log");
  rename("sdmc:" ROOT "/cobalt.log", "sdmc:" ROOT "/cobalt-previous.log");
  g_log = fopen("sdmc:" ROOT "/cobalt.log", "w");
  chdir("sdmc:/");
  // The GPU driver's messages. Its own file, as its writes do not use our lock.
  if (freopen("sdmc:" ROOT "/gpu.log", "w", stderr)) setvbuf(stderr, nullptr, _IOLBF, 0);
  PlatformLog("OunceTube " VERSION "\n");
  LogConsole();
  consoleUpdate(nullptr);
  // The app did not close after it got an update, as when HOME closed it. The
  // old one runs now, so the new one has to start.
  const std::string app = PlatformAppFile();
  for (const std::string& root : {app.substr(0, app.rfind('/')), std::string(ROOT)}) {
    if (app.empty() || !UpdateInstall(root + "/update")) continue;
    StartAgain();
    SaveLog();
    fclose(g_log);
    consoleExit(nullptr);
    return 0;
  }

  SocketInitConfig sockets = *socketGetDefaultInitConfig();
  sockets.num_bsd_sessions = 8;
  Result rc = socketInitialize(&sockets);
  if (R_FAILED(rc)) rc = socketInitializeDefault();
  if (R_FAILED(rc)) SB_LOG(ERROR) << "No network: " << 2000 + R_MODULE(rc) << "-" << R_DESCRIPTION(rc);
  nifmInitialize(NifmServiceType_User);

  pthread_attr_t attributes;
  pthread_attr_init(&attributes);
  pthread_attr_setstacksize(&attributes, 8 << 20);
  pthread_t thread;
  if (pthread_create(&thread, &attributes, RunCobalt, nullptr)) {
    PlatformLog("Cannot start Cobalt's thread\n");
    SaveLog();
    svcExitProcess();
  }

  // Every controller counts, and works as the same one.
  padConfigureInput(8, HidNpadStyleSet_NpadStandard);
  PadState pad;
  padInitializeAny(&pad);
  hidInitializeTouchScreen();
  bool told = false;
  unsigned frame = 0;
  // The screen stays black until Cobalt draws, normally for half a second. Only
  // if that fails or takes 10 seconds does it show the log's last lines.
  constexpr unsigned kShowAfter = 10 * 60;
  constexpr size_t kShownText = 2400;  // Less than the screen holds.
  bool shown = false;
  std::string unshown;
  // What closed the keyboard is not for the page, and + would close the app.
  uint32_t ignored_buttons = 0;
  bool ignore_touch = false;
  while (appletMainLoop()) {
    if (g_finished && !told) {
      PlatformLog("\nFinished. Press + to go back.\n");
      told = true;
    }
    std::string text;
    {
      std::lock_guard<std::mutex> lock(g_log_mutex);
      text.swap(g_screen);
      if (++frame % 15 == 0) SaveLog();
    }
    if (g_display == kWanted) {
      consoleExit(nullptr);
      g_display = kGiven;
    }
    if (g_display == kGiven) {
      if (g_finished) Leave(thread);  // The user chose to exit.
      LogSuspended();
      std::string typed;
      if (KeyboardWanted(&typed)) {
        InputUpdate(0);
        ShowKeyboard(typed);
        ignored_buttons = ~0u;
        ignore_touch = true;
      }
      const uint32_t held = ReadController(&pad);
      ignored_buttons &= held;
      InputUpdate(held & ~ignored_buttons);
      ReadTouch(&ignore_touch);
      int width, height;
      if (SbWindowIsValid(CurrentWindow()) && ScreenSize(&width, &height)) WindowResized(width, height, appletGetOperationMode() == AppletOperationMode_Console);
      svcSleepThread(16'000'000);
      continue;
    }
    if (told) {
      padUpdate(&pad);
      if (padGetButtonsDown(&pad) & HidNpadButton_Plus) Leave(thread);
    }
    if (shown) {
      fputs(text.c_str(), stdout);
    } else {
      unshown += text;
      if (unshown.size() > kShownText) {
        const size_t line = unshown.find('\n', unshown.size() - kShownText);
        unshown.erase(0, line == std::string::npos ? unshown.size() - kShownText : line + 1);
      }
      if (told || frame >= kShowAfter) {
        printf("OunceTube " VERSION "%s\nLog: sdmc:" ROOT "/cobalt.log\n\n%s", told ? " could not start" : " is still starting", unshown.c_str());
        shown = true;
      }
    }
    consoleUpdate(nullptr);
  }
  // The console wants it to end: closed in the HOME Menu, or for a game.
  SB_LOG(INFO) << "Closed by the console";
  BackgroundLeave(!UpdateRestart());
  {
    std::lock_guard<std::mutex> lock(g_log_mutex);
    SaveLog();
  }
  svcExitProcess();
}
