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

## 15 novembre 2026 — Banc D2 isolé et premières segmentations

Travail autonome autorisé, sur `patch_detection`. Environnement Python dédié
sous `build-patch_detection/venv`, sans modification des environnements de
Claude ou du débruitage. SAM2 officiel est épinglé à
`2b90b9f5ceec907a1c18123530e92e794ad901a4`, installé sans extension CUDA ni
extras OpenCV. Les versions utilisées sont conservées dans
`tests/segmentation-requirements.txt` et la preuve de prévol.
Le contrôle des dépendances ne signale aucune incompatibilité.

### Inventaire et distinction des données

Les dossiers autorisés Escalade, Paysage et Italie contiennent **1 815 JPEG**
lisibles pour les métadonnées, sans erreur de lecture : 371 R6 Mark III,
1 340 EOS 60D, 71 EOS R7 et 33 sans modèle identifié. Ils donnent **48 groupes
boîtier/jour EXIF** connus, conservés ensemble même entre dossiers.
Les variantes d'export ne sont pas comptées comme des scènes indépendantes.
Les premiers essais prennent les deux premiers groupes distincts de chaque
dossier, dans l'ordre des chemins. Ce choix est exploratoire, pas aléatoire ni
représentatif : trois groupes R6 III et trois 60D, aucun R7 dans ces six cas.
L'absence d'EXIF n'est pas remplacée par une date de modification inventée.

La lecture des JPEG ne qualifie pas les RAW correspondants. Une journée est
un regroupement conservateur, pas une annotation exacte des scènes ; il faudra
fusionner les séances liées et figer une réserve avant une comparaison finale.
Les images déjà inspectées ici ne sont plus réservées. Il manque toujours
les contours de référence des objets naturels : **aucun IoU naturel n'est calculé**.

### Banc et contrôles

Le [protocole B5](../protocols/protocole-detection.md) décrit les entrées et les
commandes. L'image est orientée, convertie en sRGB si elle porte un ICC, puis
réduite à 1 024 pixels de grand côté au maximum. Sans ICC, l'hypothèse sRGB est
déclarée. Trois témoins utilisent les plages de luminance, de couleur et leur
intersection, avec composantes 4-connexes reliées aux clics positifs.
Ils sont une référence de banc, pas une réécriture certifiée du moteur IPR.

SAM utilise ses poids figés en F32, PyTorch CPU, huit threads et un thread
d'interopération. Aucun apprentissage n'a lieu. L'encodage est séparé des clics ;
parmi trois masques proposés, le score prédit le plus élevé est retenu, sans
accès à une vérité terrain. Le post-traitement adaptatif et les corrections
de trous/îlots sont désactivés. Un score prédit ne constitue pas une
probabilité calibrée ; aucune abstention qualité n'est encore qualifiée.

**11 tests du banc passent**, ainsi que les **19 tests de sélection des suites**.
Les contrats contrôlés comprennent : clic invalide, clic négatif, composantes
disjointes, IoU connu, frontière, annotation incertaine, orientation EXIF,
non-écrasement, absence de modèle local, regroupement entre dossiers et génération
reproductible des cas de contrôle. Aucun code de production n'est modifié.

### Photos exploratoires et erreurs de clic conservées

Preuves : [premier passage](../raw/b5-click-natural-v001-20261115T212714Z.json),
[clics corrigés et mesures répétées](../raw/b5-click-natural-v002-20261115T213014Z.json).
Le premier passage comprend deux clics placés à côté de leur cible : eau sous
un phare, initialement nommé bateau, et roche à côté de la cascade. Une vue
avec croix sur les entrées révèle l'erreur. Le second passage corrige ces deux
coordonnées et l'identité du phare, sans modifier les paramètres du modèle
ou des témoins. **Ces corrections ne constituent pas une amélioration du réseau**
et ne doivent pas être comptées comme des succès sur une réserve indépendante.

Lecture de la planche locale par Codex, à l'échelle d'ensemble, non validée par
l'utilisateur : le chien, l'arbre et le ciel semblent mieux isolés que par le
témoin combiné. Sur le grimpeur, le masque de meilleur score prend le vêtement,
pas toute la personne. La granularité de l'objet reste ambiguë ; une future
interaction devra permettre des clics supplémentaires ou le choix d'un autre
masque. Le phare et la cascade montrent l'importance d'un clic précis, sans
apporter de vérité sur leur frontière. Aucun taux de réussite n'est inféré.

| Coût CPU du second passage | Mesure |
| --- | ---: |
| Chargement initial, imports et création du modèle inclus | 3,69 s |
| Encodage d'image, médiane / plage sur six images | 0,950 s / 0,887–1,039 s |
| Réponse au clic, médiane des médianes par image | 37,5 ms |
| Plage des médianes par image | 29,8–43,0 ms |
| Pic mémoire du processus | 1 649 Mio |

Chaque image utilise trois appels identiques du décodeur, avec l'encodage
conservé ; les masques binaires restent identiques. Les durées individuelles
figurent dans le JSON. La cible de 250 ms paraît accessible dans ce banc,
sans qualifier la latence IHM, ONNX ou DirectML. Le pic inclut décodage des JPEG
pleine taille, tenseurs et rétention de l'allocateur ; ce n'est pas la seule
mémoire du modèle. Au lancement, environ 4,67 Gio étaient disponibles ; le banc
refuse un démarrage neuronal sous 3 Gio disponibles. Le témoin en Python
n'est pas une référence de vitesse de l'implémentation C++ d'une plage.

### Contrôles synthétiques à vérité connue

[Campagne synthétique](../raw/b5-click-synthetic-v001-20261115T213113Z.json).
Les trois fixtures et leurs masques exacts proviennent de
`tests/make_segmentation_fixtures.py`, sans photo privée ni bruit aléatoire.

| Cas | IoU du témoin combiné | IoU SAM | F de frontière SAM, tolérance 2 px |
| --- | ---: | ---: | ---: |
| Deux disques disjoints de même couleur, un seul ciblé | 1,000 | 0,999 | 1,000 |
| Rectangle peu contrasté | 0,203 | 0,995 | 1,000 |
| Croix fine | 1,000 | 0,968 | 1,000 |

La sélection classique est meilleure sur deux de ces contrôles simples ;
le modèle distingue mieux le rectangle dont la couleur passe dans la plage
du fond. La frontière tolérante peut rester parfaite malgré une différence
de surface : lire l'IoU en même temps. Trois formes artificielles ne qualifient
pas une segmentation naturelle et ne justifient pas de choisir un modèle.

### État courant et prochaine porte

[Prévol, versions et inventaire groupé](../raw/b5-d2-preflight-v001-20261115T213314Z.json).
Le banc fonctionne et les premiers coûts CPU sont compatibles avec une
interaction au clic après mise en cache de l'encodage. **D2 reste non qualifié** :
annotations d'objets naturels, réserve indépendante, séquences de clics et
seuil d'abstention doivent encore être fixés. Aucun réglage du modèle n'a été
ajusté sur ces photos, mais elles appartiennent désormais à l'exploration.

Les planches privées restent dans `build-patch_detection/`. La prochaine étape
utile est de préparer l'annotation et les corrections interactives, puis de
mesurer les frontières sur les objets réellement voulus. L'apprentissage IPR
reste une cible distincte : le nombre d'objets prévu pour comparer les étalons
ne démontre pas la suffisance des données pour entraîner depuis zéro.
D3 devra réutiliser ONNX Runtime de B4, sans nouveau moteur livré ; aucune
intégration C++, aucun entraînement, push, fusion vers `dev` ou tag n'est lancé.

## 15 novembre 2026 — Annotateur manuel prêt pour la prise en main

L'étape suivante prépare les vérités de référence sans afficher de prédictions.
`tests/segmentation_annotation.py` sert une petite interface locale sur
`127.0.0.1`, avec jeton d'accès, sans modèle ni requête sortante. Le
[guide de prise en main](../tools/annotateur-segmentation.md) décrit le lanceur,
les gestes, les raccourcis et le dossier persistant.

Le catalogue propose **95 photos** : 75 de développement issues de 38 groupes
boîtier/jour, et 20 de réserve issues de 10 groupes. La sélection utilise la
première et la dernière prise de chaque groupe après déduplication des dates
EXIF identiques ; deux entrées de panoramas de 95,7 Mpx sont écartées du choix
pour borner la mémoire. Le partage par hachage est déterministe ; les groupes
déjà examinés dans le pilote restent obligatoirement en développement.
Ce partage reste à relire humainement : jour et séance ne sont pas synonymes.
Les pixels des nouvelles séances réservées ne sont pas examinés par Codex.

L'opérateur nomme l'objet, remplit un contour ou peint son masque, marque
éventuellement les pixels incertains, puis place les clics positifs/négatifs.
La photo est orientée et convertie comme dans le banc, puis transportée
localement en PNG sans perte. Le masque est rasterisé à la définition orientée
originale, avec les seules valeurs 0/128/255, dans une limite de 40 Mpx.
Les gestes sont conservés pour reprendre le travail ; l'aperçu du bord du
pinceau peut différer d'un pixel du raster Pillow enregistré.

Chaque sauvegarde ajoute une révision numérotée et un masque, sans toucher
l'original ni les révisions précédentes. La dernière révision peut être un
brouillon : elle n'est alors pas exportée comme objet terminé. Le dossier
`tests/image/annotations/b5` du dépôt principal conserve aussi une copie du
catalogue, hors du cache de build ; il doit être sauvegardé comme des données
manuelles. L'export vérifie les empreintes et produit un nouveau manifeste
consommable par le banc. Une source modifiée ou des clics incompatibles avec
une référence complète sont refusés. La case « vérifié » est une déclaration
de l'opérateur, pas une relecture indépendante.

### Contrôles exécutés

Preuve canonique :
[b5-annotation-tool-v002-20261115T220731Z.json](../raw/b5-annotation-tool-v002-20261115T220731Z.json) (version finale ; le prévol v001 reste historique)..

- **12 tests d'annotation**, **13 tests du banc** et **19 tests de sélection**
  réussis. Les tests d'annotation sont rejoués avec les avertissements de
  ressources traités comme erreurs.
- Dans Edge hors écran : contour, clic positif, fin, sauvegarde, reprise,
  export et lecture par les témoins du banc, annulation et retour en brouillon.
  Le navigateur est fermé et le thread serveur rejoint à la fin du test.
- Accès sans jeton ou origine externe refusés ; chemins arbitraires non servis,
  sources hors racine autorisée refusées par le constructeur du catalogue.
- Une photo du pilote de **4 640 × 6 960 pixels** s'ouvre dans l'interface,
  avec canevas à cette taille et sans erreur JavaScript : environ 2,87 s dans
  cet essai unique. La conversion/émission PNG côté Python prend environ 2,09 s,
  pour un pic processus de **597 Mio** ; la mémoire totale du navigateur n'est
  pas mesurée. Aucun masque naturel n'est créé par ce contrôle.
- Le lanceur réutilise son serveur existant au lieu d'en démarrer un autre
  quand catalogue et sortie correspondent.

Le banc refuse désormais les séances `reserve` par défaut ; leur ouverture
nécessite `--allow-reserve` pour une évaluation finale convenue. La cohérence
des clics et des étiquettes est contrôlée sur la référence originale avant
réduction, pour ne pas masquer une erreur d'annotation par le rééchantillonnage.

### État courant

L'outil est prêt pour annoter d'abord **cinq objets de développement**, afin de
vérifier la prise en main et la définition des cibles, puis constituer le lot
d'environ cent objets. Aucune annotation humaine complète n'est encore reçue.
D2 reste non qualifié ; ni entraînement ni D3 ne sont lancés. Le travail est
consigné localement, sans publication, fusion vers `dev` ou tag. L'utilisateur
demande ensuite la mise en veille du PC à la fin du travail.

## 16 novembre 2026 — Sept premières références manuelles reçues

L'utilisateur indique que ses manifestes sont prêts. Sept exports successifs
sont présents ; **seul le plus récent est mesuré**, sans compter plusieurs fois
les objets des exports précédents :
`manifest-development-v001-20261116T105457429500Z.json`.
Il contient sept objets terminés de six groupes de prise, tous du Canon EOS 60D.
Deux objets appartiennent au même groupe du 31 mai ; ils ne sont pas des
observations indépendantes pour une généralisation par séance. Aucune réserve
n'est ouverte.

L'audit retrouve les dernières révisions complètes, les bonnes dimensions
orientées et les empreintes inchangées des sept sources et des sept masques.
Les clics positifs sont dans les régions annotées et les labels sont valides.
Aucun pixel incertain n'est déclaré. Les références sont exploitables pour
ce premier comparatif ; cela ne constitue pas une relecture indépendante des
contours. Les originaux, annotations et anciens manifestes restent intacts.

Preuves : [audit de réception](../raw/b5-human-annotation-audit-v001-20261116T105827Z.json)
et [comparaison complète](../raw/b5-human-annotations-v001-20261116T105608Z.json).
Une copie locale figée du manifeste alimente le banc ; les paramètres et poids
du candidat restent ceux du premier jalon. La politique demeure le masque au
meilleur score prédit, sans choix guidé par la référence.

### Recouvrement avec les masques manuels

IoU à la résolution d'analyse (grand côté au plus 1 024 pixels). L'IoU est le
rapport intersection/union des surfaces, pas un taux de bonnes classifications
général du modèle.

| Cible et source | Luminance | Couleur | Combiné | SAM 2.1 tiny |
| --- | ---: | ---: | ---: | ---: |
| Personne entière, IMG_3875 | 0,046 | 0,129 | 0,046 | 0,333 |
| Prise, IMG_4330 | 0,480 | 0,016 | 0,480 | 0,950 |
| « arrière plan », IMG_5804 | 0,980 | 0,411 | 0,975 | 0,969 |
| Ciel, IMG_5870 | 0,925 | 0,620 | 0,613 | 0,974 |
| Eau, IMG_5932 | 0,056 | 0,523 | 0,052 | 0,984 |
| Arbre, IMG_5882 | 0,068 | 0,040 | 0,073 | 0,811 |
| Prise, IMG_6258-Enhanced-NR | 0,417 | 0,040 | 0,417 | 0,962 |

La médiane descriptive est 0,962 pour SAM contre 0,417 pour le témoin combiné
fixé à l'avance. Les sept objets ne permettent pas d'estimer une performance
sur de nouvelles scènes ou un autre boîtier. Le témoin de luminance fait mieux
que SAM sur le fond clair d'IMG_5804 : le réseau n'est pas supérieur partout.

La frontière ne raconte pas exactement la même chose : F médian de 0,549 pour
SAM à deux pixels de tolérance. Sur le ciel IMG_5870, SAM gagne en surface
(0,974 contre 0,925 pour la luminance), mais son F de bord est légèrement plus
faible (0,405 contre 0,441). Les masques polygonaux, sans pixels incertains,
peuvent être plus grossiers que la frontière photographique. Conserver ces
scores et relire les contours avant d'en faire une qualification fine.

### Lecture de la planche et coût

La planche privée `build-patch_detection/human-comparison-v001.jpg` juxtapose
photo, référence et sélection SAM, avec les clics. Lecture par Codex :

- Les prises, l'eau et le ciel se recouvrent bien à l'échelle d'ensemble.
- Le masque de personne comprend le corps entier ; SAM retient principalement
  le vêtement sous le clic. L'échec de granularité est donc réel par rapport
  à la cible manuelle, sans erreur de rangement ni de coordonnées détectée.
- L'arbre est isolé, mais les bords fins et les espaces entre branches demandent
  une comparaison plus précise et une référence relue.

SAM analyse l'image en 0,960 s en médiane ; réponse au clic médiane 28,4 ms
(médianes par objet de 25,5 à 29,4 ms, trois appels à encodage conservé).
Pic processus : 1 470 Mio. Ces coûts CPU à huit threads restent ceux du banc,
pas d'une intégration IHM/ONNX. Aucun nouveau poids ni paramètre n'est appris.

### Conclusion actuelle

Les sauvegardes et manifestes de l'utilisateur fonctionnent pour ces sept
objets. Le résultat confirme l'intérêt d'une proposition neuronale combinée
à la correction manuelle, et le besoin de préciser objet entier ou sous-partie
par l'interaction. Il ne clôt pas D2 : corpus limité au développement d'un
seul boîtier, frontières à relire et réserve intacte. La prochaine épreuve
utile porte sur les clics supplémentaires ou le choix entre propositions,
avant toute décision d'entraînement ou d'intégration. Aucun changement de
production, publication, fusion vers `dev` ni tag n'est effectué.

## 16 novembre 2026 — Clics supplémentaires et choix entre propositions

L'utilisateur autorise la prochaine étude. Question : l'échec « personne entière
contre vêtement » vient-il d'un manque de capacité du réseau, d'une ambiguïté du
clic ou de la sélection automatique parmi ses propositions ?

### Plan et séparation des diagnostics

[Plan figé avant inférence](../raw/b5-click-refinement-plan-v001-20261116T110743Z.json).
Les sept objets de développement restent les mêmes. Sur la personne seulement,
trois clics sont ajoutés dans cet ordre : positif sur le visage (0,79 ; 0,40),
positif sur le pantalon (0,81 ; 0,91), négatif sur la personne voisine (0,63 ; 0,65).
Ils sont placés visuellement sur la photo avant les nouvelles prédictions,
puis leur cohérence avec les labels manuels est vérifiée. Cela reste une étude
exploratoire non aveugle, sans réserve ni nouveau seuil choisi sur les résultats.
Les six autres objets gardent leurs clics d'origine comme contrôles.

Deux modes sont comparés : meilleur score prédit parmi trois propositions,
et sortie à masque unique. Pour chaque ensemble de propositions, l'IoU du
meilleur candidat **d'après la référence** est conservé séparément comme
borne diagnostique. Ce choix « oracle » n'est jamais présenté comme une
politique automatique utilisable. Aucun clic n'est généré depuis une carte
d'erreur et aucun masque précédent n'est réinjecté.

L'image est encodée une seule fois, puis ce cache est réutilisé pour tous ses
préfixes et les deux modes. Chaque prédiction est répétée trois fois ; les
masques restent identiques. Les poids, résolutions, domaines et huit threads
CPU sont inchangés. La première tentative s'arrête au rendu de la planche,
avant écriture du JSON : l'API officielle fournit des masques binaires sous
forme de flottants 0/1, à convertir en booléens pour indexer les pixels. Ce
problème du nouveau banc est corrigé et testé, sans changer les prédictions.

### Personne entière

[Résultats complets](../raw/b5-click-refinement-v001-20261116T110831Z.json).
L'état à un clic, en mode trois propositions, reproduit exactement l'IoU des
sept objets du passage précédent (écart maximal zéro).

| Clics de la personne | IoU, meilleur score parmi trois | F de frontière | IoU, sortie unique |
| --- | ---: | ---: | ---: |
| 1 : vêtement d'origine | 0,3335 | 0,1218 | 0,3436 |
| 2 : visage ajouté | 0,9601 | 0,5787 | 0,9557 |
| 3 : pantalon ajouté | 0,9586 | 0,5645 | 0,9601 |
| 4 : voisin exclu | 0,9614 | 0,5788 | 0,9623 |

Le visage suffit à lever l'essentiel de l'ambiguïté dans ce cas. Les clics
suivants n'améliorent pas monotoniquement la surface, et ne justifient pas de
forcer quatre clics. Les scores de frontière restent sensibles aux détails
fins et au tracé manuel ; l'IoU seul ne qualifie pas les cheveux.

Dès le premier clic, une autre proposition obtient **0,9606 d'IoU** contre la
référence de personne entière. Son score prédit est pourtant 0,331, contre
0,944 pour le vêtement choisi automatiquement. Le réseau produit donc déjà
la bonne échelle d'objet dans cet exemple ; le classement ne reflète pas
l'intention « corps entier ». Cela ne suffit pas à déclarer les scores mal
calibrés sur tous les objets, mais interdit de les assimiler à une certitude
sur l'intention de l'utilisateur.

La planche privée `build-patch_detection/refinement-person-v001.jpg` montre
référence, proposition choisie au premier clic, autre proposition et résultat
à deux clics. L'autre proposition illustrée est identifiée à l'aide de la
référence : c'est le diagnostic oracle, pas un succès de sélection automatique.

### Contrôles et comparaison équitable aux plages

Le masque unique n'est pas une solution générale : sur l'arbre, l'IoU tombe
de **0,8105 à 0,4984**. Il est aussi légèrement inférieur sur les cinq autres
contrôles. On ne remplace donc pas la politique courante par ce mode sur la
base de la personne.

Les témoins fixes sont rejoués sur les mêmes préfixes visuels de la personne,
sans ajuster leurs paramètres :
[plan du complément](../raw/b5-click-refinement-witness-plan-v001-20261116T111056Z.json),
[résultats](../raw/b5-click-refinement-witness-v001-20261116T111056Z.json).

| Clics | IoU luminance | IoU couleur | IoU combiné |
| --- | ---: | ---: | ---: |
| 1 | 0,0464 | 0,1292 | 0,0461 |
| 2 | 0,0564 | 0,1633 | 0,0550 |
| 3 | 0,1449 | 0,1329 | 0,1303 |
| 4 | 0,0564 | 0,5180 | 0,0550 |

Les plages peuvent progresser avec les clics, mais restent nettement sous le
recouvrement neuronal pour cette personne. Des tons communs entre personne,
voisin et fond expliquent qualitativement cette difficulté ; aucune conclusion
sur tous les portraits n'est tirée.

### Coût, tests et direction

Les vingt états modèle (dix ensembles de clics, deux modes) demandent entre
27,2 et 40,4 ms par prédiction médiane ; pour les états à plusieurs clics,
médiane de 29,3 ms. Pic processus : 1 469 Mio. L'encodage n'est pas refait à
chaque clic. Ces mesures ne comprennent pas une IHM de production.
Quatre tests protègent le classement par score, la séparation de l'oracle,
les sorties binaires flottantes officielles et le refus d'entrées invalides.

La direction utile est de **montrer plusieurs propositions et permettre les
clics positifs/négatifs**, tout en laissant le choix final à l'utilisateur.
Le prototype interactif de revue devra rester séparé de l'annotateur manuel,
pour ne pas contaminer les références avec les sorties du candidat évalué.
La qualité D2 reste ouverte : sept objets, un boîtier, aucune nouvelle réserve,
annotations non relues indépendamment. Aucun entraînement ni moteur C++ n'est
intégré et aucune politique universelle de confiance n'est validée ici.

## 16 novembre 2026 — Prototype interactif prêt

