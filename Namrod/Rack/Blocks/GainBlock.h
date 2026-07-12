#pragma once

#include <cmath>

#include "../IBlock.h"

namespace rack
{
// Second trivial block type: proves the rack's per-slot param bank (not just
// Process()) is wired correctly end-to-end before real DSP blocks are added.
class GainBlock : public IBlock
{
public:
  void Process(BlockSample** inputs, BlockSample** outputs, int numFrames) override
  {
    const double gain = mGainDB > -100.0 ? std::pow(10.0, mGainDB / 20.0) : 0.0;
    for (int c = 0; c < 2; c++)
    {
      for (int s = 0; s < numFrames; s++)
      {
        outputs[c][s] = inputs[c][s] * gain;
      }
    }
  }

  void Reset(double sampleRate, int maxBlockSize) override {}

  int NumParams() const override { return 1; }

  void SetParam(int localParamIdx, double value) override
  {
    if (localParamIdx == 0)
      mGainDB = value;
  }

  double GetParam(int localParamIdx) const override { return localParamIdx == 0 ? mGainDB : 0.0; }

  ParamMeta GetParamMeta(int localParamIdx) const override
  {
    if (localParamIdx == 0)
      return ParamMeta{"Gain", 0.0, -100.0, 24.0, 0.1, "dB"};
    return ParamMeta{};
  }

  EBlockType GetType() const override { return kBlockGain; }

private:
  double mGainDB = 0.0;
};

} // namespace rack
