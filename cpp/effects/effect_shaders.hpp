#pragma once
#include <string>

namespace f1::effects {

/** Turns depth-buffer samples back into distances and world positions. */
extern const std::string kDepthHelpers;

extern const std::string kBloomPrefilter, kBloomDownsample, kBloomUpsample;
extern const std::string kGather, kGatherBlur;
extern const std::string kMirrorMaskVertex, kMirrorMaskFragment, kMirrorTrace;
extern const std::string kClouds;
extern const std::string kCarMotionVertex, kCarMotionFragment;
/** Puts every effect together, then tone maps to the screen. */
extern const std::string kComposite;

}  // namespace f1::effects
