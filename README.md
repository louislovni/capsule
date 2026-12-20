# Capsule

Capsule est un frontal d'émulation pour consoles portables (GBA, Game Boy / Game Boy Color et DS), sur
iPhone, Android et PC Windows. Il ajoute aux jeux un assistant qui lit la mémoire du jeu en cours (équipe,
statistiques, zone, sac, carte), un HUD, le jeu à deux et une banque qui range les créatures entre les
sauvegardes. Ces fonctions visent certains RPG de capture de créatures ; les autres jeux se jouent
simplement, sans elles.

Les jeux tournent sur le moteur de Capsule (`Engine/`) : les cœurs libres mGBA et DSperate, avec, intégrés,
le HUD, le menu rapide, l'affichage élargi (EXPAND), la DS sur un seul écran et le jeu à deux. Ce moteur
vient de PokeDaisy. Capsule fournit les applications (image, son, boutons, toucher, sauvegardes, cloud),
l'**assistant** et la **banque**.

Based on PokeDaisy by Lidor Itzhari - https://github.com/lidor30/pokedaisy

Capsule n'est ni fait ni approuvé par les auteurs de PokeDaisy. Il n'est ni affilié à Nintendo ni approuvé
par Nintendo ; Game Boy, Game Boy Color, Game Boy Advance et Nintendo DS sont des marques de Nintendo,
citées seulement pour dire quels formats de fichiers Capsule lit.

## Aucun jeu, aucun BIOS fourni

Capsule ne contient ni ne télécharge aucun jeu, BIOS, firmware, police, clé ou autre fichier propriétaire.
Il n'en a pas besoin pour fonctionner : le cœur GBA utilise le BIOS de remplacement libre de mGBA, et le
cœur DS démarre les jeux directement avec FreeBIOS et un firmware généré (DSperate). Tu joues avec tes
propres copies de tes jeux, et tes propres sauvegardes.

Si tu veux utiliser les fichiers de ta propre console (le menu du firmware DS, par exemple), place
`bios9.bin`, `bios7.bin` et `firmware.bin`, extraits de ta console, dans le dossier des données du cœur :

- **iPhone** : `Sur mon iPhone > Capsule > Settings` (app Fichiers) ;
- **PC** : le dossier `saves` à côté de `Capsule.exe` ;
- **Android** : pas encore possible (le dossier du cœur est interne à l'app).

## Plateformes

- **iPhone** : l'app iOS (SwiftUI), installée en IPA (voir plus bas).
- **Android** : l'APK, compilé par le même flux GitHub Actions.
- **PC Windows** : `Capsule.exe` (fenêtre WebView2) joue les jeux dans sa propre fenêtre par le même pont
  que les téléphones ; le zip est publié par le flux (version « windows »). `LISEZMOI.txt` dans le zip
  explique l'installation.

Les sauvegardes se synchronisent entre les trois par le cloud de Capsule (compte Google).

## Commandes

- **GBA / Game Boy** : **X** ouvre l'assistant, **Y** le menu rapide.
- **DS** : A, B, X, Y sont ceux du jeu. La rangée entre L et R donne ASSISTANT, MENU (menu rapide), ÉCRANS
  (passe d'une disposition à l'autre : un seul écran, côte à côte...) et TACTILE (fait apparaître l'écran
  tactile). Le cœur DS tourne sans JIT (iOS l'interdit) : il lui faut un iPhone récent.
- **Toucher l'image** agit sur le HUD (et sur l'écran tactile DS).
- La barre du haut : pause, vitesse ×1 / ×2 / ×4, états de sauvegarde, redémarrage.
- **Tourne le téléphone**, ou touche le bouton plein écran de la barre (il marche même avec le
  verrouillage de rotation), pour jouer en plein écran : l'image prend tout l'écran et les boutons se
  posent dessus, en transparence.
- **GBA** : l'affichage démarre en EXPAND, la carte dessinée jusqu'aux bords de l'écran (réglable :
  ORIGINAL, EXPAND, ZOOM OUT). L'assistant, le HUD et EXPAND ne marchent que sur les fichiers que le moteur
  reconnaît à leur empreinte exacte : au lancement, Capsule affiche son verdict (aussi dans le menu « … »),
  et le journal des cœurs est dans `Settings/journal.txt` (celui de la fois d'avant dans `journal-precedent.txt`).
- **DS en plein écran** : sur les jeux reconnus, la 3D de la carte est dessinée au-delà des bords de
  l'écran DS, jusqu'aux bords du téléphone, avec le HUD dans les coins ; hors de la carte (menus,
  combats), les côtés restent noirs. En mode un seul écran, les commandes de combat s'affichent sous le
  combat.
- **3DS sur un seul écran** : l'écran du haut, toujours. Dans Ultra Soleil / Ultra Lune, les menus de l'écran
  tactile deviennent ceux de Capsule, dessinés par-dessus l'écran du haut (le curseur du jeu suivi, aux
  boutons ou au toucher) : le menu X, la sauvegarde et l'écran Pokémon (l'équipe et ses PV, l'ordre, le menu
  d'un Pokémon, celui de son objet) et le Sac (la liste de chaque poche sous le haut de l'écran du jeu, le menu d'un objet) et le Résumé d'un Pokémon (son talent, ses capacités et leur ordre), le Pokédex (le choix du Pokédex, la liste d'Alola, la grille d'une île, la fiche, la répartition, les formes et la recherche), le Passe Dresseur et sa photo (les touches) et les Options (et leur question en partant), le clavier (nom du joueur, surnom d'un Pokémon), les questions Oui / Non ; dans Pokémon X / Y et Rubis Oméga / Saphir Alpha, le menu X, l'écran Pokémon, le menu d'un Pokémon et son Résumé (objet et capacités), le Sac et le Pokédex (le choix, la grille ou la liste) à côté de l'écran du haut ; sur DS, le menu X de HeartGold / SoulSilver et de Noire 2 / Blanche 2 pour
  l'instant. Pour un écran que Capsule ne dessine pas
  encore (et les écrans d'équipe ou de sac en combat), l'écran tactile s'ouvre en fenêtre de secours par-dessus,
  le jeu assombri autour ; L3 (« Écran tactile ») l'ouvre ou le ferme, toucher les côtés sombres aussi.
- **PC** : touches et manette décrites dans `windows/LISEZMOI.txt`.

## État du projet

- **Banque, fiches, sauvegardes** : tests automatiques sur des données fabriquées et sur des fichiers
  d'exemple publics (suite de tests de PKHeX) ; la banque refuse toute sauvegarde dont les sommes de
  contrôle ne collent pas, et fait une copie de secours de chaque sauvegarde avant d'y écrire (dossier
  `Backups`). Garde quand même ta propre copie de tes `.sav`.
- **Hôte des cœurs** : testé sous Linux (image, son, états, sauvegarde, assistant).
- **DS** : le cœur DSperate passe ses propres tests sans JIT. L'assistant DS reconnaît les jeux de 4e et
  5e génération que le moteur connaît, en anglais et en français ; les autres se jouent sans. La banque
  gère les sauvegardes de 4e et 5e génération ; une créature ne passe qu'entre jeux de la même
  génération.

## Obtenir l'IPA sans Mac

1. Crée un dépôt **public** sur GitHub et envoies-y le contenu de ce dossier (branche `main`). La
   compilation sur Mac est gratuite pour les dépôts publics.
2. Onglet **Actions** : le flux « Build IPA » démarre à chaque envoi. Tu peux aussi le lancer à la main.
3. Quand il est vert, ouvre l'exécution et télécharge l'artefact **Capsule-ipa** (un zip contenant
   `Capsule.ipa`).
4. Installe l'IPA depuis ton PC avec AltStore, SideStore ou Sideloadly et ton identifiant Apple. Avec un
   compte gratuit, il faut la re-signer tous les 7 jours.

Si le flux échoue, l'artefact **xcodebuild-log** contient le détail de l'erreur. Le même flux produit
l'APK Android et le zip Windows.

## Utilisation

- **Importer** : bouton + de l'écran d'accueil, ou dépose les fichiers dans l'app Fichiers,
  `Sur mon iPhone > Capsule > ROMs` (fichiers `.gba`, `.gb`, `.gbc`, `.nds`, non compressés) et `Saves`
  (sauvegardes `.sav` portant le même nom que le jeu). Sur PC : les dossiers `roms` et `saves` à côté de
  `Capsule.exe`.
- **Jouer** : touche un jeu. La barre du haut donne la pause, la vitesse, l'équipe et un menu (états,
  soin, redémarrage).
