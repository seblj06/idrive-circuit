<!-- SPDX-License-Identifier: MPL-2.0 -->
# RaceChrono

[English](racechrono.md) · **Français**

Circuit peut alimenter RaceChrono par le Wi-Fi de la voiture, avec les vrais
noms de canaux de RaceChrono. Mettre le réglage « Pont RaceChrono » de l'app
sur `on` et garder Circuit à l'écran.

## Comment ça marche

L'app se fait passer pour un adaptateur OBD-II ELM327 Wi-Fi sur le port TCP
35000. RaceChrono pose une seule question, le PID `0x22C100`, et l'app répond
aussitôt avec 33 valeurs tirées de sa mémoire ; cette question n'est pas
transmise à la voiture. Chaque canal RaceChrono est un canal OBD-II
personnalisé sur ce même PID, avec une équation qui dit où lire ses deux
octets : une seule réponse les alimente tous.

Les autres demandes OBD-II sont transmises à la voiture, en lecture seule,
uniquement vers le moteur, la boîte, le DSC et la direction.

## Réglage

1. Connecter le téléphone au Wi-Fi de la voiture.
2. Dans RaceChrono, ajouter un lecteur OBD-II de type ELM327 Wi-Fi : adresse
   IP affichée sur la page R.CHRONO, port 35000.
3. Importer le profil véhicule prêt à l'emploi :
   [racechrono/vehicle_bmw_m2_f87_circuit.rcz](../racechrono). Ou créer les
   canaux à la main avec le tableau ci-dessous (PID `0x22C100`, en-tête OBD-II vide).
4. Vérifier sur la page R.CHRONO que l'état indique « CONNECTÉ ».

## Canaux

| Donnée | Canal RaceChrono | Unité envoyée | Équation |
| --- | --- | --- | --- |
| Contrôle : doit afficher 1234 | — | | `bytesToInt(raw, 1, 2)` |
| Vitesse | Speed | m/s | `bytesToInt(raw, 9, 2) / 36` |
| Angle volant | Steering angle | ° | `bytesToInt(raw, 3, 2) / 10` |
| Pédale de gaz | Accelerator pedal position | % | `bytesToInt(raw, 5, 2) / 10` |
| Pression de frein | Brake pressure | kPa | `bytesToInt(raw, 7, 2) * 10` |
| Contact de frein | Brake pedal position | 0 / 100 % | `bytesToInt(raw, 65, 2) * 100` |
| Régime | Engine RPM | rpm | `bytesToInt(raw, 11, 2)` |
| Rapport (code brut) | Gear |  | `bytesToInt(raw, 13, 2)` |
| G latéral | Lateral acceleration | g | `bytesToInt(raw, 15, 2) / 1000` |
| G longitudinal | Longitudinal acceleration | g | `bytesToInt(raw, 17, 2) / 1000` |
| Pression pneu AV G | Tyre pressure, LF | kPa | `bytesToInt(raw, 19, 2)` |
| Pression pneu AV D | Tyre pressure, RF | kPa | `bytesToInt(raw, 21, 2)` |
| Pression pneu AR G | Tyre pressure, LR | kPa | `bytesToInt(raw, 23, 2)` |
| Pression pneu AR D | Tyre pressure, RR | kPa | `bytesToInt(raw, 25, 2)` |
| Température pneu AV G | Tyre temperature, LF | °C | `bytesToInt(raw, 27, 2) / 10` |
| Température pneu AV D | Tyre temperature, RF | °C | `bytesToInt(raw, 29, 2) / 10` |
| Température pneu AR G | Tyre temperature, LR | °C | `bytesToInt(raw, 31, 2) / 10` |
| Température pneu AR D | Tyre temperature, RR | °C | `bytesToInt(raw, 33, 2) / 10` |
| Huile | Engine oil temperature | °C | `bytesToInt(raw, 35, 2) / 10` |
| Eau | Engine coolant temperature | °C | `bytesToInt(raw, 37, 2) / 10` |
| Boîte | Gearbox temperature | °C | `bytesToInt(raw, 39, 2) / 10` |
| Admission | Intake air temperature | °C | `bytesToInt(raw, 41, 2) / 10` |
| Extérieur | Ambient air temperature | °C | `bytesToInt(raw, 43, 2) / 10` |
| Carburant | Fuel level (volume) | L | `bytesToInt(raw, 45, 2) / 10` |
| Batterie | Battery voltage | V | `bytesToInt(raw, 47, 2) / 100` |
| Vitesse roue AV G | Wheel speed, LF | m/s | `bytesToInt(raw, 49, 2) / 36` |
| Vitesse roue AV D | Wheel speed, RF | m/s | `bytesToInt(raw, 51, 2) / 36` |
| Vitesse roue AR G | Wheel speed, LR | m/s | `bytesToInt(raw, 53, 2) / 36` |
| Vitesse roue AR D | Wheel speed, RR | m/s | `bytesToInt(raw, 55, 2) / 36` |
| Couple moteur | Engine torque | Nm | `bytesToInt(raw, 59, 2)` |
| Débit carburant | Engine fuel rate | l/h | `bytesToInt(raw, 63, 2) / 10` |

Le « raw » de RaceChrono commence au dernier octet de l'écho du PID, d'où les
positions impaires. Unités : RaceChrono convertit depuis ses unités de base
(vitesse en m/s, pression en kPa) vers celles que vous affichez.

Une valeur à 0 signifie que la voiture ne l'a pas fournie récemment (capteurs
de pneus endormis à l'arrêt, par exemple).

## Ce qui est vérifié

- Vérifié sur la voiture : RaceChrono se connecte et lit la réponse en
  direct ; les positions ci-dessus correspondent à une réponse relevée.
- Non vérifié : l'import du fichier de profil, l'unité attendue par
  RaceChrono pour le carburant et le débit, la cadence réelle. Les
  identifiants de canaux du profil viennent d'une
  [discussion du forum sur le format du fichier](https://racechrono.com/forum/d/2659-2659),
  pas d'une documentation officielle. Comparer vitesse et pressions avec le
  dash après import.

## L'autre voie : RaceChrono DIY ($RC3)

Les ports 35001 et 35002 envoient des lignes `$RC3` 20 fois par seconde
(appareil « RaceChrono DIY » en TCP/IP). Aucun canal à créer, mais ils
gardent les noms « Analog 1…15 » et RaceChrono n'accepte qu'un appareil DIY à
la fois. La page R.CHRONO indique quelle valeur est sur quel canal.
