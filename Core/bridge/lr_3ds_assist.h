/* lr_3ds_assist.h: the assistant (the apps' AssistantView, play.js) for a Pokémon 3DS game on Azahar's core: its JSON
 * built by the bridge from the game's memory (ram: its FCRAM, from Capsule's Azahar patch) or its last save. */
#pragma once

#include <stddef.h>
#include <stdint.h>

/* The JSON into out (its length), -1 for none yet. */
int lr3ds_assist(const uint8_t* ram, size_t ramSize, const char* userDir, uint64_t title, char* out, int cap);
