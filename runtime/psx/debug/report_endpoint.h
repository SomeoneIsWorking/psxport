// psx::debug::ReportEndpoint — the one thing another program of the same user can ask of a running game: save a bug
// report now, with the next presents at full size. A socket in the user's own runtime folder
// ($XDG_RUNTIME_DIR/psxport/report-<pid>.sock, folder 0700, socket 0600), open while a player's game runs. It takes no
// other request, setting or input (plan 0345). Client: tools/save_report.py.
//
//   request  `report <presents>\n`, 1 to kMostPresents
//   answer   `saved <presents> <folder>\n` once the report is whole, or `refused <why>\n`
//
// One request at a time. The listener's thread only hands it over; the game takes it at a field boundary.
#pragma once

#include <memory>
#include <optional>
#include <string>

namespace psx::debug {

class ReportEndpoint {
public:
  static constexpr int kMostPresents = 120;

  static ReportEndpoint &process();
  ReportEndpoint(const ReportEndpoint &) = delete;
  ReportEndpoint &operator=(const ReportEndpoint &) = delete;

  // Opens the socket, once per process; a host without a runtime folder, and Windows, has no endpoint.
  void listen();
  // The request waiting for this game: how many presents. The taker owes it a reply.
  std::optional<int> take();
  // The answer to the request taken last, without its newline; from any thread.
  void reply(std::string answer);

private:
  ReportEndpoint();
  ~ReportEndpoint();

  struct Listener;
  std::unique_ptr<Listener> listener_;
};

} // namespace psx::debug
