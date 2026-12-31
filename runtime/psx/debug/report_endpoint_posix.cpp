#include "report_endpoint.h"

#include "config_vars.h"

#include <lucent/log.h>

#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <array>
#include <atomic>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

namespace psx::debug {
namespace {

constexpr std::string_view kVerb = "report ";
constexpr std::string_view kPrefix = "report-";
constexpr std::string_view kSuffix = ".sock";
constexpr int kRequestWaitMs = 2000;
// A game that takes no request in this long is held (its menu is open, a form is up) or loading.
constexpr std::chrono::seconds kTakeWait{5};
constexpr std::chrono::seconds kSaveWait{120};

std::optional<sockaddr_un> addressOf(const std::filesystem::path &path) {
  sockaddr_un address{};
  address.sun_family = AF_UNIX;
  const std::string text = path.string();
  if (text.size() >= sizeof address.sun_path) {
    return std::nullopt;
  }
  std::memcpy(address.sun_path, text.c_str(), text.size() + 1);
  return address;
}

int localSocket() {
  const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
  if (fd >= 0) {
    ::fcntl(fd, F_SETFD, FD_CLOEXEC);
  }
  return fd;
}

// Sockets of games that ended without closing theirs: nothing listens there.
void removeAbandoned(const std::filesystem::path &folder) {
  std::error_code failed;
  for (std::filesystem::directory_iterator at(folder, failed), end; !failed && at != end; at.increment(failed)) {
    const std::string name = at->path().filename().string();
    const std::optional<sockaddr_un> address = addressOf(at->path());
    if (!name.starts_with(kPrefix) || !name.ends_with(kSuffix) || !address) {
      continue;
    }
    const int fd = localSocket();
    if (fd < 0) {
      return;
    }
    if (::connect(fd, reinterpret_cast<const sockaddr *>(&*address), sizeof *address) != 0 && errno == ECONNREFUSED) {
      ::unlink(address->sun_path);
    }
    ::close(fd);
  }
}

// `report <presents>`, nothing else.
std::optional<int> parseRequest(std::string_view line) {
  if (!line.starts_with(kVerb)) {
    return std::nullopt;
  }
  line.remove_prefix(kVerb.size());
  int presents = 0;
  const auto [end, error] = std::from_chars(line.data(), line.data() + line.size(), presents);
  if (error != std::errc{} || end != line.data() + line.size() || presents < 1 ||
      presents > ReportEndpoint::kMostPresents) {
    return std::nullopt;
  }
  return presents;
}

} // namespace

struct ReportEndpoint::Listener {
  ~Listener() {
    if (thread.joinable()) {
      {
        const std::lock_guard lock(mutex);
        stopping = true;
      }
      changed.notify_all();
      ::shutdown(stop[1], SHUT_RDWR);
      thread.join();
      ::unlink(path.c_str());
    }
    for (const int fd : {listening, stop[0], stop[1]}) {
      if (fd >= 0) {
        ::close(fd);
      }
    }
  }

  bool open(const std::filesystem::path &folder) {
    std::error_code failed;
    std::filesystem::create_directory(folder, failed);
    struct stat info{};
    if (::lstat(folder.c_str(), &info) != 0 || !S_ISDIR(info.st_mode) || info.st_uid != ::getuid() ||
        ::chmod(folder.c_str(), S_IRWXU) != 0) {
      return false;
    }
    removeAbandoned(folder);
    path = folder / (std::string(kPrefix) + std::to_string(::getpid()) + std::string(kSuffix));
    const std::optional<sockaddr_un> address = addressOf(path);
    if (!address || ::socketpair(AF_UNIX, SOCK_STREAM, 0, stop.data()) != 0) {
      return false;
    }
    for (const int fd : stop) {
      ::fcntl(fd, F_SETFD, FD_CLOEXEC);
    }
    listening = localSocket();
    ::unlink(path.c_str()); // an earlier process of the same number
    if (listening < 0 || ::bind(listening, reinterpret_cast<const sockaddr *>(&*address), sizeof *address) != 0) {
      return false;
    }
    if (::chmod(path.c_str(), S_IRUSR | S_IWUSR) != 0 || ::listen(listening, 1) != 0) {
      ::unlink(path.c_str());
      return false;
    }
    thread = std::thread([this] {
      serve();
    });
    return true;
  }

