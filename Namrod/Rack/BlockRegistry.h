#pragma once

#include <memory>

#include "IBlock.h"

namespace rack
{
// Single factory point for slot-type -> concrete IBlock construction, so new
// block types (reverb, tone stack, noise gate ports, ...) register in one place.
std::unique_ptr<IBlock> CreateBlock(EBlockType type);

} // namespace rack
