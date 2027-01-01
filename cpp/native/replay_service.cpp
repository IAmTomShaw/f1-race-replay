#include "replay_service.hpp"
#include "circuit_replay.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <thread>

namespace f1::native {

using nlohmann::json;

namespace {

constexpr auto kPollInterval = std::chrono::milliseconds(700);

/** The answer as JSON. Throws with the server's own words when it reports a problem. */
json answerOf(const HttpResponse& response, const std::string& problem) {
  const json body = json::parse(response.body, nullptr, false);
  if (response.isOk() && !body.is_discarded()) return body;
  if (body.is_object() && body.contains("error") && body["error"].is_string()) throw std::runtime_error(body["error"].get<std::string>());
  throw std::runtime_error(problem);
}

std::string textOf(const json& object, const char* key) {
  const auto it = object.find(key);
  return it != object.end() && it->is_string() ? it->get<std::string>() : "";
}

RaceEvent parseEvent(const json& event, double now) {
  std::string start = textOf(event, "date");
  if (const auto dates = event.find("session_dates"); dates != event.end() && dates->is_object() && !textOf(*dates, "Race").empty()) start = textOf(*dates, "Race");
  return {event.at("round_number").get<int>(), textOf(event, "event_name"), textOf(event, "country"), parseIsoTime(start).value_or(0) > now};
}

std::vector<float> parseFrames(const std::string& bytes) {
  if (bytes.size() % sizeof(float) != 0) throw std::runtime_error("Replay data arrived incomplete");
  std::vector<float> frames(bytes.size() / sizeof(float));
  std::memcpy(frames.data(), bytes.data(), bytes.size());
  return frames;
}

}  // namespace

std::optional<double> parseIsoTime(const std::string& text) {
  int year, month, day, hour = 0, minute = 0, second = 0, read = 0;
  if (std::sscanf(text.c_str(), "%4d-%2d-%2d%n", &year, &month, &day, &read) != 3) return std::nullopt;
  const bool hasTime = std::sscanf(text.c_str() + read, "%*1[T ]%2d:%2d:%2d", &hour, &minute, &second) >= 2;
  std::tm parts{};
  parts.tm_year = year - 1900, parts.tm_mon = month - 1, parts.tm_mday = day;
  parts.tm_hour = hour, parts.tm_min = minute, parts.tm_sec = second, parts.tm_isdst = -1;
  const std::string rest = hasTime ? text.substr(size_t(read) + 1) : "Z";
  const size_t zone = rest.find_first_of("Z+-");
  if (zone == std::string::npos) return double(std::mktime(&parts));
  using namespace std::chrono;
  const sys_days date = std::chrono::year(year) / month / day;
  double seconds = double(duration_cast<std::chrono::seconds>(date.time_since_epoch()).count()) + hour * 3600 + minute * 60 + second;
  int zoneHours = 0, zoneMinutes = 0;
  if (rest[zone] != 'Z' && std::sscanf(rest.c_str() + zone + 1, "%2d:%2d", &zoneHours, &zoneMinutes) >= 1) seconds -= (rest[zone] == '-' ? -1 : 1) * (zoneHours * 3600 + zoneMinutes * 60);
  return seconds;
}

Progress ReplayService::progress() const {
  const std::lock_guard lock(mutex_);
  return progress_;
}

void ReplayService::report(std::string stage, double percent) {
  const std::lock_guard lock(mutex_);
  progress_ = {std::move(stage), percent};
}

std::future<ServerStatus> ReplayService::status() {
  return std::async(std::launch::async, [this] {
    const json body = answerOf(http_.get("/api/status"), "The server's status could not be read");
    const json& auth = body.at("auth");
    ServerStatus status;
    status.signIn = {auth.value("signed_in", false) || !auth.value("needs_sign_in", false), textOf(auth, "description")};
    status.season = body.at("current_season").get<int>();
    status.years = body.value("years", std::vector<int>{status.season});
    status.circuits = body.value("circuits", std::vector<std::string>{});
    if (status.years.empty()) status.years = {status.season};
    return status;
  });
}

std::future<std::vector<RaceEvent>> ReplayService::schedule(int year) {
  return std::async(std::launch::async, [this, year] {
    const json body = answerOf(http_.get("/api/schedule?year=" + std::to_string(year)), "Schedule unavailable");
    std::vector<RaceEvent> events;
    for (const json& event : body.at("events")) events.push_back(parseEvent(event, double(std::time(nullptr))));
    return events;
  });
}

std::future<LoadedReplay> ReplayService::load(const RaceChoice& choice) {
  report("Starting FastF1 telemetry pipeline...", 8);
  return std::async(std::launch::async, [this, choice] { return download(choice); });
}

LoadedReplay ReplayService::download(const RaceChoice& choice) {
  if (!choice.circuit.empty()) {
    if (!std::all_of(choice.circuit.begin(), choice.circuit.end(), [](unsigned char c) {
          return std::isalnum(c) || c == '_' || c == '-';
        })) throw std::invalid_argument("Invalid circuit name");
    auto data = answerOf(http_.get("/api/circuits/" + choice.circuit), "Could not load circuit");
    auto& meta = data.at("meta");
    const auto& format = meta.at("buffer_format");
    const int rows = format.at("num_frames"), slots = format.at("slots_per_frame");
    if (rows <= 0 || rows > 100000 || slots < 2 || slots > 100) throw std::invalid_argument("Invalid demo format");
    std::vector<float> frames(size_t(rows) * slots * 8);
    buildCircuitReplay(meta, data.at("csv"), choice.circuit, frames);
    return {parseSession(meta), std::move(frames), std::nullopt, true};
  }
  const bool isDemo = choice.round == 0;
  const std::string resource = isDemo ? "/api/demo" : "/api/sessions/" + waitForSession(choice);
  if (!isDemo) report("Downloading 3D track & Float32 telemetry...", 95);
  const std::string problem = "Replay data could not be downloaded";
  const json meta = answerOf(http_.get(resource + "/meta.json"), problem);
  const HttpResponse frames = http_.get(resource + "/frames.bin");
  if (!frames.isOk()) throw std::runtime_error(problem);
  return {parseSession(meta), parseFrames(frames.body), scenarioForSession(choice.year, choice.round, choice.sessionType), isDemo};
}

std::string ReplayService::waitForSession(const RaceChoice& choice) {
  json job = answerOf(http_.post("/api/sessions/load", {{"year", choice.year}, {"round", choice.round}, {"session_type", choice.sessionType}}), "Failed to start session load");
  const std::string id = textOf(job, "job_id");
  while (textOf(job, "status") == "loading") {
    std::this_thread::sleep_for(kPollInterval);
    if (http_.isCancelled()) throw std::runtime_error("Closing");
    job = answerOf(http_.get("/api/jobs/" + id), "Failed to check session progress");
    const std::string stage = textOf(job, "stage");
    report(stage.empty() ? "Processing..." : stage, std::max(8.0, job.value("progress", 10.0)));
  }
  if (textOf(job, "status") == "error") throw std::runtime_error(textOf(job, "error").empty() ? "Session failed to load" : textOf(job, "error"));
  const std::string key = textOf(job, "session_key");
  const bool isPlain = !key.empty() && std::all_of(key.begin(), key.end(), [](unsigned char c) { return std::isalnum(c) || c == '_' || c == '-'; });
  if (!isPlain) throw std::runtime_error("The server gave the session an unusable name");
  return key;
}

std::future<SignIn> ReplayService::signIn(std::string username, std::string password) {
  if (!canSignIn()) throw std::runtime_error("Your password can only be sent to a server on this computer or over https");
  return std::async(std::launch::async, [this, username = std::move(username), password = std::move(password)] {
    const json body = answerOf(http_.post("/api/auth/login", {{"username", username}, {"password", password}}), "Sign-in failed");
    return SignIn{true, textOf(body, "description")};
  });
}

}  // namespace f1::native
