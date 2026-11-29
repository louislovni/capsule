# Le moteur de Capsule

Based on PokeDaisy by Lidor Itzhari - https://github.com/lidor30/pokedaisy

Ce dossier, c'est ce qui fait tourner les jeux dans Capsule (iPhone, Android, PC). Il vient de
PokeDaisy (GPL 3, voir `LICENSE` et `NOTICE`, à garder tels quels), avec les changements de Capsule,
sans ce que Capsule n'utilise pas (l'app Android de PokeDaisy, sa version 3DS, son site, son compagnon).

| Dossier | Ce qu'il y a |
| --- | --- |
| `gba/` | le cœur GBA / Game Boy (libretro, mGBA dedans) : HUD, menu rapide, EXPAND, jeu à deux, l'assistant (`pd_assist.inc`) |
| `ds/` | le cœur DS (libretro, DSperate dedans) : un seul écran, commandes de combat, HUD, l'assistant |
| `dsdata/` | ce que le cœur DS lit des jeux DS (équipe, sac, carte, zone) et ses tables |
| `ui/` | le dessin partagé (police, fenêtres, HUD), les tables des jeux et les traductions (`pd_tr_fr_gen.c`) |
| `shell/` | le HUD et le menu rapide communs, et `main.c`, l'application PC (SDL2) |
| `native/` | les appels au jeu, EXPAND, le jeu à deux sur Émeraude (le pont de liaison) |
| `tools/` | les générateurs des adresses du jeu à deux (Émeraude, Rouge Feu / Vert Feuille) |
| `third_party/` | mGBA et DSperate (sous-modules), le patch de DSperate, les correctifs de ROM |

Les tables autrefois générées depuis l'app Android de PokeDaisy (`dsdata/data_gen.h`, `dsdata/guide_gen.h`,
`ui/pd_tr_fr_gen.c`) sont maintenant de simples fichiers : on les modifie directement.

Compiler : `scripts/build_core.sh host|ios|android|windows` à la racine de Capsule.
