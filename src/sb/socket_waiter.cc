// Starboard's socket waiter on poll(). Another thread wakes it through a
// loopback UDP socket, as Horizon has no pipe, eventfd or socketpair.
// A blocked poll() holds one of the few sessions with the network service, so
// a waiter without sockets waits on a condition variable instead.
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <vector>

#include "leave.h"
#include "starboard/common/log.h"
#include "starboard/common/time.h"
#include "starboard/shared/posix/socket_internal.h"
#include "starboard/socket_waiter.h"

struct SbSocketWaiterPrivate {
  struct Entry {
    void* context;
    SbSocketWaiterCallback callback;
    int interests;
    bool persistent;
    uint64_t id;  // Tells a socket that was removed and added again.
  };
  std::map<SbSocket, Entry> entries;
  uint64_t next_id = 1;
  int wake_fd = -1;
  std::mutex mutex;  // For the next three.
  std::condition_variable woken;
  int wake_ups = 0;
  bool polling = false;
  bool Open();
  bool TakeWakeUp();
  SbSocketWaiterResult Wait(int64_t duration_us);
};

bool SbSocketWaiterPrivate::Open() {
  wake_fd = socket(AF_INET, SOCK_DGRAM, 0);
  if (wake_fd < 0) return false;
  // The socket is connected to itself, so only this process's sends arrive.
  sockaddr_in address = {};
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  socklen_t length = sizeof(address);
  auto* a = reinterpret_cast<sockaddr*>(&address);
  return !bind(wake_fd, a, length) && !getsockname(wake_fd, a, &length) && !connect(wake_fd, a, length) &&
         fcntl(wake_fd, F_SETFL, fcntl(wake_fd, F_GETFL, 0) | O_NONBLOCK) != -1;
}

bool SbSocketWaiterPrivate::TakeWakeUp() {
  std::lock_guard<std::mutex> lock(mutex);
  if (!wake_ups) return false;
  --wake_ups;
  return true;
}

SbSocketWaiterResult SbSocketWaiterPrivate::Wait(int64_t duration_us) {
  LeaveWait leave([](void* waiter) { SbSocketWaiterWakeUp(static_cast<SbSocketWaiter>(waiter)); }, this);
  const int64_t start = starboard::CurrentMonotonicTime();
  const bool forever = duration_us == kSbInt64Max;
  std::vector<pollfd> fds;
  std::vector<std::pair<SbSocket, uint64_t>> sockets;
  if (entries.empty()) {
    std::unique_lock<std::mutex> lock(mutex);
    const auto ready = [this] { return wake_ups > 0; };
    if (forever) {
      woken.wait(lock, ready);
    } else if (!woken.wait_for(lock, std::chrono::microseconds(std::min<int64_t>(duration_us, 1LL << 50)), ready)) {
      return kSbSocketWaiterResultTimedOut;
    }
    --wake_ups;
    return kSbSocketWaiterResultWokenUp;
  }
  for (;;) {
    fds.assign(1, pollfd{wake_fd, POLLIN, 0});
    sockets.assign(1, {kSbSocketInvalid, 0});
    for (const auto& [socket, entry] : entries) {
      short events = 0;
      if (entry.interests & kSbSocketWaiterInterestRead) events |= POLLIN;
      if (entry.interests & kSbSocketWaiterInterestWrite) events |= POLLOUT;
      fds.push_back({socket->socket_fd, events, 0});
      sockets.push_back({socket, entry.id});
    }
    int timeout = -1;
    if (!forever) {
      const int64_t left = std::max<int64_t>(0, duration_us - (starboard::CurrentMonotonicTime() - start));
      timeout = static_cast<int>(std::min<int64_t>((left + 999) / 1000, 60 * 60 * 1000));
    }
    {
      // Ready sockets get their turn even when a wake-up is waiting.
      std::lock_guard<std::mutex> lock(mutex);
      polling = true;
      if (wake_ups) timeout = 0;
    }
    const int ready = poll(fds.data(), fds.size(), timeout);
    {
      std::lock_guard<std::mutex> lock(mutex);
      polling = false;
    }
    if (ready < 0 && errno != EINTR) {
      SB_LOG(ERROR) << "poll: " << strerror(errno);
      usleep(1000);
    }
    if (ready > 0) {
      for (size_t i = 1; i < fds.size(); ++i) {
        if (!fds[i].revents) continue;
        // A callback may have removed or replaced this one.
        auto it = entries.find(sockets[i].first);
        if (it == entries.end() || it->second.id != sockets[i].second) continue;
        const Entry entry = it->second;
        int interests = 0;
        if (fds[i].revents & (POLLIN | POLLHUP | POLLERR)) interests |= kSbSocketWaiterInterestRead;
        if (fds[i].revents & (POLLOUT | POLLHUP | POLLERR)) interests |= kSbSocketWaiterInterestWrite;
        interests &= entry.interests;
        if (!interests) continue;
        if (!entry.persistent) {
          it->first->waiter = kSbSocketWaiterInvalid;
          entries.erase(it);
        }
        entry.callback(this, sockets[i].first, entry.context, interests);
      }
      char bytes[64];
      while (fds[0].revents && recv(wake_fd, bytes, sizeof(bytes), 0) > 0) {
      }
    }
    if (TakeWakeUp()) return kSbSocketWaiterResultWokenUp;
    if (!forever && starboard::CurrentMonotonicTime() - start >= duration_us) return kSbSocketWaiterResultTimedOut;
  }
}

