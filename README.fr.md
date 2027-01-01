# Mystic Quest MD

Fabrique une ROM Mega Drive à partir de **votre** ROM Super Nintendo de *Final Fantasy Mystic Quest* (version américaine, révision 1.0 ou 1.1).
Le projet ne contient aucune donnée du jeu : tout est lu dans votre ROM, sur votre ordinateur.

*[English version](README.md)*

## Utilisation

**Windows 10 ou 11**

1. Décompressez ce dossier dans un endroit simple, par exemple `C:\mystic-quest-md`.
2. Copiez-y votre ROM (`.sfc` ou `.smc`).
3. Double-cliquez sur `setup.bat`, ou déposez votre ROM dessus.

**Linux**

1. Installez Python 3.10 ou plus et Wine, capable de lancer des programmes 32 bits. Sur Mint, Ubuntu ou Debian :
   `sudo apt install python3 python3-venv wine`
2. Copiez votre ROM (`.sfc` ou `.smc`) dans ce dossier.
3. Lancez `./setup.sh`

La ROM Mega Drive est `mystic_quest_md.bin`. La première fois, l'installeur demande la permission de télécharger numpy et Pillow (20 Mo) et
SGDK 2.11, le compilateur Mega Drive (75 Mo) ; tout reste dans ce dossier. Sous Windows, il propose aussi d'installer Python s'il manque.
Toutes les options : `setup.bat --help` ou `./setup.sh --help`. En cas de problème, le journal est `out/setup.log`.

Mise à jour : décompressez la nouvelle version par-dessus l'ancienne et relancez l'installation.

## Commandes

| Touche | Sur la carte | En combat |
|---|---|---|
| Croix | marcher, pousser les pierres ; carte du monde : lieu suivant | choisir |
| A | parler, ouvrir, se servir d'un outil, entrer dans un lieu | valider |
| C | arme suivante ; carte du monde : entrer dans un lieu | valider |
| B | sauter (une ou deux cases) | revenir en arrière |
| START | menu : ITEM, SPELL, ARMOR, WEAPONS, STATUS, CUSTOMIZE, SAVE | |

