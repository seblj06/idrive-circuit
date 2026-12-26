<!-- SPDX-License-Identifier: MPL-2.0 -->
# Guide de A à Z

[English](guide.md) · **Français**

Tout ce qu'il faut pour partir d'une voiture d'origine et arriver à un
afficheur de piste qui alimente RaceChrono. Lisez d'abord
[DISCLAIMER.md](../DISCLAIMER.md).

## 1. Ce qu'il faut

**La voiture**

- Une BMW avec iDrive **NBT Evo (ID6)**. Testé sur M2 F87 N55 DCT.
- L'autoradio doit être **codé pour les apps** : dans le module HU_NBT, les
  valeurs `REMOTE_HMI`, `A4A` et `A4A_REMOTE_APPS` sur `aktiv`. Sans cela,
  l'iDrive refuse le plugin sans aucun message et le menu des apps n'apparaît
  jamais. Une BMW sans l'option Apps les a désactivées : les coder avec
  BimmerCode (mode expert) ou E-Sys, puis redémarrer l'autoradio.
- Le point d'accès Wi-Fi de l'iDrive activé (pour le téléphone).

**Le matériel**

- Un **câble ENET** (prise OBD de la voiture vers Ethernet) et un ordinateur
  Windows, macOS ou Linux, connecté à Internet en Wi-Fi en même temps.
- Ou, sans ordinateur : un adaptateur ENET Wi-Fi, ou le câble ENET sur un
  adaptateur USB-Ethernet branché au téléphone (Android, partage Ethernet activé).
- Un téléphone Android 10 ou plus, ou un iPhone sous iOS 16.4 ou plus.
- Pour RaceChrono : l'app RaceChrono Pro et, idéalement, un GPS externe.

Conseil : faites l'installation contact mis, batterie en bon état ou sur
chargeur, et ne coupez rien pendant une écriture.

