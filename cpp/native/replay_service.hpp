#pragma once
#include <future>
#include <mutex>

#include "http_client.hpp"
#include "race_scenarios.hpp"
#include "session.hpp"

namespace f1::native {

struct SignIn {
  bool isReady = false;  // signed in, or no need to be
  std::string text;
};

struct ServerStatus {
  SignIn signIn;
  int season = 0;
  std::vector<int> years;
  std::vector<std::string> circuits;
};

struct RaceEvent {
  int round = 0;
  std::string name, country;
  bool isUpcoming = false;  // no timing data yet
};

struct RaceChoice {
  int year = 0, round = 0;  // round 0 is the demo
  std::string sessionType = "R";
  std::string circuit;
};

struct LoadedReplay {
  Session session;
  std::vector<float> frames;
  std::optional<RaceScenario> scenario;
  bool isDemo = false;
};

struct Progress {
  std::string stage;
  double percent = 0;
};

/** Runs the server's API in the background. Every call returns at once; look at the future each frame. */
class ReplayService {
 public:
  explicit ReplayService(std::string baseUrl) : http_(std::move(baseUrl)) {}
  /** Drop every future first: they may still be using this. */
  void cancel() { http_.cancel(); }

  std::future<ServerStatus> status();
  std::future<std::vector<RaceEvent>> schedule(int year);
  std::future<LoadedReplay> load(const RaceChoice& choice);
  std::future<SignIn> signIn(std::string username, std::string password);

  Progress progress() const;
  bool canSignIn() const { return http_.isPrivate(); }
  const std::string& address() const { return http_.baseUrl(); }

 private:
  LoadedReplay download(const RaceChoice& choice);
  std::string waitForSession(const RaceChoice& choice);
  void report(std::string stage, double percent);

  HttpClient http_;
  mutable std::mutex mutex_;
  Progress progress_;
};

/** Seconds since 1970 for an ISO date or time, or nothing. A time without a zone is local, as in JavaScript. */
std::optional<double> parseIsoTime(const std::string& text);

}  // namespace f1::native
