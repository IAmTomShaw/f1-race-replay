#pragma once
#include <atomic>
#include <nlohmann/json.hpp>
#include <string>

namespace f1::native {

struct HttpResponse {
  long status = 0;
  std::string body;
  bool isOk() const { return status >= 200 && status < 300; }
};

/** Blocking requests to the replay server. Safe to use from several threads at once. */
class HttpClient {
 public:
  /** @param baseUrl for example "http://127.0.0.1:8765". Throws std::invalid_argument for anything but http(s). */
  explicit HttpClient(std::string baseUrl);

  /** These throw std::runtime_error when the server cannot be reached. */
  HttpResponse get(const std::string& path) const;
  HttpResponse post(const std::string& path, const nlohmann::json& body) const;

  /** Makes running and future requests fail quickly, so that the app can close. */
  void cancel() { isCancelled_ = true; }
  bool isCancelled() const { return isCancelled_; }
  /** True when a password can be sent: the server is on this computer, or the line is encrypted. */
  bool isPrivate() const;
  const std::string& baseUrl() const { return baseUrl_; }

 private:
  HttpResponse send(const std::string& path, const std::string* body) const;

  std::string baseUrl_;
  std::atomic<bool> isCancelled_ = false;
};

}  // namespace f1::native
