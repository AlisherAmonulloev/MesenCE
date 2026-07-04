#include "pch.h"
#include "MegaDrive/MdVdp.h"

// Scanline renderer for the Mega Drive VDP. One call renders a full visible scanline
// by evaluating plane B, plane A (with the window plane overriding it where active) and
// the sprite layer, then compositing them with the priority rules from ares' dac.cpp.

void MdVdp::RenderPlaneLine(bool planeA, uint32_t y, uint8_t* colorOut, uint8_t* prioOut)
{
	uint32_t width = _renderWidth;
	uint16_t base = planeA ? _reg.planeANametable : _reg.planeBNametable;

	uint32_t hmask = 32 * (1 + _reg.nametableWidth) - 1;
	uint32_t vmask = 32 * (1 + _reg.nametableHeight) - 1;
	int planeW = (int)((hmask + 1) * 8);
	int planeH = (int)((vmask + 1) * 8);

	//Horizontal scroll (one value per line/cell/screen depending on the mode).
	static const uint32_t hmaskTable[4] = { 0u, 7u, ~7u, ~0u };
	uint32_t hentry = _reg.hscrollAddress + ((y & hmaskTable[_reg.hscrollMode]) << 1);
	uint16_t hA = ReadVramWord(hentry & 0x7FFF);
	uint16_t hB = ReadVramWord((hentry + 1) & 0x7FFF);
	int hscroll = (planeA ? hA : hB) & 0x3FF;

	for(uint32_t x = 0; x < width; x++) {
		//Vertical scroll: whole-screen or per-16px-column (VSRAM).
		int vscroll;
		if(_reg.vscrollMode) {
			uint32_t col = x >> 4;
			uint32_t idx = col * 2 + (planeA ? 0 : 1);
			vscroll = _vsram[idx % 40] & 0x3FF;
		} else {
			vscroll = _vsram[planeA ? 0 : 1] & 0x3FF;
		}

		int px = ((int)x - hscroll) % planeW;
		if(px < 0) px += planeW;
		int py = ((int)y + vscroll) % planeH;
		if(py < 0) py += planeH;

		uint32_t tileCol = ((uint32_t)px >> 3) & hmask;
		uint32_t tileRow = ((uint32_t)py >> 3) & vmask;
		uint32_t entryWord = base + tileRow * (hmask + 1) + tileCol;
		uint16_t e = ReadVramWord(entryWord & 0x7FFF);

		uint32_t tileIdx = e & 0x7FF;
		bool hflip = (e & 0x800) != 0;
		bool vflip = (e & 0x1000) != 0;
		uint8_t palette = (e >> 13) & 0x3;
		uint8_t prio = (e >> 15) & 0x1;

		int fy = py & 7; if(vflip) fy ^= 7;
		int fx = px & 7; if(hflip) fx ^= 7;
		uint32_t byteAddr = (tileIdx * 32 + fy * 4 + (fx >> 1)) & 0xFFFF;
		uint8_t b = _vram[byteAddr];
		uint8_t color4 = (fx & 1) ? (b & 0xF) : (b >> 4);

		colorOut[x] = color4 ? (uint8_t)((palette << 4) | color4) : 0;
		prioOut[x] = prio;
	}
}

void MdVdp::RenderSprites(uint32_t y, uint8_t* colorOut, uint8_t* prioOut)
{
	uint32_t width = _renderWidth;
	for(uint32_t x = 0; x < width; x++) {
		colorOut[x] = 0;
		prioOut[x] = 0;
	}

	uint32_t maxSprites = _reg.h40 ? 80 : 64;
	uint32_t lineLimit = _reg.h40 ? 20 : 16;
	uint16_t base = _reg.h40 ? (_reg.spriteTable & ~0x1FF) : _reg.spriteTable;

	//Phase 1: walk the sprite link list and collect the sprites intersecting this line.
	uint8_t visible[20];
	uint32_t visCount = 0;
	uint32_t link = 0;
	for(uint32_t iter = 0; iter < maxSprites; iter++) {
		uint32_t ent = base + link * 4;
		uint16_t w0 = ReadVramWord(ent & 0x7FFF);
		uint16_t w1 = ReadVramWord((ent + 1) & 0x7FFF);

		int spriteY = (int)(w0 & 0x1FF) - 128;
		int hTiles = ((w1 >> 8) & 0x3) + 1;
		int hpx = hTiles * 8;
		uint32_t nextLink = w1 & 0x7F;

		if((int)y >= spriteY && (int)y < spriteY + hpx) {
			visible[visCount++] = (uint8_t)link;
			if(visCount >= lineLimit) { _spriteOverflow = true; break; }
		}

		if(nextLink == 0 || nextLink >= maxSprites) break;
		link = nextLink;
	}

	//Phase 2/3: render the collected sprites; earlier sprites in link order win overlaps.
	for(uint32_t i = 0; i < visCount; i++) {
		uint32_t id = visible[i];
		uint32_t ent = base + id * 4;
		uint16_t w0 = ReadVramWord(ent & 0x7FFF);
		uint16_t w1 = ReadVramWord((ent + 1) & 0x7FFF);
		uint16_t w2 = ReadVramWord((ent + 2) & 0x7FFF);
		uint16_t w3 = ReadVramWord((ent + 3) & 0x7FFF);

		int spriteY = (int)(w0 & 0x1FF) - 128;
		int hTiles = ((w1 >> 8) & 0x3) + 1;
		int wTiles = ((w1 >> 10) & 0x3) + 1;
		uint32_t tileBase = w2 & 0x7FF;
		bool hflip = (w2 & 0x800) != 0;
		bool vflip = (w2 & 0x1000) != 0;
		uint8_t palette = (w2 >> 13) & 0x3;
		uint8_t prio = (w2 >> 15) & 0x1;
		int spriteX = (int)(w3 & 0x1FF) - 128;

		int row = (int)y - spriteY;
		if(vflip) row = hTiles * 8 - 1 - row;
		int rowInTile = row & 7;

		for(int col = 0; col < wTiles; col++) {
			int effCol = hflip ? (wTiles - 1 - col) : col;
			uint32_t tileNum = tileBase + effCol * hTiles + (row >> 3);
			for(int p = 0; p < 8; p++) {
				int sx = spriteX + col * 8 + p;
				if(sx < 0 || sx >= (int)width) continue;

				int fx = hflip ? (7 - p) : p;
				uint32_t byteAddr = (tileNum * 32 + rowInTile * 4 + (fx >> 1)) & 0xFFFF;
				uint8_t b = _vram[byteAddr];
				uint8_t color4 = (fx & 1) ? (b & 0xF) : (b >> 4);
				if(!color4) continue;

				if(colorOut[sx] == 0) {
					colorOut[sx] = (uint8_t)((palette << 4) | color4);
					prioOut[sx] = prio;
				} else {
					_spriteCollision = true;
				}
			}
		}
	}
}

