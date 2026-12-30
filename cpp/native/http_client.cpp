#include "http_client.hpp"

#include <curl/curl.h>

#include <memory>
#include <stdexcept>

namespace f1::native {

namespace {

constexpr long kConnectTimeoutMs = 4000;
constexpr size_t kMaxBody = size_t(1) << 30;

struct Transfer {
  std::string body;
  const std::atomic<bool>* isCancelled;
};

size_t receive(char* data, size_t size, size_t count, void* user) {
  auto& transfer = *static_cast<Transfer*>(user);
  if (transfer.body.size() + size * count > kMaxBody) return 0;
  transfer.body.append(data, size * count);
  return size * count;
}

int watch(void* user, curl_off_t, curl_off_t, curl_off_t, curl_off_t) { return *static_cast<Transfer*>(user)->isCancelled ? 1 : 0; }

struct CurlLibrary {
  CurlLibrary() { curl_global_init(CURL_GLOBAL_DEFAULT); }
  ~CurlLibrary() { curl_global_cleanup(); }
};

}  // namespace

HttpClient::HttpClient(std::string baseUrl) : baseUrl_(std::move(baseUrl)) {
  static const CurlLibrary library;
  while (baseUrl_.ends_with('/')) baseUrl_.pop_back();
  if (!baseUrl_.starts_with("http://") && !baseUrl_.starts_with("https://")) throw std::invalid_argument("The server address must start with http:// or https://");
}

bool HttpClient::isPrivate() const {
  if (baseUrl_.starts_with("https://")) return true;
  const std::unique_ptr<CURLU, decltype(&curl_url_cleanup)> url(curl_url(), curl_url_cleanup);
  char* host = nullptr;
  if (!url || curl_url_set(url.get(), CURLUPART_URL, baseUrl_.c_str(), 0) != CURLUE_OK || curl_url_get(url.get(), CURLUPART_HOST, &host, 0) != CURLUE_OK) return false;
  const std::string name = host;
  curl_free(host);
  return name == "127.0.0.1" || name == "localhost" || name == "[::1]";
}

HttpResponse HttpClient::get(const std::string& path) const { return send(path, nullptr); }

HttpResponse HttpClient::post(const std::string& path, const nlohmann::json& body) const {
  const std::string text = body.dump();
  return send(path, &text);
}

HttpResponse HttpClient::send(const std::string& path, const std::string* body) const {
  const std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> curl(curl_easy_init(), curl_easy_cleanup);
  if (!curl) throw std::runtime_error("Could not start a request");
  Transfer transfer{{}, &isCancelled_};
  std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> headers(nullptr, curl_slist_free_all);
  const std::string url = baseUrl_ + path;
  curl_easy_setopt(curl.get(), CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl.get(), CURLOPT_PROTOCOLS_STR, "http,https");
  curl_easy_setopt(curl.get(), CURLOPT_CONNECTTIMEOUT_MS, kConnectTimeoutMs);
  curl_easy_setopt(curl.get(), CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION, receive);
  curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &transfer);
  curl_easy_setopt(curl.get(), CURLOPT_NOPROGRESS, 0L);
  curl_easy_setopt(curl.get(), CURLOPT_XFERINFOFUNCTION, watch);
  curl_easy_setopt(curl.get(), CURLOPT_XFERINFODATA, &transfer);
  if (body) {
    headers.reset(curl_slist_append(nullptr, "Content-Type: application/json"));
    curl_easy_setopt(curl.get(), CURLOPT_HTTPHEADER, headers.get());
    curl_easy_setopt(curl.get(), CURLOPT_POSTFIELDS, body->c_str());
    curl_easy_setopt(curl.get(), CURLOPT_POSTFIELDSIZE, long(body->size()));
  }
  const CURLcode result = curl_easy_perform(curl.get());
  if (result != CURLE_OK) throw std::runtime_error("No answer from " + baseUrl_ + " (" + curl_easy_strerror(result) + ")");
  HttpResponse response{0, std::move(transfer.body)};
  curl_easy_getinfo(curl.get(), CURLINFO_RESPONSE_CODE, &response.status);
  return response;
}

}  // namespace f1::native
