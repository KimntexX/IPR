# Analyse de la détection (B5)

Rapport unique du lot B5. Plan : [préparation de B5](../../architecture/detection-objets.md).
Suivi de la validation partielle : [issue 30](https://github.com/KimntexX/IPR/issues/30).

## Point de décision, 5 novembre 2026

**Le redressement d'après les lignes fonctionne sur les horizons, sans réseau ni OpenCV, en 30 ms.** Il refuse souvent, et c'est
voulu. **Il est raccordé au panneau Géométrie et intégré à `dev`.** Sur 470 photos de bâtiments que le réglage n'avait jamais
vues, il corrige la perspective de 134 d'entre elles, et ce que j'ai regardé paraît juste à une exception près. **Mais sa lecture y
est bien moins stable que sur les corpus du réglage**, et seul l'avis de l'utilisateur dira si ces propositions sont les bonnes.

## D1 : lignes et proposition de redressement

**Méthode.** `src/detect/LineDetection` : les pixels de fort gradient forment des régions de même direction, et une région
longue, droite et dense devient un segment. Les morceaux alignés d'une même ligne se rejoignent, y compris derrière un obstacle
comme un mât. `src/detect/Straightening` lit ces segments à travers la géométrie et propose une rotation, puis les deux
perspectives si les lignes le permettent. Il refuse quand elles sont trop courtes, trop peu nombreuses ou en désaccord, et une
grande correction demande plus de preuves qu'une petite. Le détecteur est en C++ standard ; la proposition passe encore par
`Geometry`, donc par OpenCV, jusqu'à la migration de ce module.

**Ce que ces mesures prouvent et ne prouvent pas.** La vérité disponible est une rotation que nous appliquons nous-mêmes à une
photo : elle mesure la **répétabilité de la lecture**. Elle ne dit pas si la proposition est le bon niveau pour la scène. Celui-ci
n'a été jugé qu'à l'œil, par moi, sur des planches : ce n'est pas une validation de l'utilisateur.

### Scènes de synthèse

Tests automatiques `lineDetectionTests`, sur une grille photographiée à travers une géométrie connue, avec et sans bruit :

| Vérifié | Tolérance tenue |
| --- | --- |
| Rotation connue, de -8° à 10° | 0,1° |
| Perspective verticale connue, de -40 à 50 | 3 pas |
| Les deux perspectives ensemble | 4 pas |
| Image droite | Aucune correction |
| Bruit seul, cercle, arc lent, éventail de lignes, image plate | Aucune ligne longue ou refus |

### Photos réelles

Preuves : [base](../raw/line-straightening-base-v001-20261105.json),
[lac de Garde](../raw/line-straightening-italie-v001-20261105.json) et
[photos mixtes](../raw/line-straightening-mixtes-v001-20261105.json), révision `a518568`. Les deux derniers corpus sont des JPEG
de l'utilisateur, lus sur des copies privées, un sur deux et un sur neuf : ce sont des échantillons de dossiers, sans sélection.

| Corpus | Photos | Proposent | Refus | Erreur sur rotation connue : médiane, p95, pire | Mesures | Détection |
| --- | --- | --- | --- | --- | --- | --- |
| Base (rochers, escalade, surtout) | 29 | 2 | 27 | 0,010°, 0,082°, 0,082° | 16 | 29 ms |
| Lac de Garde | 24 | 4 | 20 | **2,58°, 3,14°, 3,14°** | 4 | 31 ms |
| Mixtes (côtes, phares, divers) | 61 | 11 | 50 | 0,008°, 0,219°, 0,231° | 39 | 28 ms |

La détection tourne sur une image de 2 048 pixels de côté, sur un poste chargé par d'autres calculs : elle est largement sous
la cible de 250 ms, sans cache ni tâche de fond.

**Vu sur les planches**, pour les propositions de la base et du lac de Garde et six de celles des photos mixtes :

- **Juste :** horizons marins redressés de -3,9° et 2,2° autour d'un phare, autres horizons de mer conservés presque tels quels.
  C'est le cas où l'outil rend service.
- **Faux :** `IMG_5974`, 3,6° d'après deux fils électriques devant une montagne. Ils sont longs, droits et d'accord entre eux :
  rien, dans les lignes seules, ne les distingue d'un horizon. **Une proposition doit donc rester visible et refusable, jamais
  automatique.**
- **Faux, mais faible :** `IMG_8435_DxO`, perspective verticale de 14 en mode complet sur une vue plongeante.
- **Instable :** `IMG_5932`, un bâtiment au bord de l'eau. Sa lecture s'écarte jusqu'à 3,1° selon la rotation, d'où l'erreur du lac
  de Garde : ces quatre mesures viennent de deux photos, et ce chiffre indique une fragilité sans donner de taux général.
- **Voilier (`6V1A0007`) :** avant le réglage du vote, les vagues l'emportaient sur l'horizon et penchaient la photo de 0,8°.
  Avec le seuil actuel, il refuse, faute d'une longueur d'horizon suffisante. C'est moins utile, mais plus sûr qu'une erreur.

**Trois réglages ont été faits sur ces mêmes photos**, après des échecs vus sur les planches : le seuil de preuve (9° d'après des
troncs d'arbres), la longueur de vote (vagues) et la jonction derrière un obstacle. **Ces corpus ne sont donc plus indépendants** :
les taux ci-dessus décrivent un comportement sans prédire celui d'un nouveau corpus. Un corpus neuf reste à mesurer.

### Corpus neuf : bâtiments de Wikimedia Commons

470 photos sous licence libre, téléchargées le 5 novembre 2026 en aperçus de 1 920 pixels, **hors du dépôt** ;
[liste, licences et auteurs](../raw/line-straightening-commons-corpus-v001-20261105.json). Sont écartées 46 images trop petites, non
JPEG ou sans licence libre. **Aucun seuil n'a été retouché** : la révision mesurée est celle du panneau.

| Catégorie | Photos | Niveau refusé | Perspective proposée | Écart de lecture médian | 95e centile | Pire | Preuve |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Perspective à corriger | 169 | 77 | 45 | 0,062° | 4,38° | 17,4° | [JSON](../raw/line-straightening-commons-perspective-v001-20261105.json) |
| Contre-plongées de bâtiments | 301 | 131 | 89 | 0,046° | 2,80° | 19,4° | [JSON](../raw/line-straightening-commons-lowangle-v001-20261105.json) |

- **La perspective est enfin mesurée :** 134 propositions, contre une seule, fausse, sur les 114 photos précédentes.
- **À l'œil, sur 31 planches :** 16 tirées au hasard (graine fixe, 8 par catégorie) et 16 parmi les plus fortes, une étant commune.
  Les façades redressées paraissent justes. **Une proposition tirée au hasard paraît fausse** : `86437728`, une tour, tournée
  d'après la diagonale d'un toit au premier plan. Les petites corrections ne se jugent pas à cette taille, et je suis seul à avoir
  regardé.
- **La lecture est instable.** L'écart médian entre l'angle appliqué et l'angle relu passe de 0,01° à environ 0,05°, et le
  95e centile atteint 4,38°. Une même façade, légèrement tournée, peut donc recevoir une autre proposition. La cause n'est pas
  établie ; ces photos ont beaucoup de lignes concurrentes, ce qui reste une hypothèse.
- **12 corrections butent sur la borne du curseur,** à ±100 : la photo reste alors sous-corrigée, ou la lecture est excessive.
- **Ce corpus n'est pas fait que de bâtiments :** on y trouve des tableaux, un billet et un train. Il ne contient que des JPEG déjà
  développés, parfois retouchés, et personne n'y a annoté la bonne correction.

### Ce qui reste à vérifier

1. **Jugement de l'utilisateur** sur les propositions, dans l'application.
2. **Stabilité de la lecture** sur les façades : comprendre l'écart du corpus neuf avant tout nouveau réglage, et garder un corpus
   de contrôle, ce corpus-ci servant désormais lui aussi de référence.
3. Les **intérieurs** : ni le corpus ni les photos précédentes ne les isolent.
4. Le taux de refus : est-il acceptable à l'usage ? 97 photos sur 114 ne reçoivent aucune proposition, dont 84 faute de lignes
   assez longues. Ces corpus comptent toutefois peu de lignes droites : rochers, végétation, personnes.

## D0 : licences lues à la source

Lues le 5 novembre 2026 dans les dépôts, sans aucun téléchargement de poids :

| Candidat | Code | Poids |
| --- | --- | --- |
| [SAM 2](https://github.com/facebookresearch/sam2) | Apache-2.0 | **Apache-2.0, écrit dans le README** |
| [MobileSAM](https://github.com/ChaoningZhang/MobileSAM) | Apache-2.0 | **Non établi** : la licence ne parle pas des poids |
| [EfficientSAM](https://github.com/yformer/EfficientSAM) | Apache-2.0 | **Non établi** : la licence ne parle pas des poids |

Le corpus, l'annotation et les droits d'entraînement de ces modèles restent à lire avant D2. Ces lignes ne sont pas un avis
juridique.

## 18 novembre 2026 — D3 : moteur de segmentation au clic en C++

Répartition décidée par l'utilisateur le 18 novembre : Codex poursuit le
corpus et le futur modèle (D2, branche `patch_detection`) ; Claude prend le
moteur D3, puis D4 et B6, sur `patch_detection_engine`, créée depuis `dev`.
Le masque issu d'un modèle sera enregistré dans un actif `.ipr-data` associé
(issue [#21](https://github.com/KimntexX/IPR/issues/21)).

Preuve : [b5-d3-engine-v001-20261118T083043Z.json](../raw/b5-d3-engine-v001-20261118T083043Z.json).

**Le moteur ne dépend pas du modèle.** `ipr::neural::ObjectSegmenter`
(`src/neural/ObjectSegmenter.h`) charge deux fichiers ONNX sur l'ONNX Runtime
1.23 déjà livré pour B4 :

- un encodeur, qui analyse l'image une fois ;
- un décodeur, qui répond à chaque clic à partir de cette analyse.

Le contrat est fixé par `tests/detection/export_sam21_onnx.py` :

- l'encodeur reçoit une image 1024 × 1024 ;
- le décodeur reçoit les clics (positifs ou négatifs) et, s'il y en a un, le
  masque précédent à affiner ;
- il rend quatre candidats de 256 × 256 avec leur IoU prédite.

SAM 2.1 tiny, reçu le 15 novembre, sert de modèle provisoire. Ce n'est pas
une décision sur le modèle final : un autre réseau qui suit le même contrat le
remplace sans toucher au moteur. Les poids et les fichiers ONNX restent dans
le dossier de build, sans être commités ni livrés.

Le moteur reproduit SAM2ImagePredictor :

- **Préparation** : redimensionnement en 1024 × 1024 avec un filtre
  triangle élargi en réduction, comme torchvision avec antialiasing, puis
  normalisation ImageNet.
- **Choix du candidat** : pour un clic, la meilleure des trois alternatives.
  Pour plusieurs clics, le masque unique, sauf si sa stabilité tombe sous 0,98.
- **Masque final** : agrandissement bilinéaire des logits, seuil à zéro.
- **Coordonnées** : les clics sont normalisés sur l'image analysée.

Le cache `EmbeddingCache` garde les analyses par empreinte de source, sous
un plafond en octets. La moins récemment utilisée part en premier ; perdre
une entrée ne coûte qu'une nouvelle analyse. Une analyse occupe 16 Mio.

L'annulation pendant l'encodeur passe par une terminaison du runtime. Le fil
qui la surveille est toujours rejoint, y compris sur erreur.

**Parité de l'export ONNX avec PyTorch** : 3 images, 18 jeux de 1 à 3 clics
tirés au hasard.

| Mesure | Résultat |
| --- | ---: |
| IoU minimale des masques basse résolution | 1,0 |
| Écart maximal des logits | 1,5e-4 |
| Écart maximal de l'IoU prédite | 3e-6 |
| Écart maximal des cartes de l'encodeur | 1,6e-5 |

Un premier passage donnait de faux écarts sur plusieurs clics : l'export
remettait le modèle PyTorch de référence en mode entraînement, ce qui coupait
son choix par stabilité. Le script fixe désormais le mode d'évaluation et le
vérifie.

**Moteur C++ contre PyTorch** : test `objectSegmenterModelCase`, sur
`6V1A9910.jpg` réduite à 800 × 401, avec 4 jeux de clics (1, 1, 2 et 3 clics,
dont des clics négatifs).

| Mesure | CPU, 8 fils | DirectML (RTX 3060) |
| --- | ---: | ---: |
| Entrée 1024 × 1024, écart maximal | 0 | 0 |
| Candidat choisi | 4/4 identiques | 4/4 identiques |
| IoU des masques basse résolution et pleine taille | 1,0 | 1,0 |
| Première analyse, chargement compris | 3,2 s | 3,1 s |
| Analyse suivante | 0,72 s | 0,11 s |
| Réponse à un clic | 15 à 25 ms | 13 à 21 ms |
| Agrandissement du masque | < 1 ms | < 1 ms |
| Annulation pendant l'analyse | 67 ms | 99 ms |

Le décodeur tourne sur le CPU : le nombre de points varie à chaque clic, et
il répond bien en dessous de la cible de 250 ms. Le test `objectSegmenterContract`
couvre, sans modèle :

- la préparation de l'image ;
- la stabilité et le choix du candidat ;
- l'agrandissement du masque ;
- le cache (budget, ordre d'éviction, remplacement) ;
- les refus d'entrées invalides ;
- l'annulation avant le chargement ;
- le modèle absent.

Limites : cette campagne mesure une parité, pas la qualité de la segmentation,
qui relève du banc D2. Elle porte sur une seule photo, en sRGB d'affichage.
Le raccordement au rendu neutre d'IPR et aux coordonnées de la photo après
géométrie appartient à D4.

## 18 novembre 2026 — D4, première partie : le masque d'objet dans la recette

La branche `patch_detection_engine` intègre d'abord `patch_object_removal`.
C'est la retouche de Codex qui suit la géométrie, acceptée par l'utilisateur
le 15 novembre. B6 s'appuiera dessus, et elle touche le même format de
recette.

**Forme « objet ».** Un masque peut désormais contenir une forme `object` :
les pixels proposés par un modèle sur le canevas de création du masque. Elle
se combine comme les autres formes (ajout, soustraction, intersection,
inversion). La correction manuelle reste donc celle de B2 : un pinceau en
ajout ou en soustraction dans le même masque.

La recette ne garde pas les pixels. Elle garde :

- le nom de l'actif, c'est-à-dire l'empreinte SHA-256 de son fichier ;
- les clics qui l'ont produit, normalisés sur le canevas et marqués positifs
  ou négatifs. Ils permettront de recalculer le masque si l'actif est perdu et
  que le modèle est présent (ADR-0021).

Le format du sidecar passe à 15. Une version antérieure d'IPR refuse une
recette qui contient un objet plutôt que de l'ouvrir sans lui.

**Actifs `.ipr-data`** (`src/core/MaskAssets`, issue
[#21](https://github.com/KimntexX/IPR/issues/21)) :

- **Stockage.** Chaque masque est un PNG gris, rangé dans
  `<photo>.ipr-data/<sha256>.png` et écrit de façon atomique. Un même masque
  n'est stocké qu'une fois, et un fichier écrit ne change plus.
- **Lecture.** L'empreinte est vérifiée à chaque lecture : un actif modifié
  ou abîmé est traité comme perdu, jamais lu de travers.
- **Pas de suppression.** IPR ne supprime jamais un actif : l'historique et
  l'annulation peuvent encore y renvoyer.
- **Actif perdu.** La forme ne couvre rien, la recette reste intacte et le
  panneau reçoit `missing`. À l'ouverture, le message « Image prête » le
  signale avec le dossier concerné.
- **Rattachement.** Les pixels sont rattachés à l'ouverture et à chaque pas
  d'historique, car la recette décodée ne les porte pas. Coller des réglages
  sur une autre photo ne transfère pas ses masques, ce qui était déjà la règle.

**Rendu.** Les pixels sont rééchantillonnés en bilinéaire à la résolution du
canevas. Un bord net est donc lissé sur un pixel de l'aperçu, quelle que soit
la taille de l'actif. La clé de cache du rendu contient le nom de l'actif et
sa présence : un actif perdu puis retrouvé relance le rendu.

**Tests :**

- `localAdjustmentsTests` : couverture, bord, inversion, actif absent ou d'un
  autre type, bornes, clé de rendu ;
- `maskAssetsTests` : empreinte stable, relecture exacte, fichier modifié ou
  absent, nom invalide, chemin accentué ;
- `sidecarTests` : aller-retour de la recette, nom et clic malformés refusés ;
- `editorMasksTests` : réouverture avec les pixels, annulation, actif perdu
  signalé.

Suite complète : 82 tests sur 82 au dernier passage. `folderRefreshTests` a
échoué une fois sous charge parallèle, puis passé trois fois seul ; ce test de
surveillance de dossier n'a pas de lien avec ces changements.

**Reste pour D4 :**

- la commande de l'éditeur : analyser le rendu neutre du canevas, cliquer,
  proposer, confirmer ;
- le service de modèle dans l'application : où trouver les fichiers ONNX, le
  coût sans GPU, la préférence prévue pour le U-Net ;
- l'outil dans le panneau Masques ;
- la revue visuelle de l'utilisateur.

Décision de l'utilisateur du 18 novembre : SAM 2.1 tiny n'est pas livré.
L'application attend le modèle de Codex, qui suivra le même contrat
encodeur/décodeur. SAM ne sert qu'au développement et aux tests.
