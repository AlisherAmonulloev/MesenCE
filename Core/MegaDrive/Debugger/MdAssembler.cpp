#include "pch.h"
#include "MegaDrive/Debugger/MdAssembler.h"

MdAssembler::MdAssembler(LabelManager* labelManager)
{
	_labelManager = labelManager;
}

uint32_t MdAssembler::AssembleCode(string code, uint32_t startAddress, int16_t* assembledCode)
{
	//Not implemented yet (documented gap - see this class' header comment). Report every
	//non-empty line as a parsing error rather than guessing at bytes.
	uint32_t count = 0;
	size_t pos = 0;
	while(pos <= code.size()) {
		size_t eol = code.find('\n', pos);
		string line = code.substr(pos, eol == string::npos ? string::npos : eol - pos);
		bool blank = line.find_first_not_of(" \t\r") == string::npos;

		assembledCode[count++] = blank ? (int16_t)AssemblerSpecialCodes::OK : (int16_t)AssemblerSpecialCodes::ParsingError;
		assembledCode[count++] = (int16_t)AssemblerSpecialCodes::EndOfLine;

		if(eol == string::npos) {
			break;
		}
		pos = eol + 1;
	}

	return count;
}
