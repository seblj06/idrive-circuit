<!-- SPDX-License-Identifier: MPL-2.0 -->
# Circuit — un afficheur de piste pour BMW iDrive 6 (NBT Evo)

[English](README.md) · **Français**

Une application de journée circuit qui tourne sur l'écran iDrive de la
voiture, sous [NBT Manager](https://github.com/NBTFoundry/manager)
(NBTFoundry). Chrono, grand afficheur lisible, pneus, températures, graphes,
pont vers RaceChrono, et quelques commandes (clapet d'échappement, feux).

![La page DASH en fonctionnement](docs/img/dash.gif)

**[Voir la vidéo de démonstration d'une minute](docs/media/circuit-demo.mp4)** (toutes les pages, légendes en français).

> **À lire avant tout.** Installer un logiciel sur l'autoradio peut le rendre
> inutilisable ([DISCLAIMER.md](DISCLAIMER.md)). Cette application *envoie
> aussi des commandes de diagnostic* à la voiture (clapet, feux). Faire
> clignoter des feux ou des clignotants sur route ouverte est interdit : les
> pages de feux sont faites pour un circuit fermé ou une voiture à l'arrêt, à
> vos risques. Ne manipulez jamais l'écran en roulant. Sans lien avec BMW AG.

## Deux éditions

| | Édition catalogue | Édition complète |
| --- | --- | --- |
| Paquet | `prebuilt/track-<version>.nbt` | `prebuilt/track-full-<version>.nbt` |
| Action sur la voiture | **Lecture seule.** Aucune commande n'est envoyée | Lecture, et sur demande : clapet, séquences de feux, safety car |
| Autorisation diagnostic | `read` sur moteur, boîte, DSC, direction | la même, plus `control` sur le moteur et les deux modules de feux |
| Pages | 7 (sans FEUX ni CLAPET) | 9 |
| Compilation | `make native` (par défaut) | `make EDITION=full native` |
| Pour | tout le monde ; celle proposée au catalogue NBTFoundry | un propriétaire qui accepte le risque, sur circuit fermé |

Les deux viennent des mêmes sources : l'édition complète ajoute
`src/controls.cpp`, le seul fichier qui change quelque chose sur la voiture.
Elles portent le même identifiant d'application : une seule peut être
installée à la fois (désinstaller l'une avant d'installer l'autre). Détails :
[docs/permissions.md](docs/permissions.md) (en anglais).

## Ce que fait l'app

| Page | Contenu |
| --- | --- |
| DASH | 30 LED de régime (500–8000 tr/min), rapport, 4 pressions et températures de pneus, huile, eau, boîte, admission, carburant. Tout l'écran clignote en rouge au rupteur que vous réglez |
| CIRCUIT | Chrono GPS (le circuit est appris sur place), écart au meilleur tour, pneus avec pression cible par roue, températures, carburant, G-mètre |
| MOTEUR | Valeurs lues dans le calculateur moteur (suralimentation, rampe, lambda, avance…) |
| PILOTAGE | Gaz, pression de frein, volant, vitesses des 4 roues, couple |
| TOURS | Liste des tours |
| GRAPHES | 15 minutes des températures principales et des pressions de pneus |
| R.CHRONO | Pont RaceChrono : état, adresse, liste des canaux |
| FEUX (édition complète) | Séquences de feux à l'arrêt, stroboscope, et un mode « safety car » sur les clignotants |
| CLAPET (édition complète) | Clapet d'échappement : auto / ouvert / fermé |

Depuis la 0.17.0, le chrono, le pont RaceChrono et le safety car continuent
en arrière-plan quand vous quittez l'écran de l'app.

## Captures

Prises sur l'application tournant sur PC avec des données inventées (source
démo) : la page moteur et la liste des tours y sont vides, elles ont besoin
de la vraie voiture.

| | |
| --- | --- |
| ![DASH](docs/img/dash.png) DASH | ![Rupteur : tout l'écran clignote en rouge](docs/img/dash-rupteur-flash.png) Rupteur : tout l'écran clignote en rouge |
| ![Réglage du rupteur](docs/img/dash-reglage-rupteur.png) Réglage du rupteur | ![CIRCUIT](docs/img/circuit.png) CIRCUIT |
| ![MOTEUR](docs/img/moteur.png) MOTEUR | ![PILOTAGE](docs/img/pilotage.png) PILOTAGE |
| ![TOURS](docs/img/tours.png) TOURS | ![GRAPHES](docs/img/graphes.png) GRAPHES |
| ![R.CHRONO](docs/img/racechrono.png) R.CHRONO | ![FEUX](docs/img/feux.png) FEUX, safety car actif : cadre orange sur toutes les pages |
| ![CLAPET](docs/img/clapet.png) CLAPET | |


## Testé sur

- BMW M2 F87 (N55, DCT), iDrive NBT Evo ID6, NBT Manager 0.32.4 pendant le
  développement, puis la dernière version (0.57.0 au 25 décembre 2026).
- D'autres Série F en NBT Evo peuvent fonctionner pour les pages qui ne
  lisent que les données de l'iDrive. Les parties diagnostic utilisent les
  adresses et identifiants de cette voiture (moteur 0x12, boîte 0x18, DSC
  0x29, direction 0x30, module avant 0x40, module arrière 0x72) : **non
  testé ailleurs**.

## Démarrage rapide

1. Installer NBT Manager sur l'autoradio et appairer l'app téléphone : suivre
   [NBTFoundry](https://github.com/NBTFoundry) (manager, installer, mobile-app).
2. Ajouter la clé développeur de ce projet dans l'app téléphone (Car ›
   Developer keys) : [release/developer-public.pem](release/developer-public.pem),
   empreinte `e019 de70 4392 3cc6`.
3. Envoyer [prebuilt/track-0.18.0.nbt](prebuilt) (ou l'édition complète,
   `track-full-0.18.0.nbt`) à la voiture et valider sur
   l'écran iDrive.
4. Ouvrir **Circuit** depuis le menu iDrive.

Le pas-à-pas complet, d'une voiture d'origine jusqu'aux données dans
RaceChrono : **[docs/guide.fr.md](docs/guide.fr.md)**.

## Documentation

- [docs/guide.fr.md](docs/guide.fr.md) — installation et utilisation, de A à Z
- [docs/racechrono.fr.md](docs/racechrono.fr.md) — réglage de RaceChrono, profil véhicule prêt à importer, tableau des canaux
- [docs/car-notes.md](docs/car-notes.md) — ce qui a été décodé sur la F87 (en anglais)
- [docs/DEVLOG.md](docs/DEVLOG.md) — notes de développement version par version (en anglais)

## Compiler soi-même

Il faut le [SDK](https://github.com/NBTFoundry/sdk) et le
[manager](https://github.com/NBTFoundry/manager) à côté de ce dossier
(`../sdk` avec `make toolchain` fait, `../manager`).

```sh
make -j"$(nproc)" host test            # version PC et tests
TRACK_DEMO=1 ./build/nbt-track-host    # l'essayer sur PC avec des données inventées
make native                            # le binaire de la voiture (QNX 6.5, ARMv7)
make APP_KEY=/chemin/vers/ma-cle.pem APP_SEQ=3000 package
```

Les paquets sont signés. Pour diffuser votre propre version, créez votre
clé (ce projet utilise du RSA 3072) et donnez sa moitié publique à ceux qui
l'installent :

```sh
openssl genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:3072 -out ma-cle.pem
openssl pkey -in ma-cle.pem -pubout -out developer-public.pem
```

Ne publiez jamais la clé privée (`.gitignore` refuse les `*.pem`, sauf la clé publique).

## Liens

- [NBTFoundry](https://github.com/NBTFoundry) : [manager](https://github.com/NBTFoundry/manager) · [sdk](https://github.com/NBTFoundry/sdk) · [installer](https://github.com/NBTFoundry/installer) · [mobile-app](https://github.com/NBTFoundry/mobile-app)
- [RaceChrono](https://racechrono.com) · [tutoriel appareils DIY](https://racechrono.com/article/2572) · [équations](https://racechrono.com/support/equations)
- [iDriveDeck](https://github.com/inotbarnacle/iDriveDeck) — notes utilisées pour la page moteur
- [ediabasx-docs-sgbd](https://github.com/emdzej/ediabasx-docs-sgbd) — références des modules, utilisées pour les sorties de feux
- [Saira](https://github.com/Omnibus-Type/Saira) — la police (SIL OFL 1.1)

## Crédits et licence

Par **Demon00GrandSport**, écrit avec Claude (Anthropic). Les projets et
auteurs sur lesquels celui-ci s'appuie sont cités dans
**[CREDITS.md](CREDITS.md)** : NBTFoundry, inotbarnacle (iDriveDeck), emdzej
(ediabasx-docs-sgbd), aollin et timurrrr (RaceChrono DIY), Omnibus-Type
(Saira), LVGL, et d'autres. MPL-2.0
([LICENSE](LICENSE)) ; mentions des tiers dans [legal/NOTICE.txt](legal/NOTICE.txt).
BMW, iDrive et NBT sont des marques de BMW AG.
