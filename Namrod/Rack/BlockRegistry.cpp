#include "BlockRegistry.h"

#include "Blocks/DelayBlock.h"
#include "Blocks/GainBlock.h"
#include "Blocks/IRBlock.h"
#include "Blocks/NAMBlock.h"
#include "Blocks/PassthroughBlock.h"

namespace rack
{
std::unique_ptr<IBlock> CreateBlock(EBlockType type)
{
  switch (type)
  {
    case kBlockPassthrough:
      return std::make_unique<PassthroughBlock>();
    case kBlockGain:
      return std::make_unique<GainBlock>();
    case kBlockNAM:
      return std::make_unique<NAMBlock>();
    case kBlockIR:
      return std::make_unique<IRBlock>();
    case kBlockDelay:
      return std::make_unique<DelayBlock>();
    case kBlockNone:
    case kNumBlockTypes:
    default:
      return nullptr;
  }
}

} // namespace rack
