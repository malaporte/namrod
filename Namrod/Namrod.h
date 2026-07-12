#pragma once

#include <array>
#include <atomic>
#include <vector>

#include "IPlug_include_in_plug_hdr.h"

#include "Rack/RackChain.h"

const int kNumPresets = 1;

enum EParams
{
  kSlotTypeBase = 0,
  kSlotBypassBase = kSlotTypeBase + rack::kMaxSlots,
  kSlotParamBase = kSlotBypassBase + rack::kMaxSlots,
  kNumParams = kSlotParamBase + rack::kMaxSlots * rack::kMaxParamsPerSlot
};

inline int SlotTypeParamIdx(int slot) { return kSlotTypeBase + slot; }
inline int SlotBypassParamIdx(int slot) { return kSlotBypassBase + slot; }
inline int SlotParamIdx(int slot, int localParamIdx) { return kSlotParamBase + slot * rack::kMaxParamsPerSlot + localParamIdx; }

using namespace iplug;
using namespace igraphics;

class Namrod final : public Plugin
{
public:
  Namrod(const InstanceInfo& info);

  void OnReset() override;
  void OnIdle() override;
  void OnParamChange(int paramIdx) override;

#if IPLUG_DSP // http://bit.ly/2S64BDd
  void ProcessBlock(sample** inputs, sample** outputs, int nFrames) override;
#endif

private:
  // Re-syncs a slot's generic param bank (name/range/default) to match the type
  // just requested for that slot, and tells the host the param details changed.
  // Called from OnIdle() only - never real-time safe, never called from
  // OnParamChange directly (which may run on the audio thread for host automation).
  void _SyncDirtySlotParamBanks();

  rack::RackChain mRack;

  // Set (any thread, in OnParamChange) when a slot's type param changes; consumed
  // (UI thread, in OnIdle) to know which slots' param banks need re-syncing.
  // -1 == nothing pending.
  std::array<std::atomic<int>, rack::kMaxSlots> mSlotTypePendingSync;

  // Pre-allocated (in OnReset) so ProcessBlock never allocates. mMonoDupBuffer
  // holds a duplicate of channel 0 when only one input channel is actually
  // connected (e.g. a guitar plugged into a single interface input) so the
  // rack's internal stereo bus sees the same full-amplitude signal on both
  // channels, rather than silence on one side. mScratchOutL/R are the rack's
  // real output, copied out to however many output channels are actually
  // connected (which may be fewer than 2).
  std::vector<sample> mMonoDupBuffer;
  std::vector<sample> mScratchOutL;
  std::vector<sample> mScratchOutR;
};