À la demande de l'utilisateur, un prototype local de revue est préparé, distinct
de l'annotateur manuel. Le [guide](../tools/prototype-selection-segmentation.md)
décrit son lanceur `build-patch_detection/Start-B5-Selection.cmd`. Il utilise
les sept objets de développement déjà reçus ; les références et photos ne
sont jamais modifiées et la réserve est refusée à l'ouverture du service.

Un clic positif produit trois propositions. L'utilisateur choisit celle qui
correspond à son intention, puis ajoute des positifs ou des exclusions
(bouton ou Maj+clic). Annuler et recommencer restent disponibles. Les scores
sont explicitement nommés « internes », sans être présentés comme une fiabilité.
La référence est cachée au départ et consultable seulement après une première
prédiction ; elle sert alors à la comparaison, jamais au classement des candidats.

Le modèle est chargé au premier choix de photo. L'encodage de cette image est
gardé pour les clics ; le cache est borné à une entrée. Les sessions, résultats
et révisions de requêtes empêchent une réponse ancienne de redevenir courante.
Une préparation échouée invalide le cache ; une remise à zéro invalide le
résultat précédent. L'inférence CPU déjà engagée n'est pas interrompue au milieu
d'un noyau : le prototype ignore les réponses obsolètes, sans revendiquer une
annulation fine de production. Aucun masque précédent n'est réinjecté.

Les essais enregistrés vont dans `tests/image/segmentation-reviews/b5`, hors
des références manuelles. Chaque dossier conserve un masque à la taille
d'analyse et un JSON (clics, proposition choisie, scores, temps, empreintes,
versions et consultation éventuelle de la référence). Le marquage « prédiction
de revue, pas vérité manuelle » évite de mélanger ces sorties à l'apprentissage.
Consulter la référence reste consigné même après de nouveaux clics.

### Contrôles et limites

Preuve canonique :
[b5-interactive-selection-v001-20261116T130141Z.json](../raw/b5-interactive-selection-v001-20261116T130141Z.json).

- **10 tests du service de revue**, **13 tests de l'annotateur/transport partagé**,
  **13 tests du banc** et **4 tests de raffinement** passent, ainsi que les
  **19 tests de sélection des suites**.
- Edge hors écran exécute le parcours avec un double de test, puis avec
  **le vrai SAM 2.1 tiny CPU** : chargement, trois propositions, choix manuel,
  ajout positif et négatif, comparaison, enregistrement, annulation et remise
  à zéro. Les empreintes des références restent identiques ; aucune erreur
  JavaScript n'est remontée. Le parcours de l'annotateur est rejoué pour protéger
  l'extraction du transport HTTP commun. Navigateurs et threads de test sont fermés.
- Sur la personne du pilote, l'appel du modèle du dernier essai enregistré
  prend **32,9 ms** ; le pic Python est d'environ **1 074 Mio**. Ce n'est ni
  une campagne de latence IHM ni la mémoire cumulée du navigateur et du serveur.
  Les tests de navigateur utilisent des sorties temporaires, sans enregistrer
  de prédiction dans les références de l'utilisateur.

Le transport loopback et le lanceur sont partagés pour ne pas maintenir deux
implémentations de jeton, d'origine et de journalisation. Le lanceur courant
est `tests/start_segmentation_bench.ps1`, en mode annotation ou review ; le
précédent fichier spécifique est remplacé. Le lanceur d'annotation déjà fourni
reste disponible et pointe vers ce script courant. Les processus de serveur
sont séparés, et le prototype n'a pas besoin de lancer IPR.

La prise en main utilisateur reste à faire. Le prototype est limité à l'analyse
RGB 1 024 pixels et à Windows/Edge pour ces contrôles ; géométrie IPR, exécution
ONNX/DirectML, persistance de masque dans une recette et autres OS restent les
jalons suivants. Aucun entraînement, changement de calcul photographique IPR,
push, fusion vers `dev` ni tag n'est effectué.

## 16 novembre 2026 — Analyse des 17 sélections de l'utilisateur

Preuve canonique :
[b5-user-render-review-v001-20261116T132749Z.json](../raw/b5-user-render-review-v001-20261116T132749Z.json).
Les 17 essais sauvegardés sur six photos sont relus sans nouvelle inférence,
sans modification des sources, des masques manuels ou des prédictions.
L'analyseur `tests/analyse_segmentation_reviews.py` vérifie les empreintes des
photos, du manifeste et de chaque prédiction, les dimensions et les labels
binaires. Les mesures sont faites à la définition d'analyse, au maximum
1 024 pixels de côté ; les références sont ramenées par voisin le plus proche.
Les planches privées sont dans `build-patch_detection/user-review-boards/`.

### Séparer changement d'objet et échec de sélection

Le prototype conserve le nom de l'objet du catalogue même si l'utilisateur
clique sur un autre sujet. Sur **13 essais**, les clics ne correspondent plus
à la référence initiale : autres personnes, autres prises, toits, cascade,
tour et bâtiment. La relecture des planches confirme ces changements apparents
d'intention. Leur IoU contre l'ancien objet est nul, mais **ce n'est pas une
mesure d'échec de la sélection demandée**. Aucun masque de référence n'existe
pour noter ces nouveaux sujets et l'intention n'est pas enregistrée séparément.

Les quatre autres essais ont chacun un clic positif dans l'objet initial.
Les superpositions confirment qu'ils sélectionnent cet objet :

| Photo | Objet initial | IoU | F de contour, tolérance 2 px |
| --- | --- | ---: | ---: |
| IMG_4330 | Prise d'escalade | 0,9491 | 0,9406 |
| IMG_5870 | Ciel | 0,9784 | 0,4221 |
| IMG_5932 | Eau | 0,9879 | 0,8776 |
| IMG_6258-Enhanced-NR | Grande prise gauche | 0,9631 | 0,9851 |

Le ciel illustre la différence entre surface et contour : la surface est très
proche, tandis que la ligne d'horizon et les sommets diffèrent de l'annotation.
La référence manuelle doit elle aussi être relue sur ces limites ; le F de
contour bas ne prouve pas à lui seul que le modèle suit moins bien la photo.
Aucune moyenne générale sur les 17 essais n'est produite et ces quatre objets
déjà étudiés ne constituent pas une validation indépendante.

### Lecture visuelle des autres sujets

- **Personnes (IMG_3875, deux essais)** : les personnes centrale et gauche
  sont sélectionnées en grande partie, au lieu de la personne droite du
  masque initial. Le modèle sait donc changer de sujet ; cheveux, contacts
  entre personnes et extrémités restent à annoter avant de chiffrer la précision.
- **Prises (IMG_6258, six essais)** : les clics isolent plusieurs prises de
  couleurs et formes différentes. La lecture des planches est favorable pour
  ces objets contrastés ; seule la grande prise gauche a une vérité manuelle.
- **Toits et cascade (IMG_5882, quatre essais)** : les deux premiers masques
  isolent de petits toits ; le troisième suit une bande étroite de cascade.
  Au dernier état, avec quatre positifs et deux négatifs, la sélection s'étend
  à une grande partie de la falaise. Ce cas expose une ambiguïté de frontière :
  davantage de clics ne garantit pas un meilleur contour. L'intention exacte
  du dernier état et un masque de cascade manquent pour un verdict numérique.
- **Tour et bâtiment (IMG_5932)** : après 14 puis 7 clics positifs, les masques
  couvrent respectivement la tour et le bâtiment bas. Ce nombre de clics
  indique une sélection difficile à guider, sans prouver que tous les clics
  étaient nécessaires. Les contours fins et les éventuels débordements ne
  peuvent pas être notés contre la référence de l'eau.

### Interaction, coût et suite

Dans trois essais sur 17, l'utilisateur a retenu une proposition différente
de celle suggérée par le score interne : ciel, eau et bâtiment bas. Cela
confirme l'intérêt pratique du choix entre propositions ; **cela ne mesure
pas le gain du choix**, car seul le masque retenu est enregistré. Les cinq
essais ayant consulté la référence sont identifiés dans le JSON. Les essais
successifs sont corrélés et ne valent pas 17 objets indépendants.

L'appel de prédiction enregistré prend une médiane de **35,4 ms**, entre
**29,3 et 48,1 ms**, sur CPU à huit threads. L'encodage de la photo, le premier
chargement, le transport et le dessin navigateur sont exclus de ces temps.
Quatre tests de l'analyseur vérifient l'accord exact, le changement de sujet,
le refus de fichiers modifiés et la conservation des données d'entrée.

Le prototype est utilisable pour explorer les objets simples. Les cas ambigus
restent ouverts : il faut enregistrer une intention par essai ou l'associer à
un nouvel objet annoté, puis comparer des aides de sélection sur les mêmes
cibles (par exemple un cadre englobant pour la cascade et les bâtiments).
L'ajout de clics seul ne doit pas être présenté comme une garantie de progrès.
Aucun entraînement n'est justifié par ces 17 sauvegardes seules. La qualification
D2, les autres boîtiers, la réserve et le raccordement ONNX/IPR restent à faire.

## 16 novembre 2026 — Préparer le corpus du futur modèle

À la demande de l'utilisateur, le prototype évolue vers la constitution d'un
corpus : délimiter d'abord une zone ciblée, puis associer les zones à des
catégories d'objets inertes ou vivants. Les futurs parcours IHM sont sélection
interactive et préfiltres ciel / arrière-plan / humains / animaux. Le texte
est reporté après la version stable. Le
[guide pas à pas](../tools/constituer-corpus-segmentation.md) décrit les gestes,
les données attendues et les estimations de prises ; la décision est tracée
dans l'[architecture](../../architecture/detection-objets.md#8-corpus-du-futur-modèle--décision-du-16-novembre-2026).

### Fonctionnement livré dans le prototype

Le module `tests/segmentation_training_corpus.py` est distinct de l'inventaire
existant `tests/segmentation_corpus.py`, qui est conservé sans modification.
L'annotateur partage son dessin pleine définition et son transport loopback
avec le nouveau mode corpus ; il conserve son parcours de comparatif manuel.
Le nouveau lanceur est `build-patch_detection/Start-B5-Corpus.cmd`.

Chaque objet reçoit une intention précise, une catégorie éventuelle, une
étendue, une difficulté et un état brouillon / corrigé / relu. Les brouillons
et corrigés non relus restent exclus de l'export. Les références sont relues
par une personne nommée, sans prétendre à une relecture indépendante. Pinceaux
d'ajout, retrait, incertitude, contours, zoom, annulation et raccourcis permettent
de terminer le masque à la définition de la source orientée.

Les essais SAM peuvent être importés comme points de départ. La copie de
provenance conserve masque initial, JSON et empreintes dans le corpus ; les
originaux ne sont pas changés. Les propositions réduites sont agrandies sans
être déclarées précises à pleine définition. Un bouton relit les essais
nouvellement enregistrés sans redémarrer le service. Le choix de l'intention
reste humain, y compris si le catalogue de proposition porte un ancien intitulé.

L'inventaire par photo permet de confirmer qu'une catégorie est exhaustive,
ou absente après inspection. Il est invalidé par toute révision d'objet. Une
case non cochée ne signifie pas absence. Les photos négatives vérifiées sont
exportables sans faux masque vide. Les sujets principaux sont enregistrés
pour définir un arrière-plan relatif ; aucun masque de fond n'est encore
matérialisé et le sujet principal n'est pas automatiquement reconnu.

Le cadre de guidage et le raffinement de la proposition choisie sont aussi
ajoutés à l'assistant de sélection. Le raffinement réinjecte ses sorties
intermédiaires, avec traçabilité du résultat parent et de son indice. Annuler
un clic ou changer de cadre repart des indications courantes. Leur bon
fonctionnement est testé, sans nouvelle affirmation de qualité sur nos bâtiments,
personnes ou cascade. Le réencodage local reste une piste à comparer.

### Corpus initial et import sans perte du travail manuel

Preuve canonique :
[b5-corpus-preparation-v001-20261116T143149Z.json](../raw/b5-corpus-preparation-v001-20261116T143149Z.json).

Le catalogue initial propose **95 photos / 48 groupes** : 55 photos
d'apprentissage (28 groupes), 20 de validation (10), 20 de test final (10).
Il contient 69 photos du 60D, 24 du R6 Mark III et 2 du R7. Les groupes déjà
exposés restent en apprentissage et l'ancienne réserve devient le test. Le
contrôle des 95 empreintes ne trouve **aucune copie identique entre ensembles**.
Cela ne détecte pas les recadrages, les rendus différents ou les séances liées :
l'audit humain des groupes et quasi-doublons reste requis avant entraînement.

L'assistant du corpus propose seulement les 75 photos d'apprentissage et de
validation, via `Start-B5-Corpus-Assistant.cmd`. Le test final est absent de
ce catalogue et refuse les imports de proposition dans l'outil de corpus.
Le modèle reste paresseux, CPU huit threads, sans nouveau téléchargement.

Les **sept anciennes références manuelles** sont copiées comme brouillons,
avec identité de l'objet et provenance. Le rejeu de leurs gestes reproduit
exactement leurs pixels ; les empreintes des références originales sont
vérifiées après l'import. Catégorie et étendue restent à compléter, puis à
relire : aucune ancienne référence n'est certifiée automatiquement pour
l'apprentissage. Un second import laisse les objets déjà présents intacts.

L'estimation de préparation est **120 photos distinctes et au moins 240 masques
relus**, idéalement 300 à 360, avec un premier lot de prise en main limité à
12–20 photos / 25–40 masques. Ce ne sont pas des seuils scientifiques de
suffisance pour un apprentissage depuis zéro. L'effort sera réévalué après
contrôle de diversité et courbes d'apprentissage ; les 95 propositions ne sont
pas encore 95 images qualifiées.

### Contrôles et limites

- **83 tests Python ciblés passent** : corpus (17), annotation (13), revue (13),
  banc de segmentation (13), raffinement (4), analyse des essais (4), sélection
  des suites (19). Ils protègent les exclusions, l'affectation, la provenance,
  les références corrompues, les inventaires périmés et l'import sans écrasement.
- Edge vérifie le parcours corpus : proposition, intention, clic, état corrigé
  exclu, relecture, sauvegarde, rechargement, inventaire, export et couverture.
  Une photo négative s'exporte sans créer d'objet vide. Source et proposition
  sont inchangées et aucune erreur JavaScript n'est remontée.
- Le parcours Edge de l'annotateur manuel est rejoué avec succès.
- Le vrai SAM 2.1 tiny passe le parcours de sélection, y compris cadre,
  suppression de cadre et raffinement : dernier appel enregistré 34,1 ms,
  pic processus Python 1 126 621 184 octets, références manuelles inchangées.
  Ce n'est pas une distribution de latence ni une mesure de gain de qualité.

Le corpus est **préparé, non qualifié pour l'apprentissage**. Il manque les
masques et inventaires relus en quantité, l'audit de groupes et la qualification
du futur chargeur (incertitudes, transformations et classes partielles).
L'export ne fabrique pas de carte sémantique complète. Aucun entraînement,
préfiltre en production, intégration ONNX/IPR, publication ou tag n'est effectué.
Les données utilisateur restent hors Git et nécessitent une sauvegarde avec
leurs sources. La prochaine action utilisateur est le petit lot décrit dans
le guide, en commençant par les brouillons manuels déjà repris.

## 17 novembre 2026 — Préannotations autonomes des séries demandées

Preuve canonique :
[b5-requested-preannotations-v001-20261117T143233Z.json](../raw/b5-requested-preannotations-v001-20261117T143233Z.json).

### Périmètre et sources

Les deux plages contiennent **495 RAW canoniques** : 159 de 6V1A9425 à
6V1A9616 et 336 de 6V1A0278 à 6V1A0643. La variante 0390-2 est conservée
comme apparentée. Le repérage lit les métadonnées Canon et produit 42 planches
privées à partir des JPEG embarqués, sans erreur d'extraction. Ces aperçus ne
sont ni les entrées du modèle, ni des sources d'apprentissage.

Un lot de calage diversifié de **24 RAW** est rendu en PNG sRGB neutre pleine
définition par IPR, avec empreintes des RAW, des PNG et de l'exécutable, et
déclaration des réglages. Camera Neutral, calibration active, optiques et
retouches désactivées. Les RAW et sidecars restent inchangés. Les 24 empreintes
RAW/PNG et les sept références manuelles antérieures sont revérifiées.

Le catalogue v003 contient **119 rendus / 118 prises identifiées** :
64 fichiers d'apprentissage, 35 de validation, 20 de test final. Le JPEG et le
PNG de 0278 sont liés à la même prise de validation. Les affectations initiales
restent intactes ; les deux séances demandées ne deviennent pas des centaines
de scènes indépendantes. L'assistant propose 98 rendus, sans test final ni
rendu alternatif. L'audit humain des groupes reste nécessaire.

### Résultats préparés et corrections

**275 instances IA** sont conservées sur les 24 photos : 186 prises ou volumes,
30 personnes, 4 chiens, 10 murs avec prises, 5 tapis, 6 ciels, 4 mers, 12 régions
de roche, 1 touffe fleurie, 14 arrière-plans relatifs et 3 exclusions auxiliaires
d'équipement. Chaque personne correspond à sa partie visible, vêtements,
cheveux et chaussures portées inclus, sans reconstitution des parties cachées.
Les murs comprennent volontairement leurs prises mais excluent les personnes.
Aucun sol dur caché sous le tapis ni arbre non identifiable n'est inventé.

Les classes et guidages sont proposés par lecture visuelle de Codex ; SAM 2.1
tiny fournit les contours guidés, en CPU huit threads, sans détecteur sémantique
ajouté ni nouveaux poids. Certaines grandes régions utilisent un tracé explicite
ou un complément. Les masques ont la taille de la source, mais la proposition
initiale est calculée à 1 024 pixels au plus : les contours agrandis ne constituent
pas une annotation native précise.

Les refus de points incompatibles ou d'exclusions manquantes sont conservés.
Trois scènes du premier lot et quatre du second sont reprises avec des points
intérieurs relus sur l'image individuelle ; les masques dépendants sont ensuite
recalculés. Le contrôle visuel repère aussi deux propositions qui satisfaisaient
les points sans être correctes : 0360 sélectionnait du fond autour de la femme ;
0469 débordait sur le rocher tenu par la grimpeuse. Des révisions explicites
corrigent ces cas sans effacer leurs anciennes versions ni créer deux instances
du même objet. La sélection par score et contraintes de points n'est donc pas
une preuve d'identité ou de précision du contour.

Les personnes et chiens sont examinés sur des planches de superposition ; des
régions de tapis, murs, volumes, mer et roche sont aussi inspectées. Cela ne vaut
pas relecture exhaustive des 186 prises. Cheveux, doigts, petits objets, trous
dans les silhouettes et frontières occultées restent à contrôler. L'attribution
des bras hors cadre de 0469/0643, du fragment de 0298, des équipements portés et
de la touffe fleurie de 0290 est explicitement provisoire. La grimpeuse de 0469
garde notamment des bords et trous fins à corriger au zoom.

### Outils et contrôles

L'état `preannotated_ai` ne coche ni achèvement ni vérification humaine et
n'inscrit aucun relecteur ; il est exclu de l'export de références. Le compteur
sépare fichiers, prises, masques relus et propositions IA. Une famille de rendus
ne peut traverser les ensembles ; une rafale de noms différents à la même seconde
ne se réduit pas artificiellement à une prise unique.

- **74 tests Python de segmentation** réussissent, ainsi que 17 tests de portée
  CI. Les tests couvrent notamment révision IA sans perte, refus d'écraser une
  annotation humaine, exclusion de l'export, sous-catégories, familles de rendus
  et métadonnées Canon tronquées.
- Edge vérifie les parcours corpus et annotation manuelle sur des données
  temporaires ; état IA sauvegardé mais non exportable, puis relecture et export
  humain explicites, sans toucher aux sources.
- La galerie locale charge 24 photos et leurs 275 objets courants, affiche les
  notes de difficulté et permet de masquer la superposition, sans erreur JS.
- Le corpus réel recharge les trois objets révisés de 0360 avec les cases de
  vérification humaine décochées ; aucune sauvegarde humaine n'est simulée.
- Les empreintes et dimensions des 275 masques courants sont vérifiées.