Ce chapitre et les deux suivants résument la documentation de NBTFoundry telle
qu'elle était le 25 décembre 2026. En cas de différence, **leur documentation
fait foi** : [installer](https://github.com/NBTFoundry/installer),
[mobile-app](https://github.com/NBTFoundry/mobile-app),
[manager](https://github.com/NBTFoundry/manager).

## 2. Installer NBT Manager sur la voiture

NBT Manager est le programme qui fait tourner des applications sur l'iDrive.
Il ne fait pas partie de ce dépôt. Circuit a été développé avec NBT Manager
0.32.4, et son auteur l'utilise avec la dernière version (0.57.0 au 25
décembre 2026).

### Avec un ordinateur (méthode de référence)

1. Télécharger l'installateur pour votre système sur la page
   [Releases de NBTFoundry/installer](https://github.com/NBTFoundry/installer/releases).
   Le programme n'est pas signé par un éditeur : Windows et macOS demandent
   de confirmer le premier lancement.
2. Brancher le câble ENET entre la prise OBD et l'ordinateur. Mettre le
   contact. Garder le Wi-Fi de l'ordinateur connecté à Internet :
   l'installateur télécharge lui-même la dernière version de NBT Manager.
3. Lancer l'installateur. Dans **Head unit**, laisser **NBT EVO**.
4. Cliquer **Connect**. L'adresse et les identifiants par défaut de
   l'autoradio sont déjà remplis.
5. Si la connexion est refusée, l'installateur propose d'**activer SSH** sur
   l'autoradio, et ne le fait qu'après votre accord. La méthode normale passe
   par un service en ligne qui envoie des commandes de diagnostic à la
   voiture. Si elle échoue, une méthode hors ligne est proposée : elle écrit
   dans la mémoire de l'autoradio de façon permanente, ne convient qu'à
   certaines versions de logiciel et peut empêcher l'autoradio de démarrer si
   elle est interrompue. Lisez le chapitre
   [Enabling SSH](https://github.com/NBTFoundry/installer#enabling-ssh) avant
   de l'accepter.
6. Une fois connecté, l'installateur indique si l'autoradio est codé pour les
   apps. Si ce n'est pas le cas, faire le codage (chapitre 1) avant de continuer.
7. Cliquer **Install**. L'installateur vérifie la version signée, l'envoie et
   l'installe. Ne rien débrancher.
8. Redémarrer l'autoradio quand c'est demandé. Le menu des apps de NBT
   Manager apparaît alors dans l'iDrive.

Le même programme sert ensuite à mettre à jour (**Update**), à récupérer des
diagnostics et à désinstaller NBT Manager.

### Avec le téléphone seul

Dans l'app téléphone (chapitre 3) : onglet **Car** › **Install NBT Manager on
a car**. Un assistant en 5 étapes (Prepare, Connection, Connect, Install,
Finish) fait la même chose, par un adaptateur ENET Wi-Fi ou par le câble ENET
sur un adaptateur USB-Ethernet avec le partage Ethernet activé. Garder les
données mobiles activées.

## 3. Installer l'app téléphone et l'appairer

1. Installer **NBT Manager** sur le téléphone. L'app est en bêta ouverte :
   - Android : [Google Play](https://play.google.com/store/apps/details?id=org.nbtfoundry.manager),
     ou le fichier [nbt-manager.apk](https://github.com/NBTFoundry/mobile-app/releases/latest/download/nbt-manager.apk) ;
   - iPhone : [TestFlight](https://testflight.apple.com/join/qFBAC9W4) ;
   - marche à suivre pour rejoindre la bêta : [nbtfoundry.github.io/beta.html](https://nbtfoundry.github.io/beta.html).
2. Dans la voiture, ouvrir NBT Manager depuis l'iDrive, puis **Settings ›
   Pairing › Add phone**. Un QR code Wi-Fi s'affiche pendant 60 secondes.
3. Sur le téléphone, onglet **Car** › **Pair a car**, et scanner le QR code.
   Le téléphone rejoint le Wi-Fi de la voiture.
4. Le téléphone et l'écran de la voiture affichent **six chiffres**. S'ils
   sont identiques, confirmer sur la voiture.

L'appairage se fait une fois par voiture. Le téléphone ne valide jamais rien
à votre place : chaque installation est confirmée sur l'écran de la voiture.

## 4. Installer Circuit

Circuit n'est pas dans le catalogue de NBTFoundry. Il s'installe donc en deux
temps : faire accepter la clé du développeur, puis envoyer le paquet.

**Récupérer les deux fichiers sur le téléphone**

- la clé publique : [release/developer-public.pem](../release/developer-public.pem) ;
- le paquet : `track-0.18.0.nbt`, dans [prebuilt](../prebuilt) ou dans les
  [Releases](../../../releases) de ce dépôt.

**Ajouter la clé développeur**

1. App téléphone, onglet **Car** › **Developer keys** › **Add a key**.
2. **Pick a key file** : choisir `developer-public.pem`. Donner un nom, par
   exemple `Circuit`.
3. Vérifier l'empreinte affichée : **`e019 de70 4392 3cc6`**.
4. **Send to the car**. La voiture affiche la même empreinte : confirmer sur
   la voiture seulement si elle est identique.

Une app signée avec une clé développeur peut faire tout ce que font les apps
de NBTFoundry : n'ajoutez que des clés en lesquelles vous avez confiance.

**Envoyer le paquet**

1. App téléphone, **More** › **Downloads** › **Add a file** : choisir
   `track-0.18.0.nbt`.
2. Lancer l'installation depuis l'app. L'écran de la voiture affiche
   « Developer key: » suivi du nom donné, et ce que l'app demande (données de
   la voiture, diagnostic, réseau).
3. Confirmer sur la voiture. **Circuit** apparaît dans le menu des apps.

Seul le `.nbt` s'installe. Le reste du dépôt est le code source. Pour une
mise à jour, il suffit d'envoyer le nouveau `.nbt` : la clé reste en place.

## 5. Réglages de l'app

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

## 6. Commandes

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

## 7. Fonctionnement en arrière-plan

Depuis la version 0.17.0, Circuit tourne en deux parties : un service sans
écran, qui lit la voiture, et l'écran, qui affiche.

- Quand vous quittez l'écran de Circuit (retour à l'iDrive, GPS, musique), le
  **chrono, les graphes, le pont RaceChrono et le safety car continuent**.
- Les séquences de feux à l'arrêt (AVANT, ARRIÈRE, CROISÉ, SHOW, STROBO)
  s'arrêtent quand l'écran est quitté. Le safety car, lui, continue.
- En revenant sur Circuit, vous retrouvez la même page et la session en cours.
- Pour **tout arrêter**, service compris : dans le menu des apps de NBT
  Manager, maintenir l'appui de la molette sur Circuit.
- Avec « Start with the car » activé pour Circuit dans NBT Manager, le
  service démarre avec la voiture.

Si NBT Manager n'accorde pas le service, Circuit fonctionne comme avant, en
une seule partie qui s'arrête avec l'écran.

## 8. Premier roulage sur circuit

1. Ouvrir Circuit avant de partir : les capteurs de pneus se réveillent en roulant.
2. Sur la page CIRCUIT, passer la ligne et appuyer deux fois sur la molette
   (ou le faire à l'arrêt sur la ligne : le chrono partira au premier passage).
3. Le premier tour complet devient le tracé de référence. Jusqu'à 8 circuits
   sont gardés et retrouvés automatiquement à moins de 3 km de leur ligne.
4. Rouler sur la page DASH. L'écran entier clignote en rouge au rupteur réglé.

## 9. Feux et clapet

*Ce chapitre concerne l'édition complète (`track-full-…nbt`). L'édition catalogue n'a aucune de ces deux pages et n'envoie aucune commande.*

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

## 10. RaceChrono

Voir [racechrono.fr.md](racechrono.fr.md) : profil véhicule prêt à importer
et tableau des canaux.

## 11. En cas de problème

- **Le menu des apps n'apparaît pas dans l'iDrive** : l'autoradio n'est pas
  codé pour les apps (chapitre 1), ou il n'a pas été redémarré après l'installation.
- **L'app ne s'installe pas** : la clé développeur n'est pas ajoutée, ou la
  version de NBT Manager est trop ancienne (pont 1.21 requis).
- **L'appairage échoue** : le point d'accès Wi-Fi de l'iDrive est coupé, ou
  les 60 secondes du QR code sont passées. Recommencer « Add phone ».
- **Pneus vides à l'arrêt** : normal, les capteurs dorment. Rouler quelques minutes.
- **Feux « non autorisé »** : l'autorisation diagnostic n'a pas été acceptée à l'installation.
- **Autre chose** : mettre « Debug log » sur on, reproduire, récupérer le
  journal de l'app avec l'app téléphone et ouvrir un ticket avec ce journal.

## 12. Limites connues

- Testé sur une seule voiture.
- La fréquence de rafraîchissement dépend des réponses de la voiture.
- Les commandes de feux directes allument un coin après l'autre, pas les 4 exactement ensemble.
- Le fonctionnement en arrière-plan (0.17.0) et les deux éditions (0.18.0) n'ont été essayés que sur PC, pas encore sur la voiture.
- Les touches mémoire ne sont vues que lorsque Circuit est à l'écran.
