// SPDX-License-Identifier: MPL-2.0
#include "link.hpp"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "nbt/app/log.hpp"

namespace track {
namespace {

bool address(const char* path, struct sockaddr_un* out) {
  memset(out, 0, sizeof(*out));
  out->sun_family = AF_UNIX;
  if (strlen(path) >= sizeof(out->sun_path)) return false;
  snprintf(out->sun_path, sizeof(out->sun_path), "%s", path);
  return true;
}

void unblock(int fd) {
  const int flags = fcntl(fd, F_GETFL, 0);
  if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);
  int size = 512 * 1024;
  setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &size, sizeof(size));
  setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &size, sizeof(size));
}

#ifdef MSG_NOSIGNAL
const int kSendFlags = MSG_NOSIGNAL;
#else
const int kSendFlags = 0;
#endif

}  // namespace

ServiceLink::ServiceLink()
    : listen_fd_(-1), client_(-1), out_(NULL), out_size_(0), out_done_(0), in_n_(0) {
  path_[0] = 0;
}

ServiceLink::~ServiceLink() { stop(); }

bool ServiceLink::start(const char* data_dir) {
  if (!data_dir || !*data_dir) return false;
  snprintf(path_, sizeof(path_), "%s/service.sock", data_dir);
  struct sockaddr_un addr;
  if (!address(path_, &addr)) return false;
  out_ = static_cast<uint8_t*>(malloc(sizeof(Picture)));
  if (!out_) return false;
  const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
  if (fd < 0) return false;
  unlink(path_);  // a socket an earlier service left
  if (bind(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0 || listen(fd, 1) != 0) {
    nbt::app::log_info("service: no socket (errno %d)", errno);
    close(fd);
    return false;
  }
  unblock(fd);
  listen_fd_ = fd;
  return true;
}

void ServiceLink::drop() {
  if (client_ >= 0) close(client_);
  client_ = -1;
  out_size_ = out_done_ = 0;
  in_n_ = 0;
}

void ServiceLink::stop() {
  drop();
  if (listen_fd_ >= 0) {
    close(listen_fd_);
    unlink(path_);
  }
  listen_fd_ = -1;
  free(out_);
  out_ = NULL;
}

bool ServiceLink::next(Event* event) {
  if (listen_fd_ < 0) return false;
  const int fresh = accept(listen_fd_, NULL, NULL);
  if (fresh >= 0) {  // the newest screen process is the one served
    drop();
    client_ = fresh;
    unblock(client_);
    nbt::app::log_info("service: the screen is here");
  }
  while (client_ >= 0) {
    const ssize_t n = recv(client_, in_ + in_n_, sizeof(in_) - in_n_, 0);
    if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
      nbt::app::log_info("service: the screen left");
      drop();
      return false;
    }
    if (n < 0) return false;
    in_n_ += static_cast<size_t>(n);
    if (in_n_ < sizeof(in_)) continue;
    in_n_ = 0;
    memcpy(event, in_, sizeof(*event));
    if (event->magic == Picture::kMagic) return true;
    nbt::app::log_info("service: not the screen's words");
    drop();
  }
  return false;
}

void ServiceLink::send(const Picture& picture) {
  if (client_ < 0 || !out_) return;
  if (out_done_ >= out_size_) {  // nothing on its way: this one goes
    memcpy(out_, &picture, sizeof(picture));
    out_size_ = sizeof(picture);
    out_done_ = 0;
  }
  while (out_done_ < out_size_) {
    const ssize_t n = ::send(client_, out_ + out_done_, out_size_ - out_done_, kSendFlags);
    if (n > 0) {
      out_done_ += static_cast<size_t>(n);
    } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
      return;  // the rest at the next call
    } else {
      nbt::app::log_info("service: the screen left");
      drop();
      return;
    }
  }
}

void ServiceLink::wait(int ms) {
  fd_set set;
  FD_ZERO(&set);
  int top = -1;
  if (listen_fd_ >= 0) {
    FD_SET(listen_fd_, &set);
    top = listen_fd_;
  }
  if (client_ >= 0) {
    FD_SET(client_, &set);
    if (client_ > top) top = client_;
  }
  struct timeval tv;
  tv.tv_sec = ms / 1000;
  tv.tv_usec = (ms % 1000) * 1000;
  select(top + 1, top >= 0 ? &set : NULL, NULL, NULL, &tv);
}

ViewerLink::ViewerLink() : fd_(-1), in_(NULL), in_n_(0) { path_[0] = 0; }

ViewerLink::~ViewerLink() {
  close_now();
  free(in_);
}

void ViewerLink::set_dir(const char* data_dir) {
  snprintf(path_, sizeof(path_), "%s/service.sock", data_dir && *data_dir ? data_dir : ".");
}

bool ViewerLink::connect_now() {
  if (fd_ >= 0) return true;
  if (!in_) in_ = static_cast<uint8_t*>(malloc(sizeof(Picture)));
  struct sockaddr_un addr;
  if (!in_ || !address(path_, &addr)) return false;
  const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
  if (fd < 0) return false;
  if (connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
    close(fd);
    return false;
  }
  unblock(fd);
  fd_ = fd;
  in_n_ = 0;
  return true;
}

void ViewerLink::close_now() {
  if (fd_ >= 0) close(fd_);
  fd_ = -1;
  in_n_ = 0;
}

void ViewerLink::send(const Event& event) {
  if (fd_ < 0) return;
  // Small and rare: sent whole, or the link is given up.
  size_t done = 0;
  int tries = 0;
  while (done < sizeof(event)) {
    const ssize_t n = ::send(fd_, reinterpret_cast<const uint8_t*>(&event) + done, sizeof(event) - done, kSendFlags);
    if (n > 0) {
      done += static_cast<size_t>(n);
    } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) && ++tries < 50) {
      usleep(2000);
    } else {
      close_now();
      return;
    }
  }
}

bool ViewerLink::latest(Picture* picture) {
  bool got = false;
  while (fd_ >= 0) {
    const ssize_t n = recv(fd_, in_ + in_n_, sizeof(Picture) - in_n_, 0);
    if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
      close_now();
      break;
    }
    if (n < 0) break;
    in_n_ += static_cast<size_t>(n);
    if (in_n_ < sizeof(Picture)) continue;
    in_n_ = 0;
    uint32_t head[3];
    memcpy(head, in_, sizeof(head));
    if (head[0] != Picture::kMagic || head[1] != Picture::kVersion || head[2] != sizeof(Picture)) {
      nbt::app::log_info("screen: the service speaks another version");
      close_now();
      break;
    }
    memcpy(static_cast<void*>(picture), in_, sizeof(Picture));
    got = true;
  }
  return got;
}

}  // namespace track
