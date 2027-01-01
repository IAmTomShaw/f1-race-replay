#include <map>
#include <string_view>

#include "venues.hpp"

namespace f1 {
namespace {

using Names = std::map<std::string, std::string>;

// id, ground colour, relief, tree spacing, hills, city, landmark, floodlights, water
const std::vector<VenueProfile> kVenues{
    {"demo", 0x5a7245, 12, 47, 0, "", "", false, {}},
    {"austin", 0x879151, 19, 62, 0, "", "observation tower", false, {}},
    {"bahrain", 0xc8a374, 17, 0, 0, "", "sakhir tower", true, {}},
    {"baku", 0xa9a18e, 13, 0, 0, "coastal", "", false, Water{WaterKind::Coast, 'z', 0.36, 0, 0, 0, 0, false, 0x42909b}},
    {"barcelona", 0x9a995e, 27, 57, 36, "", "", false, {}},
    {"budapest", 0x728b47, 36, 39, 39, "", "", false, {}},
    {"imola", 0x779752, 29, 32, 0, "village", "", false, Water{WaterKind::River, 'x', -0.48, 0, 0, 0, 0, false, 0x537c72}},
    {"istanbul", 0xa29d65, 37, 66, 38, "", "", false, {}},
    {"jeddah", 0xbbad94, 5, 0, 0, "coastal", "", true, Water{WaterKind::Coast, 'z', 0.31, 0, 0, 0, 0, false, 0x348d9a}},
    {"hockenheim", 0x678749, 8, 27, 0, "", "", false, {}},
    {"interlagos", 0x5e763b, 27, 47, 0, "skyline", "", false, {}},
    {"las_vegas", 0x9d8d78, 12, 0, 50, "strip", "sphere", true, {}},
    {"le_castellet", 0x9a9765, 26, 35, 34, "", "", false, {}},
    {"lusail", 0xc6a783, 7, 0, 0, "", "", true, {}},
    {"madrid", 0x9c946e, 23, 67, 0, "modern", "exhibition halls", false, {}},
    {"melbourne", 0x719655, 7, 36, 0, "skyline", "", false, Water{WaterKind::Lake, 'z', 0, -0.035, 0.24, 0.34, 0.18, true, 0x518492}},
    {"mexico_city", 0x88935f, 7, 58, 29, "skyline", "", false, {}},
    {"miami", 0x79975f, 3, 43, 0, "modern", "stadium", false, {}},
    {"monaco", 0x9a917f, 52, 22, 0, "harbour", "", false, Water{WaterKind::Harbour, 'z', 0, 0, 0, 0, 0, false, 0x3c98a4}},
    {"montreal", 0x6a8856, 5, 37, 0, "", "", false, Water{WaterKind::Island, 'z', 0.37, 0, 0, 0, 0, false, 0x557f95}},
    {"monza", 0x607c42, 9, 25, 0, "", "", false, {}},
    {"mugello", 0x929854, 38, 40, 63, "", "", false, {}},
    {"nurburgring", 0x5b784a, 38, 27, 54, "", "", false, {}},
    {"portimao", 0x9d985b, 34, 60, 52, "", "", false, {}},
    {"shanghai", 0x799353, 5, 54, 0, "modern", "", false, Water{WaterKind::Lake, 'z', 0, 0.05, -0.23, 0.21, 0.15, false, 0x588e87}},
    {"silverstone", 0x779959, 8, 72, 0, "", "airfield", false, {}},
    {"singapore", 0x728477, 6, 57, 0, "coastal", "flyer", true, Water{WaterKind::Lake, 'z', 0, 0.17, -0.05, 0.27, 0.32, false, 0x3d7e8a}},
    {"sochi", 0x87987b, 9, 62, 53, "modern", "", false, Water{WaterKind::Coast, 'z', -0.49, 0, 0, 0, 0, false, 0x497c9c}},
    {"spa", 0x526d45, 47, 25, 55, "", "", false, {}},
    {"spielberg", 0x739455, 46, 36, 82, "", "", false, {}},
    {"suzuka", 0x6d905b, 19, 39, 0, "", "ferris wheel", false, {}},
    {"yas_marina", 0xbda986, 6, 69, 0, "marina", "marina hotel", true, Water{WaterKind::Lake, 'z', 0, 0.19, 0.06, 0.26, 0.28, false, 0x3e858f}},
    {"zandvoort", 0xb1a477, 23, 76, 31, "", "", false, Water{WaterKind::Coast, 'z', 0.67, 0, 0, 0, 0, false, 0x698996}},
};

const Names kLocations{
    {"yas island", "yas_marina"},
    {"yas marina", "yas_marina"},
    {"melbourne", "melbourne"},
    {"spielberg", "spielberg"},
    {"baku", "baku"},
    {"sakhir", "bahrain"},
    {"spa francorchamps", "spa"},
    {"sao paulo", "interlagos"},
    {"montreal", "montreal"},
    {"shanghai", "shanghai"},
    {"le castellet", "le_castellet"},
    {"hockenheim", "hockenheim"},
    {"nurburgring", "nurburgring"},
    {"silverstone", "silverstone"},
    {"budapest", "budapest"},
    {"imola", "imola"},
    {"monza", "monza"},
    {"mugello", "mugello"},
    {"suzuka", "suzuka"},
    {"mexico city", "mexico_city"},
    {"monaco", "monaco"},
    {"monte carlo", "monaco"},
    {"zandvoort", "zandvoort"},
    {"portimao", "portimao"},
    {"lusail", "lusail"},
    {"losail", "lusail"},
    {"sochi", "sochi"},
    {"jeddah", "jeddah"},
    {"singapore", "singapore"},
    {"marina bay", "singapore"},
    {"barcelona", "barcelona"},
    {"montmelo", "barcelona"},
    {"madrid", "madrid"},
    {"istanbul", "istanbul"},
    {"austin", "austin"},
    {"las vegas", "las_vegas"},
    {"miami", "miami"},
    {"miami gardens", "miami"},
};

// Older metadata may lack a usable location
const Names kEvents{
    {"abu dhabi", "yas_marina"},
    {"australian", "melbourne"},
    {"austrian", "spielberg"},
    {"styrian", "spielberg"},
    {"azerbaijan", "baku"},
    {"bahrain", "bahrain"},
    {"sakhir", "bahrain"},
    {"belgian", "spa"},
    {"brazilian", "interlagos"},
    {"sao paulo", "interlagos"},
    {"canadian", "montreal"},
    {"chinese", "shanghai"},
    {"french", "le_castellet"},
    {"german", "hockenheim"},
    {"eifel", "nurburgring"},
    {"british", "silverstone"},
    {"70th anniversary", "silverstone"},
    {"hungarian", "budapest"},
    {"emilia romagna", "imola"},
    {"italian", "monza"},
    {"tuscan", "mugello"},
    {"japanese", "suzuka"},
    {"mexican", "mexico_city"},
    {"mexico city", "mexico_city"},
    {"monaco", "monaco"},
    {"dutch", "zandvoort"},
    {"portuguese", "portimao"},
    {"qatar", "lusail"},
    {"russian", "sochi"},
    {"saudi arabian", "jeddah"},
    {"singapore", "singapore"},
    {"barcelona", "barcelona"},
    {"turkish", "istanbul"},
    {"united states", "austin"},
    {"las vegas", "las_vegas"},
    {"miami", "miami"},
};

const BarrierStyle kStreet{3.95, true, true}, kHybrid{7.5, true, true}, kPermanent{11.5, false, true}, kWide{20, false, true};

const std::map<std::string, CircuitDetails> kDetails{
    {"austin", {"red-blue", {{"terrace", "15", 0.72, 0xaa3334}}, kPermanent}},
    {"bahrain", {"", {{"canopies", "", 0.02, 0xf5efe0}}, kPermanent}},
    {"baku", {"", {{"castle", "8", 0.37, 0xb39c73}}, kStreet}},
    {"barcelona", {"", {{"covered stand", "", 0.04, 0x546d88}}, kPermanent}},
    {"budapest", {"", {{"paddock", "", 0.03, 0xb3bcc3}}, kPermanent}},
    {"imola", {"", {{"memorial", "2", 0.14, 0x897554}}, kPermanent}},
    {"istanbul", {"gravel", {{"terrace", "8", 0.44, 0x7d2f40}}, kPermanent}},
    {"jeddah", {"", {{"pavilion", "", 0.055, 0x99857c}}, kStreet}},
    {"hockenheim", {"", {{"covered stand", "16", 0.85, 0x6b8798}}, kPermanent}},
    {"interlagos", {"", {{"terrace", "15", 0.88, 0x50866a}}, kPermanent}},
    {"las_vegas", {"", {{"paddock", "", 0.02, 0xb8adae}}, kStreet}},
    {"le_castellet", {"red-blue", {{"paddock", "", 0.04, 0x7895a6}}, kWide}},
    {"lusail", {"", {{"covered stand", "", 0.025, 0x886a91}}, kWide}},
    {"madrid", {"", {{"terrace", "12", 0.58, 0xaf8e64}}, kHybrid}},
    {"melbourne", {"", {{"pontoon", "", 0.55, 0xbca685}}, kHybrid}},
    {"mexico_city", {"", {{"terrace", "13", 0.85, 0xb78a48}}, kHybrid}},
    {"miami", {"", {{"canopies", "7", 0.29, 0xe5f1ed}}, kHybrid}},
    {"monaco", {"", {{"pool", "15", 0.76, 0x5ba9bf}, {"tunnel canopy", "9", 0.56, 0xaca69a}}, kStreet}},
    {"montreal", {"", {{"champions wall", "14", 0.96, 0xe6e0d1}}, kHybrid}},
    {"monza", {"gravel", {{"banked oval", "11", 0.86, 0x948b7d}}, kPermanent}},
    {"mugello", {"gravel", {{"covered stand", "", 0.04, 0xb79e73}}, kPermanent}},
    {"nurburgring", {"gravel", {{"terrace", "3", 0.15, 0x687e8c}}, kPermanent}},
    {"portimao", {"gravel", {{"covered stand", "", 0.027, 0xb7a373}}, kPermanent}},
    {"shanghai", {"", {{"wing roof", "", 0.031, 0xc6cdd1}}, kPermanent}},
    {"silverstone", {"gravel", {{"wing roof", "", 0.02, 0xacb8be}}, kPermanent}},
    {"singapore", {"", {{"pedestrian bridge", "13", 0.61, 0xd9d0bc}}, kStreet}},
    {"sochi", {"", {{"plaza", "3", 0.21, 0xa0bac0}}, kHybrid}},
    {"spa", {"gravel", {{"covered stand", "4", 0.15, 0xa2a7a6}}, kPermanent}},
    {"spielberg", {"gravel", {{"wing roof", "", 0.035, 0xadb6bf}}, kPermanent}},
    {"suzuka", {"gravel", {{"covered stand", "", 0.045, 0xb6c0c0}}, kPermanent}},
    {"yas_marina", {"", {{"pavilion", "9", 0.68, 0xcddbe7}}, kHybrid}},
    {"zandvoort", {"gravel", {{"terrace", "1", 0.07, 0xb66c39}}, kPermanent}},
};

// Base letters of U+00C0..U+017F; a space where Unicode has no decomposition
constexpr char kLatinBase[] =
    "aaaaaa ceeeeiiii nooooo  uuuuy  aaaaaa ceeeeiiii nooooo  uuuuy yaaaaaaccccccccdd  eeeeeeeeeegggg"
    "gggghh  iiiiiiiii   jjkk llllll    nnnnnn   oooooo  rrrrrrsssssssstttt  uuuuuuuuuuuuwwyyyzzzzzz ";

const std::string* find(const Names& names, const std::string& key) {
  const auto it = names.find(key);
  return it == names.end() ? nullptr : &it->second;
}

}  // namespace

std::string normalizeName(const std::string& utf8) {
  std::string out;
  const auto put = [&](char c) {
    if (c != ' ') out += c;
    else if (!out.empty() && out.back() != ' ') out += ' ';
  };
  for (size_t i = 0; i < utf8.size(); i++) {
    const auto c = static_cast<unsigned char>(utf8[i]);
    if (c >= 'A' && c <= 'Z') put(char(c + 32));
    else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) put(char(c));
    else if (c >= 0xC3 && c <= 0xC5 && i + 1 < utf8.size()) {
      const int code = ((c & 0x1F) << 6) | (static_cast<unsigned char>(utf8[++i]) & 0x3F);
      put(code <= 0x17F ? kLatinBase[code - 0xC0] : ' ');
    } else if (c == 0xCC || c == 0xCD) {
      i++;  // a combining accent: drop it and keep the letter before it
    } else if (c < 0x80 || c >= 0xC0) {
      put(' ');
    }
  }
  while (!out.empty() && out.back() == ' ') out.pop_back();
  return out;
}

VenueProfile venueProfile(const SessionInfo& session) {
  std::string event = normalizeName(session.eventName);
  constexpr std::string_view suffix = " grand prix";
  if (event.ends_with(suffix)) event.resize(event.size() - suffix.size());

  std::string id;
  if (!session.venueId.empty()) id = session.venueId;
  else if (session.isDemo) id = "demo";
  else if (const auto* byLocation = find(kLocations, normalizeName(session.location))) id = *byLocation;
  else if (const auto* byEvent = find(kEvents, event)) id = *byEvent;
  else if (event == "spanish") id = session.year >= 2026 ? "madrid" : "barcelona";
  for (const VenueProfile& venue : kVenues) {
    if (venue.id == id) return venue;
  }
  VenueProfile fallback;
  fallback.id = "default";
  return fallback;
}

CircuitDetails circuitDetails(const std::string& venueId) {
  const auto it = kDetails.find(venueId);
  return it == kDetails.end() ? CircuitDetails{"", {}, kPermanent} : it->second;
}

std::vector<std::string> venueIds() {
  std::vector<std::string> ids;
  for (const VenueProfile& venue : kVenues) ids.push_back(venue.id);
  return ids;
}

}  // namespace f1
