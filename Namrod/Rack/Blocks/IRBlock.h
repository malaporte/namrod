#pragma once

#include "../IBlock.h"

#include <atomic>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "ImpulseResponse.h"

namespace rack
{
// Cabinet IR convolution block. Wraps AudioDSPTools's dsp::ImpulseResponse
// (wav loading + resampling + convolution) rather than reimplementing on top of
// NAM Core's nam::Linear, which is a .nam-style JSON+weights linear model - a
// different workflow (no wav-loading path) that would add work for no benefit
// here (see the project plan's rationale for keeping IR handling on
// AudioDSPTools). Like NAMBlock, mono internally: L+R summed before convolution,
// mono result duplicated to both outputs, matching ImpulseResponse's own
// documented "Mono" nature (dsp::History::_UpdateHistory only reads channel 0).
class IRBlock : public IBlock
{
public:
  void Process(BlockSample** inputs, BlockSample** outputs, int numFrames) override
  {
    if (mIRSwapPending.exchange(false, std::memory_order_acq_rel))
      mIR = std::move(mStagedIR);

    if (!mIR || mIR->GetWavState() != dsp::wav::LoadReturnCode::SUCCESS)
    {
      for (int c = 0; c < 2; c++)
        for (int s = 0; s < numFrames; s++)
          outputs[c][s] = inputs[c][s];
      return;
    }

    mMonoIn.resize(static_cast<size_t>(numFrames));
    for (int s = 0; s < numFrames; s++)
      mMonoIn[s] = 0.5 * (inputs[0][s] + inputs[1][s]);

    double* monoInPtr = mMonoIn.data();
    double** monoOut = mIR->Process(&monoInPtr, 1, numFrames);

    const double gain = DbToLinear(mLevelDB);
    for (int c = 0; c < 2; c++)
      for (int s = 0; s < numFrames; s++)
        outputs[c][s] = monoOut[0][s] * gain;
  }

  void Reset(double sampleRate, int maxBlockSize) override
  {
    mSampleRate = sampleRate;
    mMaxBlockSize = maxBlockSize;
    mMonoIn.assign(static_cast<size_t>(maxBlockSize), 0.0);

    // Not real-time safe, but Reset() isn't required to be - rebuild from the
    // kept raw audio at the new sample rate, matching the reference plugin's
    // _ResetModelAndIR.
    if (mIR && mIR->GetSampleRate() != sampleRate)
    {
      const auto irData = mIR->GetData();
      mIR = std::make_unique<dsp::ImpulseResponse>(irData, sampleRate);
    }
  }

  // Not real-time safe - call from the UI/idle thread only. Loads a cabinet .wav
  // file and stages it for Process() to pick up, mirroring the reference
  // plugin's _StageIR but scoped to this one block.
  // Returns an empty string on success, or an error message on failure.
  std::string LoadIR(const std::string& path)
  {
    auto candidate = std::make_unique<dsp::ImpulseResponse>(path.c_str(), mSampleRate);
    if (candidate->GetWavState() != dsp::wav::LoadReturnCode::SUCCESS)
      return dsp::wav::GetMsgForLoadReturnCode(candidate->GetWavState());

    mStagedIR = std::move(candidate);
    mIRPath = path;
    mIRSwapPending.store(true, std::memory_order_release);
    return "";
  }

  int NumParams() const override { return 1; }

  void SetParam(int localParamIdx, double value) override
  {
    if (localParamIdx == 0)
      mLevelDB = value;
  }

  double GetParam(int localParamIdx) const override { return localParamIdx == 0 ? mLevelDB : 0.0; }

  ParamMeta GetParamMeta(int localParamIdx) const override
  {
    if (localParamIdx == 0)
      return ParamMeta{"Level", 0.0, -40.0, 40.0, 0.1, "dB"};
    return ParamMeta{};
  }

  EBlockType GetType() const override { return kBlockIR; }

  void SerializeExtra(iplug::IByteChunk& chunk) const override { chunk.PutStr(mIRPath.c_str()); }

  int UnserializeExtra(const iplug::IByteChunk& chunk, int startPos) override
  {
    WDL_String path;
    const int pos = chunk.GetStr(path, startPos);
    if (path.GetLength())
      LoadIR(path.Get());
    return pos;
  }

private:
  static double DbToLinear(double db) { return std::pow(10.0, db / 20.0); }

  std::unique_ptr<dsp::ImpulseResponse> mIR;
  std::unique_ptr<dsp::ImpulseResponse> mStagedIR;
  std::atomic<bool> mIRSwapPending{false};
  std::string mIRPath;

  double mLevelDB = 0.0;

  double mSampleRate = 44100.0;
  int mMaxBlockSize = 512;
  std::vector<double> mMonoIn;
};

} // namespace rack
