#include "pch.h"
#include "MegaDrive/Debugger/MdVdpTools.h"
#include "MegaDrive/MdConsole.h"
#include "MegaDrive/MdTypes.h"
#include "Debugger/DebugTypes.h"
#include "Debugger/MemoryDumper.h"
#include "Debugger/Debugger.h"
#include "Shared/SettingTypes.h"

namespace {
	uint16_t ReadVramWord(uint8_t* vram, uint32_t wordAddr)
	{
		uint32_t b = (wordAddr << 1) & 0xFFFF;
		return ((uint16_t)vram[b] << 8) | vram[b | 1];
	}

	//Genesis CRAM stores a packed 9-bit R(0-2)/G(3-5)/B(6-8) value (see MdVdp.h/MdVdp::WriteCram) -
	//distinct from the raw 0000 BBB0 GGG0 RRR0 hardware word format exposed through the VDP data
	//port. Converts a 3-bit channel to 8-bit the same way ColorUtilities::Convert5BitTo8Bit does
	//for 5-bit channels.
	uint8_t Convert3BitTo8Bit(uint8_t color)
	{
		return (uint8_t)((color << 5) | (color << 2) | (color >> 1));
	}

	uint32_t Bgr333ToArgb(uint16_t value)
	{
		uint8_t r = Convert3BitTo8Bit(value & 0x07);
		uint8_t g = Convert3BitTo8Bit((value >> 3) & 0x07);
		uint8_t b = Convert3BitTo8Bit((value >> 6) & 0x07);
		return 0xFF000000 | (r << 16) | (g << 8) | b;
	}
}

MdVdpTools::MdVdpTools(Debugger* debugger, Emulator* emu, MdConsole* console) : PpuTools(debugger, emu)
{
	_console = console;
}

FrameInfo MdVdpTools::GetTilemapSize(GetTilemapOptions options, BaseState& baseState)
{
	MdVdpState& state = (MdVdpState&)baseState;

	if(options.Layer == 2) {
		//Window plane - fixed-size grid matching the current H32/H40 mode, full frame height
		uint32_t winWidth = state.H40 ? 64 : 32;
		return { winWidth * 8, state.FrameHeight };
	}

	uint32_t hmask = 32 * (1 + state.NametableWidth);
	uint32_t vmask = 32 * (1 + state.NametableHeight);
	return { hmask * 8, vmask * 8 };
}

DebugTilemapInfo MdVdpTools::GetTilemap(GetTilemapOptions options, BaseState& baseState, BaseState& ppuToolsState, uint8_t* vram, uint32_t* palette, uint32_t* outBuffer)
{
	MdVdpState& state = (MdVdpState&)baseState;
	FrameInfo size = GetTilemapSize(options, baseState);

	DebugTilemapInfo result = {};
	result.Bpp = 4;
	result.Format = TileFormat::WsBpp4Packed; //4bpp packed nibbles - see MdDisUtils/MdVdpRender's own tile decode
	result.TileWidth = 8;
	result.TileHeight = 8;
	result.ColumnCount = size.Width / 8;
	result.RowCount = size.Height / 8;
	result.ScrollWidth = state.FrameWidth;
	result.ScrollHeight = state.FrameHeight;

	bool grayscale = options.DisplayMode == TilemapDisplayMode::Grayscale;
	if(grayscale) {
		palette = (uint32_t*)_grayscaleColorsBpp4;
	}

	uint16_t base;
	if(options.Layer == 2) {
		base = state.H40 ? (state.WindowNametable & ~0x400) : state.WindowNametable;
		result.ScrollX = 0;
		result.ScrollY = 0;
	} else {
		base = options.Layer == 0 ? state.PlaneANametable : state.PlaneBNametable;
		result.ScrollX = 0;
		result.ScrollY = 0;
	}
	result.TilemapAddress = base * 2;

	for(uint32_t row = 0; row < result.RowCount; row++) {
		for(uint32_t column = 0; column < result.ColumnCount; column++) {
			uint32_t entryWord = base + row * result.ColumnCount + column;
			uint16_t e = ReadVramWord(vram, entryWord & 0x7FFF);

			uint32_t tileIdx = e & 0x7FF;
			bool hflip = (e & 0x800) != 0;
			bool vflip = (e & 0x1000) != 0;
			uint8_t tilePalette = (e >> 13) & 0x3;

			for(int y = 0; y < 8; y++) {
				int fy = vflip ? (7 - y) : y;
				for(int x = 0; x < 8; x++) {
					int fx = hflip ? (7 - x) : x;
					uint32_t byteAddr = (tileIdx * 32 + fy * 4 + (fx >> 1)) & 0xFFFF;
					uint8_t b = vram[byteAddr];
					uint8_t color4 = (fx & 1) ? (b & 0xF) : (b >> 4);
					uint32_t outPos = (row * 8 + y) * result.ColumnCount * 8 + column * 8 + x;
					outBuffer[outPos] = grayscale ? palette[color4] : palette[tilePalette * 16 + color4];
				}
			}
		}
	}

	return result;
}

