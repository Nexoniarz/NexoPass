// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "platform/http.h"

#include <windows.h>
#include <winhttp.h>

#include <memory>
#include <stdexcept>

namespace nexopass {

namespace {

constexpr std::size_t kMaxBytes = std::size_t{16} << 20;  // the breach list is about 1.2 MB in 2026
constexpr int kTimeoutMs = 15'000;

struct Close { void operator()(void *h) const { WinHttpCloseHandle(h); } };
using Handle = std::unique_ptr<void, Close>;

void check(bool good) {
  if (!good) throw std::runtime_error("Network error " + std::to_string(GetLastError()));
}

}  // namespace

std::string https_get(const std::string &url) {
  constexpr std::string_view kScheme = "https://";
  if (!url.starts_with(kScheme)) throw std::runtime_error("Only HTTPS is allowed");
  const auto slash = url.find('/', kScheme.size());
  if (slash == url.npos) throw std::runtime_error("The address has no path");
  // Both addresses NexoPass asks for are plain ASCII.
  const std::wstring host(url.begin() + kScheme.size(), url.begin() + static_cast<std::ptrdiff_t>(slash));
  const std::wstring path(url.begin() + static_cast<std::ptrdiff_t>(slash), url.end());

  const Handle session(WinHttpOpen(L"NexoPass", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0));
  check(session != nullptr);
  WinHttpSetTimeouts(session.get(), kTimeoutMs, kTimeoutMs, kTimeoutMs, kTimeoutMs);
  const Handle connection(WinHttpConnect(session.get(), host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0));
  check(connection != nullptr);
  const Handle request(WinHttpOpenRequest(connection.get(), L"GET", path.c_str(), nullptr, nullptr, nullptr, WINHTTP_FLAG_SECURE));
  check(request != nullptr);
  DWORD no_redirects = WINHTTP_DISABLE_REDIRECTS;
  check(WinHttpSetOption(request.get(), WINHTTP_OPTION_DISABLE_FEATURE, &no_redirects, sizeof no_redirects));
  check(WinHttpSendRequest(request.get(), L"Add-Padding: true", static_cast<DWORD>(-1), nullptr, 0, 0, 0));
  check(WinHttpReceiveResponse(request.get(), nullptr));
  DWORD status = 0, size = sizeof status;
  check(WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &size, nullptr));
  if (status != 200) throw std::runtime_error("HTTP " + std::to_string(status));
  std::string out;
  char buffer[1 << 14];
  for (;;) {
    DWORD n = 0;
    check(WinHttpReadData(request.get(), buffer, sizeof buffer, &n));
    if (n == 0) return out;
    out.append(buffer, n);
    if (out.size() > kMaxBytes) throw std::runtime_error("The answer is too big");
  }
}

}  // namespace nexopass
