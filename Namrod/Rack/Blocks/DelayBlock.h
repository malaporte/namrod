#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

#include "../IBlock.h"

namespace rack
{
// From-scratch stereo delay - no reference implementation exists in either of
// the source repos this project builds on. Its purpose is to prove the IBlock
// interface generalizes to a stateful, non-file-loading effect: unlike
// NAMBlock/IRBlock (which are mono internally, matching their underlying model
// libraries), this block is genuinely stereo, with independent delay lines per
// channel and an optional cross-channel ("ping-pong") feedback path.
class DelayBlock : public IBlock
{
public:
  void Process(BlockSample** inputs, BlockSample** outputs, int numFrames) override
  {
    for (int s = 0; s < numFrames; s++)
    {
      // One-pole smoothing on the raw parameter values (not just the derived
      // delay-in-samples) avoids audible clicks/zipper noise when Time,
      // Feedback, or Mix are changed while audio is playing.
      mTimeMsSmoothed += (mTimeMs - mTimeMsSmoothed) * kSmoothCoeff;
      mFeedbackSmoothed += (mFeedback - mFeedbackSmoothed) * kSmoothCoeff;
      mMixSmoothed += (mMix - mMixSmoothed) * kSmoothCoeff;

      const int bufferSize = static_cast<int>(mDelayLineL.size());
      const int delaySamples =
        std::clamp(static_cast<int>(std::lround(mTimeMsSmoothed * 0.001 * mSampleRate)), 1, bufferSize - 1);
      const int readIdx = (mWriteIdx - delaySamples + bufferSize) % bufferSize;

      const double delayedL = mDelayLineL[readIdx];
      const double delayedR = mDelayLineR[readIdx];

      const double inL = inputs[0][s];
      const double inR = inputs[1][s];

      // Ping-pong: feedback crosses channels, so a repeat bounces L/R/L/R.
      // Otherwise, each channel feeds back into itself independently.
      const double feedbackIntoL = mPingPong ? delayedR : delayedL;
      const double feedbackIntoR = mPingPong ? delayedL : delayedR;

      mDelayLineL[mWriteIdx] = inL + mFeedbackSmoothed * feedbackIntoL;
      mDelayLineR[mWriteIdx] = inR + mFeedbackSmoothed * feedbackIntoR;

      outputs[0][s] = inL * (1.0 - mMixSmoothed) + delayedL * mMixSmoothed;
      outputs[1][s] = inR * (1.0 - mMixSmoothed) + delayedR * mMixSmoothed;

      mWriteIdx = (mWriteIdx + 1) % bufferSize;
    }
  }

  void Reset(double sampleRate, int maxBlockSize) override
  {
    mSampleRate = sampleRate;
    const int bufferSize = static_cast<int>(std::ceil(kMaxDelaySeconds * sampleRate)) + maxBlockSize;
    mDelayLineL.assign(static_cast<size_t>(bufferSize), 0.0);
    mDelayLineR.assign(static_cast<size_t>(bufferSize), 0.0);
    mWriteIdx = 0;
    // Snap smoothed values to their targets so the first block after a
    // sample-rate/size change doesn't ramp in audibly from stale state.
    mTimeMsSmoothed = mTimeMs;
    mFeedbackSmoothed = mFeedback;
    mMixSmoothed = mMix;
  }

  int NumParams() const override { return 4; }

  void SetParam(int localParamIdx, double value) override
  {
    switch (localParamIdx)
    {
      case 0: mTimeMs = std::clamp(value, 1.0, kMaxDelaySeconds * 1000.0); break;
      case 1: mFeedback = std::clamp(value, 0.0, 0.95); break; // clamped <1 to avoid runaway
      case 2: mMix = std::clamp(value, 0.0, 1.0); break;
      case 3: mPingPong = value >= 0.5; break;
      default: break;
    }
  }

  double GetParam(int localParamIdx) const override
  {
    switch (localParamIdx)
    {
      case 0: return mTimeMs;
      case 1: return mFeedback;
      case 2: return mMix;
      case 3: return mPingPong ? 1.0 : 0.0;
      default: return 0.0;
    }
  }

  ParamMeta GetParamMeta(int localParamIdx) const override
  {
    switch (localParamIdx)
    {
      case 0: return ParamMeta{"Time", 350.0, 1.0, kMaxDelaySeconds * 1000.0, 1.0, "ms"};
      case 1: return ParamMeta{"Feedback", 0.3, 0.0, 0.95, 0.01, ""};
      case 2: return ParamMeta{"Mix", 0.3, 0.0, 1.0, 0.01, ""};
      case 3: return ParamMeta{"Ping-Pong", 0.0, 0.0, 1.0, 1.0, ""};
      default: return ParamMeta{};
    }
  }

  // A feedback delay is an effect with a tail, not a fixed processing delay -
  // it doesn't need PDC-style latency reporting (unlike NAMBlock's resampler).
  int GetLatencySamples() const override { return 0; }

  EBlockType GetType() const override { return kBlockDelay; }

private:
  static constexpr double kMaxDelaySeconds = 2.0;
  // One-pole coefficient for per-sample parameter smoothing (fixed rather than
  // sample-rate-derived - a v1 simplification; fine given how gently these
  // change during normal knob use).
  static constexpr double kSmoothCoeff = 0.002;

  std::vector<double> mDelayLineL;
  std::vector<double> mDelayLineR;
  int mWriteIdx = 0;
  double mSampleRate = 44100.0;

  double mTimeMs = 350.0;
  double mFeedback = 0.3;
  double mMix = 0.3;
  bool mPingPong = false;

  double mTimeMsSmoothed = 350.0;
  double mFeedbackSmoothed = 0.3;
  double mMixSmoothed = 0.3;
};

} // namespace rack