- **Banque** : touche l'icône de boîte à côté d'un jeu, **jeu fermé**. Seules les créatures rangées dans
  le PC du jeu peuvent être déposées. Une créature retirée arrive dans la première place libre du PC.

### À savoir sur la banque

- Elle modifie le fichier de sauvegarde. Sauvegarde dans le jeu avant de l'ouvrir.
- Après un transfert, repars de la sauvegarde du jeu. Charger un **état** enregistré avant le transfert
  puis sauvegarder en jeu remettrait le PC d'avant ; l'app te prévient dans ce cas.
- Les sauvegardes dont le PC n'a pas le format des jeux d'origine (certains hacks) sont refusées.

## Organisation du code

```
App/            l'app iOS (SwiftUI)
android/        l'app Android (Kotlin)
windows/        Capsule pour Windows : launcher/ (Capsule.exe, Go + WebView2 : bibliothèque, compte,
                cloud, jeu dans la fenêtre) et le jeu à deux sur PC (coop_pc.c, dans capsule_bridge.dll)
Engine/         le moteur (venu de PokeDaisy) : gba/ (cœur mGBA), ds/ et dsdata/ (cœur DSperate),
                native/ (EXPAND), ui/ (HUD, assistant, tables), shell/ (HUD, menu rapide, terrain) ;
                third_party/ : mGBA et DSperate (sous-modules git)
Core/bridge/    le pont C entre les cœurs libretro (mGBA, DSperate) et les apps (iOS, Android, PC)
Core/pkcore/    sauvegardes, structures des créatures, recherche en mémoire (C portable)
Core/coop/      le jeu à deux (chiffrement, liaison)
Core/tests/     tests, exécutables sur n'importe quel Unix
relay/, firebase/  le relais du jeu à deux et les règles du cloud
scripts/        build_core.sh : compile les cœurs et les apps (host, ios, windows, android)
tools/          générateurs de tables (adresses, objets des zones DS...)
project.yml     description du projet Xcode (XcodeGen)
```

Lancer les tests sur un PC Linux ou WSL (il faut `git`, `cmake` et un compilateur C) :

```
sh scripts/build_core.sh host
```

## Licence

GPL v3 (voir `LICENSE` et `NOTICE`). mGBA est sous MPL 2.0, DSperate sous GPL v3 (FreeBIOS sous sa propre
licence) ; la table d'adresses vient de [PokeDaisy](https://pokedaisy.com) (GPL v3).