L'outil est choisi tout seul selon ce qu'il y a devant le héros : épée, hache pour les arbres et les buissons, bombe
(les Mega Grenades partent jusqu'à quatre cases), griffe du dragon pour les crochets. S'il n'y a rien à faire, A essaie l'arme choisie dans le vide
(une bombe posée est donc une bombe dépensée). Avec une griffe, on grimpe en marchant vers la paroi.
Pendant une chute ou sur un tapis roulant, A lance aussi la griffe ou la bombe. Dans les sables mouvants, gardez la direction enfoncée.

En combat : BATTLE, RUN, ou CONTROL pour que le compagnon joue seul (AUTO) ou selon vos ordres (MANUAL).
CUSTOMIZE change la couleur des fenêtres et garde deux aides pour les essais : `Areas (test)` va dans n'importe quelle zone,
`Walk through walls` traverse les murs.

## Ce que contient cette version

- **Les événements d'origine** : la console exécute les scripts du jeu lus dans votre ROM. Dialogues complets, choix,
  personnages qui bougent, apparaissent et disparaissent selon l'histoire, compagnons qui rejoignent et quittent le héros.
- **L'interface d'origine** : police, cadres, icônes des 64 objets, barre d'état qui montre aussi le poison et les autres états, nom des lieux et des monstres, avec une disposition adaptée à l'écran plus large de la Mega Drive.
- **L'écran titre d'origine** : le Q géant qui tourne, l'éclair, le cristal sous la loupe, les cinq cristaux et leurs lueurs.
- **La saisie du nom** au début d'une partie, comme l'original : A ou C ajoute une lettre, B efface, START ou END termine.
  Une partie sauvegardée avec une version plus ancienne garde le nom Benjamin.
- **Les gestes d'origine** sur le terrain : coup d'épée, moulinet de hache, bombe et sa mèche, trois explosions, griffe et sa corde.
- **Le relief** : l'eau, les portes, les ossements, les comptoirs et les ponts cachent la moitié ou la totalité des personnages.
- **Les salles cachées** : elles apparaissent, avec leurs coffres, quand le héros y entre.
- **Les décors vivants** : sables mouvants, eau, lave, cascades, flammes et couleurs qui pulsent.
- **Les coffres**, avec leur contenu, qui restent ouverts ; les boutiques et les lits.
- **Les obstacles** : pierres à pousser, arbres et statues à couper, murs à bombes, parois, crochets, trous à sauter.
- **La carte du monde**, avec ses nuages qui se lèvent à chaque cristal, ses villes, temples, tours et champs de bataille dessinés, dont les chemins s'ouvrent avec l'histoire (flèches jaunes et rouges : chemin ouvert ; grises : fermé), et les champs de bataille avec leurs récompenses.
- **Les combats** : 36 décors selon le lieu et l'histoire, les 81 monstres et boss avec leur image « blessé », leurs attaques, faiblesses et états ;
  les effets animés du jeu pour les armes, magies, objets et attaques, les poses des cinq personnages, les chiffres qui rebondissent ;
  armes, magies, objets, défense, fuite, coups critiques, expérience et niveaux.
- **Les 26 musiques**, dans leur lieu ou leur combat, avec leur boucle : les partitions sont lues dans la ROM et jouées par
  la puce FM et le PSG, les percussions avec les échantillons du jeu.
- **Les bruitages** de votre ROM : menus, sauts, portes, objets, outils, coups, magies, attaques des monstres.
- **La sauvegarde** sur la cartouche (un emplacement).

## Comparé à l'original

La version Super Nintendo et celle-ci ont été jouées côte à côte dans deux émulateurs, avec les mêmes positions et les mêmes
actions, pour comparer images, vitesses, dégâts, coffres et dialogues. En viennent :

- les vraies couleurs, les ombres, la brume et le second plan des décors ;
- la vitesse de marche, de saut et des scènes, les villageois qui se promènent ;
- les messages de victoire, avec leur durée ;
- la disposition des combats, l'ombre des monstres volants, les attaques surprises, l'ordre des tours et la réussite des fuites ;
- les règles de combat, lues dans le code d'origine : dégâts, coups critiques, états, soins, ripostes, avec les mêmes chiffres dans les deux jeux ;
- le contenu de tous les coffres et l'effet des dialogues sur l'histoire.

## Vérifié par un robot

Un robot joue la ROM dans un émulateur (il marche, parle, pousse, saute, combat). Il a suivi l'histoire de la première scène à « THE END »,
en plusieurs parties, avec deux aides : points de vie rechargés et ennemis affaiblis. La difficulté réelle des combats
et le fonctionnement sur une vraie console ne sont donc pas vérifiés.

## Ce qui manque ou diffère

- Les timbres sont des équivalents FM calculés sur ceux de la SNES : l'air et l'équilibre sont ceux du jeu, pas le grain exact.
  L'écho de la SNES est seulement suggéré. Après un combat, la musique du lieu reprend au début.
- Quelques bruitages d'ambiance (chutes...) ne sont pas déclenchés.
- En combat, Quake fait seulement trembler l'écran, Meteor prend les météores des monstres, et les attaques propres au dernier boss
  sont remplacées par un choc simple. Dans les listes, armes et magies sont écrites, sans leurs icônes.
- Les transparences sont calculées d'avance : elles ne suivent pas les personnages. Les jambes du héros se mélangent à l'eau, au sable
  ou à la lave comme sur SNES, avec les couleurs les plus proches dont dispose la zone ; les autres personnages, eux, restent opaques.
- Le carré noir qui se referme sur le héros au changement de zone et avant un combat suit la courbe de la SNES. La mosaïque du décor
  n'a que deux tailles de pixels, 8 et 16, au lieu de grossir un point à la fois de 6 à 16.
- Les dialogues s'ouvrent près de celui qui parle, comme sur SNES, mais la fenêtre qui n'a plus la parole ne s'assombrit pas,
  et elles s'ouvrent d'un coup, sans se déplier.
- L'écran titre ne lance pas la démonstration automatique : il recommence.
  La mention « Licensed by Nintendo » n'est pas affichée.
- Le compagnon lance ses flèches ou ses étoiles tant qu'il en a, puis frappe à mains nues, comme dans l'original ; son icône d'arme reste alors
  affichée avec un zéro, au lieu du poing.
- Les effets des scènes sont dessinés (séismes, éclairs, cristaux, mort des boss, lave, arbre géant…), avec les limites de la console : fondus en moins de paliers, mosaïque par carrés de 8 pixels.
- L'armure du compagnon compte toujours. L'original l'oublie dès que le héros reçoit un objet à porter, sans doute par erreur.
- Dans les sables mouvants de Bone Dungeon, on remonte le courant plus facilement que dans l'original.
- Le choix des attaques du compagnon en mode AUTO est approché.
- Après une défaite, on recommence le combat avec tous ses points de vie, ce qui est plus doux que l'original.

## Comment ça marche

- `tools/ffmq.py` lit les formats du jeu (cartes, tuiles, palettes, personnages, passages) ;
- `tools/revision.py` transforme une ROM 1.0 en 1.1, dont le convertisseur connaît les adresses ;
- `tools/scripts.py` décrit les commandes des scripts du jeu ;
- `tools/convert.py` convertit tout au format Mega Drive dans `src/data.*` et `src/bin/` ;
- `tools/screens.py` lit l'interface, les icônes, les lieux de la carte et les décors de combat ;
- `tools/title.py` fait jouer l'écran titre à votre ROM et relève chaque image, grâce au petit processeur de `tools/cpu816.py` ;
- `tools/motion.py` lit ce qui bouge : sols animés, outils du héros, effets et poses de combat ;
- `src/main.c` est le moteur des cartes, `src/script.c` l'interpréteur des scripts, `src/party.c` les personnages, `src/menu.c` les menus,
  `src/battle.c` les combats, `src/title.c` l'écran titre, `src/naming.c` la saisie du nom, `src/sound.c` le son, tous écrits pour ce projet avec SGDK ;
- `tools/akao.py` lit les partitions, `tools/music.py` les convertit pour le pilote XGM2 de SGDK, `tools/synth.py` rend les échantillons,
  `tools/spc700.py` exécute le pilote sonore d'origine pour obtenir les bruitages ;
- `tools/setup.py` enchaîne les étapes, `tools/build.py` compile.

L'option `--png` écrit aussi une image de chaque zone dans `out/zones/`.

## Désassemblage

- `disasm/mystic_quest.cdl` : le code repéré dans la ROM (39 046 instructions). Dans [DiztinGUIsh](https://github.com/diztools/diztinguish),
  créez un projet avec votre ROM américaine 1.1, puis importez ce fichier comme CDL BizHawk. Il ne contient que des marques, aucune donnée du jeu.
- `disasm/labels.csv` : les noms des routines reprises dans ce portage, à importer dans la fenêtre des étiquettes.

Point de départ : le désassemblage DiztinGUIsh du projet ffmq-info, complété de 4 218 instructions aux endroits où il s'interrompait.

## Crédits

- [FFMQRando](https://github.com/wildham0/FFMQRando) (MIT) : emplacement et sens des données du jeu, formules de combat, corrections de la révision 1.0 vers la 1.1 ;
- [ffmq-info](https://github.com/TheAnsarya/ffmq-info) (domaine public) : désassemblage du jeu ;
- [ff6gen](https://github.com/BlitzProcessing/ff6gen) (MIT) : méthode générale, `tools/colorconv.py` et `tools/xgc.py` ;
- [VGMTrans](https://github.com/vgmtrans/vgmtrans) (zlib) : sens des commandes des partitions ;
- [SGDK](https://github.com/Stephane-D/SGDK) (MIT) : outils et bibliothèque Mega Drive.

Le code de ce projet est sous licence MIT (`LICENSE`) ; les autres licences sont dans `ext/`. *Final Fantasy Mystic Quest* appartient à Square Enix, qui n'a aucun lien avec ce projet amateur : ne partagez ni votre ROM, ni celle que
ce programme fabrique, ni les dossiers `out/` et `src/bin/`.
