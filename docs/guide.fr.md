<!-- SPDX-License-Identifier: MPL-2.0 -->
# Guide de A à Z

[English](guide.md) · **Français**

Tout ce qu'il faut pour partir d'une voiture d'origine et arriver à un
afficheur de piste qui alimente RaceChrono. Lisez d'abord
[DISCLAIMER.md](../DISCLAIMER.md).

## 1. Ce qu'il faut

- Une BMW avec iDrive **NBT Evo (ID6)**. Testé sur M2 F87 N55 DCT.
- Un téléphone, et un PC pour l'installation initiale de NBT Manager.
- Pour RaceChrono : l'app RaceChrono Pro et, idéalement, un GPS externe.

## 2. Installer NBT Manager sur la voiture

NBT Manager est le programme qui fait tourner des applications sur l'iDrive.
Il ne fait pas partie de ce dépôt.

1. Suivre la procédure du projet [NBTFoundry](https://github.com/NBTFoundry) :
   [installer](https://github.com/NBTFoundry/installer) pour le poser sur
   l'autoradio, [mobile-app](https://github.com/NBTFoundry/mobile-app) pour
   l'app téléphone.
2. Appairer le téléphone avec la voiture, comme indiqué par ces projets.

Version utilisée ici : NBT Manager 0.32.4.

## 3. Installer Circuit

1. Télécharger [release/developer-public.pem](../release/developer-public.pem)
   et [prebuilt/track-0.16.1.nbt](../prebuilt).
2. Dans l'app téléphone NBTFoundry, ajouter la clé développeur (Developer
   keys) avec le fichier `.pem`. La voiture demande confirmation.
3. Envoyer le fichier `.nbt` à la voiture. L'écran iDrive affiche ce que
   l'app demande (données voiture, diagnostic, réseau) : valider.
4. L'app apparaît dans le menu iDrive sous le nom **Circuit**.

Seul le `.nbt` s'installe. Le reste du dépôt est le code source.

## 4. Réglages de l'app

Dans NBT Manager, réglages de l'app Circuit :

| Réglage | Rôle |
| --- | --- |
| Source | `auto` = vraie voiture, `demo` = données inventées |
| Huile / Eau / Boîte / Admission max | Seuils : la valeur passe orange puis rouge |
| Pneus AV / AR cible | Pression cible par défaut |
| Carburant mini, Batterie mini | Seuils d'alerte |
| Pneus (lecture DSC) | Lecture des capteurs de pneus par le DSC |
| Pont RaceChrono | `on` pour envoyer les données à RaceChrono |
| Debug log | Journal détaillé, pour chercher une panne |

## 5. Commandes

- **Molette tournée** ou **doigt sur un onglet** : changer de page.
- **BACK** : annuler ; appui long : fermer l'app.

| Page | Geste | Effet |
| --- | --- | --- |
| CIRCUIT | Appui molette, deux fois en 5 s | Pose la ligne de départ à l'endroit où est la voiture |
| CIRCUIT | OPTION, deux fois en 5 s | Efface les tours de la session |
| CIRCUIT | Doigt sur un pneu, puis molette | Règle la pression cible de cette roue (vert à ±0,15 bar) |
| DASH | Doigt sur le rapport, puis molette | Règle le rupteur (3000–8000 tr/min, pas de 50) |
| FEUX | OPTION ou doigt | Choisit la séquence |
| FEUX | Appui molette | Démarre / arrête |
| CLAPET | Appui molette | Envoie le mode choisi |
| Toutes | Touche mémoire 3 | Stroboscope (à l'arrêt) |
| Toutes | Touche mémoire 4 | Safety car 2 marche / arrêt |

Les touches mémoire ne sont vues que si Circuit est à l'écran, et l'iDrive y
réagit aussi de son côté.

## 6. Premier roulage sur circuit

1. Ouvrir Circuit avant de partir : les capteurs de pneus se réveillent en roulant.
2. Sur la page CIRCUIT, passer la ligne et appuyer deux fois sur la molette
   (ou le faire à l'arrêt sur la ligne : le chrono partira au premier passage).
3. Le premier tour complet devient le tracé de référence. Jusqu'à 8 circuits
   sont gardés et retrouvés automatiquement à moins de 3 km de leur ligne.
4. Rouler sur la page DASH. L'écran entier clignote en rouge au rupteur réglé.

## 7. Feux et clapet

- **AVANT, ARRIÈRE, CROISÉ, SHOW, STROBO** : seulement à l'arrêt (3 km/h maxi).
- **SAFETY CAR** : fonction warnings du module avant, par flashs courts.
- **SAFETY CAR 2** : commande directe des clignotants avant puis arrière, 3
  flashs chacun, en boucle, sans limite de vitesse ni de durée.
- Quand un safety car est actif, toutes les pages affichent un cadre orange
  et une plaque « SAFETY CAR ».
- **CLAPET** : auto / ouvert / fermé, utilisable en roulant.

Ces commandes passent par le diagnostic de la voiture. À la fin, l'app
éteint les sorties et rend la main aux modules. Usage sur circuit fermé
uniquement, sous votre responsabilité.

## 8. RaceChrono

Voir [racechrono.fr.md](racechrono.fr.md) : profil véhicule prêt à importer
et tableau des canaux.

## 9. En cas de problème

- **L'app ne s'installe pas** : la clé développeur n'est pas ajoutée, ou la
  version de NBT Manager est trop ancienne (pont 1.21 requis).
- **Pneus vides à l'arrêt** : normal, les capteurs dorment. Rouler quelques minutes.
- **Feux « non autorisé »** : l'autorisation diagnostic n'a pas été acceptée à l'installation.
- **Autre chose** : mettre « Debug log » sur on, reproduire, récupérer le
  journal de l'app avec l'app téléphone et ouvrir un ticket avec ce journal.

## 10. Limites connues

- Testé sur une seule voiture.
- La fréquence de rafraîchissement dépend des réponses de la voiture.
- Les commandes de feux directes allument un coin après l'autre, pas les 4 exactement ensemble.
- L'app doit rester à l'écran pour fonctionner.
