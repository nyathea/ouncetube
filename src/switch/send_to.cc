// Horizon's network code is BSD's, which refuses an address on a connected UDP
// socket, even the connected one. Linux allows it, and Cobalt's QUIC does it.
#include <errno.h>
#include <sys/socket.h>

#include "send_to.h"

ssize_t SendTo(int fd, const void* data, size_t size, int flags, const sockaddr* address, socklen_t length) {
  const ssize_t sent = sendto(fd, data, size, flags, address, length);
  return sent < 0 && errno == EISCONN && address ? send(fd, data, size, flags) : sent;
}
