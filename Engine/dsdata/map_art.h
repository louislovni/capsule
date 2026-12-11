// GPL-3.0. DS map assets decoded from the owner's cartridge, as NdsArt.kt does.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "companion.h"
struct DsMapArt {
  std::vector<uint32_t> background,base;
  std::vector<std::vector<uint32_t>> blocks,heads;
  std::vector<uint32_t> cursor;
  std::vector<uint8_t> tiles,screen;
  std::vector<std::vector<uint32_t>> skins;
  int width=0,height=0,skin=-1,unlock=-1;
  uint64_t arrivals=0;
};
// The cart's own names (its language: a French cart's are French), from its message banks (NdsArt.kt's NameBanks):
// species, moves, items, places by line. False for a cart it has no banks for (Japanese, Korean, a hack's own).
struct DsCartNames { std::vector<std::string> species,moves,items,places; };
bool ds_cart_names(const std::vector<uint8_t>& rom,DsGame game,DsCartNames& out);
DsMapArt ds_map_art(const std::vector<uint8_t>& rom,DsGame game=DsGame::Platinum);
void ds_map_update(DsMapArt&,const DsCompanion&);
int ds_map_section(int x,int y);
const char* ds_map_name(int section);

// First 32x32 frame per national species; zero pixels are transparent.
std::vector<std::vector<uint32_t>> ds_party_icons(const std::vector<uint8_t>& rom,DsGame game=DsGame::Platinum);


std::vector<std::vector<uint32_t>> ds_hud_item_icons(const std::vector<uint8_t>& rom, DsGame game);
// Each move's base PP from the cart's move table (empty when it doesn't check out): the battle strip's max PP.
std::vector<uint8_t> ds_move_base_pp(const std::vector<uint8_t>& rom, DsGame game);
// Origin HeartGold's tables from the player's cart (DsOrigin); false when they don't read.
bool ds_origin_read(const std::vector<uint8_t>& rom,DsOrigin& out);
// Heartfelt Gold's / Chaos Purple's ([chaos]) tables from the player's cart; false when they don't read.
bool ds_hg_engine_read(const std::vector<uint8_t>& rom,bool chaos,DsOrigin& out);
// HeartGold's / SoulSilver's wild encounter files (a/0/3/7, a/1/3/6: 196 bytes each) from the cart; empty if they don't read.
std::vector<std::vector<uint8_t>> ds_johto_encounters(const std::vector<uint8_t>& rom,bool soulSilver);
