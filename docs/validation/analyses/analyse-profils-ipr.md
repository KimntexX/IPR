# Analyse — Styles de base d'IPR

Profils couleur livrés avec IPR pour l'EOS 60D et l'EOS R6 Mark III. Suivi :
[issue #39](https://github.com/KimntexX/IPR/issues/39).

## 4 décembre 2026 — Premiers styles : Neutral, Standard et Vivid

### Pourquoi

Sans profil Adobe, une photo se développait sans courbe de tons, donc terne, et les DNG assemblés par IPR (empilement,
panorama, HDR) étaient refusés. L'utilisateur a demandé des courbes propres à IPR, avec plusieurs styles possibles.

### Ce que contient un style

Chaque style est un profil DCP de 1,4 ko, écrit par [build_ipr_profiles.py](../../../scripts/build_ipr_profiles.py) et relu par
le moteur existant. Aucune valeur ne vient d'un profil ou d'une courbe d'Adobe.

| Élément | Origine |
| --- | --- |
| Matrice du boîtier | Celle de LibRaw, déjà utilisée par IPR sans profil |
| Correction de couleur, 3 × 3 | Mesurée sur des paires RAW et JPEG du même boîtier (ci-dessous) |
| Courbe de tons | `(1 + k) xⁿ / (xⁿ + k)` : un contraste `n` et la place du gris moyen |
| Saturation | Neutre pour Neutral, quatre valeurs pour Standard et Vivid, sans changer les teintes |

Les trois contrastes sont 1,45, 1,60 et 1,72. Le gris moyen, 0,090 sur le 60D et 0,060 sur le R6 Mark III, est choisi à l'œil
et d'après la luminosité des JPEG : l'ajustement ne le fixe pas bien, car il se confond avec l'exposition de chaque photo. Le point
blanc est celui du mode du capteur, déjà mesuré dans `raw-normalization.json`.

### Mesure des couleurs

Les photos prises dans le style d'image **Neutral** du boîtier, jusqu'à 1 600 ISO, donnent des zones unies communes au RAW et au JPEG :
23 photos du EOS R6 Mark III (5 à part) et 42 photos du EOS 60D (10 à part). L'écart est mesuré sur les photos à part, en chroma Oklab × 100 contre le JPEG.

| Boîtier | Couleurs | Écart médian | 95ᵉ centile | Saturation | Teinte des bleus |
| --- | --- | ---: | ---: | ---: | ---: |
| EOS R6 Mark III | LibRaw seul | 1,316 | 4,356 | 1,315 | 16,2° |
| EOS R6 Mark III | Styles IPR | 0,476 | 2,937 | 0,964 | -17,7° |
| EOS 60D | LibRaw seul | 0,172 | 2,498 | 1,16 | 25,5° |
| EOS 60D | Styles IPR | 0,167 | 0,766 | 0,949 | 0,4° |

- Le 95ᵉ centile baisse sur les deux boîtiers, et la saturation n'est plus exagérée.
- Les bleus violacés du 60D sont corrigés. Sur le R6 Mark III, ils passent d'un côté à l'autre de la teinte du JPEG ; cinq photos à
  part seulement les mesurent, presque toutes en extérieur.
- Les corrections livrées viennent d'un premier passage de la même méthode : certaines photos « à part » ont pu y servir. L'ajustement
  refait sans elles donne presque les mêmes écarts (0,45 et 0,15 en médiane), ce qui soutient les valeurs livrées.
- Une seule matrice sert pour tous les éclairages. La lumière artificielle n'est pas calibrée à part.

Preuve : [JSON](../raw/ipr-profile-calibration-v001-20261204T103731Z.json), sans nom de photo. Outil :
[calibrate_ipr_profiles.py](../../../tests/calibrate_ipr_profiles.py).

### Choix automatique

`Camera Neutral` d'Adobe reste le premier choix là où il est installé : les photos déjà retouchées gardent leur rendu. Sans lui,
IPR prend `IPR Neutral`. Les styles se choisissent aussi dans la liste des profils du panneau RAW.

### Vérifications

- `test_ipr_profiles.py` : les fichiers du dépôt sont ceux du script ; noir, blanc, gris moyen et neutralité des gris.
- `cameraDngTests` : un DNG assemblé s'ouvre avec les seuls styles d'IPR ; un gris reste gris ; Camera Neutral reste prioritaire.
- `rawNormalizationTests` : le point blanc du capteur, sans l'exposition d'un autre profil.
- Le contrôle des paquets n'accepte que les profils identiques à ceux du dépôt.
- L'agent a regardé onze photos, avec le JPEG du boîtier et Camera Neutral à côté. **L’utilisateur a accepté les trois styles le 4 décembre 2026.**

### Limites

- Deux boîtiers seulement. Les autres gardent le rendu sans courbe.
- Calibré sur les JPEG de deux exemplaires de boîtier, pas sur une mire : les couleurs suivent le goût de Canon, pas une mesure
  absolue.
- Le R6 Mark III a été photographié avec l'optimisation automatique de luminosité au plus fort, qui éclaircit les JPEG.
