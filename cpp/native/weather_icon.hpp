#pragma once
#include <imgui.h>

#include "weather.hpp"

namespace f1::native {

/** The animated picture for a set of conditions: sun or moon, clouds, rain and gusts of wind. */
void drawWeatherIcon(ImDrawList& canvas, ImVec2 topLeft, float size, const Condition& condition, double seconds);

}  // namespace f1::native
