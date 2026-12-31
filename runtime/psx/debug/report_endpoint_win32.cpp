// Windows has no endpoint yet (plan 0345).
#include "report_endpoint.h"

namespace psx::debug {

struct ReportEndpoint::Listener {};

ReportEndpoint::ReportEndpoint() = default;
ReportEndpoint::~ReportEndpoint() = default;

ReportEndpoint &ReportEndpoint::process() {
  static ReportEndpoint endpoint;
  return endpoint;
}

void ReportEndpoint::listen() {}

std::optional<int> ReportEndpoint::take() {
  return std::nullopt;
}

void ReportEndpoint::reply(std::string) {}

} // namespace psx::debug