DebugTilemapTileInfo MdVdpTools::GetTilemapTileInfo(uint32_t x, uint32_t y, uint8_t* vram, GetTilemapOptions options, BaseState& baseState, BaseState& ppuToolsState)
{
	DebugTilemapTileInfo result = {};

	FrameInfo size = GetTilemapSize(options, baseState);
	if(x >= size.Width || y >= size.Height) {
		return result;
	}

	MdVdpState& state = (MdVdpState&)baseState;
	uint32_t columnCount = size.Width / 8;

	uint32_t row = y / 8;
	uint32_t column = x / 8;
	result.Row = row;
	result.Column = column;
	result.Width = 8;
	result.Height = 8;

	uint16_t base = options.Layer == 2 ? (state.H40 ? (state.WindowNametable & ~0x400) : state.WindowNametable)
		: (options.Layer == 0 ? state.PlaneANametable : state.PlaneBNametable);

	uint32_t entryWord = base + row * columnCount + column;
	uint16_t e = ReadVramWord(vram, entryWord & 0x7FFF);

	uint32_t tileIdx = e & 0x7FF;
	uint8_t tilePalette = (e >> 13) & 0x3;

	result.TileMapAddress = (int32_t)(entryWord * 2);
	result.TileIndex = tileIdx;
	result.AddAddress(tileIdx * 32);
	result.PaletteIndex = tilePalette;
	result.PaletteAddress = tilePalette * 16;
	result.HighPriority = (e & 0x8000) ? NullableBoolean::True : NullableBoolean::False;
	result.VerticalMirroring = (e & 0x1000) ? NullableBoolean::True : NullableBoolean::False;
	result.HorizontalMirroring = (e & 0x800) ? NullableBoolean::True : NullableBoolean::False;

	return result;
}

void MdVdpTools::GetSpriteInfo(DebugSpriteInfo& sprite, uint32_t* spritePreview, uint16_t i, MdVdpState& state, uint8_t* vram, uint32_t* palette)
{
	uint16_t base = state.H40 ? (state.SpriteTable & ~0x1FF) : state.SpriteTable;
	uint32_t ent = base + i * 4;

	uint16_t w0 = ReadVramWord(vram, ent & 0x7FFF);
	uint16_t w1 = ReadVramWord(vram, (ent + 1) & 0x7FFF);
	uint16_t w2 = ReadVramWord(vram, (ent + 2) & 0x7FFF);
	uint16_t w3 = ReadVramWord(vram, (ent + 3) & 0x7FFF);

	int spriteY = (int)(w0 & 0x1FF) - 128;
	int hTiles = ((w1 >> 8) & 0x3) + 1;
	int wTiles = ((w1 >> 10) & 0x3) + 1;
	uint32_t tileBase = w2 & 0x7FF;
	bool hflip = (w2 & 0x800) != 0;
	bool vflip = (w2 & 0x1000) != 0;
	uint8_t spritePalette = (w2 >> 13) & 0x3;
	uint8_t prio = (w2 >> 15) & 0x1;
	int spriteX = (int)(w3 & 0x1FF) - 128;

	sprite.SpriteIndex = (int16_t)i;
	sprite.Bpp = 4;
	sprite.Format = TileFormat::WsBpp4Packed;
	sprite.RawY = (int16_t)(w0 & 0x1FF);
	sprite.RawX = (int16_t)(w3 & 0x1FF);
	sprite.Y = (int16_t)spriteY;
	sprite.X = (int16_t)spriteX;
	sprite.Width = (uint16_t)(wTiles * 8);
	sprite.Height = (uint16_t)(hTiles * 8);
	sprite.TileIndex = (int32_t)tileBase;
	sprite.TileAddress = (int32_t)(tileBase * 32);
	sprite.PaletteAddress = spritePalette * 16;
	sprite.Palette = spritePalette;
	sprite.Priority = prio ? DebugSpritePriority::Foreground : DebugSpritePriority::Background;
	sprite.HorizontalMirror = hflip ? NullableBoolean::True : NullableBoolean::False;
	sprite.VerticalMirror = vflip ? NullableBoolean::True : NullableBoolean::False;
	sprite.UseExtendedVram = false;
	sprite.TileCount = 1;
	sprite.TileAddresses[0] = tileBase * 32;

	if(sprite.X + sprite.Width <= 0 || sprite.X >= (int32_t)state.FrameWidth) {
		sprite.Visibility = SpriteVisibility::Offscreen;
	} else {
		sprite.Visibility = SpriteVisibility::Visible;
	}

	for(int col = 0; col < wTiles; col++) {
		int effCol = hflip ? (wTiles - 1 - col) : col;
		for(int row = 0; row < hTiles; row++) {
			int effRow = vflip ? (hTiles - 1 - row) : row;
			uint32_t tileNum = tileBase + effCol * hTiles + effRow;

			for(int y = 0; y < 8; y++) {
				int fy = vflip ? (7 - y) : y;
				for(int x = 0; x < 8; x++) {
					int fx = hflip ? (7 - x) : x;
					uint32_t byteAddr = (tileNum * 32 + fy * 4 + (fx >> 1)) & 0xFFFF;
					uint8_t b = vram[byteAddr];
					uint8_t color4 = (fx & 1) ? (b & 0xF) : (b >> 4);

					uint32_t outX = col * 8 + x;
					uint32_t outY = row * 8 + y;
					uint32_t outOffset = outY * sprite.Width + outX;
					spritePreview[outOffset] = color4 ? palette[spritePalette * 16 + color4] : 0;
				}
			}
		}
	}
}

