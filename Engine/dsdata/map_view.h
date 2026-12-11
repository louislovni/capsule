// GPL-3.0. The cartridge's map for the HUD's minimap and Capsule's assistant (its places).
#pragma once
#include "companion.h"
#include <string>
#include "map_art.h"
extern "C" {
#include "pd_canvas.h"
}
struct DsMapPosition { int x=-1,y=-1; };
struct DsMapPlace { DsMapPosition position; const char* name; };
DsMapPosition ds_map_cursor_max(DsGame);
DsMapPosition ds_map_position(const DsCompanion&);
// The place (the map's own name) nearest pixel (px, py) of the whole map's picture; empty: none near.
std::string ds_map_place_at(const DsCompanion&,int px,int py);
void ds_draw_minimap(pd_canvas*,const DsCompanion&,const DsMapArt&,int,int,int,int);