SbSocketWaiter SbSocketWaiterCreate() {
  auto* waiter = new SbSocketWaiterPrivate;
  if (waiter->Open()) return waiter;
  SB_LOG(ERROR) << "Socket waiter: " << strerror(errno);
  SbSocketWaiterDestroy(waiter);
  return kSbSocketWaiterInvalid;
}

bool SbSocketWaiterDestroy(SbSocketWaiter waiter) {
  if (!SbSocketWaiterIsValid(waiter)) return false;
  for (auto& [socket, entry] : waiter->entries) socket->waiter = kSbSocketWaiterInvalid;
  if (waiter->wake_fd >= 0) close(waiter->wake_fd);
  delete waiter;
  return true;
}

bool SbSocketWaiterAdd(SbSocketWaiter waiter, SbSocket socket, void* context, SbSocketWaiterCallback callback,
                       int interests, bool persistent) {
  if (!SbSocketWaiterIsValid(waiter) || !SbSocketIsValid(socket) || !callback || !interests ||
      SbSocketWaiterIsValid(socket->waiter))
    return false;
  waiter->entries[socket] = {context, callback, interests, persistent, waiter->next_id++};
  socket->waiter = waiter;
  return true;
}

bool SbSocketWaiterRemove(SbSocketWaiter waiter, SbSocket socket) {
  if (!SbSocketWaiterIsValid(waiter) || !SbSocketIsValid(socket) || socket->waiter != waiter) return false;
  socket->waiter = kSbSocketWaiterInvalid;
  return waiter->entries.erase(socket) != 0;
}

void SbSocketWaiterWait(SbSocketWaiter waiter) {
  if (SbSocketWaiterIsValid(waiter)) waiter->Wait(kSbInt64Max);
}

SbSocketWaiterResult SbSocketWaiterWaitTimed(SbSocketWaiter waiter, int64_t duration_us) {
  return SbSocketWaiterIsValid(waiter) ? waiter->Wait(std::max<int64_t>(0, duration_us)) : kSbSocketWaiterResultInvalid;
}

void SbSocketWaiterWakeUp(SbSocketWaiter waiter) {
  if (!SbSocketWaiterIsValid(waiter)) return;
  std::lock_guard<std::mutex> lock(waiter->mutex);
  ++waiter->wake_ups;
  waiter->woken.notify_one();
  if (!waiter->polling) return;
  const char byte = 1;
  // A full buffer means that poll() is already due to return.
  if (send(waiter->wake_fd, &byte, 1, 0) != 1 && errno != EAGAIN && errno != EWOULDBLOCK)
    SB_LOG(ERROR) << "Socket waiter wake-up: " << strerror(errno);
}
