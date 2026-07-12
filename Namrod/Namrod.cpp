#include <algorithm>
#include <string>

#include "Namrod.h"
#include "IPlug_include_in_plug_src.h"
#include "IControls.h"

#include "Rack/BlockRegistry.h"

using namespace rack;

Namrod::Namrod(const InstanceInfo& info)
: Plugin(info, MakeConfig(kNumParams, kNumPresets))
{
  for (int i = 0; i < kMaxSlots; i++)
  {
    mSlotTypePendingSync[i].store(-1, std::memory_order_relaxed);

    const std::string typeName = "Slot " + std::to_string(i + 1) + " Type";
    const std::string bypassName = "Slot " + std::to_string(i + 1) + " Bypass";

    GetParam(SlotTypeParamIdx(i))
      ->InitEnum(typeName.c_str(), kBlockNone, {"None", "Passthrough", "Gain", "NAM", "IR", "Delay"});
    GetParam(SlotBypassParamIdx(i))->InitBool(bypassName.c_str(), false);

    for (int j = 0; j < kMaxParamsPerSlot; j++)
    {
      const std::string paramName = "Slot " + std::to_string(i + 1) + " Param " + std::to_string(j);
      GetParam(SlotParamIdx(i, j))->InitDouble(paramName.c_str(), 0.0, 0.0, 1.0, 0.01);
    }
  }

#if IPLUG_EDITOR // http://bit.ly/2S64BDd
  mMakeGraphicsFunc = [&]() {
    return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS, GetScaleForScreen(PLUG_WIDTH, PLUG_HEIGHT));
  };

  mLayoutFunc = [&](IGraphics* pGraphics) {
    pGraphics->AttachCornerResizer(EUIResizerMode::Scale, false);
    pGraphics->AttachPanelBackground(COLOR_GRAY);
    pGraphics->LoadFont("Roboto-Regular", ROBOTO_FN);
    const IRECT b = pGraphics->GetBounds();
    pGraphics->AttachControl(new ITextControl(b.GetFromTop(40), "Namrod Rack (debug view - Phase 1)", IText(20)));

    // Minimal debug controls for the first two slots only, just to prove
    // add/remove/reorder + per-slot params work end to end. Replaced by a
    // proper dynamic rack UI in a later phase.
    const int numDebugSlots = 2;
    const float slotW = b.W() / (numDebugSlots + 1);
    for (int i = 0; i < numDebugSlots; i++)
    {
      const IRECT slotArea = b.GetFromTop(400).GetGridCell(0, i, 1, numDebugSlots + 1).GetPadded(-10);
      pGraphics->AttachControl(new ITextControl(slotArea.GetFromTop(20), ("Slot " + std::to_string(i + 1)).c_str()));
      pGraphics->AttachControl(new IVKnobControl(slotArea.GetFromTop(120).GetVShifted(30), SlotTypeParamIdx(i), "Type"));
      pGraphics->AttachControl(
        new IVKnobControl(slotArea.GetFromTop(120).GetVShifted(160), SlotParamIdx(i, 0), "Param 0"));
      pGraphics->AttachControl(
        new IVSwitchControl(slotArea.GetFromTop(40).GetVShifted(290), SlotBypassParamIdx(i), "Bypass"));
    }

    const IRECT swapArea = b.GetFromTop(400).GetGridCell(0, numDebugSlots, 1, numDebugSlots + 1).GetPadded(-10);
    pGraphics->AttachControl(new IVButtonControl(
      swapArea.GetFromTop(40).GetVShifted(30),
      [this](IControl* pCaller) { mRack.RequestMoveSlot(0, 1); }, "Swap 0<->1"));
  };
#endif
}

void Namrod::OnReset()
{
  mRack.Reset(GetSampleRate(), GetBlockSize());

  const size_t blockSize = static_cast<size_t>(GetBlockSize());
  mMonoDupBuffer.assign(blockSize, 0.0);
  mScratchOutL.assign(blockSize, 0.0);
  mScratchOutR.assign(blockSize, 0.0);
}

void Namrod::OnIdle()
{
  mRack.ProcessPendingRequests();
  _SyncDirtySlotParamBanks();
}

