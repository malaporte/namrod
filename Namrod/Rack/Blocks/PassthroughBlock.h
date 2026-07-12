#pragma once

#include "../IBlock.h"

namespace rack
{
// Trivial block used to validate the rack skeleton (slot add/remove/reorder,
// param-bank remapping, staging) before any real DSP is wired in.
class PassthroughBlock : public IBlock
{
public:
  void Process(BlockSample** inputs, BlockSample** outputs, int numFrames) override
  {
    for (int c = 0; c < 2; c++)
    {
      for (int s = 0; s < numFrames; s++)
      {
        outputs[c][s] = inputs[c][s];
      }
    }
  }

  void Reset(double sampleRate, int maxBlockSize) override {}

  int NumParams() const override { return 0; }
  void SetParam(int localParamIdx, double value) override {}
  double GetParam(int localParamIdx) const override { return 0.0; }
  ParamMeta GetParamMeta(int localParamIdx) const override { return ParamMeta{}; }

  EBlockType GetType() const override { return kBlockPassthrough; }
};

} // namespace rack
