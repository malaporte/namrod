#include "RackChain.h"

#include "BlockRegistry.h"

namespace rack
{
RackChain::RackChain()
{
  for (int i = 0; i < kMaxSlots; i++)
  {
    mPendingSlotType[i].store(-1, std::memory_order_relaxed);
    mSlotOrder[i] = i;
    mStagedSlotOrder[i] = i;
  }
}

void RackChain::Reset(double sampleRate, int maxBlockSize)
{
  mSampleRate = sampleRate;
  mMaxBlockSize = maxBlockSize;

  mScratchA.assign(2, std::vector<BlockSample>(static_cast<size_t>(maxBlockSize), 0.0));
  mScratchB.assign(2, std::vector<BlockSample>(static_cast<size_t>(maxBlockSize), 0.0));
  mScratchAPointers = {mScratchA[0].data(), mScratchA[1].data()};
  mScratchBPointers = {mScratchB[0].data(), mScratchB[1].data()};

  for (int i = 0; i < kMaxSlots; i++)
  {
    mSlotOrder[i] = i;
    mStagedSlotOrder[i] = i;
    if (mSlots[i])
      mSlots[i]->Reset(sampleRate, maxBlockSize);
  }
}

void RackChain::Process(BlockSample** inputs, BlockSample** outputs, int numFrames)
{
  ApplyStaging();

  BlockSample** currentInput = inputs;
  BlockSample** currentOutput = mScratchAPointers.data();
  BlockSample** nextOutput = mScratchBPointers.data();

  for (int pos = 0; pos < kMaxSlots; pos++)
  {
    const int slotIdx = mSlotOrder[pos];
    IBlock* block = mSlots[slotIdx].get();
    if (block == nullptr || mSlotBypassed[slotIdx].load(std::memory_order_relaxed))
      continue;

    block->Process(currentInput, currentOutput, numFrames);
    currentInput = currentOutput;
    std::swap(currentOutput, nextOutput);
  }

  for (int c = 0; c < 2; c++)
  {
    for (int s = 0; s < numFrames; s++)
    {
      outputs[c][s] = currentInput[c][s];
    }
  }
}

void RackChain::ApplyStaging()
{
  for (int i = 0; i < kMaxSlots; i++)
  {
    if (mSlotSwapPending[i].load(std::memory_order_acquire))
    {
      mSlots[i] = std::move(mStagedSlots[i]);
      mSlotSwapPending[i].store(false, std::memory_order_release);
    }
  }

  if (mOrderSwapPending.load(std::memory_order_acquire))
  {
    mSlotOrder = mStagedSlotOrder;
    mOrderSwapPending.store(false, std::memory_order_release);
  }
}

void RackChain::RequestSlotType(int slotIdx, EBlockType newType)
{
  if (slotIdx < 0 || slotIdx >= kMaxSlots)
    return;
  mPendingSlotType[slotIdx].store(static_cast<int>(newType), std::memory_order_release);
}

void RackChain::ProcessPendingRequests()
{
  for (int i = 0; i < kMaxSlots; i++)
  {
    const int requested = mPendingSlotType[i].load(std::memory_order_acquire);
    if (requested < 0)
      continue;

    mPendingSlotType[i].store(-1, std::memory_order_release);

    auto newBlock = CreateBlock(static_cast<EBlockType>(requested));
    if (newBlock)
      newBlock->Reset(mSampleRate, mMaxBlockSize);

    // If the audio thread hasn't picked up a previously staged block for this slot
    // yet, this simply replaces it (destructed here, off the audio thread) in favor
    // of the newest request.
    mStagedSlots[i] = std::move(newBlock);
    mSlotSwapPending[i].store(true, std::memory_order_release);
  }
}

void RackChain::SetSlotBypassed(int slotIdx, bool bypassed)
{
  if (slotIdx < 0 || slotIdx >= kMaxSlots)
    return;
  mSlotBypassed[slotIdx].store(bypassed, std::memory_order_relaxed);
}

bool RackChain::IsSlotBypassed(int slotIdx) const
{
  if (slotIdx < 0 || slotIdx >= kMaxSlots)
    return false;
  return mSlotBypassed[slotIdx].load(std::memory_order_relaxed);
}

void RackChain::SetSlotParam(int slotIdx, int localParamIdx, double value)
{
  if (slotIdx < 0 || slotIdx >= kMaxSlots)
    return;
  if (IBlock* block = mSlots[slotIdx].get())
    block->SetParam(localParamIdx, value);
}

double RackChain::GetSlotParam(int slotIdx, int localParamIdx) const
{
  if (slotIdx < 0 || slotIdx >= kMaxSlots)
    return 0.0;
  if (IBlock* block = mSlots[slotIdx].get())
    return block->GetParam(localParamIdx);
  return 0.0;
}

EBlockType RackChain::GetSlotType(int slotIdx) const
{
  if (slotIdx < 0 || slotIdx >= kMaxSlots)
    return kBlockNone;
  if (IBlock* block = mSlots[slotIdx].get())
    return block->GetType();
  return kBlockNone;
}

IBlock* RackChain::GetSlotBlock(int slotIdx)
{
  if (slotIdx < 0 || slotIdx >= kMaxSlots)
    return nullptr;
  return mSlots[slotIdx].get();
}

int RackChain::GetSlotOrderPosition(int slotIdx) const
{
  for (int pos = 0; pos < kMaxSlots; pos++)
  {
    if (mSlotOrder[pos] == slotIdx)
      return pos;
  }
  return -1;
}

void RackChain::RequestMoveSlot(int fromPosition, int toPosition)
{
  if (fromPosition < 0 || fromPosition >= kMaxSlots || toPosition < 0 || toPosition >= kMaxSlots
      || fromPosition == toPosition)
    return;

  std::array<int, kMaxSlots> newOrder = mSlotOrder;
  const int moved = newOrder[fromPosition];

  if (fromPosition < toPosition)
  {
    for (int p = fromPosition; p < toPosition; p++)
      newOrder[p] = newOrder[p + 1];
  }
  else
  {
    for (int p = fromPosition; p > toPosition; p--)
      newOrder[p] = newOrder[p - 1];
  }
  newOrder[toPosition] = moved;

  mStagedSlotOrder = newOrder;
  mOrderSwapPending.store(true, std::memory_order_release);
}

} // namespace rack