Ouvrir `build-patch_detection/Start-B5-Preannotations.cmd` pour consulter,
`Start-B5-Corpus.cmd` pour corriger. Le
[guide](../tools/constituer-corpus-segmentation.md#13-préannotations-déléguées-à-lia--17-novembre-2026)
précise la marche à suivre et les conventions.

### État courant et prochaine étape

**Lot de calage préparé, corpus non qualifié.** Aucun masque n'est déclaré relu
humainement par cette campagne ; aucune exhaustivité n'est certifiée. Les
**471 autres RAW ne sont pas annotés**. Relire les intentions et contours du
lot avant d'étendre aux séries proches évite de multiplier un défaut de consigne.
Après correction d'une personne, relire toutes les régions qui l'utilisaient
comme exclusion. La diversité hors de ces deux séances et le chargeur restent
à qualifier avant apprentissage. Aucun entraînement, changement du moteur IPR,
push, fusion vers dev ou tag n'est effectué.

### 17 novembre 2026 — Retour utilisateur : décalage dans la galerie

Preuve complémentaire : [b5-gallery-alignment-v001-20261117T155908Z.json](../raw/b5-gallery-alignment-v001-20261117T155908Z.json).

La capture utilisateur de 9425 révèle un défaut de présentation : sur une
fenêtre de 1 920 × 1 440, la photo mesure 683 × 1 024 pixels CSS, mais le calque
superposé 683 × 1 224. La grille étirait le conteneur à la hauteur de la liste ;
le masque absolu suivait ce conteneur, alors que la photo conservait son ratio.
Ce décalage ne prouve donc pas une erreur de localisation du modèle. Le premier
contrôle navigateur testait chargement, boutons et visibilité, pas cette égalité
des rectangles : sa couverture était insuffisante pour détecter ce défaut.

Le conteneur est désormais aligné sur son contenu. La galerie des 24 photos
est régénérée ; le test Edge vérifie source et superposition à 0,1 pixel CSS
près sur trois tailles de fenêtre (72 ouvertures), avec dimensions intrinsèques
identiques, bascule de visibilité et aucune erreur JavaScript. Aucun masque
ni fichier source n'est transformé pour compenser le défaut d'affichage.

Un problème de segmentation distinct demeure : Prise 03 de 9425 regroupe deux
prises séparées. Les petites prises demandent des cadres plus serrés, des
contre-points et un contrôle explicite d'instance. Ne pas propager ce lot comme
référence validée ; reprendre la relecture avec la galerie actualisée. Le bilan
reste celui de préannotations IA en attente, sans nouvelle validation humaine.

### 17 novembre 2026 — Audit d'attribution du mur de 9549

Preuve : [b5-wall-provenance-audit-v001-20261117T160558Z.json](../raw/b5-wall-provenance-audit-v001-20261117T160558Z.json).

L'utilisateur signale un mur incomplet. La provenance est sans ambiguïté :
`method=polygon`, auteur Codex. Ce n'est pas un cadre guidant une prédiction
SAM du mur, mais le contour directement rasterisé, moins le masque SAM de
Personne 1. Les cinq sommets normalisés sont (0,38 ; 0), (0,9999 ; 0),
(0,9999 ; 0,9999), (0,31 ; 0,9999), (0,31 ; 0,17).

Ce tracé omet le mur noir gauche et une partie des pans beiges gauches ; son
arête supérieure inclut aussi une portion de plafond. L'erreur de définition
et de contour vient de Codex, pas d'une prédiction du mur par SAM. Une note
mentionne à tort un rocher dans cette scène de salle : défaut de contexte dans
la consigne enregistrée, à ne pas considérer comme preuve de contrôle visuel.

Les dix instances de mur du lot utilisent un polygone Codex. Cette vérification
de méthode ne valide pas leurs contours : ils demandent un audit systématique
avant toute référence. Le premier contrôle de grandes régions était insuffisant.
Aucun masque n'est modifié par cet audit, aucune référence humaine ni donnée
d'entraînement n'est créée. Suspendre toute propagation des tracés de murs
jusqu'à correction de leur couverture et relecture des frontières.

### 17 novembre 2026 — Réaudit complet des 275 masques et propositions ciblées

Preuves canoniques :
[audit initial objet par objet](../raw/b5-full-mask-audit-v001-20261117T163237Z.json),
[propositions révisées et contrôles](../raw/b5-mask-audit-corrections-v001-20261117T164338Z.json).

À la demande de l'utilisateur, les **275 masques sont examinés**, sur 31 planches
de paires source/masque. Les petits objets utilisent des découpes de la source
pleine définition ; les grandes régions conservent le cadrage entier. Le contrôle
porte sur l'identité, le contour global, les objets fusionnés, les débordements,
les exclusions et le périmètre demandé. Les empreintes des 24 PNG et des 275
masques initiaux sont contrôlées. C'est une relecture de Codex, **pas une
validation humaine indépendante**, ni une vérification exhaustive de tous les
pixels ou de tous les objets présents dans les photos.

| Constat sur les versions initiales | Nombre |
| --- | ---: |
| Défaut important à reprendre | 173 |
| Contour global plausible, bords à reprendre | 32 |
| Globalement plausible, encore à relire | 44 |
| Exclusions ou complément à reprendre | 15 |
| Périmètre ou attribution à confirmer | 11 |

Les prises concentrent les défauts : **151 des 186** présentent une erreur
importante dans cette relecture. Plusieurs sorties englobent le mur, plusieurs
prises ou les logos peints. Ces nombres décrivent la qualité de notre préparation
guidée, pas la précision intrinsèque de SAM mesurée contre des références.
Les personnes sombres présentent des trous, des chaussures manquantes, des
objets tenus inclus et des échanges de membres entre personnes. Les compléments
héritent de ces erreurs. Les dix murs et cinq tapis dessinés par polygone
demandent une correction ou un contrôle de frontière ; leur responsabilité
revient au tracé de Codex.

La relecture peut elle-même se tromper : les prises blanches 143 et 144 semblaient
identiques sur leurs découpes, mais leurs positions dans la photo et leurs
masques disjoints confirment deux prises différentes. L'alerte de doublon est
levée, sans suppression. À l'inverse, les guidages 253 et 254 aboutissent à une
paire fusionnée blanche/orange ; il faut séparer les instances plutôt qu'effacer
arbitrairement une entrée. Les recouvrements de masques servent ici de diagnostic,
jamais d'IoU de précision contre une vérité indépendante.

#### Onze propositions révisées, conservées pour le contrôle utilisateur

- **9425 / Prise 02 et Prise 03** : recadrages locaux natifs et cadres resserrés,
  deux prises rouges séparées. Chacune contient son point intérieur et exclut
  le point intérieur de l'autre ; ce contrôle ne certifie pas ses bords.
- **9433 / Prise 10**, **9616 / Prise 06 et Prise 11** : le recadrage local
  isole mieux les petites prises du mur noir et des lettres peintes. Même modèle
  et mêmes poids ; les cinq essais de prises sont ciblés sur des défauts connus,
  sans prétention à une estimation générale de gain.
- **9549 / Mur visible avec prises** : polygone redessiné pour inclure le mur
  noir gauche et les pans beiges, et exclure le plafond. La frontière sombre
  haute reste à confirmer et l'exclusion du grimpeur conserve ses défauts fins.
- **0283 / personne accroupie et fond relatif** : vêtement tenu retiré, puis
  complément recalculé. Le vêtement sombre porté garde des lacunes ; ce n'est
  pas une référence achevée.
- **0295 / deux personnes et fond relatif** : jambe rendue à la personne
  arrière, puis complément recalculé. La séparation des instances progresse,
  mais les trous des vêtements et certains membres restent à corriger.

Les versions initiales sont toutes conservées. **Onze objets ont un nouveau
masque ; 264 masques initiaux restent inchangés**, avec leur constat d'audit.
Aucune de ces révisions n'est marquée relue humainement ou éligible à l'export.
Une erreur de dépendance est aussi corrigée dans l'outil : après une révision
refusée, il réutilisait encore l'ancien masque comme exclusion pour le fond.
Le nom révisé est désormais invalidé dans le lot avant le calcul ; une dépendance
échouée ou non encore calculée provoque un refus. L'essai fautif est conservé,
les personnes et leur fond sont rejoués après correction, et un test de
non-régression empêche ce repli silencieux.

#### Livraison locale et état courant

Ouvrir `build-patch_detection/Start-B5-Audit.cmd` : bilan, filtre et constat pour
chacun des 275 objets, avec lien direct vers son masque. La galerie indique les
défauts initiaux et distingue les propositions révisées ; le bouton **Voir avant
correction** compare les versions. Les 31 planches initiales restent accessibles.
Le prototype de corpus conserve le rôle de correction et de relecture humaine.

**77 tests Python ciblés réussissent.** Edge contrôle les 24 photos sur trois
tailles de fenêtre, soit 72 ouvertures et 33 bascules avant/après, sans erreur
JavaScript ni décalage de rectangles supérieur à 0,1 pixel CSS. Le filtre de
l'audit, le lien vers le mur révisé et la comparaison de versions sont vérifiés.
Ces tests vérifient le fonctionnement des outils ; ils ne prouvent pas la
justesse des annotations.

Le lot initial est trop dégradé pour être propagé ou utilisé pour apprendre.
La prochaine validation porte sur les propositions ciblées ci-dessus ; les
erreurs restantes et périmètres ambigus sont explicitement à reprendre. Les
471 autres RAW restent non annotés. Aucun entraînement, nouvelle référence
humaine, changement du moteur IPR, téléchargement de poids, push, fusion ou tag.
La mise en veille reste désactivée à la demande de l'utilisateur.

### 17 novembre 2026 — Retour utilisateur sur le réaudit

Preuve : [b5-user-audit-feedback-v001-20261117T174843Z.json](../raw/b5-user-audit-feedback-v001-20261117T174843Z.json).

L'utilisateur juge les petites prises d'escalade vraiment défectueuses, mais
les scènes extérieures, humains et animaux plutôt bons sur les cas examinés.
Ce retour qualitatif ne certifie pas tous les objets, leurs bords ou les
inventaires de photos ; aucun état individuel de vérification humaine n'est
modifié automatiquement.

La capture montre 9425 / Prise 11 (objet 74 de l'audit), dont le masque initial
reste signalé « Défaut à reprendre ». Elle n'appartient pas aux onze propositions
révisées. Son maintien dans la galerie sert à garder visible le travail restant,
pas à en faire une référence acceptable. Les petites prises restent un groupe
de difficulté distinct : recadrages natifs, cadres serrés, contre-points et
relecture spécifique, sans propager les masques défectueux à l'apprentissage.
Les préannotations des sujets plus grands restent utiles comme point de départ,
avec confirmation humaine des contours et des catégories avant export.

### 17 novembre 2026 — Reprise pilote des prises et du tapis de 9440

Preuve :
[b5-holds-mat-rework-v001-20261117T182552Z.json](../raw/b5-holds-mat-rework-v001-20261117T182552Z.json).

L'utilisateur demande la reprise des prises et signale que le tapis s'arrête
au second plan. La vérification native confirme l'omission : la surface de
réception se prolonge à droite, derrière le mur, sous les équipements. Le
polygone initial ne couvrait que la bande de premier plan. C'est une erreur du
tracé de Codex ; le réaudit précédent avait signalé des bords à reprendre sans
identifier explicitement ce manque de profondeur.

Le pilote porte sur **une photo complète de contrôle, 6V1A9440**, avant extension
aux autres séries. Vingt-trois masques de prises existants sont repris avec
fenêtres locales natives, cadres serrés et contre-points ; quatre prises omises
sont proposées séparément (bleue gauche de la paire haute, noire supérieure
près du plafond, noires gauche et droite près de la main). Le tapis est étendu
à la portion réellement visible en retrait ; le mur et les équipements restent
exclus. Aucun tapis caché sous le mur n'est reconstruit. Le volume gris haut
droit, le mur et la personne conservent leurs trois états antérieurs signalés.
La photo compte désormais **31 objets**, dont 28 prises/volumes. Le lot complet
compte 279 propositions IA sur les mêmes 24 RAW, sans nouvelle source.

Une limite de l'outil est corrigée : la première version des recadrages locaux
revenait à la grille de l'aperçu global avant enregistrement. Les prédictions
locales sont désormais composées sur la grille orientée de la source et gardent
leurs pixels natifs ; les polygones sont aussi rasterisés sur cette grille.
Le chemin SAM de pleine image reste explicitement fondé sur un aperçu de
1 024 pixels au plus, agrandi une seule fois. Les masques de doublonnage sont
mis en cache en petite définition et les exclusions natives chargées à la
demande, sans garder tous les masques natifs en mémoire. Un test avec neuf
pixels synthétiques vérifie leur conservation exacte sur une source plus
grande que l'aperçu. Cela ne certifie pas le contour inféré par SAM.

Les 31 objets sont relus sur quatre planches source/masque, complétées par une
découpe native de la petite prise noire basse et une vue avant/après du tapis
en retrait. Plusieurs erreurs venaient des points initiaux : certaines marques
peintes ou portions du mur étaient désignées à la place du relief. La petite
prise noire basse est reprise une seconde fois après constat que son nouveau
point était encore au-dessus de l'objet. Toutes les tentatives sont conservées.

La séparation des objets progresse visuellement, mais la reprise reste
**partielle en qualité** : 11 propositions sont globalement plausibles, six
demandent une relecture de bord, 13 présentent encore un défaut et une garde un
périmètre ambigu. Ces nombres décrivent la relecture de Codex, pas une mesure
indépendante d'IoU. Parmi les défauts restants : logos inclus, contours blancs
bruités, trou central d'une prise blanche rempli, base d'une prise noire
tronquée, intérieur de la grande prise rouge troué. Ne pas transformer ces
propositions en références d'apprentissage sans correction et relecture humaine.

**78 tests Python ciblés passent.** Edge vérifie les 24 pages sur trois tailles
de fenêtre et 105 bascules avant/après, sans erreur JavaScript et à 0,1 pixel CSS
près. Le lien vers le tapis et son constat actuel sont vérifiés. Les sondes de
masque confirment l'ajout de la zone de tapis en retrait, l'exclusion du mur et
des équipements, et la conservation du premier plan ; ce ne sont pas des
mesures de précision contre un masque humain.

Ouvrir `build-patch_detection/Start-B5-Reprise-9440.cmd` pour les vues détaillées,
les 31 constats et les liens vers la galerie mise à jour. Les masques révisés
gardent leur comparaison avec la version initiale ; le constat actuel précise
les défauts encore présents. L'audit initial des 275 reste historique. Les
autres photos de prises ne sont pas reprises par ce pilote, l'extension reste
suspendue au contrôle utilisateur. Aucun état relu humainement, entraînement,
changement du moteur IPR, téléchargement de poids, push, fusion ou tag.


### 17 novembre 2026 — Corrections guidées par le contrôle utilisateur de 9440

Preuve : [b5-user-hold-corrections-v001-20261117T192029Z.json](../raw/b5-user-hold-corrections-v001-20261117T192029Z.json).

Le contrôle utilisateur précise les frontières attendues : les prises 03 et 14
sont chacune deux objets distincts ; les gouttes bleues sous 07/19 et les deux
étiquettes sous 14 sont des marquages, pas des prises. Les ouvertures traversantes
de 05/06/08/11 doivent être exclues. La base noire de 20, la matière rouge visible
sous la main et le bas gauche de 21 doivent être conservés. Le tapis ne doit pas
recouvrir le mur du premier plan.

Six prédictions SAM sur recadrages natifs reprennent les prises 03/14/20/21.
Des retouches géométriques explicites corrigent ensuite les étiquettes, les trous
et la séparation des deux rouges ; elles ne sont pas présentées comme des sorties
spontanées du modèle. Chaque édition désigne son masque parent par SHA-256 et
produit une nouvelle révision immuable. Une petite portion de rouge était aussi
incluse à tort dans le masque de la personne, puis soustraite de 21 : cette
frontière est corrigée localement dans les deux masques. Aucun corps caché n'est
reconstitué. La limite du tapis suit par segments le pied courbe du mur ; sa
portion visible en retrait à droite est maintenue.

La photo passe de **31 à 33 instances**, avec deux nouvelles « bis ». Douze objets
existants sont révisés, dont le tapis et la frontière de la personne ; les
19 autres restent inchangés. Le lot compte **281 propositions sur 24 photos**.
Les autres photos ne sont pas reprises et les 471 RAW restants ne sont pas annotés.

**81 tests ciblés passent.** Vingt-six sondes de pixels/topologie contrôlent les
exclusions, les ajouts, la séparation sans chevauchement de 03/14 et la conservation
des masques antérieurs. Une attente de sonde est corrigée après constat natif que
son point était sur l'avant-bras ; ce constat est conservé dans la preuve et n'a
pas servi à peindre le bras comme prise. Les sondes ne mesurent pas la précision
d'un contour humain indépendant. La galerie complète est contrôlée sur trois
tailles de fenêtre, puis la dernière version de 9440 est vérifiée sur ses
33 sélections ; 14 vues rapprochées avant/après se chargent sans erreur JavaScript.

Ouvrir `build-patch_detection/Start-B5-Reprise-9440.cmd` : il mène désormais aux
corrections de cette liste, avec source, ancien masque et proposition actuelle.
Les deux « bis » comparent leur nouvelle instance au masque groupé précédent.
La galerie de photo complète conserve aussi son historique antérieur.

Les défauts demandés sont repris, **sans certification globale** : 05 et 08 ont
encore un contour extérieur bruité et des débordements, les limites sous les doigts
et sur les ombres demandent le contrôle humain. Tous les états restent
`preannotated_ai`, exclus des références d'entraînement. Aucun entraînement,
changement du moteur IPR, téléchargement de poids, push, fusion ou tag.


### 17 novembre 2026 — Nouveau contour des petites prises blanches 05/06/08

Preuve : [b5-white-hold-contours-v001-20261117T192916Z.json](../raw/b5-white-hold-contours-v001-20261117T192916Z.json).

L'utilisateur juge la frontière tapis/mur « quasi parfaite » mais signale encore
des débordements ou des portions absentes sur les prises 05, 06 et 08 de 9440.
Le tapis reste strictement identique, empreinte vérifiée contre la campagne
précédente. Ce retour favorable ne transforme pas automatiquement son état IA
en annotation certifiée dans le corpus.

La relecture des sources natives confirme les défauts : le masque de 05 descend
largement sur le mur, tandis que les trois contours bruités ne suivent pas toute
la matière claire et les branches sombres. La proximité de teinte avec le mur et
l'ombre portée rendent les propositions initiales difficiles à corriger par une
simple exclusion de l'ouverture centrale.

Les trois périmètres sont donc retracés explicitement par Codex, avec maintien
des évidements. Ce sont des polygones de correction sur la grille native, pas une
nouvelle inférence SAM ni un apprentissage. Chaque tracé crée une révision et
conserve son parent identifié par SHA-256. Les triptyques source/avant/après sont
relus ; les différences de pixels documentent l'édition, pas une précision contre
une vérité indépendante. Les limites floues matière/ombre restent à confirmer par
l'utilisateur. Une courbe plus lisse n'est pas une preuve de justesse.

La page `build-patch_detection/white-holds-v001/index.html`, également ouverte par
`Start-B5-Reprise-9440.cmd`, cible ces trois prises. La page de la reprise précédente
est signalée comme historique et renvoie à cette nouvelle vue ; la galerie de
9440 affiche les derniers masques et leur constat courant. Edge vérifie trois
vues, trois liens d'objet, les bascules avant/après et l'alignement sur trois
tailles de fenêtre, sans erreur JavaScript. Le nombre d'instances reste 33 sur
9440 et 281 sur le lot. Aucun autre objet ni code moteur modifié. Les trois masques
restent `preannotated_ai` et exclus de la vérité d'apprentissage en attente de
relecture humaine.


### 17 novembre 2026 — Précision matérielle et référence de forme des poignées

Preuve : [b5-handle-form-reference-v001-20261117T193740Z.json](../raw/b5-handle-form-reference-v001-20261117T193740Z.json).

L'utilisateur précise que les prises 05, 06 et 08 sont des **poignées en bois**.
Le libellé « prises blanches » des reprises précédentes décrivait leur apparence
claire et ne doit pas être interprété comme une identification du matériau. La
page [Big'Poignée XL d'Osm'Ose](https://www.prises-escalade-osmose.com/prises-xl/484-14363-5-prises-escalade-big-poignee-xl.html) et trois de ses photographies sont consultées
comme analogie de forme, pas comme identification du modèle exact. La fiche du
produit de comparaison déclare du PE GreenMix ; elle ne contredit pas le matériau
bois indiqué par l'utilisateur pour ses propres prises.

Cette information renforce la séparation entre matière visible de la poignée,
y compris ses faces sombres, vide laissant voir le mur et ombre portée sur le
mur. Une fixation sombre reste une surface de l'objet ; elle n'est pas assimilée
à un trou laissant voir le fond. La topologie précise du vide dans la projection
photographique ne doit pas être imposée à partir du produit comparable : une
encoche ouverte et une ouverture paraissant fermée selon l'angle ne s'annotent
pas par simple analogie. Les photos natives restent la référence du tracé.

La précision est ajoutée à la page de contrôle des trois objets. Aucun pixel de
masque n'est modifié à partir de cette seule analogie ; les propositions restent
à relire. Les photos commerciales ne sont ni ajoutées au corpus d'apprentissage,
ni versionnées dans le dépôt. Le tapis conserve son masque inchangé.


### 17 novembre 2026 — Reprise de la forme de poignée, avec limite de confiance

Preuve : [b5-handle-notch-rework-v002-20261117T194724Z.json](../raw/b5-handle-notch-rework-v002-20261117T194724Z.json).

L'utilisateur demande une nouvelle tentative et propose de tracer lui-même si
la reprise reste incorrecte. L'examen porte sur les trois découpes natives,
des vues éclaircies pour inspection, les JPEG embarqués de six prises voisines
et celui du même RAW 9440. Ces rendus boîtier facilitent la lecture du relief,
mais ne constituent ni une nouvelle source d'apprentissage ni une géométrie à
transférer sur l'image IPR : les dimensions et les corrections peuvent différer.

La relecture met en doute le masque précédent : une grande partie du triangle
sombre inférieur semble être l'ombre projetée sur le mur, et non une fermeture
en bois entourant un petit trou. Les contours sont repris comme des poignées
à **échancrure ouverte**, avec leur matière sombre visible, en retirant le pont
inférieur jusque-là rempli. C'est une interprétation de Codex proposée au contrôle
utilisateur, pas une topologie certifiée par le produit de comparaison.

Trois révisions sont enregistrées, sans inférence SAM et sans changement moteur.
Les 30 autres objets de 9440, dont le tapis, restent strictement identiques ;
les anciens masques sont conservés. Les contrôles vérifient la liaison du vide
au fond extérieur pour les trois masques, les empreintes antérieures et les
comptes inchangés (33 objets sur 9440, 281 dans le lot). Cela vérifie ce qui a été
tracé, pas sa justesse physique. Edge contrôle les trois comparaisons, leurs liens,
les bascules avant/après et l'alignement sur trois tailles de fenêtre, sans erreur.

Ouvrir `build-patch_detection/handle-shape-v002/index.html`, ou le lanceur
`Start-B5-Reprise-9440.cmd`. Le JPEG du même RAW peut être affiché sous chaque
comparaison pour mieux lire le relief ; le contour reste calé sur la source IPR.
Le bas du pied gauche et le raccord sombre sont les frontières encore incertaines.
Si la proposition reste incorrecte, demander le tracé manuel de ces trois objets
existants et l'utiliser comme référence, plutôt que poursuivre des interprétations
sans nouvelle information. Tous les états restent IA non validés et exclus de
l'apprentissage. Les futures corrections humaines ne mettront pas automatiquement
à jour les poids du modèle : elles alimenteront le banc et un entraînement séparé.


### 17 novembre 2026 — Tracés manuels reçus et sauvegarde de brouillon clarifiée

Preuve : [b5-draft-save-ui-v001-20261117T202840Z.json](../raw/b5-draft-save-ui-v001-20261117T202840Z.json).

L'utilisateur pense avoir exporté ses tracés, puis précise le message affiché :
« Aucun masque relu ni absence de catégorie à exporter ». Ce refus est celui de
l'export strict du corpus, qui exclut les brouillons ; il n'indique pas la perte
du tracé. La sauvegarde locale suffit pour que l'analyse lise les fichiers.
Trois révisions du même brouillon sont finalement présentes ; la copie inspectée
et sauvegardée séparément est la révision 3, d'empreinte
`ab656b2785e67d82a2e2a20bac2816816f07ad226b13dce3600bb66c5bb2c133`. Aucun masque utilisateur n'est modifié par cette intervention.

Ce brouillon nommé « prise d'escalade 05 06 08 » groupe trois contours. Leurs
positions correspondent à 06, 05 et à la poignée située à droite, numérotée 09
dans la galerie actuelle. La prise 08 sous la 05 à gauche n'est pas couverte par
ce masque. Ne pas déduire une identité d'instance du seul nom du brouillon, ni
l'importer comme trois objets humains validés : son état reste **draft**.
Les tracés montrent une échancrure ouverte et sont utiles pour reprendre la
frontière bois/ombre. Leur séparation et leur exploitation restent à préparer
après clarification de cette correspondance.

L'annotateur reçoit un bouton **Fermer et sauvegarder en brouillon**. Il ferme
un contour d'au moins trois points, sauvegarde sans exiger de clic positif et
ne confère aucune validation humaine. Le résultat indique la révision et le
chemin enregistré. Un export avec polygone encore ouvert dirige maintenant vers
cette sauvegarde, au lieu de laisser croire que ce contour a été exporté.
L'export des références conserve ses critères de relecture stricts.

L'utilisateur signale aussi des menus bloqués. La cause exacte dans son onglet
n'est pas observée ; l'outil avait un chemin d'attente réseau sans limite pendant
le verrouillage des commandes. Les requêtes et la lecture de leur réponse sont
bornées à 30 secondes. Sur erreur, le tracé reste en mémoire et les commandes
sont libérées. Une sauvegarde déjà réussie reste annoncée comme telle même si
le rafraîchissement de la liste échoue ensuite. Le rechargement de l'onglet n'est
conseillé qu'après vérification de l'enregistrement des derniers gestes.

**30 tests unitaires** passent, ainsi que les trois parcours Edge isolés
(annotateur, corpus et nouveau contrôle des brouillons). Ce dernier reproduit
les contours non terminés, le refus d'export d'un brouillon, les délais réseau,
la libération des commandes et le rechargement exact après sauvegarde. Aucun
test n'écrit dans les annotations utilisateur. Aucun code moteur, entraînement,
publication ou fusion modifié.


### 17 novembre 2026 — Prise 08 guidée par le tracé manuel accepté

Preuve : [b5-hold08-user-guided-v001-20261117T203939Z.json](../raw/b5-hold08-user-guided-v001-20261117T203939Z.json).

L'utilisateur confirme que ses tracés lui conviennent et autorise la reprise de
la 08, sous la 05 à gauche. Les trois contours de son brouillon correspondent
aux 05/06/09 ; ils ne sont pas modifiés. Le contour manuel de la **05** est utilisé
comme guide de forme pour la 08 : son polygone et ses retouches au pinceau sont
adaptés à l'enveloppe visible de la cible, puis relus sur sa découpe native. Le
pied gauche devient plus large et arrondi que dans la proposition précédente,
tout en conservant l'échancrure ouverte et l'exclusion de l'ombre portée.

Cette adaptation est une **proposition géométrique de Codex**, pas un tracé humain
de la 08 ni un modèle réentraîné. Les poignées ne sont pas supposées identiques.
Les échelles horizontale et verticale diffèrent légèrement ; le rayon des
pinceaux est adapté par leur moyenne géométrique, ce qui constitue une
approximation. Les coordonnées, les indices des gestes sources et les empreintes
sont conservés dans la preuve. L'acceptation des exemples manuels ne valide pas
automatiquement leur adaptation à la cible.

Une seule révision IA est ajoutée. Les 33 autres objets de la photo, dont le
brouillon manuel groupé et le tapis, restent identiques ; tous les anciens
masques sont conservés. La photo compte 33 propositions IA et un brouillon manuel
groupé, et le lot reste à 281 propositions IA. Le masque sauvegardé correspond
exactement à l'aperçu préparé. Des sondes confirment l'ouverture au fond extérieur,
la conservation du bois supérieur et l'exclusion du mur inférieur ; ce sont des
contrôles d'édition, pas une mesure de justesse contre une référence humaine.

Ouvrir `build-patch_detection/08-user-guided-v001/index.html`, également accessible
par `Start-B5-Reprise-9440.cmd`. La page montre source/ancienne proposition/nouvelle
proposition, le tracé 05 utilisé comme guide et l'emplacement de la 08 sur la photo.
La galerie complète et son constat courant sont mis à jour. Edge vérifie le
chargement des vues, le lien ciblé, la bascule avant/après et l'alignement sur trois
tailles de fenêtre, sans erreur JavaScript ni écriture dans les annotations.

Le contrôle utilisateur doit porter sur **l'arrondi et la largeur du pied gauche,
sa frontière inférieure avec l'ombre et le raccord sombre sous la barre**. La
08 reste `preannotated_ai`, exclue de la vérité d'apprentissage. Aucun changement
du moteur, inférence, entraînement, propagation aux autres photos, push, fusion
ou tag.


### 18 novembre 2026 — Réception des annotations retouchées et relues de 9440

Preuve : [b5-user-reviewed-9440-v001-20261118T122907Z.json](../raw/b5-user-reviewed-9440-v001-20261118T122907Z.json).

L'utilisateur indique avoir corrigé et validé presque tous les objets de 9440.
La dernière révision de chaque instance fait foi : **29 objets sont « Relu »**,
avec auteur `victor`, confirmation humaine et admissibilité enregistrées. Ils
comprennent **28 prises/volumes et le tapis**. Les empreintes source et masques,
la grille native 4 639 × 6 959, les valeurs 0/128/255, les comptes de premier plan
et les boîtes englobantes sont vérifiés pour les 34 objets du dossier. Aucun
pixel ni métadonnée d'annotation utilisateur n'est modifié par cette réception.

Parmi les 33 objets individuels, il reste quatre états non relus : **Prise 08**
est corrigée et complète mais non confirmée ; **Prise bleue gauche de la paire
haute** est en brouillon ; **Mur avec prises** et **Personne 1 au bas du mur**
sont encore des préannotations IA. Le 34e enregistrement est l'ancien exemple
groupé « prise d'escalade 05 06 08 », en réalité 05/06/09. Ce guide est conservé
à part, sans l'exporter ni demander sa validation comme objet individuel. Les
05/06/09 disposent désormais de leurs propres versions relues : aucune séparation
supplémentaire du groupe n'est nécessaire pour disposer de ces références.

Un export local immuable du corpus relu est généré par l'outil courant ; il
contient exactement les 29 objets acceptés, aucun des cinq états exclus. Son
chemin et son empreinte sont consignés dans la preuve. **Aucun inventaire
exhaustif de la photo n'est confirmé**, donc aucun de ces objets n'est encore
admis comme preuve de détection exhaustive. L'export est un ensemble de références
de segmentation d'une seule photo, pas un banc d'entraînement qualifié sur des
séances indépendantes. Aucun entraînement ni nouvelle inférence n'est lancé.

La galerie est adaptée à cet état mixte : elle conserve les objets redessinés
manuellement même si leur dernière révision n'a plus de point de départ IA,
affiche « Relu par victor » pour les confirmations valides et distingue les
brouillons/corrections en attente. Les constats anciens de Codex restent
historiques, sans remplacer une relecture humaine. Une incohérence des champs
de validation produit un avertissement, jamais un label de référence acceptée.

**20 tests unitaires** passent (trois tests de galerie, dont les variantes de
confirmation incohérente, et 17 tests du corpus). Edge vérifie les 24 pages sur
trois tailles de fenêtre et 126 bascules avant/après, sans erreur JavaScript.
Le premier contrôle supposait à tort qu'une modification native serait toujours
visible sur l'aperçu réduit : une petite prise noire garde le même aperçu. La
sonde vérifie maintenant l'image attendue et l'état avant/après, même si les
aperçus sont identiques ; trois bascules de ce type sont explicites dans le bilan.
Un contrôle ciblé confirme les 29 labels humains, les quatre objets en attente
et le brouillon groupé séparé. Ces tests ne retouchent aucune annotation.

Ouvrir `build-patch_detection/user-validation-9440-v001/index.html`, également
accessible par `Start-B5-Reprise-9440.cmd`. Le récapitulatif renvoie aux masques
actuels. La priorité pour terminer les prises est d'enregistrer la confirmation
de la 08 si son nouveau contour convient, puis de terminer la grande bleue de
gauche. Le mur et la personne peuvent ensuite être relus pour finir la photo ;
l'exhaustivité des catégories se vérifie séparément. Les anciens tracés et preuves
restent conservés. Aucune publication, fusion ou création de tag.


### 18 novembre 2026 — Guidage de la grande bleue corrigé sans retoucher le masque

Preuve : [b5-guidance-repair-v001-20261118T131605Z.json](../raw/b5-guidance-repair-v001-20261118T131605Z.json).

L'utilisateur signale un dernier brouillon bloqué par un guide et confirme que
tout le reste est validé. Sur **Prise bleue gauche de la paire haute**, un ancien
positif en (630, 1983) se trouve désormais dans le fond. Le négatif en (848, 1948)
et le nouveau positif en (701, 1971) sont corrects. Seul le clic obsolète est retiré.
Le masque rerendu est identique octet pour octet et son empreinte reste
`87e95a54084162f889f70f3dfe9ab2da2ea402176bc5f5a8c3e80961d7705b81`.
La révision 6 est enregistrée en **Corrigé**, sans inventer une validation humaine
de cet objet. Elle peut maintenant être confirmée sans refaire le contour.

La 08 était encore « Corrigé » malgré le retour de l'utilisateur. Sa confirmation
que tout le reste est validé est consignée par une révision de métadonnées « Relu »
(auteur `victor`, comme les autres relectures), avec pixels et empreinte inchangés.
Les 34 empreintes de masques restent identiques. L'export contient désormais
**32 références relues** ; la grande bleue en attente et l'ancien groupe de
poignées restent exclus. L'inventaire exhaustif n'est pas certifié.

L'annotateur propose maintenant un bouton **Retirer** pour chaque clic, avec son
signe et sa position. La suppression n'enlève aucun geste de contour ou de pinceau.
**Annuler / Ctrl+Z** peut rétablir le clic retiré ; les boutons restent utilisables
après rechargement de l'objet. Les quatre parcours Edge (guides, brouillon, corpus,
annotateur initial) passent, sans modifier les données utilisateur pendant les
tests. Le nouveau contrôle vérifie l'égalité des empreintes de masque et la
conservation des gestes de dessin, avant et après retrait/restauration du guide.

Le récapitulatif courant est
`build-patch_detection/guidance-repair-9440-v001/index.html`, via le lanceur habituel.
Pour terminer, recharger l'objet afin d'abandonner les anciens clics encore en
mémoire dans l'onglet, puis confirmer sa relecture si le contour convient. Aucun
modèle, poids ni calcul photographique n'est modifié. L'utilisateur autorise
ensuite une poursuite autonome et demande la mise en veille en fin de travail ;
cette nouvelle consigne remplace l'annulation de veille du 17 novembre.

### 18 novembre 2026 — Diagnostic figé sur les références relues et préparation de l’apprentissage

Le [prévol](../raw/b5-learning-readiness-v001-20261118T132000Z.json) compte
**32 masques relus, une prise, une séance, un boîtier**, tous dans l’apprentissage.
Il n’existe encore aucune référence relue dans la validation. Les objets, les
variantes de rendu et les augmentations ne sont pas des prises indépendantes.
Le garde-fou refuse donc de lancer un apprentissage exploratoire : il exige au
minimum deux groupes d’apprentissage et un groupe de validation indépendants.
Ce seuil est une protection technique minimale, pas une qualification statistique.
L’audit vérifie les recouvrements de source, de prise et de groupe entre partitions ;
il ne certifie pas automatiquement l’indépendance de scènes ressemblantes.

Le [plan figé](../raw/b5-reviewed-diagnostic-plan-v001-20261118T132448Z.json)
porte sur les 32 objets, sans sélectionner les plus favorables. Le
[résultat complet](../raw/b5-reviewed-diagnostic-v001-20261118T132448Z.json)
contient 256 mesures : quatre méthodes et deux guidages par objet.
Un bras utilise le premier positif enregistré ; l’autre tous les guides conservés.
Les témoins couleur, luminance et combiné gardent les seuils précédemment fixés,
sans recalage après lecture des résultats. SAM 2.1 tiny conserve les poids déjà
autorisés et leur empreinte ; aucun téléchargement ni entraînement n’a lieu.

| Méthode | IoU native médiane, un positif | IoU native médiane, guides conservés |
| --- | ---: | ---: |
| Plage de luminance | 0,0738 | 0,0041 |
| Plage de couleur | 0,0291 | 0,0008 |
| Plages combinées | 0,0917 | 0,0040 |
| SAM 2.1 tiny | 0,8280 | 0,8397 |

La [synthèse dérivée](../raw/b5-reviewed-diagnostic-summary-v001-20261118T133457Z.json) conserve aussi les
résultats appariés : les guides améliorent 11 objets, laissent 15 objets inchangés
et en dégradent 6. Les plages classiques restent de simples témoins à seuils fixes :
un guide négatif peut supprimer une grande composante connectée. Ce résultat ne
prouve pas que toute sélection classique est inférieure sur toutes les photos.

Sur les poignées 06 et 08, l’IoU native reste respectivement à 0,589 et 0,684 :
la réduction à 1 024 pixels et la proposition du modèle ne restituent pas tous les
contours. Sur la personne entière, la sélection par score interne donne seulement
0,183 d’IoU native. Une autre proposition atteint 0,946 **sur la grille d’analyse**,
mais n’est pas retenue par ce score. Le classement est sous-optimal sur 7 objets
sur cette grille. La vérité sert ici à diagnostiquer une possibilité, jamais à
choisir le masque livré. Aucun correctif arbitraire de classement n’est ajusté
sur cette seule photo ; le choix explicite de proposition reste nécessaire.

Les mesures principales comparent le masque proposé, remonté au plus proche
voisin, au masque humain **natif non réduit**. Les IoU des candidats et le score
de contour à tolérance de deux pixels appartiennent à la grille d’analyse et sont
nommés séparément. Le modèle encode une seule fois la photo, puis réutilise cet
encodage pour les clics. Campagne CPU 8 threads, flottants 32 bits : 209,0 s au
total et pic de mémoire du processus de 1 237,6 Mio. Ce temps inclut les témoins,
les empreintes et les métriques natives ; ce n’est pas une latence de clic IPR.

Ces références ont pu commencer comme propositions assistées avant correction et
relecture humaine. Elles constituent un diagnostic de développement d’une photo
déjà exposée, pas un banc indépendant, ni une mesure de généralisation.
Les annotations sources et leurs pixels n’ont pas été modifiés par l’étude.
La réserve finale reste fermée. Treize tests ciblés passent : cinq de séparation
des partitions, quatre de mesure native et de guidage, quatre de classement.
Les trois tests de galerie et les dix-sept tests du corpus passent également.

#### Suite préparée et limite de l’autonomie

Le [lot de relecture proposé](../raw/b5-next-review-queue-v001-20261118T133011Z.json) utilise six photos
existantes : quatre séances d’apprentissage du 60D et deux photos de validation
d’une même autre séance du R6 III. Il ne nécessite pas de nouvelles prises.
Il faut confirmer les contours et l’intention de chaque objet ; le vieux masque
« Humain » de IMG_3875 peut ne décrire que le vêtement. Les deux photos de
validation ne comptent pas pour deux séances indépendantes. Ce lot débloquerait
le garde-fou minimal, sans suffire à entraîner un modèle généraliste fiable.

La préparation du futur modèle est détaillée dans l’architecture (§ préparation
du premier modèle propre). Elle sépare encodeur d’image réutilisable, guidage et
décodage du masque ; la reconnaissance de catégories vient après le découpage.
Aucun réseau étudiant n’est entraîné sur ces seules références, aucun pseudo-masque
non relu n’est promu en vérité, aucun poids supplémentaire n’est téléchargé.
Le contrôle humain de la grande bleue reste à terminer ; son contour est préservé.

Le bilan visuel privé se trouve dans
`build-patch_detection/autonomy-20261118/report/index.html` : photo, référence
humaine, sortie SAM à un clic et sortie SAM avec les guides, pour les 32 objets.
Les petites vignettes y sont agrandies pour la lecture, sans nouvelle information
spatiale. Les valeurs numériques restent celles du JSON.


### 18 novembre 2026 — Préparation du candidat convolutif et lot humain de 27 cibles

L’utilisateur demande la préparation du futur modèle convolutif et un lot concret.
Le candidat de 1 765 969 paramètres est maintenant codé, avec encodeur indépendant
des clics, cartes de guidage séparées, décodeur et perte BCE/Dice ignorant les
pixels incertains. Six tests synthétiques passent, y compris l’égalité après
sauvegarde/reprise du modèle et de l’optimiseur. Aucune image réelle n’est utilisée
pour ajuster ses poids. La [preuve v002](../raw/b5-conv-model-preparation-v002-20261118T221616Z.json)
remplace la preuve technique v001 après durcissement des contrôles d’entrée et
ajout du test de reprise ; les données antérieures sont conservées.

La préparation ne constitue pas un modèle appris : ni qualité de découpage,
ni supériorité sur SAM, ni latence de production ne sont établies. La limitation
mono-masque et l’absence de raffinement local haute définition sont explicites.
Le code et sa configuration vivent uniquement dans le banc Python, sans toucher
au moteur IPR ni à ses dépendances de production.

Après inspection des photos existantes, le [plan v002](../raw/b5-conv-annotation-plan-v002-20261118T221501Z.json)
fixe 12 photos et 27 cibles : sept photos train/15 masques et cinq photos
validation/12 masques, respectivement sept et quatre groupes. Le premier plan
est conservé mais remplacé pour employer les catégories existantes « Autre objet »
pour lunettes et paille, sans introduire une catégorie invalide dans l’annotateur.
Les cibles combinent personnes, prises/volumes, ciel, eau, chien, rocher, fleurs
et accessoires. Le test final reste fermé ; les partitions ne sont pas changées.

Codex prend en charge préparation et audits, mais laisse les contours de référence
à l’utilisateur : les prises fines et leurs ombres ne peuvent pas être certifiées
automatiquement après les défauts constatés. Les brouillons existants peuvent
être repris, sans duplication des objets ni transformation d’une proposition en
validation humaine. Aucun masque source n’est modifié. Avec les 32 références
courantes de 9440, le lot apporterait 59 références sur 13 prises, si les 27 sont
confirmées et distinctes. Cette quantité amorce un pilote, pas une qualification
généraliste. Le guide §24 et la page privée
`build-patch_detection/conv-model-v001/index.html` détaillent les objets et les
exclusions. Les scènes proches entre séances restent à auditer avant apprentissage.


### 19 novembre 2026 — Réception des masques, qualification du chargeur et premier contrôle d’apprentissage

L’utilisateur annonce la fin des annotations. L’export standard reçoit **60 masques
relus** ; les douze photos demandées contiennent 28 masques, soit les 27 objets
attendus et un arrière-plan supplémentaire sur 0278. Les 32 références de 9440
restent identiques par empreinte. La grande bleue corrigée et le groupe historique
en brouillon restent hors de l’export relu. Les originaux ne sont pas modifiés.

La [réception native](../raw/b5-conv-mask-receipt-v001-20261119T124640Z.json) vérifie sur les 28
nouveaux masques les empreintes, dimensions, étiquettes 0/128/255, nombres de pixels,
boîtes de premier plan et cohérence des guides. Aucun de ces contrôles ne détecte
de défaut technique. Le premier script de vérification a pris à tort les comptes
de pixels pour un scalaire ; la lecture est corrigée vers le dictionnaire courant
fond/incertain/objet et protégée par deux tests, sans modifier les annotations.
La lecture visuelle d’ensemble et de quelques détails ne constitue pas une
certification indépendante de chaque pixel du contour.

Le [manifeste du pilote](../raw/b5-conv-pilot-input-v001-20261119T125017Z.json) retient **59 références** :
47 masques de huit prises/huit groupes train et 12 masques de cinq prises/quatre
groupes validation. L’arrière-plan relatif au chien est conservé dans le corpus,
mais exclu de ce premier pilote d’objet désigné. Aucune catégorie n’est réécrite :
24 masques sont sans catégorie, ce qui convient à une segmentation sans classe.
Ils ne permettent pas à eux seuls d’entraîner une reconnaissance sémantique.

L’intention décrite et relue par l’utilisateur fait autorité. Quatre écarts au plan
initial sont consignés : le volume 4330 inclut ses prises, la petite prise de pied
est une autre cible que la grande prise initialement demandée, la grappe de fleurs
inclut les parties fanées et deux balles de paille sont regroupées. Ce sont des
cibles redéfinies, pas une exécution exacte du protocole initial ; ne pas mesurer
ces masques contre l’ancien objet ou changer silencieusement leurs contours.
Ces groupements rendent aussi explicite l’ambiguïté possible d’un seul clic pour
le modèle mono-masque. Le seuil minimal de groupes est franchi ; il ne prouve
ni indépendance parfaite des lieux entre séances ni généralisation.

Le [chargeur](../raw/b5-conv-loader-qualification-v001-20261119T125017Z.json) accepte les 59 objets à 512 pixels :
profil RGB converti par le lecteur existant, orientation préservée, proportions
conservées, masque natif réduit au plus proche voisin, padding étiqueté incertain.
Les clics sont transformés par la même géométrie et **jamais déplacés à partir de
la vérité**. Une disparition d’objet ou un guide devenu incompatible serait refusé.
Le cache du chargeur contient les RGB préparés, pas des activations d’encodeur
réutilisées entre mises à jour des poids. Trois tests couvrent géométrie, padding,
petits objets et tirage équilibré par prise. Le tirage donne un tour à chaque
prise, puis à l’un de ses objets : les 32 masques de 9440 ne pèsent pas 32 photos.

Le [plan figé](../raw/b5-conv-smoke-plan-v001-20261119T125220Z.json) et son
[résultat](../raw/b5-conv-smoke-result-v001-20261119T125220Z.json) décrivent un **contrôle technique de 32 pas**,
à partir de zéro, graine 1729, Adam 0,001, batch 1, F32/CPU quatre threads.
Les pertes et gradients restent finis, la sauvegarde modèle/optimiseur est écrite.
Le calcul complet dure 42,96 s, pic processus 1 363,16 Mio ; limites de 600 s et
3 Gio par processus, interruption au prochain contrôle si la RAM globale atteint
92 %. Quinze objets distincts sont tirés pendant ces 32 pas, pas les 47.
L’annulation avant chargement, le refus du test final et l’exclusion de l’incertain
dans les métriques sont protégés par trois autres tests.

Les IoU de validation restent des mesures sur la grille **512 avec padding**,
pas des IoU natives, et ne sont pas comparées aux précédentes valeurs SAM à 1024.
La moyenne par objet passe de 0,1847 au hasard initial à 0,0111 au dernier pas ;
la moyenne des moyennes par photo de 0,2143 à 0,0120. Ces sorties sont mauvaises :
**aucun gain de découpage n’est établi et aucun modèle n’est livré**. Trente-deux
pas ont pour rôle de vérifier la chaîne, pas d’établir convergence, capacité ou
insuffisance de cette architecture. Aucun hyperparamètre ni checkpoint n’est
sélectionné grâce à la validation. Le checkpoint technique reste hors Git.

La prochaine expérience doit geler un apprentissage plus long et ses témoins à
résolution comparable, avant lecture des résultats, avec mesures par prise et
par groupe, petits objets, contours et regroupements. Ne pas modifier la perte
ou l’architecture seulement pour faire remonter ces douze scores de validation.
Le test final reste fermé. Aucun poids tiers téléchargé ni rendu IPR modifié.
Le bilan privé `build-patch_detection/conv-receipt-20261119/index.html` présente
les masques humains reçus, jamais des sorties du modèle entraîné.


### 19 novembre 2026 — Premier apprentissage CPU et préparation CUDA en parallèle

À la demande de l’utilisateur, les plans
[b5-conv-cpu-pilot-plan-v001-1729-20261119T130701Z.json](../raw/b5-conv-cpu-pilot-plan-v001-1729-20261119T130701Z.json) et
[b5-conv-cpu-pilot-plan-v001-2718-20261119T130701Z.json](../raw/b5-conv-cpu-pilot-plan-v001-2718-20261119T130701Z.json)
lancent deux graines de zéro, 1 024 pas chacune, CPU quatre threads, F32, batch1,
Adam 0,001, sans augmentation. Données, architecture et perte inchangées.
Le tirage reste équilibré par prise. La validation aux jalons et au dernier pas
ne choisit pas le checkpoint ; le dernier état est fixé avant calcul. La mesure
train finale doit aider à distinguer manque d’apprentissage et généralisation.
Le programme vérifie en fin que ses sources n’ont pas changé pendant l’étude.
Les résultats complets ne sont pas encore disponibles à cette entrée du journal ;
ne pas confondre le lancement avec un verdict de qualité.

Les [témoins](../raw/b5-conv-baselines-result-v001-20261119T131040Z.json) calculent 48 états : luminance,
couleur, combiné et SAM 2.1 tiny pour les 12 objets de validation, mêmes RGB,
proportions/padding 512 et clics que le modèle. Le padding est inconnu dans les
métriques, seuils classiques 0,08/0,12 inchangés, SAM choisi par son score interne.
Ces mesures remplacent, pour ce comparatif, les anciennes valeurs de 9440 à 1024 ;
les grilles différentes ne sont pas mélangées. Les poids SAM déjà autorisés et
leur empreinte sont conservés, sans téléchargement supplémentaire.

Un environnement GPU indépendant est installé avec PyTorch 2.9.1+cu128,
torchvision 0.24.1+cu128 et les dépendances du banc, depuis les distributions
[officielles](https://pytorch.org/get-started/previous-versions/#v291).
L’environnement CPU qui calcule n’est pas modifié. Le
[contrôle synthétique](../raw/b5-conv-cuda-qualification-v001-20261119T131134Z.json) mesure des sorties concordantes
(écart maximal 7,45×10⁻⁸), mais **échoue au seuil initial de concordance des gradients**.
Le biais `decoder.2.2.bias` porte l’écart : maximum environ 4,4×10⁻⁵,
norme relative L2 0,00103. Ce constat négatif reste conservé ; aucun seuil n’est
modifié pour fabriquer un succès. Un [contrôle F64](../raw/b5-conv-cuda-gradient-diagnostic-v001-20261119T131339Z.json)
séparé, sur un petit tenseur, concorde à moins de 10⁻¹⁰ en sortie et gradients.
Il appuie une explication numérique, sans prouver une identité des mises à jour
FP32 sur toute taille d’image.

Le [programme partagé sur CUDA](../raw/b5-conv-cuda-runner-result-v001-20261119T131431Z.json) termine néanmoins
son essai fonctionnel d’un pas réel avec entrée, gradients, optimiseur et sauvegarde.
L’exécution est donc disponible ; la parité stricte des trajectoires CPU/GPU reste
non validée. Le probe mesure cinq passages avant GPU chauffé de 0,0231 à 0,0241 s
sur 512×512, pic mémoire GPU allouée 579 371 520 octets ; ce sont des contrôles
synthétiques, pas une estimation garantie d’un apprentissage complet.

Le calcul CPU continue sur CPU avec les réglages figés. Aucun modèle n’est proposé
pour IPR à ce stade. Les masques sources, la réserve finale et les travaux des
autres agents restent intacts. Rapport, plans et preuves sont conservés localement ;
aucun push, fusion ni tag n’est demandé ou effectué.


L’analyse finale est préparée dans `tests/summarize_conv_segmentation.py` :
refus d’une graine incomplète, contrôle du même manifeste et des mêmes objets,
agrégation par objet, par prise puis par groupe de prises. Deux tests vérifient
qu’une photo portant dix objets ne compte pas pour dix photos et que les états
dupliqués ou les scores indéfinis sont refusés. Les deux graines ne sont pas
traitées comme deux corpus indépendants. Cette synthèse sera produite seulement
après les deux calculs terminés ; aucun verdict n’est inféré d’une courbe partielle.


Point de suivi du lancement : la graine 1729 termine ses 1 024 pas en 756,81 s ;
la graine 2718 démarre ensuite. Le bilan de qualité attend les deux états finaux.
Un contrôleur léger local surveille les fichiers de résultats puis lance la
synthèse fixe automatiquement, sans intervention de l’utilisateur ni attente
active de l’agent. Il s’arrête après 40 minutes au maximum ou si un résultat est
incomplet. Journal :
`build-patch_detection/conv-cpu-pilot-20261119/finish-pilot.log`.
Il ne ferme aucune application et ne programme aucune mise en veille.


### 19 novembre 2026 — Résultats complets : v001 non retenu, portée des clics à revoir

Les deux graines ont terminé sans erreur : 1 024 pas en 756,81 s pour 1729 et
691,31 s pour 2718, soit **24 min 08 s de calcul cumulé**. Pics des processus :
environ 1,34 et 1,35 Gio, sous le budget de 3 Gio. Le contrôleur a produit la
[synthèse canonique](../raw/b5-conv-cpu-pilot-summary-v001-20261119T130701Z.json) après les deux résultats.
Il ne reste pas d’apprentissage actif de cette campagne ; les serveurs Python
de l’annotateur peuvent rester ouverts indépendamment.

Toutes les valeurs suivantes utilisent le **dernier état à 1 024 pas**, fixé avant
calcul, et les mêmes 12 objets de cinq photos/quatre groupes de validation.
Les pixels incertains et le padding sont exclus. La grille est 512, pas native.

| Méthode | IoU moyenne par objet | Moyenne des moyennes par photo | Moyenne des moyennes par groupe |
| --- | ---: | ---: | ---: |
| CNN v001, graine 1729 | 0,346 | 0,364 | 0,336 |
| CNN v001, graine 2718 | 0,093 | 0,092 | 0,083 |
| Plage de luminance | 0,264 | 0,299 | 0,310 |
| Plage de couleur | 0,294 | 0,330 | 0,318 |
| Couleur + luminance | 0,300 | 0,344 | 0,334 |
| SAM 2.1 tiny, score interne | 0,891 | 0,915 | 0,906 |

**Verdict : aucun des deux checkpoints CNN n’est accepté pour un usage IPR.**
La graine 1729 ne se détache pas clairement du témoin classique combiné et la
2718 reste nettement en dessous. La sensibilité à l’initialisation est forte.
Le dernier état 2718 baisse aussi par rapport au jalon 768 ; ne pas récupérer
ce jalon a posteriori pour présenter la campagne comme un succès. Les quatre
groupes ne justifient ni affirmation de supériorité générale ni test de
significativité convaincant. SAM est en outre préentraîné sur un corpus vaste,
ce qui diffère de notre réseau appris ici depuis zéro.

#### Apprentissage, exposition et biais des références

La moyenne par photo sur les huit prises **train** vaut 0,299 pour 1729 et
0,124 pour 2718. Il n’y a pas de profil global « train très bien ajusté, validation
mauvaise ». Les contenus et difficultés train/validation diffèrent : ces moyennes
n’excluent donc pas une mémorisation locale et ne prouvent pas une cause unique.
Elles déconseillent de conclure immédiatement que seules de nouvelles photos
ou davantage de paramètres seraient nécessaires.

Le [diagnostic d’exposition](../raw/b5-conv-cpu-pilot-diagnostic-v001-20261119T134647Z.json) montre
46 objets vus sur les 47 train dans chaque graine. À 9440, 31 masques sur 32 sont
tirés entre une et neuf fois ; la Prise 17 n’est jamais tirée par 1729, la Prise 02
par 2718. Le tirage équilibré par photo évite le poids excessif de 9440, mais ne
garantit pas la couverture complète des objets. Pour la suite, prévoir des cycles
sans remise par objet à l’intérieur du tour de chaque photo, sans donner à 9440
le poids de 32 photos. Ce changement doit faire partie du prochain plan figé.

Trois références de validation ont une provenance de proposition SAM conservée,
puis une relecture humaine ; le champ de provenance ne mesure pas la quantité de
correction humaine. Ce lien peut favoriser ce témoin. Un
[contrôle descriptif de provenance](../raw/b5-conv-reference-origin-control-v001-20261119T134810Z.json) ne change
pas la cohorte principale : sur les neuf masques sans ce champ de proposition,
répartis sur quatre photos, les moyennes par photo restent 0,343 / 0,074 pour les
CNN, contre 0,453 pour le combiné et 0,907 pour SAM. Le constat défavorable au
prototype subsiste. Ce sous-ensemble n’est pas promu en nouveau test indépendant.

#### Rejeu des images et guidage trop local

Le [rejeu des deux checkpoints](../raw/b5-conv-pilot-review-v001-20261119T134305Z.json) produit les
59 comparatifs, sans nouvel apprentissage. Les IoU recomputées sont identiques
aux résultats finaux sur tous les objets, écart maximal zéro : pas de divergence
observée entre le chemin de mesure et le chemin de visualisation du pilote.
La lecture des planches montre fréquemment une portion de sujet autour des
clics au lieu de la silhouette entière ; la graine 2718 peut même produire
un contour en anneau autour du point. Aucune image modèle n’est corrigée pour
ces planches. Les annotations utilisateur restent intactes.

Une vérification de dépendance est menée sur **une photo train**, sans utiliser
son masque pour placer les points : déplacement d’un positif de (0,2 ; 0,5) à
(0,8 ; 0,5). Les logits ne changent que dans 25 577 pixels sur 262 144 pour 1729,
et 22 188 pour 2718 ; les zones modifiées sont confinées approximativement aux
lignes 191–317. Les 128 premières lignes restent exactement inchangées dans ce
cas. Il s’agit d’un diagnostic de dépendance, pas d’une évaluation de deux objets
correctement cliqués ni d’une borne expérimentale de tous les cas possibles.

Le code v001 injecte des cartes gaussiennes locales dans une suite de convolutions
et de changements d’échelle finis, sans branche de conditionnement global.
Cette conception limite la portée du clic : les parties éloignées d’un grand
sujet ne peuvent pas toutes être pilotées par ce seul signal local. Le premier
prototype préparé par Codex doit corriger cette limite ; ne pas l’attribuer aux
seules annotations. Ce constat ne démontre pas que tous les défauts disparaîtront
avec un conditionnement global ni que le modèle a une capacité suffisante.

Le [contrôle de respect des clics](../raw/b5-conv-click-compliance-v001-20261119T135004Z.json) garde les
positions exactes du chargeur et le seuil 0,5. En validation, 1729 respecte 20
positifs sur 21, 2718 en respecte 16 sur 21, SAM 21 sur 21 ; aucun négatif n’est
présent dans ce lot de validation. Sur train, les positifs respectés sont 50/51
et 35/51, les négatifs 21/23 et 19/23. La cohérence des clics n’est donc pas encore
un contrat garanti. Forcer les points dans la sortie pour améliorer artificiellement
ce compteur ne constituerait pas une amélioration du découpage.

#### Direction recommandée avant un autre apprentissage long

1. Conserver une architecture convolutive et l’encodage d’image réutilisable,
   mais préparer un conditionnement global issu du clic, des caractéristiques
   d’image au point et de sa position, transmis au décodeur sur toute l’image.
   Étudier aussi un contexte d’image plus large ; ne pas simplement augmenter
   le nombre de paramètres du modèle courant.
2. Tester d’abord sur des formes synthétiques à vérité exacte : grand objet
   cliqué loin d’une extrémité et choix entre deux objets. Ces tests qualifient
   l’interface et la portée du guidage, pas la qualité photographique. Les graines
   de test synthétiques restent distinctes de celles d’apprentissage.
3. Exiger une cohérence positive/négative des guides et une couverture sans remise
   des objets train dans le prochain plan, puis figer le pilote avant de consulter
   de nouveau cette petite validation. Ne pas sélectionner des variantes à répétition
   sur les mêmes cinq photos.

**Aucun nouvel apprentissage long n’est lancé par cette analyse.** Les photos et
masques actuels restent utiles pour l’étape suivante ; aucune nouvelle prise n’est
demandée pour diagnostiquer ce défaut de conception. Le GPU est disponible pour
les futurs essais contrôlés, avec la limite numérique CPU/GPU déjà tracée.
La page privée actuelle est
`build-patch_detection/conv-cpu-pilot-20261119/review-20261119T134305Z/index.html`,
également ouverte par `Start-B5-Resultats-CPU.cmd` dans le dossier du pilote.
Elle distingue photo, masque humain, deux sorties CNN et témoin SAM ; les douze
objets de validation sont présentés avant les 47 objets train.


### 19 novembre 2026 — Recommandation implémentée : v002 global, qualification fonctionnelle et pilote photo

L’utilisateur autorise la mise en place de la recommandation. Le modèle courant
est remplacé par `ipr-prompted-conv-v002`, **2 178 273 paramètres**, avec une
pyramide d’image réutilisable, des coordonnées, un contexte convolutif élargi et
un descripteur global des clics transmis au décodeur entier. Le premier modèle
local n’est pas conservé comme chemin d’exécution ; ses preuves et sources restent
historiques dans Git. La perte ajoute un terme de cohérence des clics (poids 0,2),
les deux termes de région étant chacun à 0,4. Aucun point n’est forcé après inférence.
Le sampler conserve l’équilibrage photo et couvre les objets sans remise.

#### Contrôle synthétique prospectif

Les critères sont gelés **avant les résultats** : IoU moyenne ≥0,90, pire cas
≥0,75, rappel des parties de l’objet à au moins 128 pixels du clic ≥0,90,
100 % des positifs et négatifs respectés. Les deux dernières initialisations
1729/2718 doivent passer, sans sélection d’un meilleur jalon. Images 256×256,
rectangles verticaux/horizontaux, une ou deux instances, distracteurs de couleur
identique dans une partie des cas. Le contrôle réservé contient 80 exemples sur
48 scènes (32 paires sur un même RGB et 16 scènes simples), graine 900001 distincte
des flux train `100000+seed`. Ces formes contrôlent la portée et la géométrie,
pas le bruit, les ombres réelles ou la qualité des photographies.

Le [premier essai](../raw/b5-global-prompt-gate-result-v001-20261119T172731Z.json)
s’arrête sur le garde-fou RAM avant les pas d’optimisation. Il est conservé comme
incomplet, jamais présenté comme un échec ou succès de segmentation. Le jeu de
contrôle est ensuite généré en flux plutôt qu’accumulé et la mémoire disponible
sur l’hôte est vérifiée ; les limites et critères ne sont pas relâchés. La
[relance v002](../raw/b5-global-prompt-gate-plan-v002-20261119T173119Z.json) produit le
[résultat complet](../raw/b5-global-prompt-gate-result-v002-20261119T173119Z.json) suivant :

| Graine | IoU moyenne | Pire IoU | Rappel éloigné | Positifs / négatifs respectés |
| --- | ---: | ---: | ---: | --- |
| 1729 | 0,9918 | 0,9456 | 0,9959 | 100 % / 100 % |
| 2718 | 0,9811 | 0,7667 | 0,9910 | 100 % / 100 % |

Les deux dernières sorties passent les critères, sans supprimer le pire cas de
2718 proche du seuil. Durée totale 374,80 s, pic processus 1,505 Gio, mémoire GPU
allouée maximale environ 0,688 / 0,712 Gio. Ceci établit une réussite du contrôle
technique sur des formes simples. Il ne faut pas transformer ces nombres en
performance attendue sur les photos ni en preuve de généralisation.

#### Préparation mémoire et concordance des entrées naturelles

Les images et masques sont conservés compacts, les flottants et cartes gaussiennes
matérialisés à la demande. Le [contrôle d’entrée](../raw/b5-global-prompt-input-concordance-v001-20261119T174033Z.json)
compare les 59 RGB, cibles et guides à la préparation historique : égalité bit à bit
sur chaque tenseur, perte nouvelle finie, couverture de 47/47 objets train pour
chaque graine. L’ancienne préparation est lue ponctuellement depuis Git pour
cette mesure ; aucune option legacy ou deuxième chemin de réseau n’est ajoutée.
Le stockage compact des RGB/masques vaut 61 865 984 octets (~59 Mio), hors cache
source. Les masques utilisateur ne sont pas retouchés.

Les plans d’apprentissage refusent désormais une architecture, une configuration
ou des sources différentes des empreintes gelées ; les analyses refusent de
mélanger deux architectures sous l’étiquette « deux graines ». Trente tests
ciblés passent (modèle, coordonnées/clics, masque incertain, sampler, stockage,
contrats des programmes et séparation des groupes). Un import manquant dans un
nouveau test de stockage a été corrigé avant le lancement des photos. La capture
du code et les résultats antérieurs restent conservés.

#### Pilote photographique GPU, depuis zéro

Les plans [b5-global-prompt-photo-plan-v001-1729-20261119T174237Z.json](../raw/b5-global-prompt-photo-plan-v001-1729-20261119T174237Z.json) et
[b5-global-prompt-photo-plan-v001-2718-20261119T174237Z.json](../raw/b5-global-prompt-photo-plan-v001-2718-20261119T174237Z.json)
fixent deux fois 1 024 pas, batch1, FP32/CUDA, Adam 0,0003, entrée512, aucune
augmentation. Chaque modèle part de zéro : **les poids synthétiques ne sont pas
transférés**. Les 47 objets train/12 validation et le dernier checkpoint sont
conservés, sans sélection de graine, de seuil ou de jalon. Les témoins 512 sont
réutilisés seulement après le contrôle d’égalité des entrées.

Les deux runs sont terminés sans erreur en 210,82 et 207,23 s, soit **6 min 58 s**
cumulés, pics processus ~1,536 et 1,560 Gio. La
[synthèse v002](../raw/b5-global-prompt-photo-summary-v001-20261119T175041Z.json) donne :

| Configuration | IoU moyenne par objet, validation | Moyenne par photo, validation | Moyenne par photo, train |
| --- | ---: | ---: | ---: |
| v001, 1729, historique CPU | 0,346 | 0,364 | 0,299 |
| v001, 2718, historique CPU | 0,093 | 0,092 | 0,124 |
| v002 global, 1729, GPU | 0,108 | 0,116 | 0,257 |
| v002 global, 2718, GPU | 0,160 | 0,158 | 0,318 |

Le témoin combiné reste à 0,344 par photo et SAM à 0,915 sur la validation.
**Verdict photographique : pas de gain validé, aucun modèle retenu pour IPR.**
La première graine régresse, la seconde monte depuis un niveau très faible ;
ces deux résultats ne constituent pas une amélioration robuste. Les scores train
restent faibles eux aussi. Le diagnostic de portée locale est corrigé comme
capacité technique, mais n’expliquait pas seul les défauts photographiques.

Les modifications sont groupées (contexte, modulation, coordonnées, perte,
sampler, taux d’apprentissage et backend) ; ne pas attribuer causalement les
variations à la seule branche globale. Les cinq photos/quatre groupes de validation
sont déjà exposés ; aucune revendication de qualification indépendante n’est faite.
Le test final reste fermé, aucune nouvelle annotation n’est demandée à ce stade.
La prochaine vérification utile est un ajustement sur un petit lot **train** connu
pour distinguer capacité d’apprentissage, optimisation et transfert au naturel,
avant une nouvelle série de variantes sur la même validation. Aucun troisième
apprentissage photographique n’est lancé automatiquement après ce verdict.

Une page privée regroupe les 80 cas synthétiques, du moins bon au meilleur, et
les résultats photo clairement séparés :
`build-patch_detection/global-prompt-v002-20261119/review/index.html`
(lanceur `Start-B5-Global-Prompt.cmd`). Elle ne présente pas les rectangles comme
une réussite du découpage photographique. Les sources et preuves sont consignées
localement, sans push, fusion ni tag. Aucun code de production n’est modifié.


## Vérification sur une seule photo train et reprise après coupure — 19 novembre 2026

Une coupure électrique a redémarré le poste pendant la préparation du diagnostic,
avant son lancement. Les empreintes des deux checkpoints photographiques v002
précédents ont été recalculées et correspondent aux preuves existantes.

Le contrôle apprend deux personnes distinctes, à gauche et à droite sur IMG_3875,
depuis le même RGB et des guides différents. Les deux masques sont des références
humaines train ; aucun pixel de validation ou de test final n'est chargé. Le
modèle v002 reste inchangé : 2 178 273 paramètres, FP32/CUDA, TF32 désactivé,
Adam à 0,0003, batch de 2, entrée 512 × 512, deux graines initialisées de zéro,
1 024 pas chacune, sans augmentation. Le critère fixé avant calcul est une IoU
d'au moins 0,95 pour chacun des deux masques avec tous les clics respectés.

Les sauvegardes alternées toutes les 128 étapes utilisent un fichier temporaire,
flush/fsync puis remplacement atomique. Le verrou de processus exclut deux
écrivains concurrents. Une reprise vérifie plan, sources et modèle ; un slot
corrompu peut être remplacé par le slot valide précédent. Un échec pendant une
mise à jour n'écrase pas ces sauvegardes par un état partiel de l'optimiseur.
Ces précautions réduisent le travail perdu sans garantir l'intégrité du disque.
Sept tests passent pour cette étape.

### Résultats du diagnostic train

| Graine | IoU moyenne | IoU minimale | Durée active |
| --- | ---: | ---: | ---: |
| 1729 | 0,9839 | 0,9825 | 351.43 s |
| 2718 | 0,9893 | 0,9877 | 348.38 s |

Les deux essais passent, tous les clics positifs fournis sont respectés. Aucun
clic négatif n'était fourni dans ce petit contrôle. Les prédictions sauvegardées
ont été comparées aux masques train : leurs IoU sont exactement reproduites.
Les pics processus sont d'environ 1,54 Gio, le pic CUDA alloué de 1,28 Gio.
La [synthèse canonique](../raw/b5-conv-train-fit-summary-v001-20261119T184240Z.json) conserve les mesures et empreintes.

Le modèle sait ajuster deux cibles guidées sur une même photo ; il ne s'agit pas
d'une qualification sur de nouvelles scènes. Les gradients sont finis et non nuls
dans les six groupes instrumentés. Une saturation des coefficients avant tanh
est observée (72,8 % et 45,6 % à |coefficient| ≥ 3), sans démonstration qu'elle
cause les échecs du pilote. Les annotations restent inchangées.

## Apprentissage prolongé sur le corpus figé — 19 novembre 2026

L'utilisateur autorise deux graines de 8 192 pas, en 512 × 512, batch de 2,
avec les 47 masques train de huit photos. Modèle, perte et Adam à 0,0003 restent
inchangés ; les poids du petit contrôle ne sont pas transférés. Les deux graines
repartent de zéro, sans augmentation. Le train est mesuré aux pas
0/1 024/2 048/4 096/8 192 ; les douze masques de validation sont évalués une seule
fois après fixation du dernier état. Le test final reste fermé.

Chaque graine représente 16 384 présentations. Le tirage donne un tour à chaque
photo puis parcourt ses objets sans remise : l'exposition attendue va de 64 à
2 048 par masque, pas uniformément 349. Les comptes effectifs sont vérifiés.
Le batch de 2 diffère du batch de 1 du pilote historique : la durée n'est pas
le seul facteur modifié par rapport à ce dernier.

Vingt-cinq tests passent avant lancement. Les sauvegardes restent toutes les
128 étapes, avec reconstruction exacte du sampler à la reprise. Budget de
sécurité par graine : 90 minutes actives, superviseur à 100 minutes murales,
processus ≤ 3 Gio, CUDA alloué ≤ 4 Gio et RAM globale < 92 %.

### Résultats des deux graines longues

Les deux essais terminent sans erreur en 94 min 16 s actives cumulées.
Les pics processus sont d'environ 2,01 Gio, le pic CUDA de 1,28 Gio. Les plans,
sources et checkpoints sont contrôlés par empreinte ; les agrégations sont
recalculées depuis les intersections/unions canoniques.

| Graine | Train, moyenne par photo | Train, moyenne par objet | Validation, moyenne par photo |
| --- | ---: | ---: | ---: |
| 1729 | 0,7723 | 0,5630 | 0,1855 |
| 2718 | 0,8369 | 0,5712 | 0,2627 |

La [synthèse](../raw/b5-conv-duration-summary-v001-20261119T204144Z.json) conserve les courbes train complètes.
Les scores ne sont pas monotones : la graine 2718 passe de 0,8756 par photo train
à 4 096 pas à 0,8369 à 8 192 pas. Aucune validation intermédiaire n'a servi à
retenir un autre état. Une seule cible de validation sur douze atteint 0,5 d'IoU
dans chaque graine ; les clics d'une cible de 6V1A9240 ne sont pas tous respectés.

La photo 6V1A9440 porte 32 des 47 masques mais reçoit le même nombre total de
présentations qu'une photo à un objet : ses masques ne sont vus que 64 fois chacun,
contre 512 à 2 048 fois ailleurs. Leur moyenne IoU reste 0,4629/0,4295. Cette
association ne prouve pas une causalité : les petits objets et leurs formes sont
aussi plus difficiles. Le manque d'exposition justifie un contrôle apparié.

## Rééquilibrage court — 19 novembre 2026

Deux continuations par graine repartent des mêmes parents à 8 192 pas, avec les
mêmes poids, moments/compteur Adam et RNG. Chaque continuation ajoute 1 024 pas,
en 512 × 512, batch de 2, Adam à 0,0003, sans augmentation. Le témoin poursuit
exactement le tirage par photo. Le mélange associe à chaque batch un tirage par
photo et un tirage par cycle mélangé de tous les objets sans remise. Les flux
peuvent tirer le même objet ; les doublons sont comptés.

Les masques d'escalade reçoivent 25–26 présentations chacun dans le mélange contre
8 dans le témoin. Le maximum sur les autres objets passe de 256 à 150. Les scores
train initiaux doivent reproduire exactement les 47 scores du parent, sinon le
run refuse de continuer. Le train est mesuré à 0/512/1 024, la validation au
dernier état seulement. Vingt-neuf tests passent avant calcul.

Le critère exploratoire fixé avant lancement exige, pour les deux graines,
un gain moyen d'au moins 0,02 sur 9440 et une perte moyenne ne dépassant pas 0,03
sur les sept autres photos train. Il ne qualifie pas la généralisation.

### Résultats du rééquilibrage

Les quatre runs terminent sans erreur en 25 min 10 s. Init, exposition, séquences
et empreintes sont vérifiées. Le [JSON canonique](../raw/b5-conv-sampling-summary-v001-20261119T211709Z.json)
conserve les scores complets et les contrastes.

| Graine | Gain IoU sur 9440, mixte − témoin | Variation sur les autres photos train | Critère train |
| --- | ---: | ---: | --- |
| 1729 | 0,0620 | -0,0094 | atteint |
| 2718 | 0,1846 | 0,0029 | atteint |

Les clics train sont respectés aux quatre derniers états. Le mixte 2718 avait un
clic non respecté au jalon 512, qui n'a pas été choisi à la place du dernier état.
Les deux graines concernent la même photo 9440, pas deux scènes indépendantes.

Le mixte donne 0,1558/0,2287 en validation contre 0,1377/0,2097 pour les témoins,
mais reste sous les parents (0,1855/0,2627). Le tirage mixte est conservé comme
candidat d'apprentissage ; le modèle n'est pas qualifié pour IPR.

## Taux réduit et géométrie — 19 novembre 2026

Après autorisation utilisateur, le mélange photo/objet est conservé. Le bras A
réutilise les résultats mixtes précédents à Adam 0,0003, sans augmentation.
B utilise 0,0001, sans augmentation ; C utilise 0,0001 avec miroir horizontal
et translations entières de −32 à +32 pixels. B−A mesure le taux, C−B la géométrie
au taux réduit ; l'interaction complète taux × géométrie n'est pas étudiée.

Les quatre nouveaux runs ajoutent chacun 1 024 pas depuis les mêmes parents
8 192 pas, pas depuis une continuation choisie pour ses scores. Les moments et
le compteur Adam sont conservés ; seul le taux est remplacé. Le train est mesuré
à 0/512/1 024 ; la validation n'est pas transformée et reste évaluée à la fin.

RGB, masque et guides subissent la même carte, sans interpolation. Le remplissage
est inconnu (128), jamais une vérité négative. Un candidat est refusé s'il perd
un pic de clic ou plus de 20 % de l'objet ; après huit refus, retour à l'identité.
Les tirages sont déterministes depuis graine/pas/position dans le batch, avec
traces par exemple. Il n'y a ni rotation verticale, ni zoom, ni variation de couleur.
Les transformations ne créent pas de nouvelles scènes indépendantes.

Trente-trois tests passent et 188 transformations sont contrôlées sur les 47
masques train, sans pixels de validation. L'erratum canonique
`b5-conv-geometry-metadata-correction-v001-20261119T212432Z.json` signale le texte
`augmentation: none` hérité à tort. Le champ exécuté est `augmentation_mode`,
correctement fixé à `flip_translate` pour C et à `none` pour B. Les plans
originaux sont conservés sans écrasement.

### Résultats taux et géométrie

Les quatre runs terminent sans erreur en 25 min 19 s. Les scores initiaux,
séquences d'objets, comptes d'exposition et empreintes sont vérifiés. Le taux
effectif est bien 0,0001 à chaque pas. Chacun des deux bras C consigne 2 048
géométries : 980/998 miroirs, 34/38 candidats refusés et aucun repli identité.

| Graine | Variante | Train, moyenne par photo | Validation, moyenne par photo |
| --- | --- | ---: | ---: |
| 1729 | low_lr | 0,9419 | 0,1381 |
| 1729 | low_lr_geometry | 0,8647 | 0,1800 |
| 2718 | low_lr | 0,9397 | 0,2269 |
| 2718 | low_lr_geometry | 0,9167 | 0,3213 |

La [synthèse](../raw/b5-conv-geometry-summary-v001-20261119T215248Z.json) conserve les détails. Le taux réduit
améliore l'ajustement train mais pas la validation face au témoin (−0,0177/−0,0018).
La géométrie au taux réduit gagne 0,0419/0,0944 sur B, sur quatre photos sur cinq
pour chaque graine. IMG_6556 régresse pour 1729 et 6V1A0435 pour 2718 ; le progrès
ne vaut pas pour toutes les scènes. Tous les clics de validation sont respectés
dans C1729 mais une cible échoue encore dans C2718.

C donne 0,1800/0,3213 contre 0,1855/0,2627 pour les parents 8 192 pas : un signal
exploratoire favorable à la géométrie, pas une qualification robuste. Aucun état
intermédiaire ni seule graine favorable n'est retenu. La validation est déjà
exposée à plusieurs études ; le test final reste fermé.

## Relecture de Claude et direction — 19 novembre 2026

La revue locale de Claude confirme les agrégations et souligne la faible diversité
du train, l'exposition répétée de la validation et le besoin de métriques de
contour et de résolution native. Elle propose l'affinage de SAM 2.1 tiny puis,
si nécessaire, la distillation vers un CNN léger. Ces propositions ne constituent
pas une autorisation de téléchargement, de remplacement du moteur ou de promotion
des pseudo-masques en vérité humaine. Le corpus trop restreint est une limite
majeure, sans exclure tout défaut d'architecture ou garantir qu'un affinage suffise.

Les ajouts documentaires depuis la coupure ont subi une perte d'accents dans le
passage PowerShell vers Python. Ils sont régénérés ici depuis les JSON canoniques
et le protocole, en UTF-8 explicite ; l'ancien texte est conservé comme preuve
privée. Aucune mesure ni mémoire JSON n'est réécrite.

## Continuation nocturne du CNN — 19 novembre 2026, lancement autorisé

L'utilisateur demande explicitement un apprentissage long, avec dix heures au
maximum. Les deux graines continuent leurs parents C à 1 024 pas, sans choisir
la graine au meilleur score. Chaque continuation prévoit **40 960 nouveaux pas**,
512 × 512, batch de 2, mélange photo/objet, géométrie inchangée et Adam constant
à 0,0001. Les poids, moments/compteur Adam et RNG sont conservés. Sampler et
géométrie poursuivent leurs séquences à l'offset 1 024, sans recommencer les mêmes
tirages. Chaque run présente 81 920 objets (1 031 à 5 991/5 992 par masque selon
la graine). Le train contient toujours huit photos : davantage d'étapes ne crée
pas de diversité réelle.

Les plans ci-dessous figent la provenance, les empreintes, les expositions et
l'arrêt. Les sources sont gelées et une copie de preuve est conservée sous le
dossier privé de campagne, sans moteur historique sélectionnable.

- [Plan graine 1729](../raw/b5-conv-overnight-plan-v001-1729-20261119T220655Z.json)
- [Plan graine 2718](../raw/b5-conv-overnight-plan-v001-2718-20261119T220655Z.json)

Le train est évalué au départ puis à 1 024/4 096/8 192/16 384/24 576/32 768/40 960
nouveaux pas. La validation est évaluée seulement au dernier état fixé, sans choix
de checkpoint, de seuil, de graine ou d'arrêt fondé sur elle. Le test final reste
fermé. Une coupure de sécurité sera rapportée comme un essai incomplet, jamais
comme une convergence ou une qualification.

Trente-sept tests passent avant lancement, dont arrêt et récupération d'un
processus supervisé, budget global et poursuite exacte du sampler. Checkpoints
alternés toutes les 128 étapes. Les limites restent 3 Gio de processus, 4 Gio CUDA
alloué et RAM globale < 92 %. Budget actif de 4 h 50 par graine, watchdog au plus
5 h par run, avec **une échéance globale commune de dix heures**, évaluations et
terminaison comprises. Le superviseur indépendant réserve du temps pour tuer
seulement ses processus et ne lance pas de run après l'échéance.

Le lancement a lieu le 19 novembre à 23 h 06, heure de Paris ; arrêt global au
plus tard le **20 novembre à 09 h 06**. Durée attendue : environ 8 h 30 pour les
deux graines, sans garantie de convergence ni de progrès sur de nouvelles photos.
La première graine reproduit exactement les 47 scores du parent avant de démarrer.
Le suivi privé est indiqué par `build-patch_detection/overnight-current.txt` :
`runner-status.json`, journaux par graine et `progress.json`. Un `cancel.flag`
dans le parent arrête proprement le run actif puis la chaîne. Les modèles
précédents, sources et annotations sont préservés. Aucun SAM n'est entraîné dans
cette campagne, aucun nouveau poids tiers n'est téléchargé, aucun push/fusion/tag
ni mise en veille automatique n'est prévu.


### Résultats de la continuation nocturne — 20 novembre 2026

Les deux graines terminent les **40 960 pas supplémentaires** sans erreur, aux
derniers états fixés avant calcul. La chaîne est close à **07 h 21, heure de
Paris**, après **8 h 14 min 32 s** murales, avant l'échéance de 09 h 06. Les temps
actifs cumulés valent 8 h 14 min 20 s. Les pics processus sont de 2,12/2,12 Gio,
le pic CUDA alloué de 1,28 Gio. Les ressources de l'expérience sont libérées.

La [synthèse canonique](../raw/b5-conv-overnight-summary-v001-20261120T090836Z.json) conserve les scores par objet/photo,
les courbes, les contrastes avec les parents et les preuves de provenance.
Empreintes des parents, plans, manifestes, sources et checkpoints vérifiées ;
les 47 scores initiaux reproduisent exactement les parents. Chaque graine reçoit
81 920 présentations et 81 920 géométries, avec les expositions prévues et Adam
effectivement à 0,0001 à tous les pas. Aucun repli à l'identité ; 1 492/1 505
candidats géométriques sont rejetés. Les agrégations et IoU sont recalculées
depuis les intersections/unions enregistrées, sans nouvelle inférence native.

| Moyenne IoU | Graine 1729 | Graine 2718 |
| --- | ---: | ---: |
| Train par photo, parent court | 0,8647 | 0,9167 |
| Train par photo, après la nuit | 0,9791 | 0,9708 |
| Train par objet, après la nuit | 0,9577 | 0,9494 |
| Masques d'escalade 9440, après la nuit | 0,9464 | 0,9393 |
| Validation par photo, parent court | 0,1800 | 0,3213 |
| Validation par photo, après la nuit | 0,1732 | 0,3264 |

**Verdict : ajustement train élevé, pas de progrès utile de généralisation.**
Les variations finales de validation face aux parents sont −0,0068 et +0,0051,
malgré l'importante progression sur les photos apprises. Tous les 47 masques train
dépassent 0,5 d'IoU pour les deux graines et leurs clics sont respectés au dernier
état. En validation, aucune cible sur douze ne dépasse 0,5 pour 1729, deux sur
douze pour 2718 ; le même objet ne respecte pas tous ses clics dans les deux cas
(`39ea193ae8b64449b15daf533c9bdb2b`, sur 6V1A9240).

Les écarts par photo sont mixtes : la première graine régresse fortement sur
6V1A8983 ; la seconde progresse sur IMG_6556 et 6V1A0278 mais régresse ailleurs.
Le meilleur score train intermédiaire de 2718 à 24 576 pas n'est pas retenu à
la place du dernier état ; aucune validation intermédiaire n'a été calculée.
Un clic train manquait au jalon 4 096 de 2718, puis est respecté au dernier état.

La campagne apporte une réponse à l'hypothèse du sous-entraînement : sur ce
prototype et ce corpus, davantage de pas avec rééquilibrage et géométrie suffit
pour ajuster les contours connus, sans résoudre les scènes tenues à l'écart.
Cela ne démontre pas que toute architecture CNN échouerait, ni que la seule
taille du réseau ou la seule quantité de données explique tout. La validation
de cinq photos reste exposée et les scores sont sur la grille 512 avec padding,
pas en résolution native ni en qualité des contours à 2 pixels.

**Recommandation : ne plus prolonger cette même trajectoire sur huit photos.**
Préparer la comparaison d'un modèle préentraîné adapté au domaine (piste SAM de
la revue de Claude) et, si un modèle propre léger reste souhaité, une distillation
avec des données plus variées et des cibles pseudo-annotées explicitement séparées
de la vérité humaine d'évaluation. Il faudra de nouveaux découpages indépendants :
les références déjà vues en train ne deviennent pas rétroactivement des tests.
Cette recommandation ne vaut pas lancement, nouveau téléchargement, changement
du moteur ou promotion de pseudo-masques en références humaines.

Tous les checkpoints et les JSON sont conservés ; aucun modèle n'est retenu pour
IPR, aucun nouvel apprentissage n'est lancé, aucun test final n'est ouvert et
aucune publication, fusion, création de tag ou mise en veille n'est effectuée.


## Préparation du transfert après le bilan nocturne — 20 novembre 2026

À la demande de l'utilisateur, la suite est préparée sans relancer le CNN ni
entraîner SAM sur des photos. [Inventaire](../raw/b5-segmentation-transfer-inventory-v001-20261120T091434Z.json) : 119
cas de catalogue, dont 23 dans des groupes train déjà exposés, 41 candidats
d'extension train/21 groupes, 23 dans l'ancienne validation exposée, 12 candidats
validation/6 groupes et 20 photos test/10 groupes verrouillées. Aucun catalogue,
pixel ni état d'annotation n'est modifié. Les noms des sources test sont masqués
dans la liste de travail. Le contrôle couvre l'exposition du pilote connu, pas
un historique visuel universel ni tous les quasi-doublons.

L'[inventaire des sources disponibles](../raw/b5-transfer-source-availability-v001-20261120T091854Z.json) compte,
sans décodage, 1 693 CR2/851 CR3 dans Pictures et 174 CR2/64 CR3 sous E:/DCIM.
D:/DCIM n'est pas accessible lors de ce relevé. Ces nombres sont des fichiers,
pas des scènes indépendantes, et ne certifient ni origine ni éligibilité train.
Les chemins détaillés restent dans une liste privée hors Git ; aucune photo
n'a été transmise. Les conversions, doublons et rafales devront être regroupés.

Le support SAM du GPU isolé est installé depuis les sources locales et les
dépendances Python épinglées. Le réseau du sandbox a d'abord refusé l'accès à
l'index de paquets ; la même installation a réussi via l'autorisation technique
accordée, sans nouveau téléchargement de poids et sans modifier l'environnement
CPU ou les dépendances des autres worktrees. `pip check` ne trouve pas de conflit ;
Torch reste 2.9.1+cu128. Les poids locaux sont vérifiés par SHA-256.

La [sonde synthétique](../raw/b5-sam-transfer-feasibility-v001-20261120T091646Z.json) effectue un seul passage
avant/arrière et **zéro mise à jour de poids**, sans photo source ni test :
4 221 329 paramètres dégélés sur 38 962 498, gradients attendus finis/non nuls,
encodeur image sans gradient. Pic alloué CUDA 0,58 Gio et processus 1,60 Gio.
Ce résultat ne mesure pas la qualité ni le coût complet d'un futur entraînement.
Sept tests unitaires ciblent le gel et les garde-fous de partitions.

Le [plan canonique](../raw/b5-transfer-preparation-plan-v001-20261120T092313Z.json) définit : T0 faisabilité synthétique
terminée ; T1 contrat photographique sur train, à réaliser ; T2 comparaison fixe
SAM intact/adapté, conditionnée aux nouvelles partitions et annotations ; T3
distillation pilote séparée. Les 47 masques humains existants restent train.
Le lot proposé de validation comporte douze photos et 24–36 nouveaux masques
manuels ; le guide donne les fichiers et gestes exacts. La réserve finale reste
fermée. Aucun nouveau corpus n'est déclaré qualifié, aucun modèle n'est livré,
aucune campagne d'apprentissage photographique ni génération de pseudo-masques
n'est lancée. Les exports et raccordements moteur restent à coordonner ensuite.


## T1 : contrôle photographique des têtes SAM — 20 novembre 2026

L'utilisateur autorise le processus prévu. Deux masques humains train de personnes
sur IMG_3875 sont utilisés, avec deux ordres opposés de présentation (1729/2718),
pas deux initialisations aléatoires des poids SAM. Chaque essai effectue 128 pas,
batch de 1, encodeur gelé, requêtes et image dans le repère officiel 1024,
AdamW à 1e-5 avec décroissance 0,01. Aucune augmentation dans ce contrôle.
La perte supervise le masque unique et la meilleure des trois branches multiples,
plus les scores d'IoU des quatre branches. La vérité sert uniquement à la perte
d'apprentissage ; la sortie notée est choisie par le score prédit, jamais par
son accord avec le masque humain.

Avant toute mise à jour, les coordonnées, logits bas niveau, scores et logits
natifs de l'adaptateur reproduisent **exactement** le prédicteur SAM officiel,
pour le mode unique et les trois propositions. Les projections haute résolution
restent dans le graphe de gradient, après les caractéristiques brutes gelées.
Les gradients attendus sont finis/non nuls à chaque pas, y compris la tête de
score ; les paramètres gelés sont vérifiés bit à bit inchangés à la fin. Les
têtes changent et les fichiers finaux sont relus avec `weights_only=True`,
leurs tenseurs étant vérifiés exactement contre l'état mémoire.

La première tentative v001 a atteint 128 mises à jour, mais la relecture sécurisée
a refusé un scalaire NumPy contenu dans les métriques du checkpoint. Il s'agit
d'un défaut de sérialisation du banc, pas d'une anomalie des images. La preuve
incomplète est conservée. Un test reproduit le défaut ; les métriques sont
converties en scalaires Python avant stockage. Le lecteur n'est ni affaibli ni
enrichi d'un chargement non sécurisé. Les deux essais v002 répètent le contrôle
borné, avec le même contrat de calcul et les nouvelles empreintes figées.

La [synthèse canonique](../raw/b5-sam-photo-fit-summary-v001-20261120T094127Z.json) conserve plans et résultats.
Les deux essais v002 terminent sans erreur en **27,68 s actives cumulées**
(34,73 s pour la chaîne complète). Pics processus environ 1,96 Gio, CUDA alloué
2,02 Gio, sous les limites prévues. Les checkpoints ne contiennent que les têtes
et l'état optimiseur ; ils exigent toujours le checkpoint SAM de base et son
empreinte, et ne constituent pas des exports de production autonomes.

| Ordre | Cible | IoU native initiale | IoU native finale | F-score contour natif final, rayon carré 2 px |
| --- | --- | ---: | ---: | ---: |
| 1729 | f66dad97 | 0.0684 | 0.9764 | 0.2997 |
| 1729 | 028bffd6 | 0.3333 | 0.9755 | 0.1975 |
| 2718 | f66dad97 | 0.0684 | 0.9765 | 0.2994 |
| 2718 | 028bffd6 | 0.3333 | 0.9757 | 0.1982 |

Les clics sont respectés aux derniers états. Le bon ajustement des deux régions
connues ne certifie pas les bords natifs : les F-scores à deux pixels restent
nettement inférieurs aux IoU de surface. Les sorties natives sont des logits
interpolés depuis 256 × 256, pas une nouvelle étape de raffinement. Le masque
primaire est choisi parmi quatre candidats ; ne pas comparer ces scores à une
ancienne mesure à trois candidats ou sur une autre résolution.

**T1 technique réussi, aucune généralisation validée.** Aucune photo de validation
ou de test n'a été ouverte par l'apprentissage. T2 reste conditionné à la revue
des groupes et aux nouveaux masques humains ; aucun ajustement des 47 masques
complets ni aucune distillation n'est lancé automatiquement après T1.


## Audit des sources et correction par événement — 20 novembre 2026

L'audit automatique lit 99 sources non test, sans erreur, en 72,47 s. Empreintes,
orientation/ICC normalisés et dHash64 (seuil de signalement fixé à six bits) ne
signalent aucun conflit d'identité ni paire à examiner dans ce périmètre.
Les dates EXIF originales des douze candidates initiales sont présentes et
conformes aux groupes déclarés. Aucune source test n'est ouverte et aucun modèle
n'est appliqué aux candidates par cet audit. **Ce résultat ne prouve pas
l'indépendance des événements**, ni l'absence de tout recadrage apparenté.
Les deux images lunaires du même soir sont visuellement voisines sans dépasser
ce seuil : elles étaient déjà groupées ensemble, et illustrent la limite du
détecteur automatique, pas deux observations indépendantes.

La question de contexte à l'utilisateur change la répartition logique : les
photos du 60D du 5 au 15 octobre 2025 forment un seul voyage ; les séries R6 III
des 5 et 12 août 2026 sont distinctes. Le voyage comporte **19 cas** : neuf train,
huit validation et deux test. Une politique d'événement donne la priorité à la
réserve : les 17 cas non test sont **quarantainés pour la phase transfert**,
les deux test restent verrouillés. Aucun fichier ni ancienne affectation n'est
déplacé ou réécrit. Le pilote CNN/T1 n'a appris sur aucun cas de ce voyage selon
ses manifestes ; l'historique complet des autres bancs reste à vérifier, sans
certification rétroactive de la réserve.

La [nouvelle liste canonique](../raw/b5-transfer-event-safe-worklist-v002-20261120T095244Z.json) conserve la confirmation,
l'overlay, les empreintes et le catalogue d'annotation filtré. Les candidats train
supplémentaires passent de 41 à **32** après retrait des neuf cas du voyage.
Les huit candidates validation du voyage sont remplacées par huit JPEG déjà
présents : 26 janvier 2025, 25 décembre 2025, 20 janvier 2026 et 26 avril 2026,
deux images par date, sélectionnées par quartiles temporels puis inspection
des seules sources. Un groupe d'éclipse du 29 mars, examiné sans modèle, n'est
pas retenu pour ce premier lot de contours lisibles. Ce n'est pas une sélection
selon des performances du candidat. L'inventaire de métadonnées plus large trouve
501 JPEG hors groupes du catalogue, sans en faire 501 scènes indépendantes.

La nouvelle comparaison de signatures avec les sources précédentes non
quarantainées ne signale pas de conflit ; l'indépendance événementielle des
remplaçantes reste néanmoins à confirmer. La vue d'annotation est limitée aux
douze candidates, sans test ni ancienne photo du voyage. Le backend refuse toute
proposition ou import SAM pour les cases `manual_only`, avec tests de garde.
Les annotations existantes sont conservées ; aucun masque nouveau n'est créé
ou déclaré humainement relu par l'agent. Le guide propose les intentions d'environ
24 masques, sans forcer un objet invisible à satisfaire ce nombre.

**T1 est terminé ; T2 attend les nouvelles références humaines et la confirmation
des groupes.** Aucun apprentissage complet, aucune distillation, aucun export
ONNX ni raccordement du moteur n'est lancé automatiquement. Le code reste sur
la branche d'étude et aucune publication ou fusion n'est effectuée.


## Préannotation par lecture visuelle — 20 novembre 2026

À la demande explicite de l'utilisateur, Codex a examiné les douze candidates
et préparé **25 brouillons** : douze personnes, quatre régions de ciel, trois de
mer, deux jetées, deux silhouettes d'arbres et deux régions rocheuses.
La scène côtière 8379 contient quatre personnes visibles : l'intention initiale
de deux personnes est corrigée avant toute évaluation. Le sol de galets n'est
pas fabriqué pour atteindre un quota : l'étendue parmi rochers et sacs reste
à définir humainement.

La géométrie provient de la lecture visuelle d'aperçus de 1 100 pixels, puis
de polygones rasterisés aux dimensions natives, avec trous, exclusions entre
personnes et bandes incertaines. Pour les arbres nocturnes, un seuil local de
couleur est appliqué dans des régions dessinées ; le ciel est leur complément
ternaire. Ce ne sont ni des sorties SAM, ni des masques générés par un outil
de création d'images. La lecture se fait dans cette session d'assistance ; aucun
appel d'inférence distinct ni envoi supplémentaire à un service tiers. La version
exacte des poids du modèle conversationnel n'est pas accessible et n'est pas
inventée dans la provenance.

**Limite : une taille native n'est pas une précision native.** Cheveux, doigts,
chaussures, branches, petits ouvrages, seuils sombres et étendues des régions
demandent une correction humaine au zoom. L'inspection des aperçus par l'agent
ne constitue ni une mesure de justesse ni une relecture indépendante.

La nouvelle vue v003 autorise seulement ces propositions visuelles identifiées,
et continue de refuser les propositions SAM sur ce lot manuel assisté. Les
20 cas test restent fermés, le voyage d'octobre reste exclu. Les anciennes
affectations et les 1 713 fichiers déjà présents dans les annotations sont
inchangés, empreintes vérifiées avant/après. Les 25 objets sont tous
`preannotated_ai`, sans auteur humain, non admissibles à l'export des références.
Leur origine IA persiste après correction et même si une révision retire la
graine initiale ; l'export ne les décrit pas comme des références indépendantes.

Validation technique : **66 tests unitaires passent**, dont masque natif ternaire,
correction, maintien de provenance, exclusions de réserve et refus d'écrasement.
Les 25 routes de masques restituent exactement fond transparent, objet vert et
incertain orange ; quatre objets sont rechargés dans Edge sans erreur JavaScript
ni sauvegarde par le test. Deux erreurs initiales du script de contrôle navigateur
(CSP et attente avant sélection de photo) sont corrigées dans le banc, sans
modification de la politique CSP de l'application ni des annotations.

Ouvrir `build-patch_detection/Start-B5-Validation-Transfert.cmd`, choisir une photo
puis un objet existant « IA à relire ». Corriger au pinceau objet/fond/incertain,
vérifier le clic positif, décrire l'étendue, puis choisir « Relu », renseigner
l'auteur, confirmer et sauvegarder. Les brouillons ne sont pas encore une
qualification du banc ; T2 attend cette relecture et la confirmation des groupes.
Aucun apprentissage, export ONNX, changement moteur, push, fusion ou tag.

[Provenance, géométrie et imports](../raw/b5-vision-preannotation-v001-20261120T105903Z.json). [Contrôles techniques](../raw/b5-vision-preannotation-checks-v001-20261120T110410Z.json).

[Contrôle final de l'origine dans l'interface](../raw/b5-vision-preannotation-checks-v002-20261120T110553Z.json) : 25 masques natifs, quatre objets dans le navigateur, 66 tests unitaires réussis ; aucune annotation écrite par le contrôle navigateur.

## Reprise détaillée des personnes — 20 novembre 2026

L'utilisateur signale les contours trop anguleux et demande une reprise plus
fine. Les **12 personnes de six photos** sont réexaminées dans des recadrages
agrandis, puis retracées avec **2 821 sommets** pour les surfaces et exclusions.
Ce nombre décrit le travail de tracé, **pas sa justesse**. Aucun SAM, CNN ni
service d'inférence séparé n'est utilisé ; il s'agit de la lecture visuelle de
l'assistant et d'une rasterisation déterministe. Les petites figures de 8379
ne disposent que de la définition du JPEG de 1 365 × 2 048 pixels : agrandir
l'aperçu n'invente pas de détails supplémentaires.

La revue corrige aussi des erreurs de contenu, au-delà de l'aspect rectiligne :

- sur 7618, le dos, le débardeur, le ventre et la jonction interne bras droit /
  dos de la femme au premier plan sont remplis ; la jambe du voisin derrière
  elle est retirée ; le trou extérieur du bras replié et la prise tenue restent
  exclus ;
- les contours des mains, vêtements, chaussures, bras repliés et parties visibles
  derrière d'autres personnes sont repris ; les objets portés ne deviennent pas
  automatiquement des parties du corps ;
- l'utilisateur confirme que le vêtement rose foncé sous le visage de la jeune
  fille et la jambe rose vif de 8379 appartiennent à la femme en noir derrière.
  Les deux masques sont corrigés ensemble ; les personnes du premier plan sont
  soustraites du masque arrière avec conservation des limites incertaines.

Les unions de morceaux sont rasterisées avant le calcul de la frontière réelle :
les lignes de raccord entre deux morceaux d'une même personne ne doivent pas
devenir des fentes ou des coutures orange. La bande incertaine ordinaire est de
deux pixels natifs sur les grandes sources, un sur les petits sujets ; les zones
de cheveux ambiguës utilisent un voisinage de six ou deux pixels. Cette règle
géométrique ne certifie pas la frontière : des cheveux fins, doigts, occlusions
et régions peu contrastées demandent encore une revue humaine. Aucun lissage
artificiel ni modèle de segmentation ne remplace cette revue.

**Douze nouvelles révisions r2**, sur les mêmes identifiants, sont déposées dans
l'annotateur. Les 13 autres brouillons sont inchangés. Les **1 820 fichiers
préexistants** sont vérifiés inchangés avant/après ; aucune référence humaine
n'est remplacée. L'import refuse une reprise si le parent a été modifié ou relu
entretemps. Toutes les reprises restent `preannotated_ai`, sans relecteur humain,
non admissibles à l'export des références, avec origine IA et parent conservés.
La réserve test reste fermée. Les essais intermédiaires de tracé restent privés,
ne sont ni de nouvelles références ni des données d'entraînement.

Contrôle : **72 tests unitaires réussis** ; **23 points de contrôle visuel**
vérifient notamment dos, jonction, main, vêtement rose, exclusion du voisin et de
la prise. Ce sont des sondes choisies par l'assistant, pas une vérité indépendante
ni une évaluation de tout le contour. L'IoU avec le brouillon précédent mesure
seulement l'ampleur du changement et ne constitue pas un score de précision.

Une page privée `build-patch_detection/vision-person-refinement-20261120/comparaison.html`
présente la photo, l'ancien tracé et la reprise au même recadrage. Le lanceur
habituel ouvre l'annotateur courant ; les objets portent désormais leur numéro
de révision. Recharger la photo et l'objet pour voir r2 dans une page à jour.
L'apprentissage reste suspendu à la relecture et à la qualification des groupes.

[Géométrie détaillée et demandes de l'utilisateur](../raw/b5-vision-guidance-v002-20261120T135543Z.json).
[Imports, provenance et points de contrôle](../raw/b5-vision-person-refinement-v001-20261120T135543Z.json).

[Interface et tests](../raw/b5-vision-person-refinement-checks-v001-20261120T135855Z.json) : 12 PNG natifs, quatre objets r2 dans Edge, 72 tests réussis ; aucune écriture d'annotation par le contrôle navigateur.


## Retour humain sur les personnes r2 — 20 novembre 2026

La relecture en cours de l'utilisateur porte, à ce point, sur sept masques :
les quatre personnes ciblées de 7618, la personne avec harnais de 7089, puis
la personne debout et la jeune fille en rouge de 8379. Les remarques concernent
des surfaces manquantes (dos, fesse, côté du buste, doigts, paume, oreille,
dreadlocks, peau des bras et cuisses), des contours encore trop grossiers
(jean, cheveux, menton), ainsi que de vrais fonds inclus à tort (entre bassin
et avant-bras, au-dessus du dos de la jeune fille).

Ces remarques montrent que le nombre de sommets et les sondes intérieures du
contrôle précédent ne suffisent pas à qualifier toute la surface. En particulier,
la peau à l'ombre ne doit pas être assimilée au fond ; réciproquement, compléter
les côtes ne justifie pas de remplir le véritable espace extérieur sous le bras.
Les corrections d'appartenance des vêtements roses restent applicables.

Pour ne pas changer les images sous les yeux de l'utilisateur pendant sa revue,
les propositions **r2 restent stables**. Ce lot est consigné comme **corrections
à préparer**, pas comme des modifications déjà déposées ou des masques validés.
Aucune annotation n'est écrite par cette collecte et aucun apprentissage n'est
lancé. Les éventuelles nouvelles révisions humaines auront priorité avant tout
import. Le futur contrôle devra porter sur les limites et les trous signalés,
avec comparaisons à la source, et pas seulement sur des pixels au milieu du corps.

[Retours détaillés, identités des masques et vérifications à effectuer](../raw/b5-vision-human-feedback-v001-20261120T141853Z.json).


Complément de la même revue : la personne 4 en vêtement fleuri et la personne 2
en noir de 8379 portent le lot à **neuf masques**. Pour la première, retirer la
corde libre et compléter avant-bras, doigts et retour de capuche. Pour la seconde,
toutes les zones entourées par l'utilisateur sont des oublis : épaule, vêtement
noir sous la main de la personne debout, côtés visibles derrière la jeune fille,
manche, avant-bras et doigts. Les surfaces au premier plan et la corde ne doivent
pas devenir des parties du corps arrière. Les corrections de cette photo doivent
être coordonnées pour conserver les bonnes occlusions. R2 reste inchangé pendant
la revue ; ces ajouts sont des demandes de correction, pas des validations.

[Lot consolidé de neuf masques](../raw/b5-vision-human-feedback-v002-20261120T142022Z.json), remplace la liste précédente sans l’effacer.


La personne vue du dessus de 8429 porte le relevé à **dix masques**. Compléter
l'épaule droite, la cuisse droite, le bras/coude gauches et la main droite.
Les repères de la capture sont conservés pour éviter une inversion : épaule et
cuisse à gauche de l'image, bras/coude à droite, main au bas sur le rocher.
Le fond entre les membres et entre les doigts ne doit pas être rempli par
extension uniforme. Les deux portraits de 8002 et 8022 n'ont pas reçu de remarque
dans ce lot ; cela ne les déclare pas humainement validés. Toujours aucune
modification des annotations par la collecte des retours.

[Lot consolidé de dix masques](../raw/b5-vision-human-feedback-v003-20261120T142133Z.json).


## Application du lot de retours humains — 20 novembre 2026

L'utilisateur confirme sa revue terminée. Les dix personnes signalées sont
reprises en **r3**, sur les mêmes identifiants, dans quatre photos. Les deux
portraits non signalés restent en r2, sans validation implicite. Les anciennes
révisions et les **1 868 fichiers préexistants** sont vérifiés inchangés.

Les reprises complètent les tissus du dos et du bassin, les oreilles, mains,
doigts et paumes, les côtés du buste, le poignet et le jean ; elles retirent le
fond inclus au bassin et précisent les contours au contact des sacs. Sur la
personne avec harnais, le trou qui retirait de la peau à l'ombre du bras est
réduit au vrai fond ; épaule, avant-bras, menton et cuisse sont repris. Sur 8379,
la fausse ouverture de la paume et l'exclusion excessive entre les cuisses sont
corrigées. Le vêtement fleuri et la capuche sont complétés, la corde libre est
exclue au passage sur les vêtements. Les vêtements roses restent à la personne
en noir ; les exclusions de cette dernière sont recalculées après modification
des personnes au premier plan. La vue du dessus reprend épaule, cuisse, contour
du bras et doigts, en conservant le vrai fond entre les membres.

Pour les dreadlocks, le tracé géométrique est assisté **localement** par des
différences de canaux sRGB sur une région dessinée : candidats faibles
R−G ≥ 4, G−B ≥ 2, R−B ≥ 10 ; forts 10, 8 et 22, en niveaux 8 bits. Seuls les
candidats reliés en voisinage 8 à la personne existante sont retenus ; les
candidats faibles restent incertains. Ce n'est pas un modèle appris. La région
initiale trop étroite n'ajoutait que peu de mèches ; l'inspection de la source
conduit à la corriger avant import. Des franges peuvent encore être imparfaites :
ce procédé n'est pas une vérité de segmentation et demande votre relecture.

Les occlusions peuvent désormais être imbriquées, avec refus des cycles et des
références à une autre photo. Cela permet de retirer le bras de la personne
debout du masque de la jeune fille, puis ces deux personnes du masque arrière,
sans utiliser un ancien contour devenu incohérent. Les unions de surfaces
conservent une frontière commune, pas une couture entre deux morceaux du corps.

**74 tests unitaires passent**, notamment continuité des unions, fond réel,
occlusions imbriquées, refus des cycles et absence d'ajout d'une région brune
isolée par l'aide de couleur. Sur les **35 sondes de contrôle** sélectionnées par
l'assistant, 33 correspondent à l'étiquette attendue ; **deux sur le même bord
du tee-shirt blanc restent à 128**, donc incertaines, et ne sont pas comptées
comme des pixels d'objet corrigés. Ces sondes ne sont pas une vérité humaine ni
une mesure de précision sur toute la surface. Les valeurs attendues n'ont pas
été réécrites pour masquer ces deux limites.

Le dépôt des dix r3 prend 27,49 s ; le pic de mémoire du processus est de
723,34 Mio. Les dix PNG natifs et six objets chargés dans Edge sont vérifiés,
sans sauvegarde d'annotation par le test. Tous les r3 restent `preannotated_ai`,
sans relecteur humain ni export de référence ; la réserve reste fermée et aucun
apprentissage n'est lancé.

Ouvrir le lanceur habituel puis choisir l'objet **r3**. La comparaison privée
`build-patch_detection/vision-person-refinement-20261120/feedback-r3/comparaison-r2-r3.html`
montre source, r2 et r3 au même recadrage. Les retours corrigent les brouillons ;
la qualification des références reste conditionnée à leur validation humaine.

[Corrections et contrôles par objet](../raw/b5-vision-person-feedback-corrections-v001-20261120T143424Z.json). [Interface et tests](../raw/b5-vision-person-feedback-checks-v001-20261120T143638Z.json).

## Reprise des zones non validées depuis IMG_3986 — 20 novembre 2026

La demande porte sur les objets non relus depuis IMG_3986 dans l'ordre du
catalogue : **15 masques sur sept photos**. Dix reçoivent une nouvelle révision ;
les cinq personnes récemment reprises en r3 sur 8379 et 8429 sont inspectées
et conservées sans nouvelle modification de pixels. Cela ne les valide pas
humainement. Les **dix masques déjà relus** avant IMG_3986 sont préservés, ainsi
que les **1 930 fichiers préexistants**, contrôlés par empreinte après import.

| Photos | Reprise et révision disponible |
| --- | --- |
| IMG_3986 | Mer et jetée r2. L'utilisateur confirme : ouvrage fixe uniquement, bateau rouge et antennes exclus. Le tracé distingue plateforme, muret, blocs, balise et eau ; seules les parties visibles du garde-corps sont proposées. |
| IMG_8002 et IMG_8022 | Portraits r3 : contour des cheveux, retrait de débordements et maintien des mèches reliées à la silhouette. |
| IMG_8109 et IMG_8116 | Ciel et arbres r2 : branches examinées à la définition native ; trous entre branches conservés comme ciel, franges ambiguës incertaines. |
| IMG_8379_DxO | Paroi rocheuse r2 : limites irrégulières, personnes et corde libre exclues ; quatre personnes r3 conservées. |
| IMG_8429_DxO | Rocher du premier plan r2 : bord supérieur détaillé, personne r3 exclue et conservée sans modification. |

Les aides sont des calculs classiques dans des régions dessinées d'après la
source : contraste local et composantes connexes pour les branches ; seuils
locaux de luminosité et de couleur pour les cheveux. Ces calculs opèrent sur
les pixels natifs, sans agrandissement d'un masque binaire réduit. Le ciel est
le complément ternaire des arbres : l'incertain reste incertain. Les personnes
soustraites des rochers sont des dépendances immuables, identifiées par révision
et empreinte ; leur modification entre préparation et import fait refuser
l'import. La catégorie d'origine est conservée pour chaque objet.

Les premiers aperçus ajoutaient trop de fond autour des cheveux et classaient
trop largement du ciel sombre comme incertain. Ils ne sont pas importés.
L'aide sur les cheveux remplace désormais le contour dans une bande locale,
pour pouvoir retirer autant qu'ajouter ; une pièce de mobilier visible derrière
les cheveux est explicitement exclue. Les exclusions de fond restent prioritaires
après les aides d'apparence. Aucun résultat SAM ni apprentissage n'intervient.

**86 tests unitaires passent** : connexité, frontières locales, remplacement des
débordements, exclusions, compléments ternaires, catégories et protection des
révisions. Sept contrôles d'invariants passent (deux compléments ciel/arbres et
cinq personnes exclues des rochers), ainsi que six sondes ponctuelles sur la
jetée et l'eau. Ces sondes choisies par l'assistant ne mesurent pas la justesse
du contour complet. L'import prend 36,40 s, avec un pic de mémoire du processus
de 759,25 Mio.

La comparaison privée est
`build-patch_detection/remaining-annotations-20261120/comparaison.html`.
Les nouveaux masques restent `preannotated_ai`, sans validation humaine et sans
éligibilité à l'apprentissage. Embruns, cheveux mêlés au fond et branches floues
restent à contrôler au zoom. Aucun masque réservé de test n'est ouvert.

[Guidage et intentions](../raw/b5-vision-guidance-v004-20261120T152551Z.json).
[Import, préservation et contrôles par objet](../raw/b5-vision-remaining-refinement-v001-20261120T152551Z.json).

Les dix PNG natifs servis par l'API sont comparés pixel à pixel aux masques
importés, y compris l'affichage de l'incertain. Les dix objets sont chargés dans
Edge : bonne révision, proposition associée, statut IA non relu, aucun changement
non sauvegardé ni erreur JavaScript. Cette vérification ne sauvegarde aucun
masque. [Résultats techniques et chargement](../raw/b5-vision-remaining-checks-v001-20261120T153233Z.json).

## Affinage à partir des retouches utilisateur sur 8109 et 8116 — 20 novembre 2026

L'utilisateur demande explicitement de reprendre ses ajouts et suppressions aux
limites entre ciel et branches. Les parents sont les arbres et le ciel r3 de
8109 (relus), le ciel r3 retouché de 8116 et les arbres r2 correspondants. Leurs
révisions sont conservées intégralement. Les nouvelles propositions ne reprennent
pas leur validation humaine : arbres/ciel r4 sur 8109, arbres r3 et ciel r4 sur
8116, tous en `preannotated_ai`.

Le calcul part de la différence entre les masques retouchés et leurs précédentes
propositions, puis étend cette région de **12 pixels natifs**. Il recherche les
branches sombres reliées aux guides existants, par contraste avec une référence
locale du canal rouge (maximum sur un rayon de 24 pixels, flou de 6 pixels).
Les critères forts sont un niveau ≤ 3, ou un rapport < 0,60 avec au moins
8 niveaux d'écart ; les critères faibles sont ≤ 5, ou < 0,82 avec au moins
4 niveaux d'écart. Les candidats faibles reliés restent incertains. Ces seuils
sont des aides locales déclarées, pas une estimation physique d'opacité.

Les retouches du ciel, sauvegardées en dernier pour les deux photos, ont priorité
en cas de désaccord entre les guides. Le ciel final est le complément ternaire
des arbres. Les quatre masques sont **inchangés hors de la région d'affinage** ;
les **1 986 fichiers antérieurs** sont vérifiés inchangés après import. Les bouts
arrondis du pinceau sont rapprochés des branches visibles, sans chercher à rendre
net ce qui est défocalisé dans la source. Les pixels mêlant fond et branche
restent à contrôler humainement.

Le premier import est refusé avant toute sauvegarde par la garde de provenance :
la déclaration de méthode ne correspondait pas au contrat des propositions
visuelles. Elle est corrigée ; la garde reste inchangée. Un test d'import complet
couvre désormais ce chemin, avec conservation des parents relus et absence
d'héritage de leur validation. Un autre test refuse une révision utilisateur
survenue après la préparation. Aucun modèle appris ni apprentissage n'intervient.

La comparaison privée est
`build-patch_detection/branch-user-refinement-20261120/comparaison.html`.
Le lanceur habituel charge les nouvelles propositions. Cette reprise locale ne
constitue pas une qualification globale des branches ni une référence humaine.

[Reprise et contrôles par objet](../raw/b5-branch-user-refinement-v001-20261120T160044Z.json).

Les **92 tests unitaires passent**. Les quatre PNG servis sont comparés aux
masques natifs, et les quatre objets sont chargés dans Edge avec leur bonne
catégorie, leur révision et leur statut non relu, sans erreur JavaScript ni
sauvegarde par le test. [Contrôles techniques](../raw/b5-branch-user-checks-v001-20261120T160220Z.json).

## Validation humaine du lot de transfert — 20 novembre 2026

L'utilisateur confirme avoir tout validé. La lecture des dernières révisions
enregistrées confirme **25 masques relus sur 12 photos**, tous avec confirmation
humaine et relecteur `victor`. Les empreintes des masques et de leurs photos
sources sont vérifiées avant l'export. Aucune annotation n'est modifiée pour
fabriquer une validation ; les révisions réellement enregistrées font foi.

L'[export figé des références](../raw/b5-transfer-human-reviewed-v001-20261120T161614Z.json)
conserve les pixels locaux par chemin et empreinte, les révisions, intentions,
guides, catégories et groupes de fuite. L'[audit](../raw/b5-transfer-review-audit-v001-20261120T161614Z.json)
conserve le détail des contrôles. Une empreinte ne remplace pas la conservation
des PNG locaux. Ces annotations restent d'origine assistée par IA, corrigées et
validées par l'utilisateur, sans devenir des annotations indépendantes en aveugle.

Les 12 photos restent exclusivement en **validation**. Elles permettent désormais
la comparaison sur des objets relus ; elles ne doivent pas servir à l'apprentissage.
Les photos de test réservées restent fermées. Les catégories ne sont pas déclarées
exhaustives : aucune revue globale de photo à jour n'est enregistrée. Cela ne bloque
pas la mesure des 25 objets explicitement annotés, mais ne permet pas de traiter
tout autre pixel comme un négatif sémantique ni de qualifier la détection exhaustive.

La prochaine étape est l'évaluation du modèle sur ce lot figé (contours, petits
objets, trous, débordements et corrections nécessaires), puis la décision sur
le prochain apprentissage. Cette validation des références ne valide pas encore
le modèle, son intégration en production ou sa généralisation.

## Évaluation figée du transfert photographique — 20 novembre 2026

Les **25 objets relus, 12 photos et six groupes** sont évalués sans apprentissage.
Les deux CNN v002 de 2 178 273 paramètres, graines 1729/2718, sont leurs états
finaux à 40 960 pas ; aucun meilleur état n'est choisi après lecture des nouvelles
références. Le SAM 2.1 tiny officiel déjà autorisé sert de témoin, sans adaptation.
Trois sélections classiques (luminance, couleur, combinaison) gardent leurs seuils
fixes 0,08/0,12. Tous utilisent le même RGB sRGB sur une grille **512 avec
conservation du ratio et remplissage exclu des mesures**, ainsi que les mêmes
clics enregistrés. SAM choisit son masque par son score interne, jamais selon
le masque de référence. Calcul sur CUDA, FP32, TF32 désactivé.

Le recouvrement IoU est l'intersection divisée par l'union, pas un pourcentage
de pixels correctement classés sur toute la photo. Les inconnus sont exclus ;
le score de contour ignore aussi leurs voisinages, avec une tolérance de deux
pixels sur la grille réduite. Ces mesures ne qualifient pas les contours natifs.

| Méthode | IoU médiane des 25 objets | IoU moyenne par photo | F de contour médian |
| --- | ---: | ---: | ---: |
| CNN 1729 | 0,0751 | 0,1307 | 0,0243 |
| CNN 2718 | 0,0918 | 0,1446 | 0,0238 |
| Plage luminance | 0,2551 | 0,3182 | 0,0748 |
| Plage couleur | 0,2193 | 0,3332 | 0,0573 |
| Plages combinées | 0,2551 | 0,3101 | 0,0926 |
| SAM 2.1 tiny officiel | 0,6110 | 0,5942 | 0,2476 |

La moyenne par photo donne le même poids à chaque photo, malgré les nombres
différents d'objets. La moyenne par groupe est également calculée dans l'audit ;
elle coïncide ici avec cette moyenne car chaque groupe contient deux photos.
Les résultats par objet, catégories, faux positifs/négatifs, respect des clics et
temps restent dans le JSON. Il s'agit d'une petite validation de développement,
pas d'un test final en aveugle.

**Vérification du chargement.** Les empreintes des deux états et de leur code
correspondent à la campagne de nuit. Deux objets d'apprentissage par graine sont
rejoués : leurs intersections et unions sont exactement reproduites (quatre
contrôles). Le mauvais transfert ne s'explique donc pas par un mauvais chargement
sur ces contrôles. Le jeu d'apprentissage comptait 47 objets : 29 prises, une
personne, un mur, un tapis et 15 objets non classés. Ce déséquilibre et la faible
diversité sont des pistes explicatives ; cette campagne ne prouve pas qu'ils
sont les seules causes ni que toute architecture convolutive serait inadaptée.

**Lecture visuelle.** Sur le portrait IMG_8002, le CNN ne sélectionne que de
petites régions ; SAM sélectionne principalement le visage, alors que l'intention
validée inclut cheveux et vêtements. Les personnes partiellement occultées et
les ouvrages montrent aussi des limites. SAM est nettement meilleur ici, mais
ne satisfait pas encore partout l'intention d'objet entier avec ces clics.
Il ne faut pas confondre sélection d'une sous-partie plausible et contour précis
de l'objet demandé.

**Limite de projection des clics.** Le guide positif des arbres de 8116 est
valide sur la référence native, mais tombe sur un pixel incertain après réduction
à 512. Il est conservé sans déplacement ni exclusion opportuniste de l'objet,
et la collision est tracée. Cette politique est protégée par un test dédié.
Les groupes, captures et sources sont disjoints du train déclaré ; aucune photo
du test réservé n'est ouverte. Les masques et poids restent inchangés.

Le premier lancement s'arrête sur le journal de progression, qui utilisait une
création de fichier immuable répétée. Il est conservé comme échec technique.
La correction crée un fichier de progression par objet ; la reprise complète
ne change aucun modèle, clic ni seuil. La campagne réussie produit **150 sorties**
en 37,13 s, avec un pic de mémoire du processus de 2 192,82 Mio.
Les trois nouveaux tests du banc et les treize contrats existants passent.

**Décision.** Les deux CNN ne sont pas qualifiés pour le transfert ; allonger
immédiatement le même apprentissage n'est pas justifié par ces résultats. La
suite recommandée est de préparer un train événementiellement disjoint et plus
représentatif des intentions (personnes entières, surfaces et objets), puis une
adaptation comparée, en conservant ce lot de validation et le test fermé.
SAM reste un témoin ; aucun remplacement moteur ni intégration n'est décidé.

Planche privée :
`build-patch_detection/transfer-evaluation-20261120T162312Z/renders/index.html`.
[Protocole figé](../raw/b5-transfer-evaluation-plan-v002-20261120T162312Z.json),
[résultats complets](../raw/b5-transfer-evaluation-result-v002-20261120T162312Z.json),
[audit et rejeux](../raw/b5-transfer-evaluation-audit-v001-20261120T162506Z.json).

## Préparation de la nuit SAM, autorisée le 20 novembre 2026

L'utilisateur autorise un apprentissage SAM pendant son absence et la veille en
fin de campagne. Il demande aussi si une deuxième nuit CNN serait utile. Les
courbes existantes du CNN montrent une bonne adéquation au train, sans progrès
robuste sur l'ancienne validation : pour 1729, IoU moyenne par photo train
0,8647 → 0,9791, validation 0,1800 → 0,1732 ; pour 2718, train 0,9167 → 0,9708,
validation 0,3213 → 0,3264. La perte moyenne des 1 024 premiers/derniers pas passe
de 0,0855 à 0,0090 et de 0,0618 à 0,0105. Les mesures de validation ne sont que
les deux extrémités : ne pas inventer une courbe intermédiaire de validation.
Une prolongation CNN identique n'est pas lancée. L'autorisation est consacrée
au transfert des têtes de SAM, selon le plan précédemment retenu.

**Données réellement disponibles.** L'inventaire des dernières révisions train
retrouve 47 masques relus, sur huit photos, avec la même répartition très
déséquilibrée (29 prises, 15 non classés, une personne, un mur et un tapis).
L'[export train courant](../raw/b5-sam-transfer-train-v002-20261120T164418Z.json)
est figé après contrôle des sources et masques. Aucun nouveau contour ni
pseudo-masque n'est promu en référence. Les 25 objets de validation restent
séparés ; groupes, captures et sources sont disjoints. Le voyage 60D du
5–15 octobre 2025 est exclu avant lecture des pixels. Il s'agit d'un premier
transfert exploratoire avec les données présentes, pas d'un corpus devenu
représentatif par le seul changement d'architecture.

**Contrôle préalable.** Les [128 mises à jour techniques](../raw/b5-sam-transfer-preflight-result-v001-20261120T163850Z.json)
sur ce train passent en 35,47 s. Parité initiale exacte des logits et scores
avec le prédicteur officiel, encodeur figé inchangé, têtes modifiées, checkpoint
relu exactement ; aucune lecture des pixels de validation ou test. Pic processus
2 631,93 Mio, allocations CUDA 1 212,41 Mio. Après ce contrôle, une garde explicite
est ajoutée au bornage du gradient pour refuser une norme non finie ; ce changement
ne constitue pas un résultat supplémentaire d'apprentissage.

**Campagne fixée avant calcul long.** Deux graines 1729/2718, chacune repartant
des mêmes poids officiels (pas du précontrôle ni du CNN), 32 768 mises à jour
de `sam_prompt_encoder` et `sam_mask_decoder` : 4 221 329 paramètres entraînés,
encodeur d'image et mémoire vidéo figés. AdamW à 10⁻⁵, décroissance de poids
0,01, norme globale des gradients bornée à 1, FP32 avec TF32 désactivé. Une photo
par tour, objets parcourus sans remplacement dans la photo. Un pas sur deux
conserve seulement les clics enregistrés ; l'autre ajoute des clics dans les
intérieurs connus du train, positifs et éventuellement négatifs. Les inconnus
et le remplissage ne fournissent pas de nouveaux clics.

Les images d'apprentissage sont des proxies sRGB de côté maximal 512, conservant
leur ratio dans une grille carrée, transformés ensuite par le prétraitement
officiel SAM 1024. La perte supervise une grille 256. Ce n'est pas un apprentissage
des contours à pleine définition. Le cache garde les caractéristiques brutes de
l'encodeur ; les projections `conv_s0/conv_s1` restent recalculées avec gradients.
Cache GPU borné à 512 Mio, sauvegardes de reprise alternées tous les 128 pas,
états conservés à 1 024/4 096/8 192/16 384/32 768 pas. Ni seuil ni modèle ne sont
sélectionnés d'après la validation pendant les mises à jour.

Après les deux entraînements, un travail distinct évalue l'officiel et les états
8 192/16 384/32 768 des deux graines sur les 25 objets relus, avec la même règle
de sélection des trois masques par score interne et la même grille 512. Tous les
résultats restent visibles, sans promotion automatique du meilleur état. Les
propositions, scores, erreurs de contour et pertes doivent être relus au réveil.

**Ressources et veille.** Deux threads CPU ; limite processus 4 Gio, allocations
CUDA 4 Gio, arrêt si la RAM globale atteint 92 %. Limite de 3 h 30 par entraînement
et de huit heures pour toute la chaîne, évaluation comprise : borne commune
**21 novembre à 01 h 44 min 56 s, heure de Paris**, fixée à la préparation. Un
superviseur gère seulement ses processus enfants, conserve les points de reprise
et les diagnostics, et n'enchaîne pas après un échec. La veille intervient après
la fermeture des calculs et l'enregistrement des fichiers, y compris en cas
d'arrêt de la campagne. Elle est annulable par `cancel-sleep.flag` dans son
dossier, ou `NO-SLEEP.flag` à la racine du dépôt ; un calcul Python ou une
compilation étrangère encore active fait différer la demande. Aucun travail
d'un autre agent n'est arrêté.

Dossier de suivi privé : `build-patch_detection/sam-night-20261120T164418Z/`,
avec `runner-status.json`, journaux et `progress.json` par graine. Dix tests
des contrats SAM, prompts et superviseur passent, dont l'inhibition de veille
et le respect d'un calcul étranger actif. Aucun appel de veille réel dans ces
tests. Les mesures de durée sont un prévol ; elles ne garantissent pas le temps
total ni une amélioration de qualité. Pas de téléchargement, publication,
fusion, tag ou changement en production.

[Plan 1729](../raw/b5-sam-night-plan-v001-1729-20261120T164418Z.json),
[plan 2718](../raw/b5-sam-night-plan-v001-2718-20261120T164418Z.json),
[évaluation différée](../raw/b5-sam-night-evaluation-plan-v001-20261120T164418Z.json).

**Lancement vérifié.** Le superviseur est démarré à 17 h 47, heure de Paris.
À la vérification, la graine 1729 a effectué 256/32 768 pas et ses sauvegardes
de reprise/progression existent ; la seconde graine et l'évaluation sont encore
en attente. [Trace de lancement](../raw/b5-sam-night-launch-v001-20261120T164837Z.json).
Ces premiers pas confirment le fonctionnement, pas la qualité finale. La veille
est armée pour la fin de la chaîne ; elle n'est pas demandée pendant le calcul.

## Bilan de la nuit SAM et audit de l'évaluation — 21 novembre 2026

**Les deux graines atteignent 32 768 mises à jour, sans erreur d'apprentissage.**
Les poids gelés restent inchangés et les têtes évoluent. Les dix états
intermédiaires et les deux checkpoints finaux sont vérifiés par empreinte. Les
mises à jour ne lisent aucun pixel de validation ou de test. L'évaluation suit
les deux entraînements, sur les 25 objets relus : sept états fixes, donc 175
sorties. La chaîne finit le 20 novembre à **20 h 07 min 53 s, heure de Paris**,
bien avant sa borne. Les durées actives sont 68,61 et 68,78 minutes, puis
2,58 minutes pour la première évaluation. Pics processus 2,61/2,68 Gio,
allocations CUDA 1,27/1,18 Gio. Aucun nouveau poids n'est téléchargé ou publié.

### Correction du post-traitement, sans réentraînement

L'audit du matin trouve un écart dans `evaluate_sam_transfer.py` : la borne
±32 des logits était appliquée **avant** leur interpolation. Dans l'API SAM,
l'interpolation utilise les logits bruts ; seule la copie basse résolution
retournée séparément est bornée. Cela peut déplacer des frontières où les
valeurs positives et négatives ont des amplitudes différentes. L'apprentissage
n'utilisait pas ce post-traitement et n'est pas refait.

Le correctif local `2f2dfcb` ajoute un test sensible à cet ordre d'opérations.
Les sept états sont réévalués avec les mêmes poids, références, clics et règles
de choix ; la **v2** devient la mesure courante. La v1 est conservée comme mesure
historique remplacée. Un rejeu indépendant par le prédicteur public, FP32 et
TF32 désactivé, reproduit ensuite **exactement les 25 masques officiels**.
Un premier diagnostic exploratoire sans le verrouillage TF32, puis une erreur
de type booléen dans ce diagnostic, ont été abandonnés avant publication de
mesures ; ils ne modifient ni les prédictions ni les annotations.

### Résultats courants, grille 512

| État | IoU médiane des objets | IoU moyenne par photo | F de contour médian |
| --- | ---: | ---: | ---: |
| SAM officiel | 0,6110 | 0,5942 | 0,2476 |
| 1729, 8 192 pas | 0,9204 | 0,8323 | 0,5602 |
| 2718, 8 192 pas | 0,9246 | 0,8382 | 0,5957 |
| 1729, 16 384 pas | 0,9150 | 0,8307 | 0,5055 |
| 2718, 16 384 pas | 0,9118 | 0,8307 | 0,5068 |
| 1729, 32 768 pas | 0,9116 | 0,8302 | 0,5164 |
| 2718, 32 768 pas | 0,9065 | 0,8298 | 0,5354 |

L'adaptation apporte un gain de transfert important et cohérent entre les deux
graines. La prolongation au-delà de 8 192 pas ne l'améliore pas sur ces références :
la médiane et le contour diminuent légèrement. C'est une observation de
validation de développement, pas une sélection indépendante du meilleur modèle.
Les deux états à 8 192 pas sont des candidats à relire, sans promotion automatique.

Le progrès vient surtout des personnes : IoU moyenne par objet de 0,4570 à
0,8698/0,8722 à 8 192 pas. Les ciels progressent aussi (0,7778 à 0,8544/0,8729).
Mers et rochers, déjà bons, changent peu en moyenne. Les arbres régressent de
0,4796 à 0,4298/0,4339 ; les ouvrages de 0,4463 à 0,4222/0,4334. À 8 192 pas,
17/25 objets progressent pour 1729, 16/25 pour 2718 : respectivement huit et
neuf régressions restent visibles. Ces résultats ne permettent pas d'annoncer
un progrès sur tous les objets. Arbres, ouvrages et rochers n'ont que deux objets
chacun, les mers trois : cela ne donne pas une couverture statistique large.

### Sélection du masque et finesse des contours

Sur le portrait IMG_8002, le SAM initial sélectionnait le visage ; les deux
adaptations couvrent la personne avec ses cheveux et vêtements. Sur la scène
de groupe 7Y6A7618, une régression visible vient d'une extension vers une personne
voisine. Le masque plausible n'est donc pas toujours la bonne instance.

Un diagnostic séparé examine les trois propositions initiales de SAM. En
choisissant fictivement la meilleure **selon la référence**, l'IoU moyenne des
personnes initiales serait 0,8826, contre 0,4570 pour son vrai choix automatique.
Ce résultat oracle n'est **jamais** utilisé pour l'inférence principale ou la
sélection d'un modèle. Il montre que des silhouettes utiles existaient déjà
dans les propositions : l'adaptation améliore probablement beaucoup leur
classement selon l'intention d'objet complet. Les têtes de masque et de score
ayant été entraînées ensemble, on ne peut pas attribuer exactement toute
l'amélioration à l'un ou l'autre module avec ce seul diagnostic. Le même oracle
reste à 0,4946 pour les arbres : leur difficulté n'est pas résolue par un simple
changement de choix entre les trois propositions officielles.

Le gain de recouvrement ne prouve pas une découpe précise à pleine définition.
Les inconnus restent exclus, la mesure est en grille 512 et le train ne contient
toujours qu'une personne annotée. Les références sont assistées puis corrigées
humainement, pas créées en aveugle. Aucun pixel du test réservé n'est ouvert.

### Veille et conclusion courante

Le superviseur a noté `TimeoutExpired` autour de l'appel de veille. Les événements
détaillés **Power-Troubleshooter** confirment pourtant l'entrée en veille le
20 novembre à **20 h 08 min 41 s**, puis la reprise le 21 novembre à **10 h 59
min 44 s**, heure de Paris, par le contrôleur USB. Le PC a donc bien dormi environ
14 h 51. La première lecture du seul horodatage Kernel-Power suggérait à tort un
réveil cinq secondes plus tard ; le payload détaillé SleepTime/WakeTime corrige
cette interprétation. Il reste un défaut de statut du moniteur de veille,
distinct des apprentissages et de leur réussite. Aucune nouvelle demande de
veille n'est lancée pendant l'analyse du matin.

**Suite recommandée :** contrôle visuel des deux états à 8 192 pas, notamment
personnes adjacentes, arbres et ouvrages ; puis enrichissement disjoint du train
sur ces situations avant de prolonger l'apprentissage ou de distiller le CNN.
Pas de seconde nuit identique, pas d'intégration de ces candidats en production.
Les onze tests des contrats SAM et de supervision passent. Les sources de
l'évaluation corrigée sont figées dans `2f2dfcb` ; les poids de la nuit restent
strictement inchangés. Les données et interprétations détaillées sont conservées
dans la [synthèse auditée](../raw/b5-sam-night-summary-v001-20261121T101209Z.json).

Planche avec photo, référence et tous les états :
`build-patch_detection/sam-night-20261120T164418Z/review-summary-v002.html`.
[Résultats courants v2](../raw/b5-sam-night-evaluation-result-v002-20261121T100716Z.json),
[diagnostic des propositions officielles](../raw/b5-sam-night-candidate-diagnostic-v001-20261121T101049Z.json).