void MdVdp::RenderScanline(uint32_t y)
{
	uint32_t width = _renderWidth;
	uint16_t* line = _currentBuffer + y * width;

	if(!_reg.displayEnable) {
		//Display disabled: the whole line shows the backdrop colour.
		uint16_t bg = _cram[_reg.backgroundColor & 0x3F];
		for(uint32_t x = 0; x < width; x++) {
			line[x] = bg;
		}
		return;
	}

	uint8_t aColor[MaxWidth], aPrio[MaxWidth];
	uint8_t bColor[MaxWidth], bPrio[MaxWidth];
	uint8_t sColor[MaxWidth], sPrio[MaxWidth];

	RenderPlaneLine(false, y, bColor, bPrio);
	RenderPlaneLine(true, y, aColor, aPrio);

	//Window plane overrides plane A wherever it is active for this pixel column/row.
	uint16_t winBase = _reg.h40 ? (_reg.windowNametable & ~0x400) : _reg.windowNametable;
	uint32_t winWidth = _reg.h40 ? 64 : 32;
	for(uint32_t x = 0; x < width; x++) {
		bool windowed = ((x < _reg.windowHOffset) ^ _reg.windowHDir) || ((y < _reg.windowVOffset) ^ _reg.windowVDir);
		if(!windowed) {
			continue;
		}

		uint32_t tileCol = x >> 3;
		uint32_t tileRow = y >> 3;
		uint32_t entryWord = winBase + tileRow * winWidth + tileCol;
		uint16_t e = ReadVramWord(entryWord & 0x7FFF);

		uint32_t tileIdx = e & 0x7FF;
		bool hflip = (e & 0x800) != 0;
		bool vflip = (e & 0x1000) != 0;
		uint8_t palette = (e >> 13) & 0x3;
		uint8_t prio = (e >> 15) & 0x1;

		int fy = (int)(y & 7); if(vflip) fy ^= 7;
		int fx = (int)(x & 7); if(hflip) fx ^= 7;
		uint32_t byteAddr = (tileIdx * 32 + fy * 4 + (fx >> 1)) & 0xFFFF;
		uint8_t b = _vram[byteAddr];
		uint8_t color4 = (fx & 1) ? (b & 0xF) : (b >> 4);

		aColor[x] = color4 ? (uint8_t)((palette << 4) | color4) : 0;
		aPrio[x] = prio;
	}

	RenderSprites(y, sColor, sPrio);

	uint8_t backdrop = _reg.backgroundColor & 0x3F;
	for(uint32_t x = 0; x < width; x++) {
		uint8_t aC = aColor[x], bC = bColor[x], sC = sColor[x];
		bool aSolid = (aC & 0xF) != 0;
		bool bSolid = (bC & 0xF) != 0;
		bool sSolid = (sC & 0xF) != 0;
		bool aAbove = aPrio[x] && aSolid;
		bool bAbove = bPrio[x] && bSolid;
		bool sAbove = sPrio[x] && sSolid;

		//Plane priority (ares dac.cpp): choose the highest-priority solid plane pixel.
		uint8_t bg;
		if(aAbove || (aSolid && !bAbove)) {
			bg = aC;
		} else if(bSolid) {
			bg = bC;
		} else {
			bg = backdrop;
		}

		//Sprites sit above the planes when their priority bit is set, or when neither
		//high-priority plane pixel is present.
		uint8_t finalColor;
		if(sAbove || (sSolid && !bAbove && !aAbove)) {
			finalColor = sC;
		} else {
			finalColor = bg;
		}

		line[x] = _cram[finalColor & 0x3F];
	}

	if(_reg.leftColumnBlank) {
		uint16_t bg = _cram[backdrop];
		for(uint32_t x = 0; x < 8 && x < width; x++) {
			line[x] = bg;
		}
	}
}
