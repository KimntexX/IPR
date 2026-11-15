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

## 15 novembre 2026 — Reprise B5 D2 et réception de SAM 2.1 tiny

Branche `patch_detection`, worktree dédié créé depuis `dev` `919186f`.
Le redressement D1 reste distinct de la segmentation au clic D2. Le travail
de Claude sur les profils/LCP et les noirs reste hors de ce chantier.

Après clarification du rôle des modèles existants, l'utilisateur autorise
explicitement le téléchargement du modèle proposé. SAM 2.1 tiny sert d'étalon
préentraîné pour mesurer qualité et coût avant de choisir notre apprentissage ;
sa réception ne constitue ni l'entraînement d'un modèle IPR, ni une décision
de l'intégrer au produit. La sélection classique par couleur et luminance
reste le témoin obligatoire. MobileSAM et EfficientSAM ne sont pas téléchargés.

### Provenance et contrôle de réception

Le [script officiel](https://github.com/facebookresearch/sam2/blob/main/checkpoints/download_ckpts.sh)
donne le fichier `sam2.1_hiera_tiny.pt`, version de poids du 29 septembre 2024.
Le [README officiel](https://github.com/facebookresearch/sam2#license) déclare
le code et les checkpoints sous Apache-2.0. Déclaration relue le 15 novembre ;
elle ne remplace pas l'étude des données d'entraînement et des conditions de
redistribution avant une livraison d'IPR.

Le fichier reçu fait **156 008 466 octets (148,78 Mio)**. Cette taille mesurée
remplace, pour cet artefact précis, l'estimation de seconde main de 78 Mo citée
dans la préparation initiale. Il est conservé seulement sous
`build-patch_detection/models/`, ignoré par Git. Aucune photo n'est envoyée.

SHA-256 local :
`7402e0d864fa82708a20fbd15bc84245c2f26dff0eb43a4b5b93452deb34be69`.
Il s'agit d'une empreinte de réception ; aucune empreinte publiée séparément
par Meta n'a été vérifiée. La lecture CPU par
`torch.load(..., weights_only=True)` réussit : 471 tenseurs, 38 962 754 éléments
stockés (pas un décompte vérifié des seuls paramètres entraînables).

Preuve canonique :
[b5-sam21-tiny-receipt-v001-20261115T205229Z.json](../raw/b5-sam21-tiny-receipt-v001-20261115T205229Z.json).
L'environnement neuronal existant est inspecté sans modification : PyTorch
2.9.1 CPU, paquet `sam2` absent dans cet environnement. Aucun essai d'inférence
n'est revendiqué et aucune conclusion de qualité ou de latence n'est tirée.

### Prochaine étape

Préparer un environnement de banc isolé et versionné, les adaptateurs d'entrée
et le témoin couleur/luminance, puis les premiers cas de segmentation au clic.
Séparer analyse de l'image et réponse aux clics, documenter résolution, domaine
couleur, mémoire et latence à huit threads. Les photos de l'utilisateur restent
locales et regroupées par séance/boîtier ; annotations et réserve indépendante
doivent précéder toute conclusion comparative. Une démonstration non annotée
ne qualifie pas D2. D3 réutilisera ONNX Runtime déjà livré avec B4, sans nouveau
moteur d'inférence ni généralisation des hypothèses Bayer du débruitage aux
entrées RGB de segmentation.

Aucune intégration dans IPR, publication, fusion vers `dev` ni création de tag
n'est effectuée à ce jalon.
