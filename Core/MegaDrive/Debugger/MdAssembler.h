#pragma once
#include "pch.h"
#include "Debugger/IAssembler.h"

class LabelManager;

// Documented gap (lower priority per this phase's scope): no real 68000/Z80 assembler is
// implemented yet. This stub satisfies IAssembler so MdDebugger/MdZ80Debugger can return a valid
// (non-null) assembler instance - assembling any code always fails with ParsingError rather than
// silently producing garbage bytes or crashing. A real assembler (mnemonic parsing, addressing
// mode encoding, label resolution) can be added in a future pass, mirroring SmsAssembler/
// WsAssembler's approach.
class MdAssembler final : public IAssembler
{
private:
	LabelManager* _labelManager;

public:
	MdAssembler(LabelManager* labelManager);

	uint32_t AssembleCode(string code, uint32_t startAddress, int16_t* assembledCode) override;
};
