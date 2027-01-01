#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace f1 {

enum class WaterKind { Coast, River, Lake, Harbour, Island };

struct Water {
  WaterKind kind;
  char axis = 'z';
  double edge = 0, x = 0, z = 0, rx = 0, rz = 0;  // fractions of the track's bounds
  bool infield = false;
  uint32_t color = 0;
};

struct VenueProfile {
  std::string id;
  uint32_t ground = 0x647951;
  double relief = 16;
  int trees = 47;  // spacing; 0 for none
  double hills = 0;
  std::string city, landmark;
  bool floodlights = false;
  std::optional<Water> water;
};

struct SessionInfo {
  std::string location, eventName, sessionType, sessionTitle;
  int year = 0, round = 0;
  bool isDemo = false;
  std::string venueId;  // Explicit layout selected for a simulated circuit
};

VenueProfile venueProfile(const SessionInfo& session);

struct TrackObject {
  std::string kind, turn;
  double lap = 0;
  uint32_t color = 0;
};

struct BarrierStyle {
  double setback = 11.5;
  bool hasWall = false, hasFence = true;
};

struct CircuitDetails {
  std::string runoff;
  std::vector<TrackObject> objects;
  BarrierStyle barrier;
};

CircuitDetails circuitDetails(const std::string& venueId);
/** Every venue with its own profile, "demo" included. */
std::vector<std::string> venueIds();
/** Lower-case ASCII words: accents removed, everything else turned into single spaces. */
std::string normalizeName(const std::string& utf8);

}  // namespace f1
