#pragma once
#include <sys/socket.h>
extern "C" ssize_t SendTo(int fd, const void* data, size_t size, int flags, const sockaddr* address, socklen_t length);
