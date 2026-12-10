// watchdog_posix.cpp — watchdog_host over SIGALRM, fault and interrupt signals.
#include "watchdog_host.h"

#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

#if !defined(__ANDROID__) && (defined(__GLIBC__) || defined(__linux__))
#include <execinfo.h>
#define HAVE_BACKTRACE 1
#endif

namespace psx::platform::watchdog_host {

namespace {

// SANCTIONED SIGNAL-HANDLER EXCEPTION: a handler receives no context.
Reporters s_reporters;

void onAlarm(int) {
  s_reporters.expired();
}

void onFault(int sig) {
  char line[] = "[watchdog] signal = 00\n";
  line[20] = static_cast<char>('0' + (sig / 10) % 10);
  line[21] = static_cast<char>('0' + sig % 10);
  s_reporters.fault(line, sizeof(line) - 1);
}

void onInterrupt(int) {
  s_reporters.interrupt();
}

void backtraceTo(int fd) {
#ifdef HAVE_BACKTRACE
  void *frames[64];
  const int count = backtrace(frames, 64);
  backtrace_symbols_fd(frames, count, fd); // async-signal-safe, unlike backtrace_symbols
#else
  (void)fd;
#endif
}

bool writeAll(int fd, const char *bytes, std::size_t length) {
  while (length > 0) {
    const ssize_t written = write(fd, bytes, length);
    if (written <= 0) {
      return false;
    }
    bytes += written;
    length -= static_cast<std::size_t>(written);
  }
  return true;
}

int create(const char *path) {
  return open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
}

void handle(int sig, void (*handler)(int)) {
  struct sigaction action = {};
  action.sa_handler = handler;
  sigaction(sig, &action, nullptr);
}

} // namespace

void install(const Reporters &reporters) {
  s_reporters = reporters;
  handle(SIGSEGV, onFault);
  handle(SIGABRT, onFault);
  handle(SIGBUS, onFault);
  handle(SIGINT, onInterrupt);
  handle(SIGTERM, onInterrupt);
  handle(SIGALRM, onAlarm);
}

void arm(unsigned seconds) {
  alarm(seconds);
}

void writeError(const char *text, std::size_t length) {
  (void)!write(2, text, length);
}

void writeBacktrace() {
  backtraceTo(2);
}

bool writeReport(const PathChar *path, const char *text, std::size_t length) {
  const int fd = create(path);
  if (fd < 0) {
    return false;
  }
  const bool written = writeAll(fd, text, length);
  backtraceTo(fd);
  close(fd);
  return written;
}

bool copyTail(const PathChar *from, const PathChar *to, std::uint64_t limit) {
  const int in = open(from, O_RDONLY | O_CLOEXEC);
  if (in < 0) {
    return false;
  }
  struct stat info = {};
  if (fstat(in, &info) != 0 || (static_cast<std::uint64_t>(info.st_size) > limit &&
                                lseek(in, info.st_size - static_cast<off_t>(limit), SEEK_SET) < 0)) {
    close(in);
    return false;
  }
  const int out = create(to);
  if (out < 0) {
    close(in);
    return false;
  }
  char buffer[16384];
  bool copied = true;
  for (ssize_t got; copied && (got = read(in, buffer, sizeof buffer)) != 0;) {
    copied = got > 0 && writeAll(out, buffer, static_cast<std::size_t>(got));
  }
  close(out);
  close(in);
  return copied;
}

bool moveFile(const PathChar *from, const PathChar *to) {
  return rename(from, to) == 0;
}

void removeFile(const PathChar *path) {
  unlink(path);
}

void removeDirectory(const PathChar *path) {
  rmdir(path);
}

} // namespace psx::platform::watchdog_host
