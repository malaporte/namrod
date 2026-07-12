#pragma once

#include <array>
#include <atomic>
#include <memory>
#include <vector>

#include "IBlock.h"

namespace rack
{
constexpr int kMaxSlots = 8;
constexpr int kMaxParamsPerSlot = 8;

// Fixed-size, reorderable chain of IBlocks. Owns the audio-thread-safe machinery
// for changing a slot's block type and for reordering slots, both of which need to
// happen without allocating or locking on the audio thread:
//
//  - Slot type changes: OnParamChange (which may run on the audio thread, if a host
//    automates the slot-type param) only records a request (RequestSlotType). The
//    actual IBlock construction happens in ProcessPendingRequests(), called from
//    Plugin::OnIdle() (UI thread). The fully-constructed block is then swapped into
//    the live slot array by ApplyStaging(), called at the top of Process() (audio
//    thread) - a simple pointer move, mirroring the reference plugin's
//    mStagedModel/mStagedIR/_ApplyDSPStaging() pattern, generalized per-slot.
//
//  - Reordering: never touches IBlock instances, only the order slots are visited
//    in. The new order is staged and swapped into place the same way.
//
// Per-slot numeric params (SetSlotParam) are NOT staged: they're forwarded straight
// to the block's SetParam(), matching how the reference plugin's tone stack
// recomputes filter coefficients directly inside OnParamChange - real-time safe
// because it's just arithmetic, never allocation.
class RackChain
{
public:
  RackChain();

  void Reset(double sampleRate, int maxBlockSize);

  // Audio thread. Applies any pending staged slot/order swaps, then processes.
  void Process(BlockSample** inputs, BlockSample** outputs, int numFrames);

  // Any thread. Records a request; the actual block construction happens later
  // in ProcessPendingRequests().
  void RequestSlotType(int slotIdx, EBlockType newType);

  // UI/idle thread only (called from Plugin::OnIdle()). Not real-time safe.
  void ProcessPendingRequests();

  // Any thread; a plain bool flag read in Process(), no staging needed.
  void SetSlotBypassed(int slotIdx, bool bypassed);
  bool IsSlotBypassed(int slotIdx) const;

  // Any thread; forwarded straight to the block, no staging (see class comment).
  void SetSlotParam(int slotIdx, int localParamIdx, double value);
  double GetSlotParam(int slotIdx, int localParamIdx) const;

  EBlockType GetSlotType(int slotIdx) const;
  int GetSlotOrderPosition(int slotIdx) const;

  // UI/idle thread only. Returns the slot's live block (or nullptr if empty) for
  // callers that need to invoke block-type-specific, non-real-time-safe methods
  // not part of the generic IBlock interface (e.g. dynamic_cast to NAMBlock* to
  // call LoadModel()). Safe because such methods are never called from the audio
  // thread, and each block type that needs this handles its own internal content
  // staging (see NAMBlock::LoadModel), matching the pattern for slot-type changes.
  IBlock* GetSlotBlock(int slotIdx);

  // UI/idle thread only. Stages a new visiting order; applied in ApplyStaging().
  void RequestMoveSlot(int fromPosition, int toPosition);

private:
  void ApplyStaging();

  std::array<std::unique_ptr<IBlock>, kMaxSlots> mSlots;
  std::array<std::unique_ptr<IBlock>, kMaxSlots> mStagedSlots;
  std::array<std::atomic<bool>, kMaxSlots> mSlotSwapPending{};
  // -1 == no pending request. Otherwise an EBlockType to construct on the next
  // ProcessPendingRequests() pass.
  std::array<std::atomic<int>, kMaxSlots> mPendingSlotType;
  std::array<std::atomic<bool>, kMaxSlots> mSlotBypassed{};

  // mSlotOrder[i] = index into mSlots for the i-th slot visited during Process().
  std::array<int, kMaxSlots> mSlotOrder;
  std::array<int, kMaxSlots> mStagedSlotOrder;
  std::atomic<bool> mOrderSwapPending{false};

  double mSampleRate = 44100.0;
  int mMaxBlockSize = 512;

  // Ping-pong scratch buffers used to pass audio between slots without allocating
  // in Process(). Sized to 2 channels x mMaxBlockSize in Reset().
  std::vector<std::vector<BlockSample>> mScratchA;
  std::vector<std::vector<BlockSample>> mScratchB;
  std::vector<BlockSample*> mScratchAPointers;
  std::vector<BlockSample*> mScratchBPointers;
};

} // namespace rack
