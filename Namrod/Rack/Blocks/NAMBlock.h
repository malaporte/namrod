#pragma once

#include <atomic>
#include <cmath>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../IBlock.h"

#include "NAM/dsp.h"
#include "NAM/get_dsp.h"
// AudioDSPTools's ResamplingContainer.h (via LanczosResampler.h) assumes iplug::PI
// and DEFAULT_BLOCK_SIZE are already visible, which IBlock.h's IPlugStructs.h
// include (above) provides - must stay included before this.
#include "dsp/ResamplingContainer/ResamplingContainer.h"

namespace rack
{
// Get the sample rate of a NAM model, guessing 48k if the model doesn't know its
// own (matches the reference plugin's GetNAMSampleRate() in NeuralAmpModeler.h).
inline double GetNAMSampleRate(const std::unique_ptr<nam::DSP>& model)
{
  const double assumedSampleRate = 48000.0;
  const double reported = model->GetExpectedSampleRate();
  return reported <= 0.0 ? assumedSampleRate : reported;
}

// Wraps a nam::DSP so it can run at any host sample rate, resampling to/from the
// model's own expected rate as needed. Ported near-verbatim from the reference
// plugin's ResamplingNAM (NeuralAmpModeler.h).
class ResamplingNAM : public nam::DSP
{
public:
  ResamplingNAM(std::unique_ptr<nam::DSP> encapsulated, const double expected_sample_rate)
  : nam::DSP(encapsulated->NumInputChannels(), encapsulated->NumOutputChannels(), expected_sample_rate)
  , mEncapsulated(std::move(encapsulated))
  , mResampler(GetNAMSampleRate(mEncapsulated))
  {
    mBlockProcessFunc = [&](NAM_SAMPLE** input, NAM_SAMPLE** output, int numFrames) {
      mEncapsulated->process(input, output, numFrames);
    };

    if (mEncapsulated->HasLoudness())
      SetLoudness(mEncapsulated->GetLoudness());
    if (mEncapsulated->HasInputLevel())
      SetInputLevel(mEncapsulated->GetInputLevel());
    if (mEncapsulated->HasOutputLevel())
      SetOutputLevel(mEncapsulated->GetOutputLevel());

    Reset(expected_sample_rate, 2048);
  }

  void prewarm() override { mEncapsulated->prewarm(); }

  void process(NAM_SAMPLE** input, NAM_SAMPLE** output, const int num_frames) override
  {
    if (!NeedToResample())
      mEncapsulated->process(input, output, num_frames);
    else
      mResampler.ProcessBlock(input, output, num_frames, mBlockProcessFunc);
  }

  int GetLatency() const { return NeedToResample() ? mResampler.GetLatency() : 0; }

  void Reset(const double sampleRate, const int maxBlockSize) override
  {
    mExpectedSampleRate = sampleRate;
    mResampler.Reset(sampleRate, maxBlockSize);

    const double upRatio = sampleRate / GetEncapsulatedSampleRate();
    const auto maxEncapsulatedBlockSize = static_cast<int>(std::ceil(static_cast<double>(maxBlockSize) / upRatio));
    mEncapsulated->ResetAndPrewarm(sampleRate, maxEncapsulatedBlockSize);
  }

  double GetEncapsulatedSampleRate() const { return GetNAMSampleRate(mEncapsulated); }

private:
  bool NeedToResample() const { return GetExpectedSampleRate() != GetEncapsulatedSampleRate(); }

  std::unique_ptr<nam::DSP> mEncapsulated;
  dsp::ResamplingContainer<NAM_SAMPLE, 1, 12> mResampler;
  std::function<void(NAM_SAMPLE**, NAM_SAMPLE**, int)> mBlockProcessFunc;
};

// Amp model block. Mono internally (like the neural net itself): stereo input is
// summed to mono before inference and the mono result is duplicated to both
// output channels, matching the reference plugin's whole-signal-path behavior -
// this avoids doubling NAM inference cost per block and avoids the alternative of
// running the same stateful model instance twice per callback (once per channel),
// which would corrupt its internal state by interleaving L/R history.
class NAMBlock : public IBlock
{
public:
  void Process(BlockSample** inputs, BlockSample** outputs, int numFrames) override
  {
    if (mModelSwapPending.exchange(false, std::memory_order_acq_rel))
      mModel = std::move(mStagedModel);

    if (!mModel)
    {
      for (int c = 0; c < 2; c++)
        for (int s = 0; s < numFrames; s++)
          outputs[c][s] = inputs[c][s];
      return;
    }

    const double inputGain = DbToLinear(mInputTrimDB);
    for (int s = 0; s < numFrames; s++)
      mMonoIn[s] = 0.5 * (inputs[0][s] + inputs[1][s]) * inputGain;

    NAM_SAMPLE* inPtr = mMonoIn.data();
    NAM_SAMPLE* outPtr = mMonoOut.data();
    mModel->process(&inPtr, &outPtr, numFrames);

    double outputGainDB = mOutputTrimDB;
    if (mOutputMode == 1 && mModel->HasLoudness())
    {
      constexpr double targetLoudness = -18.0;
      outputGainDB += targetLoudness - mModel->GetLoudness();
    }
    const double outputGain = DbToLinear(outputGainDB);

    for (int c = 0; c < 2; c++)
      for (int s = 0; s < numFrames; s++)
        outputs[c][s] = mMonoOut[s] * outputGain;
  }