void MdVdpTools::GetSpritePreview(BaseState& baseState, DebugSpriteInfo* sprites, uint32_t* spritePreviews, uint32_t* palette, uint32_t* outBuffer)
{
	MdVdpState& state = (MdVdpState&)baseState;
	uint32_t bgColor = palette[0];

	std::fill(outBuffer, outBuffer + 320 * 240, bgColor);

	uint32_t maxSprites = state.H40 ? 80 : 64;
	for(int i = (int)maxSprites - 1; i >= 0; i--) {
		DebugSpriteInfo& sprite = sprites[i];
		if(sprite.Visibility == SpriteVisibility::Disabled) {
			continue;
		}

		uint32_t* spritePreview = spritePreviews + i * _spritePreviewSize;
		for(int y = 0; y < sprite.Height; y++) {
			int py = sprite.Y + y;
			if(py < 0 || py >= 240) {
				continue;
			}
			for(int x = 0; x < sprite.Width; x++) {
				int px = sprite.X + x;
				if(px < 0 || px >= 320) {
					continue;
				}
				uint32_t color = spritePreview[y * sprite.Width + x];
				if(color != 0) {
					outBuffer[py * 320 + px] = color;
				}
			}
		}
	}
}

DebugSpritePreviewInfo MdVdpTools::GetSpritePreviewInfo(GetSpritePreviewOptions options, BaseState& baseState, BaseState& ppuToolsState)
{
	MdVdpState& state = (MdVdpState&)baseState;
	DebugSpritePreviewInfo info = {};
	info.Width = 320;
	info.Height = 240;
	info.SpriteCount = state.H40 ? 80 : 64;
	info.CoordOffsetX = 0;
	info.CoordOffsetY = 0;
	info.VisibleX = 0;
	info.VisibleY = 0;
	info.VisibleWidth = state.FrameWidth;
	info.VisibleHeight = state.FrameHeight;
	info.WrapBottomToTop = false;
	return info;
}

void MdVdpTools::GetSpriteList(GetSpritePreviewOptions options, BaseState& baseState, BaseState& ppuToolsState, uint8_t* vram, uint8_t* oamRam, uint32_t* palette, DebugSpriteInfo outBuffer[], uint32_t* spritePreviews, uint32_t* screenPreview)
{
	MdVdpState& state = (MdVdpState&)baseState;
	uint32_t maxSprites = state.H40 ? 80 : 64;

	for(uint32_t i = 0; i < maxSprites; i++) {
		outBuffer[i].Init();
		GetSpriteInfo(outBuffer[i], spritePreviews + (i * _spritePreviewSize), (uint16_t)i, state, vram, palette);
	}

	GetSpritePreview(baseState, outBuffer, spritePreviews, palette, screenPreview);
}

DebugPaletteInfo MdVdpTools::GetPaletteInfo(GetPaletteInfoOptions options)
{
	DebugPaletteInfo info = {};
	info.HasMemType = true;
	info.PaletteMemType = MemoryType::MdCram;

	//RawPalette below uses our own packed R(0-2)/G(3-5)/B(6-8) internal CRAM format (see
	//Bgr333ToArgb above) rather than matching RawPaletteFormat::Rgb333's PC-Engine-specific bit
	//order exactly - RgbPalette (the actual rendered colors) is always correct either way; only
	//the raw hex breakdown shown by a palette-editing UI could be mislabeled. No UI exists to
	//exercise this in the current phase.
	info.RawFormat = RawPaletteFormat::Rgb333;
	info.ColorsPerPalette = 16;
	info.BgColorCount = 64;
	info.SpriteColorCount = 64;
	info.SpritePaletteOffset = 0;
	info.ColorCount = 64;

	uint8_t* cram = _debugger->GetMemoryDumper()->GetMemoryBuffer(MemoryType::MdCram);
	if(cram) {
		uint16_t* colors = (uint16_t*)cram;
		for(int i = 0; i < 64; i++) {
			info.RawPalette[i] = colors[i];
			info.RgbPalette[i] = Bgr333ToArgb(colors[i]);
		}
	}

	return info;
}

void MdVdpTools::SetPaletteColor(int32_t colorIndex, uint32_t color)
{
	if(colorIndex < 0 || colorIndex >= 64) {
		return;
	}

	uint8_t r = (color >> 16) & 0xFF;
	uint8_t g = (color >> 8) & 0xFF;
	uint8_t b = color & 0xFF;
	uint16_t packed = (uint16_t)((r >> 5) | ((g >> 5) << 3) | ((b >> 5) << 6));

	_debugger->GetMemoryDumper()->SetMemoryValue16(MemoryType::MdCram, colorIndex * 2, packed);
}
