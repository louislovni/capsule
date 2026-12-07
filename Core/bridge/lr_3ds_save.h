/* lr_3ds_save.h: a 3DS game's save as one file. Azahar keeps a game's save as the console does, a folder of files
 * (sdmc/Nintendo 3DS/<id0>/<id1>/title/00040000/<title>/data/); the apps sync one file a game (saves/Game.sav). The
 * bridge packs that folder into the game's .sav as it changes, and puts a newer .sav (from the cloud) back before the
 * game starts. */
#pragma once

#include <stdbool.h>
#include <stdint.h>

/* The game's title (program) ID from its ROM's header (.3ds / .cci, .cxi); false for none (.3dsx). */
bool lr3ds_title(const char* romPath, uint64_t* title);
/* Before the game starts: the .sav back into the save folder when it's newer than what's there (or the folder's
 * newer content into the .sav). userDir: Azahar's user folder ("<saves>/Azahar"). */
void lr3ds_restore(const char* userDir, uint64_t title, const char* savePath);
/* While it plays and at its end: the folder into the .sav when the folder changed. False: it couldn't be written. */
bool lr3ds_flush(const char* userDir, uint64_t title, const char* savePath);
