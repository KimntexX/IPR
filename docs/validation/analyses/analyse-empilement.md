# Analyse — Empilement

Rapport évolutif de l'empilement antibruit (lot B7, paliers M0 et M1 du
[plan d'empilement](../../architecture/empilement-et-panorama.md)). Les JSON sous
`docs/validation/raw/` font autorité ; ce rapport les interprète. Suivi des validations
partielles : [issue #23](https://github.com/KimntexX/IPR/issues/23).

État au 3 novembre 2026 : **validé par l'utilisateur dans l'application**, sur une autre série
que celles de ce rapport, `6V1A9539` (« on gagne en qualité et je ne vois pas de défaut
apparent »), après les comparaisons sur la rafale et la Lune. Restent ouvertes la lecture du DNG
dans Lightroom, Photoshop et DxO, et la correction de turbulence à l'usage.

## Choix techniques

| Choix | Raison | Solution écartée |
| --- | --- | --- |
| Fusion en RGB caméra signé, après les corrections d'objectif, avant le profil | Conforme au plan : le bruit est encore linéaire, et les valeurs sous le noir restent, sans biais vers le haut | Après le profil, où sa courbe de tons déforme déjà le signal |
| Recalage écrit pour IPR : décalage global par corrélation de phase, blocs raffinés dans une pyramide, ajustement robuste | N'ajoute aucun module OpenCV à la CI, et va dans le sens de l'indépendance de la couche image | `features2d` et `calib3d` d'OpenCV |
| Homographie si les accords couvrent l'image, similitude sinon | Quatre points groupés sur la Lune ne déterminent pas une perspective | Homographie partout |
| Grille régulière, puis grille dense sur les blocs les plus détaillés si elle ne suffit pas | Une grille régulière répartit les accords ; elle touche à peine un petit sujet | Grille dense partout, où les accords se concentrent sur une seule zone |
| Champ local lisse après la transformation globale, mesuré sur un rééchantillonnage rapide | Une scène avec de la profondeur ne tient pas dans une seule transformation ; les pixels ne sont rééchantillonnés qu'une fois | Transformation seule, qui dédouble les objets proches |
| Un fichier par image dans un dossier appartenant à la tâche, fusion par bandes | Exigence de tampon disque ; la mémoire ne croît pas avec le nombre d'images | Toutes les images en RAM : 16 Go pour cette rafale |
| Décision sur une luminance lissée en 3 x 3, retrait progressif | Une décision par pixel en tout-ou-rien laissait un bord dentelé, observé sur la rafale | Médiane par pixel, rejet franc |
| Gain mesuré par canal contre la référence, appliqué à chaque image | Corrige le scintillement d'une lampe et une balance différente ; au-delà de 25 %, l'image est écartée | Faire confiance aux métadonnées |
| Résultat en DNG linéaire caméra ou en TIFF rendu, au choix de l'utilisateur, au moment de l'export | Le DNG garde le profil, la balance et les réglages libres ; le TIFF se lit partout. Recommandation suivie par l'utilisateur, qui a demandé le choix et le bouton d'export | Un seul format ; écrire pendant le calcul |
| IPR relit son DNG lui-même, sans LibRaw | LibRaw écrêterait les valeurs sous le noir, et la calibration du boîtier ne se retrouve pas dans un fichier recomposé | Passer par le décodeur commun, avec un rendu différent de la pile |
| Objectif, ISO, pose et date dans la description du DNG, pas dans les étiquettes standard | Un autre logiciel pourrait prendre l'objectif pour une correction à faire, alors qu'elle est faite | Étiquettes EXIF : Lightroom n'affiche donc pas ces données |
| Turbulence : référence faite de la première pile, recalage fin sur le sujet depuis les pixels d'origine, moitié la plus nette des vues | Une vue seule porte sa propre déformation ; les pixels ne sont rééchantillonnés qu'une fois ; la mesure donne le gain au choix des vues, voir plus bas | 30 % des vues : gain à peine plus haut, bruit plus fort ; recaler sans choisir : presque rien |
| Image de référence choisie par l'appelant ; la mesure prend celle du milieu | Le choix appartient à l'utilisateur dans le plan, et l'image du milieu réduit l'écart aux autres | Choix automatique, qui obligerait à tout décoder avant de recaler |
| Recadrage au plus grand rectangle commun à toutes les images | Demande de l'utilisateur ; tous les pixels gardés ont alors le même nombre de contributions | Couverture partielle, reportée |

## Mesures

Boîtier R6 Mark III, sources lues seulement (empreintes et listes identiques avant et
après). Le bruit est mesuré sur les 10 % de tuiles les plus unies, contre la référence.

| | Rafale à main levée | Lune sur trépied |
| --- | --- | --- |
| Preuve | [`...225332Z`](../raw/b7-stack-audit-v001-20261102T225332Z.json) | [`...230314Z`](../raw/b7-stack-audit-v001-20261102T230314Z.json) |
| Images recalées | 42 sur 42 | 34 sur 34 (`6V1A0016` à `6V1A0049`, ISO 1600) |
| Modèle, accords | Homographie, 64 à 91 | Similitude, 132 à 141 |
| Déplacement global, au plus | 89 px | 34 px |
| Surface gardée | 94,1 % | 97,8 % |
| Bruit, rapport à une image (idéal 1/√N) | 0,156 à 0,160 (0,154) | 0,167 à 0,169 (0,171) |
| Échantillons écartés | 0,8 % | 0,9 % |
| Décodage, par image | 2,0 s | 1,7 s |
| Recalage et fusion, images décodées, sans la passe de turbulence | 101 s | 67 s |
| Tampon disque | 16,3 Go | 13,2 Go |
| Pic mémoire | 2,3 Go | 2,3 Go |

Le rapport de bruit suit 1/√N à chaque étape : 0,70, 0,50, 0,36 et 0,26 pour 2, 4, 8 et
16 images sur la rafale. Mesuré autrement, par la différence de deux demi-piles sans
image commune, il reste près de l'idéal : 0,226 à 0,242 pour 0,221. Le gain n'est donc pas
un flou : il ne vient pas du rééchantillonnage seul.

### Effet du champ local, sur la rafale

Écart restant entre une demi-pile et la référence, sur 100 à 106 blocs des tuiles les
plus détaillées :

| | Transformation seule | Avec champ local |
| --- | --- | --- |
| Médiane | 0,57 px | 0,24 px |
| 95 % des blocs | 4,57 px | 2,55 px |
| Pire | 5,35 px | 5,22 px |
| Bruit, rapport | 0,159 | 0,159 |
| Surface gardée | 95,2 % | 94,1 % |

Le champ local corrige beaucoup sans changer le bruit. Il reste des blocs à plus de
2 px, aux bords d'objets proches, où le champ lisse ne peut pas suivre une rupture de
profondeur.

### Détail

Le transfert compare deux demi-piles à la référence par fréquence : 1 signifie aucune
perte. Sur la rafale, il vaut de 0,95 à 0,97 entre 0,125 et 0,275 cycle par pixel. Sur la
Lune, de 0,81 à 0,93 sur la même plage, ce qui traduit la turbulence. Au-delà, la
cohérence tombe sous 0,2 et la mesure ne dit plus rien.

Cette mesure surestime quand la pile est décalée par rapport à la référence : la
transformation seule y donne jusqu'à 3,6, valeur sans signification. Elle ne se lit donc
qu'avec le champ local, et ne remplace pas l'œil.

### Turbulence, sur la Lune

Preuves : [sans la passe](../raw/b7-stack-audit-v001-20261103T123615Z.json),
[avec](../raw/b7-stack-audit-v001-20261103T123739Z.json). La mesure est le signal commun à
deux demi-piles indépendantes, par fréquence, sur 49 tuiles de la Lune : le bruit s'y
annule, donc une hausse est du détail retrouvé et non du bruit gardé. Gain d'amplitude par
rapport à la pile sans la passe :

| Cycles par pixel | 0,125 | 0,175 | 0,225 | 0,275 | 0,325 | 0,375 |
| --- | --- | --- | --- | --- | --- | --- |
| Toutes les vues (recalage seul) | 1,00 | 1,01 | 1,01 | 1,02 | 1,04 | 1,04 |
| **Moitié la plus nette, retenue** | 1,08 | 1,16 | 1,25 | 1,34 | 1,46 | 1,53 |
| 30 % les plus nettes | 1,10 | 1,19 | 1,31 | 1,42 | 1,58 | 1,80 |

Les lignes extrêmes viennent d'essais de réglage (mêmes données, même outil), hors preuves
versionnées. Les déplacements mesurés restent sous 0,84 px : à 200 mm, un pixel couvre
environ 6 secondes d'arc, et la turbulence courante 2 à 4. **Le recalage fin n'apporte donc
presque rien ici : c'est le choix des vues qui fait le gain.** Il devrait compter davantage
à plus longue focale, ce qui n'est pas mesuré. En contrepartie, le bruit sur le sujet
remonte d'un facteur 1,4 par rapport à toutes les vues, reste au niveau de 17 vues, et reste
invisible à 100 %. Le ciel garde toutes les vues : les rendus hors du sujet sont identiques
à l'octet (test automatique).

### Fichier résultat

Sur un vrai résultat, rouvert par le décodeur : écart de rendu de 7e-5 au pire, 1e-6 en
moyenne, dans la précision du fichier ; 189 Mo, écrit en 0,3 s, rouvert en 1 s à 2 s. Une
recherche de profils de 39 s ne survient qu'à la première ouverture d'une combinaison de
boîtier et d'objectif, comme pour un RAW, puis se retrouve d'une session à l'autre.

Parcours complet dans la vraie fenêtre, hors écran, sur 8 vues : sélection, assemblage en
31 s, aperçu, export DNG et TIFF, numérotation sans écrasement, réouverture en 1,3 s.

### Contrôle à l'œil, par l'agent

Rendus à 100 %, avec le profil de la référence. Sur la rafale, le texte « ALL FLOORS »
de l'aspirateur, illisible sur une vue, devient lisible, de même que le mouchetis du sol
et les veines du plancher ; les fils du plumeau restent fins. Sur la Lune, les cratères
du terminateur et les rayons ressortent. Ce contrôle ne remplace pas celui de
l'utilisateur.

## Limites

- **Lecture du DNG dans Lightroom, Photoshop et DxO non vérifiée** : seul l'utilisateur
  peut le faire. Lightroom n'y affichera ni l'objectif ni les réglages de prise.
- Pas de recette multi-source : le DNG garde sa provenance en mots, sans pouvoir refaire
  le calcul. Le dossier tampon n'est pas réglable : il suit le dossier temporaire du système.
- Le résultat reste en mémoire tant qu'il n'est pas remplacé : environ 370 Mo pour 32 Mpx.
- Le bord de la porte garde une très légère rugosité, à vérifier à l'œil.
- Lune : le limbe reste doux, et la netteté est mesurée par vue entière, pas par zone du
  sujet. Le sujet doit tenir dans le budget mémoire de la passe, sinon elle n'a pas lieu.
- La moyenne reste sur la majorité : un sujet mobile présent dans la plupart des vues
  n'est pas ramené à la référence.
- Aucun sujet mobile réel ni disque plein réel n'ont été essayés : refus d'espace,
  annulation et nettoyage sont couverts par `stackTests`, l'échec d'écriture en cours
  de route ne l'est pas.
- Aucune vérification des réglages de prise : ISO et ouverture différents ne sont
  détectés que par l'écart de gain.
- Deux scènes d'un seul boîtier. Les 81 vues lunaires à ISO 1000, le 60D et l'empilement
  de netteté ne sont pas mesurés.
- La parité du rendu sans empilement n'est pas à refaire : aucun fichier du moteur de
  rendu n'est modifié.

## 2 décembre 2026 — Mesure de la définition et référence Bayer drizzle (#76)

Le [banc de définition](../../../tests/stack_detail_audit.py) mesure les mêmes
zones sur la meilleure vue seule, la pile actuelle et une variante facultative.
Le [protocole](../../architecture/empilement-et-panorama.md#8-qualification-de-la-définition-76)
fixe l'échelle physique, la couverture et les prises à comparer. La
[référence Bayer drizzle](../../../tests/bayer_drizzle.py) et ses
[neuf cas de parité](../../../tests/fixtures/bayer-drizzle-parity-v1.json)
fixent les coordonnées et le calcul des poids pour le portage.

La [preuve synthétique v1](../raw/stack-detail-synthetic-v001-20261202T124218Z.json)
vérifie que la chaîne de mesure retrouve la perte de définition imposée au
témoin flouté et le niveau de détail attendu du Bayer drizzle sur une grille
idéale de 16 phases. La pile témoin est une image analytique avec flou et bruit
imposés. Les mesures de la pile réelle IPR restent à faire sur les vraies rafales.

| État synthétique | MTF50 (cycles/pixel natif) | FWHM grand axe (pixels natifs) | Écart-type de l'aplat sur la grille native |
| --- | ---: | ---: | ---: |
| Vue seule | 0,222 | 3,084 | 0,00289 |
| Témoin flouté | 0,179 | 3,925 | 0,000732 |
| Bayer drizzle ×2 | 0,220 | 3,071 | 0,000210 |

Suite de l'étude. Rejouer avec la pile issue de `StackMerge` et les mêmes
RAW sur les deux boîtiers. Figer les zones, l'ordre de sélection et les
paramètres avant de regarder la sortie. Les planches doivent montrer les
détails, le bruit et les zones à faible couverture à échelle égale.

## 3 décembre 2026 — Disque qui se remplit pendant l'écriture

L'empilement, le panorama et la fusion HDR écrivent leurs images recalées dans un dossier temporaire.
Le manque de place était refusé avant l'écriture, mais un disque qui se remplit **pendant** l'écriture
n'avait jamais été essayé.

- **Défaut corrigé** : une petite image tenait dans la mémoire tampon du fichier, et l'erreur de sa
  dernière écriture était perdue à la fermeture. C'est le cas des masques du panorama. Le tampon est
  maintenant vidé et contrôlé avant la fermeture (`FrameSpool::write`).
- **Tests** : `stackTests`, `panoramaTests` et `hdrJobTests` remplissent le disque en cours de travail.
  Le calcul s'arrête avec le message « Vérifiez l'espace libre », ne rend aucune image et supprime son
  dossier temporaire. Sous Linux, les écritures passent par `/dev/full` et reçoivent la vraie erreur du
  système. Sous Windows et macOS, le test rend seulement le fichier impossible à créer.

Aucun disque réellement plein n'a été essayé dans l'application.

## 2 décembre 2026 — Pile actuelle sur deux séries réelles (#76)

Le [banc photographique](../../../tests/stack_detail_from_audit.py) reprend
les transformations de `iprStackAudit` pour retrouver le même bord dans
chaque RAW, puis mesure la MTF50 sur les pixels natifs de chaque prise.
La meilleure image est celle dont la MTF50 est la plus haute sur ce bord,
parmi les vues retenues par la pile. L’ajustement d’une droite se fait près
du segment décrit dans la preuve. La pile actuelle est mesurée après
réouverture de son DNG linéaire en Rec.2020. Les deux séries proviennent
du corpus existant et utilisent des contours naturels, porte et tissu.

| Série | Pile | Meilleure prise | MTF50 seule → pile, cycles/pixel | Bruit résiduel seule → pile |
| --- | ---: | --- | ---: | ---: |
| R6 Mark III, porte à main levée | 12 | `6V1A9827.CR3` | 0,210 → 0,198 (−5,9 %) | 0,00874 → 0,00388 (−55,7 %) |
| EOS 60D, tissu devant un mur | 5 | `IMG_9433.CR2` | 0,1105 → 0,1084 (−1,9 %) | 0,00779 → 0,00366 (−53,0 %) |

Preuves complètes. [R6 Mark III](../raw/stack-detail-real-r6iii-v001-20261202T210512Z.json) et [EOS 60D](../raw/stack-detail-real-60d-v001-20261202T210421Z.json).

La pile réduit le bruit résiduel des aplats dans les deux scènes. Sur
les bords retenus, elle donne une MTF50 inférieure à la meilleure prise.
L’écart du 60D est faible et sa répétabilité n’a pas été mesurée.
Les dépassements autour du bord et la trame d’aplat diminuent.
Le décalage rouge-vert mesuré augmente d’environ 0,05 pixel côté R6
et 0,15 pixel en valeur absolue côté 60D. Le bord du tissu oppose deux
surfaces de couleurs différentes et ne fournit pas une cible de
qualification de l’aberration chromatique.

Ces deux mesures fixent une première référence de la pile RGB pour le
portage Bayer drizzle. Quantifier le gain du CFA ×1/×2 sur une mire ou
plusieurs étoiles isolées, et mesurer la couverture par canal. Utiliser
des décalages de capteur variés et reporter aussi les échecs de recalage
ou les zones sans mesure.

## 3 décembre 2026 — Conditions de raccordement de Bayer drizzle (#76)

Les mêmes homographies de la pile RGB sont rejouées sur un damier
Bayer RGGB de signal constant. Trois fenêtres de 64 × 64 pixels natifs
par scène couvrent le bord, l'aplat et le centre. La simulation suppose
un même repère CFA après orientation, des poids unitaires et une
empreinte carrée de 0,8 pixel natif. Elle donne la couverture
géométrique possible sous ces hypothèses. Elle ne mesure ni le détail
du rendu CFA ni les erreurs locales du recalage réellement en CFA.

| Rafale | Vues | Erreur de recalage globale par vue, hors référence | Pixels sans au moins un canal, ×1 | Pixels sans au moins un canal, ×2 |
| --- | ---: | ---: | ---: | ---: |
| R6 III, porte | 12 | 0,41 à 0,64 px natif | 0 % sur les trois fenêtres | 0 % sur les trois fenêtres |
| 60D, tissu | 5 | 0,58 à 0,66 px natif | 0 % sur les trois fenêtres | 8,5 à 12,5 % selon la fenêtre |

La pile RGB actuelle réduit le bruit d'environ 56 % sur le R6 III
et 53 % sur le 60D. Sur les bords mesurés, sa MTF50 reste inférieure
à celle des meilleures vues de 5,9 % et 1,9 %. La série du R6 III
offre des décalages assez variés pour essayer le ×2. Son recalage
global demande une vérification subpixel locale avant de compter
sur cette couverture. La courte série du 60D laisse des lacunes
rouges ou bleues au ×2. Jusqu'à 19,8 % des pixels d'un canal y
reçoivent moins du quart de son poids médian.

**Décision proposée.** Garder la pile RGB par défaut. Essayer d'abord
Bayer drizzle ×1 sur les deux boîtiers et ×2 sur un lot de 16 à 32
vues nettes aux décalages variés. Le nombre cible donne une marge
pour répartir les prises sur les phases Bayer et compenser les
rejets. La couverture rouge, verte et bleue et la répétition des
observations par zone font foi. À ×2, vérifier localement un résidu
de recalage d'environ 0,2 pixel natif ou moins comme première cible
de qualification. Pour une zone sous-échantillonnée ou mal recalée,
conserver la pile RGB. Avant d'exposer l'option, mesurer MTF50 ou FWHM,
bruit à échelle égale et artefacts face à la meilleure vue et à la
pile actuelle.

[Banc de couverture](../../../tests/stack_drizzle_coverage.py) ·
[Preuve JSON](../raw/stack-drizzle-coverage-v001-20261203T192020Z.json)

## 4 décembre 2026 — Essai Bayer drizzle à résolution native (#76)

Dans **Assembler → Empilement → Méthode**, **Définition (essai)**
dépose les échantillons de la mosaïque Bayer après soustraction du noir,
normalisation et balance boîtier. Le centre de chaque dépôt passe par
le recalage global, le champ local et les corrections optiques du
développement. Le gain post-recalage de chaque vue et les poids de rejet
de mouvement viennent de la pile RGB. Les dépôts sont des carrés de
0,8 pixel natif. Le traitement conserve le recadrage commun et les
métadonnées de la référence utilisées par l’export DNG.

La géométrie inverse est interpolée sur une grille de 16 pixels. Le
centre d’une maille dont l’erreur de reconstruction dépasse 0,10 pixel
natif empêche ses échantillons d’entrer dans la fusion. Ce contrôle
mesure l’approximation numérique du champ utilisé par IPR. Il ne valide
pas à lui seul la qualité du recalage photographique.

L’apport Bayer diminue quand l’un des trois canaux manque de poids. Un
minimum local suivi d’un lissage sur 7 × 7 pixels répartit la transition
sur six pixels. Un pixel sans couverture prend exactement le résultat
RGB. Il faut au moins cinq vues retenues pour utiliser les poids de
rejet actuels. Les mosaïques, les cartes de placement et les vues RGB
recalées vont dans le tampon disque du travail. Une bande à la fois
alimente le résultat, avec de petites marges communes.

La campagne conserve le bord et l’aplat de chacune des deux rafales
du 2 décembre. Les deux sorties sont mesurées après réouverture DNG
en Rec.2020 linéaire. La meilleure prise du premier banc est figée et
remesurée avec le développement signé et les corrections optiques
actives. Les temps des piles comprennent le décodage, le recalage et la
fusion. Les temps d’écriture et de lecture du DNG sont consignés à part.

Sur le R6 III, le bord et l’aplat ont été relocalisés en recalant
l’ancienne vue réduite sur la nouvelle pile RGB avant de mesurer le
Bayer. Le bord de la meilleure prise a été retrouvé par une recherche
élargie de 64 pixels. Les deux méthodes d’empilement ont les mêmes
transferts, vues retenues et recadrages. Les coordonnées initiales
faisaient échouer le contrôle de rectitude sur les deux piles. La
preuve indique leur report vers la même scène sur la grille actuelle.

| Boîtier et méthode | MTF50 (cycles/pixel) | Bruit d’aplat (écart-type linéaire) | Trame Bayer (amplitude crête à crête, luminance) | Temps (s) | Pic de RAM (Go) |
|---|---:|---:|---:|---:|---:|
| 60D, meilleure vue, ISO de la rafale | 0,11125 | 0,00779 | 0,000809 | 3,47 | 1,00 |
| 60D, pile actuelle, 5 vues | 0,10978 | 0,00476 | 0,000755 | 52,60 | 1,33 |
| 60D, Bayer ×1 | 0,10945 | 0,00475 | 0,000756 | 61,43 | 1,38 |
| R6 III, meilleure vue, ISO de la rafale | 0,21459 | 0,00875 | 0,000140 | 4,14 | 1,77 |
| R6 III, pile actuelle, 12 vues | 0,22605 | 0,00419 | 0,0000693 | 103,94 | 2,33 |
| R6 III, Bayer ×1 | 0,21218 | 0,00456 | 0,0000150 | 184,16 | 2,46 |

Le 60D reçoit en moyenne 9,3 % de contribution Bayer. Son écart de
MTF50 de −0,3 % face à la pile actuelle est faible et le bruit est
quasi identique. Le R6 III reçoit 85,3 % de contribution Bayer et
perd 6,1 % de MTF50 face à la pile actuelle. Son bruit d’aplat
augmente de 8,8 %. Le Bayer réduit la périodicité de luminance de cet
aplat, tandis que le sous-dépassement du bord passe de 1,71 % à 2,15 %
et l’écart rouge–vert de 0,44 à 0,57 pixel.

Le tampon passe de 1,08 à 1,47 Go sur le 60D et de 4,65 à 6,33 Go sur
le R6 III. Le pic mémoire est le maximum du working set du processus
sous Windows pendant la sonde. La sonde conserve aussi une référence
préchargée. Le temps de la vue seule court jusqu’au premier pixel
fourni par le serveur. Les quatre DNG se rouvrent. L’écart absolu moyen entre
le rendu direct et le DNG rouvert reste inférieur à 0,000058 en
Rec.2020 linéaire pour les quatre exports.

Les contrôles synthétiques couvrent les différentes phases, la
composition avec le déplacement local et l’optique, les poids de rejet,
la jonction des bandes, les canaux absents et le nettoyage du tampon.
Sous Windows, le test de disque plein empêche l’ouverture d’un fichier
de tampon CFA. Les deux rafales réelles sont statiques.

**Conclusion.** Sur ces deux rafales, le Bayer ×1 n’apporte aucun
gain de définition. Les mesures favorisent la méthode actuelle comme
choix par défaut. L’essai Windows reste disponible pour la comparaison
à l’œil. Une autre conclusion demanderait une mire ou une rafale
d’étoiles avec des déplacements subpixel mesurés indépendamment.

[Preuve 60D](../raw/stack-bayer-drizzle-60d-v001-20261204T095349Z.json) ·
[Preuve R6 Mark III](../raw/stack-bayer-drizzle-r6iii-v001-20261204T095841Z.json)