  void Reset(double sampleRate, int maxBlockSize) override
  {
    mSampleRate = sampleRate;
    mMaxBlockSize = maxBlockSize;
    mMonoIn.assign(static_cast<size_t>(maxBlockSize), 0.0);
    mMonoOut.assign(static_cast<size_t>(maxBlockSize), 0.0);
    if (mModel)
      mModel->Reset(sampleRate, maxBlockSize);
  }

  // Not real-time safe - call from the UI/idle thread only. Loads and validates a
  // .nam file, then stages it for Process() to pick up on its next call, mirroring
  // the reference plugin's _StageModel but scoped to this one block.
  // Returns an empty string on success, or an error message on failure.
  std::string LoadModel(const std::string& path)
  {
    try
    {
      auto dspPath = std::filesystem::u8path(path);
      std::unique_ptr<nam::DSP> model = nam::get_dsp(dspPath);

      if (model->NumInputChannels() != 1)
        throw std::runtime_error("Model must have 1 input channel, but has "
                                  + std::to_string(model->NumInputChannels()));
      if (model->NumOutputChannels() != 1)
        throw std::runtime_error("Model must have 1 output channel, but has "
                                  + std::to_string(model->NumOutputChannels()));

      auto wrapped = std::make_unique<ResamplingNAM>(std::move(model), mSampleRate);
      wrapped->Reset(mSampleRate, mMaxBlockSize);

      mStagedModel = std::move(wrapped);
      mModelPath = path;
      mModelSwapPending.store(true, std::memory_order_release);
    }
    catch (const std::exception& e)
    {
      return e.what();
    }
    return "";
  }

  int NumParams() const override { return 3; }

  void SetParam(int localParamIdx, double value) override
  {
    switch (localParamIdx)
    {
      case 0: mInputTrimDB = value; break;
      case 1: mOutputTrimDB = value; break;
      case 2: mOutputMode = static_cast<int>(value); break;
      default: break;
    }
  }

  double GetParam(int localParamIdx) const override
  {
    switch (localParamIdx)
    {
      case 0: return mInputTrimDB;
      case 1: return mOutputTrimDB;
      case 2: return static_cast<double>(mOutputMode);
      default: return 0.0;
    }
  }

  ParamMeta GetParamMeta(int localParamIdx) const override
  {
    switch (localParamIdx)
    {
      case 0: return ParamMeta{"Input Trim", 0.0, -20.0, 20.0, 0.1, "dB"};
      case 1: return ParamMeta{"Output Trim", 0.0, -40.0, 40.0, 0.1, "dB"};
      // 0 = Raw, 1 = Normalized (matches the DSP-side handling in Process()).
      case 2: return ParamMeta{"Output Mode", 1.0, 0.0, 1.0, 1.0, ""};
      default: return ParamMeta{};
    }
  }

  int GetLatencySamples() const override { return mModel ? mModel->GetLatency() : 0; }

  EBlockType GetType() const override { return kBlockNAM; }

  void SerializeExtra(iplug::IByteChunk& chunk) const override { chunk.PutStr(mModelPath.c_str()); }

  int UnserializeExtra(const iplug::IByteChunk& chunk, int startPos) override
  {
    WDL_String path;
    const int pos = chunk.GetStr(path, startPos);
    if (path.GetLength())
      LoadModel(path.Get());
    return pos;
  }

private:
  static double DbToLinear(double db) { return std::pow(10.0, db / 20.0); }

  std::unique_ptr<ResamplingNAM> mModel;
  std::unique_ptr<ResamplingNAM> mStagedModel;
  std::atomic<bool> mModelSwapPending{false};
  std::string mModelPath;

  double mInputTrimDB = 0.0;
  double mOutputTrimDB = 0.0;
  int mOutputMode = 1;

  double mSampleRate = 44100.0;
  int mMaxBlockSize = 512;
  std::vector<NAM_SAMPLE> mMonoIn;
  std::vector<NAM_SAMPLE> mMonoOut;
};

} // namespace rack
