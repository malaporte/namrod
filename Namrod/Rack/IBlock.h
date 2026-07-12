#pragma once

#include "IPlugStructs.h"

namespace rack
{
using BlockSample = double;

enum EBlockType
{
  kBlockNone = 0,
  kBlockPassthrough,
  kBlockGain,
  kBlockNAM,
  kBlockIR,
  kBlockDelay,
  kNumBlockTypes
};

// Metadata needed once, when a slot's block type is (re)assigned, to (re)configure
// the corresponding iPlug2 IParam for that slot (name/range/step/default).
struct ParamMeta
{
  const char* name = "";
  double defaultValue = 0.0;
  double minValue = 0.0;
  double maxValue = 1.0;
  double step = 0.01;
  const char* label = "";
};

// A single unit in the signal chain: a NAM model, an IR cab, or a standard effect.
// Process() must be real-time safe. Reset() and (Un)SerializeExtra() are not, and
// are only ever called off the audio thread (Reset() during OnReset(), which iPlug2
// guarantees isn't concurrent with ProcessBlock; loading/staging happens off-thread
// and is swapped in by RackChain, mirroring the reference plugin's staging pattern).
class IBlock
{
public:
  virtual ~IBlock() = default;

  // Audio-thread hot path. No allocation, no locking, no exceptions.
  // inputs/outputs are always 2-channel (L, R) at this boundary.
  virtual void Process(BlockSample** inputs, BlockSample** outputs, int numFrames) = 0;

  // Called when sample rate or max block size changes. Not real-time safe (may allocate).
  virtual void Reset(double sampleRate, int maxBlockSize) = 0;

  virtual int NumParams() const = 0;
  virtual void SetParam(int localParamIdx, double value) = 0;
  virtual double GetParam(int localParamIdx) const = 0;
  virtual ParamMeta GetParamMeta(int localParamIdx) const = 0;

  // For future PDC; 0 for all v1 block types except NAM (resampler latency).
  virtual int GetLatencySamples() const { return 0; }

  virtual EBlockType GetType() const = 0;

  // Non-numeric persistent state (e.g. a loaded model/IR file path). Not real-time safe.
  virtual void SerializeExtra(iplug::IByteChunk& chunk) const {}
  virtual int UnserializeExtra(const iplug::IByteChunk& chunk, int startPos) { return startPos; }
};

} // namespace rack
