#pragma once
#include "pch.h"
#include "Debugger/PpuTools.h"

class Debugger;
class Emulator;
class MdConsole;
struct MdVdpState;

// PpuTools implementation for the Mega Drive VDP - tilemap (plane A/B/window), sprite list/
// preview and palette viewers. Unlike the event viewer (MdEventManager), these all work by
// reading VRAM/CRAM/register state directly on demand (no dependency on any per-access debugger
// hook), so they're fully functional this phase.
//
// Layer convention for GetTilemap()/GetTilemapSize()/GetTilemapTileInfo()'s `options.Layer`:
// 0 = Plane A, 1 = Plane B, 2 = Window.
class MdVdpTools final : public PpuTools
{
private:
	MdConsole* _console = nullptr;

	void GetSpriteInfo(DebugSpriteInfo& sprite, uint32_t* spritePreview, uint16_t spriteIndex, MdVdpState& state, uint8_t* vram, uint32_t* palette);
	void GetSpritePreview(BaseState& baseState, DebugSpriteInfo* sprites, uint32_t* spritePreviews, uint32_t* palette, uint32_t* outBuffer);

public:
	MdVdpTools(Debugger* debugger, Emulator* emu, MdConsole* console);

	DebugTilemapInfo GetTilemap(GetTilemapOptions options, BaseState& state, BaseState& ppuToolsState, uint8_t* vram, uint32_t* palette, uint32_t* outBuffer) override;
	FrameInfo GetTilemapSize(GetTilemapOptions options, BaseState& state) override;
	DebugTilemapTileInfo GetTilemapTileInfo(uint32_t x, uint32_t y, uint8_t* vram, GetTilemapOptions options, BaseState& baseState, BaseState& ppuToolsState) override;

	DebugSpritePreviewInfo GetSpritePreviewInfo(GetSpritePreviewOptions options, BaseState& state, BaseState& ppuToolsState) override;
	void GetSpriteList(GetSpritePreviewOptions options, BaseState& baseState, BaseState& ppuToolsState, uint8_t* vram, uint8_t* oamRam, uint32_t* palette, DebugSpriteInfo outBuffer[], uint32_t* spritePreviews, uint32_t* screenPreview) override;

	DebugPaletteInfo GetPaletteInfo(GetPaletteInfoOptions options) override;
	void SetPaletteColor(int32_t colorIndex, uint32_t color) override;
};
