// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "platform/http.h"

#include <curl/curl.h>

#include <memory>
#include <stdexcept>

namespace nexopass {

namespace {

constexpr std::size_t kMaxBytes = std::size_t{16} << 20;  // the breach list is about 1.2 MB in 2026
constexpr long kTimeoutSeconds = 30;

std::size_t receive(char *data, std::size_t size, std::size_t count, void *user) {
  auto &out = *static_cast<std::string *>(user);
  const std::size_t n = size * count;
  if (n > kMaxBytes - out.size()) return 0;  // makes curl stop
  out.append(data, n);
  return n;
}

}  // namespace

std::string https_get(const std::string &url) {
  static const CURLcode ready = curl_global_init(CURL_GLOBAL_DEFAULT);
  if (ready != CURLE_OK) throw std::runtime_error("No network support");
  const std::unique_ptr<CURL, void (*)(CURL *)> c(curl_easy_init(), curl_easy_cleanup);
  if (!c) throw std::runtime_error("No network support");
  const std::unique_ptr<curl_slist, void (*)(curl_slist *)> headers(
      curl_slist_append(nullptr, "Add-Padding: true"), curl_slist_free_all);  // hides the size of the answer
  std::string out;
  curl_easy_setopt(c.get(), CURLOPT_URL, url.c_str());
  curl_easy_setopt(c.get(), CURLOPT_PROTOCOLS_STR, "https");
  curl_easy_setopt(c.get(), CURLOPT_USERAGENT, "NexoPass");  // Have I Been Pwned requires one
  curl_easy_setopt(c.get(), CURLOPT_HTTPHEADER, headers.get());
  curl_easy_setopt(c.get(), CURLOPT_ACCEPT_ENCODING, "");
  curl_easy_setopt(c.get(), CURLOPT_TIMEOUT, kTimeoutSeconds);
  curl_easy_setopt(c.get(), CURLOPT_NOSIGNAL, 1L);  // needed with threads
  curl_easy_setopt(c.get(), CURLOPT_WRITEFUNCTION, receive);
  curl_easy_setopt(c.get(), CURLOPT_WRITEDATA, &out);
  const CURLcode r = curl_easy_perform(c.get());
  if (r != CURLE_OK) throw std::runtime_error(curl_easy_strerror(r));
  long status = 0;
  curl_easy_getinfo(c.get(), CURLINFO_RESPONSE_CODE, &status);
  if (status != 200) throw std::runtime_error("HTTP " + std::to_string(status));
  return out;
}

}  // namespace nexopass
