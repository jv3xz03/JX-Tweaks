/*
ipc.c

By Jv3xz0

03-19-2000
*/

#include "jx.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

static int fillAddr(struct sockaddr_un *a, const char *path) {
  memset(a, 0, sizeof *a);
  a->sun_family = AF_UNIX;
  if (strlen(path) >= sizeof a->sun_path) return -1;
  strcpy(a->sun_path, path);
  return 0;
}

int ipcListen(const char *path) {
  struct sockaddr_un a;
  int fd;
  if (fillAddr(&a, path)) return -1;
  unlink(path);
  fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return -1;
  if (bind(fd, (struct sockaddr *)&a, sizeof a) < 0 || chmod(path, 0600) < 0 || listen(fd, 8) < 0) {
    close(fd);
    return -1;
  }
  return fd;
}

static int peerAllowed(int fd) {
  struct ucred cr;
  socklen_t len = sizeof cr;
  if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cr, &len) < 0) return 0;
  return cr.uid == 0 || cr.uid == geteuid();
}

static int writeAll(int fd, const char *s, size_t n) {
  size_t off = 0;
  while (off < n) {
    ssize_t w = write(fd, s + off, n - off);
    if (w < 0) {
      if (errno == EINTR) continue;
      return -1;
    }
    off += (size_t)w;
  }
  return 0;
}

int ipcServeOne(int lfd, char *(*handler)(const char *, void *), void *arg) {
  int fd = accept4(lfd, NULL, NULL, SOCK_CLOEXEC);
  char req[512], *resp;
  size_t got = 0;
  int64_t dl = nowMs() + 1000;
  if (fd < 0) return -1;
  if (!peerAllowed(fd)) {
    close(fd);
    logError("IPC rejected: peer is not root");
    return -1;
  }
  while (got + 1 < sizeof req && !memchr(req, '\n', got)) {
    struct pollfd p = { fd, POLLIN, 0 };
    int64_t left = dl - nowMs();
    ssize_t r;
    if (left <= 0 || poll(&p, 1, (int)left) <= 0) break;
    r = read(fd, req + got, sizeof req - 1 - got);
    if (r <= 0) break;
    got += (size_t)r;
  }
  req[got] = 0;
  {
    char *nl = strchr(req, '\n');
    if (nl) *nl = 0;
  }
  resp = handler(req, arg);
  if (resp) {
    writeAll(fd, resp, strlen(resp));
    free(resp);
  }
  close(fd);
  return 0;
}

int ipcRequest(const char *path, const char *req, char *out, size_t n, int timeoutMs) {
  struct sockaddr_un a;
  int fd;
  size_t got = 0;
  int64_t dl = nowMs() + timeoutMs;
  char line[600];
  if (fillAddr(&a, path)) return -1;
  fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return -1;
  if (connect(fd, (struct sockaddr *)&a, sizeof a) < 0) {
    close(fd);
    return -1;
  }
  snprintf(line, sizeof line, "%s\n", req);
  if (writeAll(fd, line, strlen(line))) {
    close(fd);
    return -1;
  }
  while (got + 1 < n) {
    struct pollfd p = { fd, POLLIN, 0 };
    int64_t left = dl - nowMs();
    ssize_t r;
    if (left <= 0 || poll(&p, 1, (int)left) <= 0) break;
    r = read(fd, out + got, n - 1 - got);
    if (r <= 0) break;
    got += (size_t)r;
  }
  out[got] = 0;
  close(fd);
  return (int)got;
}
