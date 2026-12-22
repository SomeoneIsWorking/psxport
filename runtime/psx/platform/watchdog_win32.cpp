// watchdog_win32.cpp — watchdog_host over a timer thread, the unhandled-exception filter and the console
// control handler.
#include "failure_notice.h"
#include "watchdog_host.h"

#include <windows.h>

#include <csignal>
#include <cstdint>

namespace psx::platform::watchdog_host {

namespace {

// Process-wide like the POSIX signal state: the filter and control handler receive no context.
Reporters s_reporters;
HANDLE s_rearm = nullptr;
volatile LONG s_seconds = 0;
DWORD s_timerThread = 0;

DWORD WINAPI timerThread(void *) {
  for (;;) {
    const LONG seconds = s_seconds;
    const DWORD wait = seconds > 0 ? static_cast<DWORD>(seconds) * 1000u : INFINITE;
    if (WaitForSingleObject(s_rearm, wait) == WAIT_TIMEOUT) {
      s_reporters.expired();
    }
  }
}

void writeHex(char *digits, std::uint64_t value, int count) {
  for (int digit = 0; digit < count; ++digit) {
    digits[digit] = "0123456789ABCDEF"[(value >> (4 * (count - 1 - digit))) & 0xFu];
  }
}

LONG WINAPI onException(EXCEPTION_POINTERS *exception) {
  char line[] = "[watchdog] exception = 0x00000000\n";
  writeHex(line + 25, exception->ExceptionRecord->ExceptionCode, 8);
  s_reporters.fault(line, sizeof(line) - 1);
  failure_notice::showCrash();
  return EXCEPTION_EXECUTE_HANDLER;
}

void onAbort(int) {
  constexpr char line[] = "[watchdog] abort\n";
  s_reporters.fault(line, sizeof(line) - 1);
  failure_notice::showCrash();
}

bool writeAll(HANDLE file, const char *bytes, std::size_t length) {
  DWORD written = 0;
  return WriteFile(file, bytes, static_cast<DWORD>(length), &written, nullptr) && written == length;
}

void backtraceTo(HANDLE file) {
  // A deadline expires on the timer thread, whose own stack says nothing about the stall.
  if (GetCurrentThreadId() == s_timerThread) {
    return;
  }
  void *frames[64];
  const USHORT count = RtlCaptureStackBackTrace(2, 64, frames, nullptr);
  const auto base = reinterpret_cast<std::uint64_t>(GetModuleHandleA(nullptr));
  char line[] = "[watchdog]   exe+0x0000000000000000\n";
  for (USHORT i = 0; i < count; ++i) {
    writeHex(line + 19, reinterpret_cast<std::uint64_t>(frames[i]) - base, 16);
    writeAll(file, line, sizeof(line) - 1);
  }
}

HANDLE create(const wchar_t *path) {
  return CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
}

BOOL WINAPI onConsoleControl(DWORD) {
  s_reporters.interrupt();
  return TRUE;
}

} // namespace

void install(const Reporters &reporters) {
  s_reporters = reporters;
  SetUnhandledExceptionFilter(onException);
  std::signal(SIGABRT, onAbort);
  SetConsoleCtrlHandler(onConsoleControl, TRUE);
  if (s_rearm == nullptr) {
    s_rearm = CreateEventA(nullptr, FALSE, FALSE, nullptr);
    CloseHandle(CreateThread(nullptr, 0, timerThread, nullptr, 0, &s_timerThread));
  }
}

void arm(unsigned seconds) {
  InterlockedExchange(&s_seconds, static_cast<LONG>(seconds));
  SetEvent(s_rearm);
}

void writeError(const char *text, std::size_t length) {
  writeAll(GetStdHandle(STD_ERROR_HANDLE), text, length);
}

void writeBacktrace() {
  backtraceTo(GetStdHandle(STD_ERROR_HANDLE));
}

bool writeReport(const PathChar *path, const char *text, std::size_t length) {
  const HANDLE file = create(path);
  if (file == INVALID_HANDLE_VALUE) {
    return false;
  }
  const bool written = writeAll(file, text, length);
  backtraceTo(file);
  CloseHandle(file);
  return written;
}

bool copyTail(const PathChar *from, const PathChar *to, std::uint64_t limit) {
  const HANDLE in =
      CreateFileW(from, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
  if (in == INVALID_HANDLE_VALUE) {
    return false;
  }
  LARGE_INTEGER size = {};
  LARGE_INTEGER start = {};
  if (GetFileSizeEx(in, &size) && static_cast<std::uint64_t>(size.QuadPart) > limit) {
    start.QuadPart = size.QuadPart - static_cast<LONGLONG>(limit);
  }
  const HANDLE out = create(to);
  bool copied = out != INVALID_HANDLE_VALUE && SetFilePointerEx(in, start, nullptr, FILE_BEGIN);
  char buffer[16384];
  for (DWORD got = 0; copied && ReadFile(in, buffer, sizeof buffer, &got, nullptr) && got > 0;) {
    copied = writeAll(out, buffer, got);
  }
  if (out != INVALID_HANDLE_VALUE) {
    CloseHandle(out);
  }
  CloseHandle(in);
  return copied;
}

bool moveFile(const PathChar *from, const PathChar *to) {
  return MoveFileExW(from, to, 0) != 0;
}

void removeFile(const PathChar *path) {
  DeleteFileW(path);
}

void removeDirectory(const PathChar *path) {
  RemoveDirectoryW(path);
}

} // namespace psx::platform::watchdog_host