  // Whether `fd` has something to read; false once the process stops or `ms` passed.
  bool readable(int fd, int ms) const {
    std::array<pollfd, 2> waits{{{fd, POLLIN, 0}, {stop[0], POLLIN, 0}}};
    int ready = 0;
    do {
      ready = ::poll(waits.data(), waits.size(), ms);
    } while (ready < 0 && errno == EINTR);
    return ready > 0 && waits[1].revents == 0;
  }

  void serve() {
    while (readable(listening, -1)) {
      const int client = ::accept(listening, nullptr, nullptr);
      if (client < 0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        continue;
      }
      ::fcntl(client, F_SETFD, FD_CLOEXEC);
      const std::optional<int> presents = parseRequest(readLine(client));
      const std::string answer =
          (presents ? ask(*presents)
                    : "refused the request is `report <presents>`, 1 to " + std::to_string(kMostPresents)) +
          "\n";
      if (::send(client, answer.data(), answer.size(), MSG_NOSIGNAL) < 0) {
        lucent::debug("bugreport", "the program that asked for a report is gone");
      }
      ::close(client);
    }
  }

  std::string readLine(int client) const {
    std::string line;
    std::array<char, 32> bytes{};
    while (line.size() < bytes.size() && readable(client, kRequestWaitMs)) {
      const ssize_t got = ::recv(client, bytes.data(), bytes.size(), 0);
      if (got <= 0) {
        break;
      }
      line.append(bytes.data(), static_cast<std::size_t>(got));
      if (const std::size_t end = line.find('\n'); end != std::string::npos) {
        return line.substr(0, end);
      }
    }
    return {};
  }

  std::string ask(int presents) {
    std::unique_lock lock(mutex);
    answer.reset();
    taken = false;
    asked.store(presents);
    if (!changed.wait_for(lock, kTakeWait, [this] {
          return taken || stopping;
        })) {
      if (asked.exchange(0) != 0) {
        return "refused the game is held: its menu is open, or it is loading";
      }
    }
    changed.wait_for(lock, kSaveWait, [this] {
      return answer || stopping;
    });
    return answer.value_or(stopping ? "refused the game is closing" : "refused the game did not finish the report");
  }

  std::filesystem::path path;
  int listening = -1;
  std::array<int, 2> stop{-1, -1};
  std::mutex mutex;
  std::condition_variable changed;
  std::atomic<int> asked{0}; // the presents of a request no game has taken; 0 for none
  bool taken = false;
  bool stopping = false;
  std::optional<std::string> answer;
  std::thread thread;
};

ReportEndpoint::ReportEndpoint() = default;
ReportEndpoint::~ReportEndpoint() = default;

ReportEndpoint &ReportEndpoint::process() {
  static ReportEndpoint endpoint;
  return endpoint;
}

void ReportEndpoint::listen() {
  if (listener_ != nullptr) {
    return;
  }
  const std::string runtime = psx::config::user_runtime_dir();
  if (runtime.empty()) {
    lucent::info("bugreport", "no user runtime folder: a report is taken from the game itself only");
    return;
  }
  auto listener = std::make_unique<Listener>();
  if (!listener->open(std::filesystem::path(runtime) / "psxport")) {
    lucent::warn("bugreport", "no report endpoint under {}: {}", runtime, std::strerror(errno));
    return;
  }
  lucent::info("bugreport", "a report can be asked for at {}", listener->path.string());
  listener_ = std::move(listener);
}

std::optional<int> ReportEndpoint::take() {
  if (listener_ == nullptr || listener_->asked.load(std::memory_order_relaxed) == 0) {
    return std::nullopt;
  }
  int presents = 0;
  {
    const std::lock_guard lock(listener_->mutex);
    presents = listener_->asked.exchange(0);
    listener_->taken = presents != 0;
  }
  listener_->changed.notify_all();
  return presents != 0 ? std::optional(presents) : std::nullopt;
}

void ReportEndpoint::reply(std::string answer) {
  if (listener_ == nullptr) {
    return;
  }
  {
    const std::lock_guard lock(listener_->mutex);
    listener_->answer = std::move(answer);
  }
  listener_->changed.notify_all();
}

} // namespace psx::debug
