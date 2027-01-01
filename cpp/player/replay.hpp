#pragma once
#include <deque>

#include "race_scenarios.hpp"
#include "session.hpp"

namespace f1 {

/** One line of the timing tower. */
struct Standing {
  int driver = 0;
  bool isPresent = false, isInPit = false;
  int position = 99;  // 99: out of the race
  double speedKph = 0, throttle = 0, brake = 0;
  int gear = 0, tyreLife = 0, tyre = 0;
  enum class Drs { Closed, Available, Open } drs = Drs::Closed;

  bool isRunning() const { return isPresent && position < 99; }
};

enum class Flag { Green, Yellow, Red, SafetyCar, VirtualSafetyCar };

/** What the panels show for the current moment. */
struct RaceMoment {
  double timeS = 0;
  int leaderLap = 1;
  Flag flag = Flag::Green;
  std::vector<Standing> standings;  // in race order
};

struct TelemetrySample {
  double speed, throttle, brake;
};

/** A loaded session and where in it we are: play, pause, jump, speed and the followed driver. */
class Replay {
 public:
  static constexpr size_t kHistory = 90;
  static constexpr double kSkipS = 5;

  /** Throws std::invalid_argument when the frames do not fit the session's description. */
  Replay(Session session, std::vector<float> frames, const std::optional<RaceScenario>& scenario);

  /** Moves the clock on. Returns true when it wrapped round to the start. */
  bool advance(double dt);
  void skip(double seconds);
  /** @param share 0 is the start, 1 the finish */
  void seek(double share);
  void restart();
  void selectDriver(int index);
  /** Adds the followed driver's numbers to the graph. */
  void recordTelemetry(const RaceMoment& moment);

  RaceMoment moment() const;
  double progress() const;
  FrameWindow window() const { return {frames, session.format, 0}; }
  const WeatherSample* weatherAt(double timeS) const { return conditionAt(session.weather, timeS); }
  /** The latest race control messages up to a time, newest first. */
  std::vector<const RaceControlMessage*> messagesUntil(double timeS, size_t most) const;

  const Session session;
  const std::vector<float> frames;
  double frameIndex = 0, speed = 1;
  bool isPlaying = true, isScrubbing = false;
  int selected = 0;
  std::deque<TelemetrySample> history;

  bool isAdvancing() const { return isPlaying && !isScrubbing; }

 private:
  Standing standingAt(int frame, int driver) const;
  double value(int frame, int slot, int field) const { return numberOrZero(window().at(frame, slot, field)); }
};

/** "01:23:45" */
std::string formatRaceClock(double seconds);

}  // namespace f1
