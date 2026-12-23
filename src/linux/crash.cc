// The test bed's crash report: where, and who called.
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <ucontext.h>
#include <unistd.h>

#include <initializer_list>

#include "crash.h"

namespace {
const uint8_t* g_base;
size_t g_size;

void Print(const char* name, uint64_t address) {
  char line[96];
  const uint64_t base = reinterpret_cast<uint64_t>(g_base);
  const bool inside = address >= base && address < base + g_size;
  const int n = snprintf(line, sizeof(line), "  %-4s %s0x%lx\n", name, inside ? "libcobalt+" : "", inside ? address - base : address);
  if (write(2, line, n) < 0) _exit(1);
}
void Report(int number, siginfo_t* info, void* context) {
  const mcontext_t& m = static_cast<ucontext_t*>(context)->uc_mcontext;
  Print("CRASH", number);
  Print("at", reinterpret_cast<uint64_t>(info->si_addr));
  Print("pc", m.pc);
  Print("lr", m.regs[30]);
  for (int i = 0; i < 4; ++i) Print("x", m.regs[i]);
  // Cobalt keeps no frame pointers: show what looks like return addresses.
  const uint64_t* stack = reinterpret_cast<const uint64_t*>(m.sp);
  const uint64_t base = reinterpret_cast<uint64_t>(g_base);
  for (int i = 0, shown = 0; i < 400 && shown < 24; ++i)
    if (stack[i] >= base && stack[i] < base + g_size) Print("stk", stack[i]), ++shown;
  _exit(128 + number);
}
}  // namespace

void InstallCrashReport(const uint8_t* base, size_t size) {
  g_base = base;
  g_size = size;
  struct sigaction action = {};
  action.sa_sigaction = &Report;
  action.sa_flags = SA_SIGINFO;
  for (int number : {SIGSEGV, SIGBUS, SIGILL, SIGABRT, SIGTRAP}) sigaction(number, &action, nullptr);
}
