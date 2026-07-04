#pragma once
#include "pch.h"
#include "Shared/Video/BaseVideoFilter.h"
#include "Shared/Emulator.h"

// Converts the VDP's raw framebuffer (one 9-bit CRAM colour value per pixel:
// bits 0-2 = R, 3-5 = G, 6-8 = B) into RGB888 using the Mega Drive DAC intensity
// lookup table (ares color.cpp). Only the "normal" intensity row is used - shadow /
// highlight are not modelled (see MdVdp.h).
class MdDefaultVideoFilter : public BaseVideoFilter
{
private:
	uint32_t _calculatedPalette[512] = {};

	void InitLookupTable()
	{
		//Mega Drive 3-bit-per-channel -> 8-bit intensity ("normal" row)
		static constexpr uint8_t normal[8] = { 0, 52, 87, 116, 144, 172, 206, 255 };
		for(int c = 0; c < 512; c++) {
			uint8_t r = normal[c & 0x7];
			uint8_t g = normal[(c >> 3) & 0x7];
			uint8_t b = normal[(c >> 6) & 0x7];
			_calculatedPalette[c] = 0xFF000000 | (r << 16) | (g << 8) | b;
		}
	}

public:
	MdDefaultVideoFilter(Emulator* emu) : BaseVideoFilter(emu)
	{
		InitLookupTable();
	}

	//The VDP already reports an exact viewport, so no overscan cropping is applied.
	OverscanDimensions GetOverscan() override { return {}; }

	void ApplyFilter(uint16_t* ppuOutputBuffer) override
	{
		uint32_t* out = GetOutputBuffer();
		FrameInfo frame = _frameInfo;
		for(uint32_t i = 0; i < frame.Width * frame.Height; i++) {
			out[i] = _calculatedPalette[ppuOutputBuffer[i] & 0x1FF];
		}
	}
};