void Namrod::_SyncDirtySlotParamBanks()
{
  bool anyChanged = false;

  for (int i = 0; i < kMaxSlots; i++)
  {
    const int requested = mSlotTypePendingSync[i].exchange(-1, std::memory_order_acq_rel);
    if (requested < 0)
      continue;

    anyChanged = true;

    // Thrown away immediately - used only to read GetParamMeta() for each local
    // param. The real instance used on the audio thread is constructed
    // separately by RackChain::ProcessPendingRequests().
    auto probe = CreateBlock(static_cast<EBlockType>(requested));
    const int numLocalParams = probe ? probe->NumParams() : 0;

    for (int j = 0; j < kMaxParamsPerSlot; j++)
    {
      if (j < numLocalParams)
      {
        const ParamMeta meta = probe->GetParamMeta(j);
        GetParam(SlotParamIdx(i, j))
          ->InitDouble(meta.name, meta.defaultValue, meta.minValue, meta.maxValue, meta.step, meta.label);
      }
      else
      {
        GetParam(SlotParamIdx(i, j))->InitDouble("", 0.0, 0.0, 1.0, 0.01);
      }
    }
  }

  if (anyChanged)
    InformHostOfParameterDetailsChange();
}

void Namrod::OnParamChange(int paramIdx)
{
  if (paramIdx >= kSlotTypeBase && paramIdx < kSlotTypeBase + kMaxSlots)
  {
    const int slot = paramIdx - kSlotTypeBase;
    const auto newType = static_cast<EBlockType>(GetParam(paramIdx)->Int());
    mSlotTypePendingSync[slot].store(static_cast<int>(newType), std::memory_order_release);
    mRack.RequestSlotType(slot, newType);
  }
  else if (paramIdx >= kSlotBypassBase && paramIdx < kSlotBypassBase + kMaxSlots)
  {
    const int slot = paramIdx - kSlotBypassBase;
    mRack.SetSlotBypassed(slot, GetParam(paramIdx)->Bool());
  }
  else if (paramIdx >= kSlotParamBase && paramIdx < kNumParams)
  {
    const int offset = paramIdx - kSlotParamBase;
    const int slot = offset / kMaxParamsPerSlot;
    const int localParamIdx = offset % kMaxParamsPerSlot;
    mRack.SetSlotParam(slot, localParamIdx, GetParam(paramIdx)->Value());
  }
}

#if IPLUG_DSP
void Namrod::ProcessBlock(sample** inputs, sample** outputs, int nFrames)
{
  const int nChansIn = NInChansConnected();
  const int nChansOut = NOutChansConnected();

  sample* rackInputs[2];
#ifdef APP_API
  // Standalone: we can't know in advance which physical input (if any) a mono
  // guitar cable is plugged into - the audio settings dialog's channel
  // pickers don't actually affect what gets opened (see config.h), so both of
  // a typical interface's inputs are captured regardless. Sum rather than
  // average or duplicate just one channel: silence + signal = signal, so this
  // reaches full gain no matter which physical jack has the source. Matches
  // the reference NAM plugin's own standalone-specific handling (skips the
  // division by channel count that a real DAW-stereo signal would need).
  for (int s = 0; s < nFrames; s++)
  {
    double sum = 0.0;
    for (int c = 0; c < nChansIn; c++)
      sum += inputs[c][s];
    mMonoDupBuffer[s] = sum;
  }
  rackInputs[0] = mMonoDupBuffer.data();
  rackInputs[1] = mMonoDupBuffer.data();
#else
  // In a DAW, NInChansConnected() reflects the track's real bus width - a
  // mono track truly means mono (duplicate it), a stereo bus truly means
  // independent L/R (don't touch it, so genuine stereo content isn't summed
  // into double loudness).
  rackInputs[0] = inputs[0];
  if (nChansIn >= 2)
  {
    rackInputs[1] = inputs[1];
  }
  else
  {
    std::copy(inputs[0], inputs[0] + nFrames, mMonoDupBuffer.begin());
    rackInputs[1] = mMonoDupBuffer.data();
  }
#endif

  sample* rackOutputs[2] = {mScratchOutL.data(), mScratchOutR.data()};
  mRack.Process(rackInputs, rackOutputs, nFrames);

  // Only write to however many output channels are actually connected -
  // outputs[1] isn't guaranteed valid when nChansOut < 2.
  for (int c = 0; c < nChansOut; c++)
  {
    const sample* src = (c == 0) ? mScratchOutL.data() : mScratchOutR.data();
    std::copy(src, src + nFrames, outputs[c]);
  }
}
#endif
