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

## Priorité au détourage guidé — 21 novembre 2026

L'utilisateur valide l'ordre suivant : affiner un tracé ou une zone peinte
sur l'image, stabiliser le geste dans IPR, puis ajouter la détection
automatique. La sélection par texte viendra ensuite. Les mesures au clic
gardent leur périmètre historique. Le prochain comparatif mettra le guide
brut, un témoin classique et un CNN local à l'épreuve des mêmes gestes,
avec les pixels natifs. Les 25 objets relus restent en validation.
[Plan d'action B5](../../architecture/detection-objets.md#plan-daction-du-détourage-guidé--21-novembre-2026).

### Banc de guides préparé le 21 novembre 2026

Le [manifeste des guides](../raw/b5-guided-cutout-guides-v001-20261121T112442Z.json)
fige deux gestes synthétiques par objet, soit 94 guides pour les 47 masques
d'apprentissage et 50 guides pour les 25 références de validation. Les
gestes sont enregistrés comme polygones ou traits dans le repère de la source
orientée. Le rasteriseur de l'annotateur produit les masques natifs. Les
144 rasterisations ont été rejouées avec une empreinte identique. Sources,
révisions, groupes et partitions sont vérifiés. Les événements réservés
restent écartés.

Sur la validation, l'IoU médiane du guide brut est de 76,3 % pour les tracés
et 25,2 % pour les peintures partielles. Ces chiffres mesurent l'ampleur de
la correction à faire. Ils dépendront du geste réel. Le
[lot manuel](../raw/b5-guided-cutout-manual-v001-20261121T112612Z.json)
ajoute huit gestes de Codex (un tracé et une peinture sur quatre photos
affichées seules). Il complète le synthétique, avec la limite que Codex
connaissait déjà les scènes. La planche locale permet de relire les deux lots
séparément dans `build-patch_detection/guided-cutout-20261121T112442Z/index.html`.

L'[audit de préparation](../raw/b5-guided-cutout-preparation-v001-20261121T112734Z.json)
présélectionne 12 captures parmi 32, avec les intentions par photo. Priorités
aux branches et ouvertures, personnes voisines, petits détails, séparations
ciel et relief, eau et roche, ainsi qu'aux contours de bâtiments. La sélection
ne contient pas de jetée dédiée. Les nouvelles scènes restent candidates
jusqu'à la revue de leur provenance et de leurs annotations. Le banc actuel
permet de comparer le guide brut et l'affinage classique. Les faux ajouts,
les parties manquantes et les contours natifs serviront à cadrer le pilote CNN.

### Peinture couvrante et témoin classique — 21 novembre 2026

L'utilisateur précise que le geste attendu couvre déjà l'essentiel de
l'objet. Le banc ajoute une peinture couvrante par objet, simulée avec
des passages larges sur une grille grossière et quelques oublis ou
débordements. Les 72 nouveaux guides couvrent le train et la validation.
Les peintures très partielles restent des cas de récupération difficiles.
Sur 23 des 25 exemples de peinture couvrante en validation, le guide couvre
plus de 70 % des pixels connus de l'objet. Les deux exceptions sont les
arbres de 8109 et 8116, à 39 % et 28 %. La simulation perd trop de branches
lors du passage sur la grille grossière. Pour le prochain pilote, prévoir
des gestes couvrants dessinés sur ces scènes pour représenter le geste
nominal sur des silhouettes fines.

Le témoin compare, sur les pixels natifs, la couleur locale au premier
plan et au fond estimés de part et d'autre du guide, dans un rayon de
24 pixels. Le guide intervient comme a priori spatial. Le calcul peut
ajouter ou retirer des pixels dans cette zone, mais sa portée ne permet
pas de retrouver une grande partie d'objet absente du trait. Les tuiles
partagent leur voisinage au bord. Un contrôle synthétique vérifie les deux
sens de correction, l'identité avec ou sans découpe en tuiles et les scores
de contour en présence de pixels incertains.

| Guides en validation | Objets | IoU médiane, guide → témoin | F de contour à 2 px, guide → témoin |
| --- | ---: | ---: | ---: |
| Peinture couvrante | 25 | 80,7 → 80,2 % | 15,2 → 10,8 % |
| Tracé synthétique | 25 | 76,3 → 72,1 % | 5,0 → 4,9 % |
| Peinture très partielle | 25 | 25,2 → 24,9 % | 6,4 → 3,5 % |
| Tracé à main levée | 4 | 76,3 → 76,2 % | 17,3 → 16,5 % |
| Peinture à main levée | 4 | 32,2 → 32,5 % | 1,7 → 0,7 % |

La campagne contient 83 comparaisons. L'affinage prend 1,07 s en médiane,
hors lecture et mesures. Sur les peintures couvrantes, sept masques
régressent en IoU, avec les écarts les plus forts sur les personnes de
8379 au contact d'autres objets. Le témoin local peut produire un ajustement
visuellement plausible sur un bord de jetée, mais détériore globalement le
contour sur cette campagne. Les guides restent la référence à dépasser.
Le pilote CNN devra en particulier exploiter le contexte pour distinguer
les surfaces proches et doser les corrections du guide. Les gestes très
partiels resteront rapportés séparément.

[Mesures par objet et guides couvrants](../raw/b5-guided-cutout-classical-v001-20261121T121737Z.json).
Planche locale `build-patch_detection/guided-classical-20261121T121737Z/index.html`.

### Premier pilote CNN en pixels natifs — 21 novembre 2026

Le premier CNN d'affinage est un U-Net résiduel de **487 585 paramètres**.
Il reçoit le RGB sRGB, le guide et une distance signée approximative à sa
frontière. La correction initiale vaut zéro et le masque de sortie reproduit
donc exactement le guide au départ. Ce pilote limite les modifications à
une bande de 32 pixels natifs des deux côtés du guide. Cette portée traite
les débordements et oublis proches mais laisse les grandes omissions hors
de portée, notamment sur les arbres.

Le [plan figé](../raw/b5-guided-cutout-cnn-plan-v002-20261121T122954Z.json)
prévoit 512 mises à jour sur GPU, en FP32, avec quatre tuiles de 192 × 192
par mise à jour et un tirage équilibré entre les huit captures. Les 376
tuiles train viennent de deux guides par objet (tracé et peinture
couvrante). La perte accorde un poids trois aux pixels où guide et
référence divergent. Les pixels incertains et les pixels hors bande sont
exclus de la perte. Le modèle est mesuré après le dernier pas, sur les 25
objets réservés à la validation, y compris les huit gestes à main levée.
L'inférence assemble des cœurs de 384 × 384 entourés de 96 pixels de
contexte. Les scores du témoin classique sont repris en vérifiant que
les mesures du guide brut sont identiques.

Le premier lancement a été arrêté après découverte d'un défaut de
dilatation près du bord. La correction a été vérifiée contre la
dilatation de référence sur 24 combinaisons de tailles et rayons. Les
tests vérifient aussi le masque à l'initialisation et l'absence de gradient
aux pixels exclus. La relance conserve les guides, la graine et le budget.

La relance termine les 512 pas et produit quatre checkpoints. La perte
moyenne passe de 0,897 à 0,581 entre le premier et le dernier bloc de 128
pas. Le checkpoint final est relu et testé sur une image synthétique.
Deux tailles de tuiles donnent exactement la même prédiction dans ce
contrôle, après 16 863 changements par rapport au guide.

| Guide évalué | Nombre | IoU guide → classique → CNN | F de contour à 2 px, guide → classique → CNN |
| --- | ---: | ---: | ---: |
| Peinture couvrante | 25 | 80,7 → 80,2 → 70,8 % | 15,2 → 10,8 → 8,6 % |
| Tracé synthétique | 25 | 76,3 → 72,1 → 71,5 % | 5,0 → 4,9 → 4,6 % |
| Tracé à main levée | 4 | 76,3 → 76,2 → 71,6 % | 17,3 → 16,5 → 21,6 % |
| Peinture à main levée | 4 | 32,2 → 32,5 → 29,2 % | 1,7 → 0,7 → 0,8 % |

Le pilote dégrade 24 peintures couvrantes et 20 tracés synthétiques en
IoU. Sur les peintures couvrantes, les parties manquantes augmentent
dans 24 cas sur 25, tandis que les débordements augmentent dans huit
cas. Le réseau tend donc à trop retirer. Sur la jetée de 3986, l'aperçu
montre des lacunes à l'intérieur du bord peint. Le gain de contour sur
quatre tracés à main levée s'accompagne d'une perte d'IoU et ne suffit
pas à retenir le candidat.

La campagne prend 195 s au total. L'inférence native prend 0,87 s en
médiane sur la RTX 3060, hors lecture et mesures de masque. Pics de
mémoire de 2,24 Gio pour le processus et 0,67 Gio d'allocations CUDA.
Ce premier essai ne sépare pas l'effet de la pondération, des exemples
choisis et de la taille du réseau. Pour le prochain comparatif, tester
d'abord la conservation des zones bien guidées et des ajouts/retraits
plus symétriques, avec la même architecture et le guide brut comme
condition minimale à dépasser. Les 58 comparaisons et les empreintes
figurent dans les [résultats](../raw/b5-guided-cutout-cnn-result-v002-20261121T122954Z.json).
La planche locale est `build-patch_detection/guided-cnn-20261121T122954Z/index.html`.

### Comparaison de durée à 8 192 pas — 21 novembre 2026

À la demande de l'utilisateur, le pilote est relancé avec 8 192 mises à
jour. Il repart de la même initialisation et conserve l'architecture,
la graine, les tuiles, la règle de tirage, la perte, le taux
d'apprentissage et les guides du pilote à 512 pas. Les empreintes des
entrées sont vérifiées avant le lancement. Cette comparaison isole
l'effet de la durée avant de modifier la protection des zones du guide.

Le banc sauvegarde un état tous les 128 pas. L'évaluation prévue compare
le dernier état aux mêmes 58 guides de validation et à leurs témoins.
Le critère principal reste le gain de contour sur les tracés et les
peintures couvrantes, avec contrôle des parties manquantes déjà observées.
La campagne est bornée à 30 minutes, avec les mêmes limites de mémoire
que le pilote. Les mesures du nouvel état seront ajoutées après calcul.
[Plan figé](../raw/b5-guided-cutout-cnn-long-plan-v001-20261121T123853Z.json).

Les 8 192 pas et les 58 comparaisons sont terminés. Les 512 premières
valeurs de perte sont identiques à celles du pilote court. La moyenne
du dernier bloc de 128 pas est de 0,037, contre 0,581 à 512 pas. Le
checkpoint final correspond à son empreinte et les 174 vues de la
planche sont présentes.

| Guide | IoU médiane, guide → 512 → 8 192 | F médian à 2 pixels, guide → 512 → 8 192 |
| --- | ---: | ---: |
| Peinture couvrante (25) | 80,7 → 70,8 → 75,1 % | 15,2 → 8,6 → 21,4 % |
| Tracé synthétique (25) | 76,3 → 71,5 → 69,2 % | 5,0 → 4,6 → 6,5 % |
| Tracé à main levée (4) | 76,3 → 71,6 → 72,4 % | 17,3 → 21,6 → 25,0 % |
| Peinture à main levée (4) | 32,2 → 29,2 → 34,9 % | 1,7 → 0,8 → 2,0 % |

Sur les peintures couvrantes, neuf masques sur 25 comportent davantage de
parties manquantes que leur guide, contre 24 à 512 pas. À 8 192 pas, les
faux ajouts augmentent sur 20 masques sur 25, contre huit à 512 pas.
Les trois plus fortes baisses d'IoU sur peinture couvrante concernent
trois personnes de la même photo, IMG_8379_DxO, avec des écarts de
−19,6 à −24,8 points. La planche montre sur l'une d'elles que le masque
s'étend vers la personne voisine. Au total, 17 peintures couvrantes
et 16 tracés synthétiques régressent en IoU face au guide.

L'apprentissage plus long donne des bords mieux placés sur une partie des
objets. Le gain local du contour coexiste avec une moins bonne délimitation
de l'objet entier. Le prochain essai devrait conserver ce réseau et mesurer
l'effet d'une pénalité sur les corrections des pixels déjà bien classés,
en suivant séparément les faux ajouts et les parties manquantes. Les
scènes avec objets voisins sont prioritaires pour l'enrichissement du train.

Durée totale de 11 min 26 s, inférence médiane de 0,84 s sur RTX 3060,
pics de 2,31 Gio pour le processus et 0,67 Gio d'allocations CUDA.
[Résultats par objet](../raw/b5-guided-cutout-cnn-long-result-v001-20261121T123853Z.json).
Planche locale `build-patch_detection/guided-cnn-long-20261121T123853Z/run/index.html`.

### Conservation des pixels corrects du guide — 21 novembre 2026

Un second essai à 8 192 pas reprend le même réseau, la même initialisation,
la même graine et les mêmes tirages que l'essai précédent. La perte donne
un poids de 2 à un pixel d'objet déjà bien sélectionné et de 4 à un pixel
de fond déjà bien exclu, contre 1 pour les deux auparavant. Le poids des
pixels à corriger reste à 3. Le choix de protéger davantage le fond vise
les débordements observés vers des objets voisins. Les zones incertaines
et l'extérieur de la bande gardent un poids nul. Quatre tests du banc
passent, dont le contrôle des gradients pour les quatre cas.

L'évaluation reprend les mêmes 58 guides. Comparer les faux ajouts et
les zones manquantes sur les tracés et peintures couvrantes, puis vérifier
si le gain de contour à 2 pixels est conservé. Le budget reste de 30
minutes pour la chaîne et le script sauvegarde tous les 128 pas. Les
sources remplacées du comparatif précédent sont archivées localement
dans le dossier de ce comparatif avec leurs empreintes d'origine.
[Plan figé](../raw/b5-guided-cutout-cnn-preserve-plan-v001-20261121T130240Z.json).

Les 8 192 pas sont terminés. Les 58 cas correspondent exactement à ceux
de l'essai précédent, avec les mêmes scores du guide et du témoin classique.
Les empreintes des entrées et du checkpoint final sont vérifiées, ainsi que
la présence des 174 vues de la planche.

| Guide | IoU médiane, guide → perte précédente → conservation | F médian à 2 px, guide → perte précédente → conservation |
| --- | ---: | ---: |
| Peinture couvrante (25) | 80,7 → 75,1 → 74,1 % | 15,2 → 21,4 → 20,8 % |
| Tracé synthétique (25) | 76,3 → 69,2 → 69,2 % | 5,0 → 6,5 → 6,6 % |
| Tracé à main levée (4) | 76,3 → 72,4 → 72,7 % | 17,3 → 25,0 → 27,5 % |
| Peinture à main levée (4) | 32,2 → 34,9 → 35,0 % | 1,7 → 2,0 → 2,1 % |

Sur les peintures couvrantes, les régressions d'IoU face au guide passent de
17 à 14. Les faux ajouts augmentent face au guide dans 19 cas, contre 20 avec
la perte précédente. La hausse médiane passe de 29 680 à 24 143 pixels, et le
nombre de cas où les parties manquantes augmentent passe de neuf à huit.
À cas identiques, l'écart d'IoU médian entre les deux modèles est de +0,04
point de pourcentage. La pondération réduit donc légèrement les débordements
sur ce lot, avec un gain global insuffisant face au guide. Sur IMG_8379_DxO,
un masque continue de recouvrir des pixels de la personne voisine et son
IoU baisse de 58,4 à 56,0 % entre les deux modèles, pour un guide à 78,0 %.
Les gains de contour sur les quatre tracés à main levée restent exploratoires.

La campagne dure 11 min 10 s. L'inférence médiane est de 0,83 s. Les pics
atteignent 2,28 Gio pour le processus et 0,67 Gio d'allocations CUDA. La
prochaine comparaison proposée vise le contexte de l'objet entier et des
exemples d'objets adjacents dans le train. Les pixels natifs resteront la
source de détail des contours. Les deux pertes restent des témoins pour
mesurer le bénéfice de ce contexte.

[Résultats par objet](../raw/b5-guided-cutout-cnn-preserve-result-v001-20261121T130240Z.json).
Planche locale `build-patch_detection/guided-cnn-preserve-20261121T130240Z/run/index.html`.

### Contexte de la zone entière — 21 novembre 2026

L'essai ajoute une vue de 96 × 96 pixels couvrant le guide et ses
environs. Elle contient la couleur et la couverture du guide, puis un
petit encodeur la transforme en carte de 24 × 24. Les coordonnées des
tuiles permettent de lire cette carte au bon endroit pendant l'affinage
natif. En validation, l'aperçu est encodé une fois par guide. Les pixels
natifs alimentent toujours le U-Net et la bande de correction reste à
32 pixels.

L'encodeur d'aperçu ajoute 12 632 paramètres, pour un total de 500 217.
Le [plan figé](../raw/b5-guided-cutout-cnn-overview-plan-v001-20261121T131909Z.json)
reprend l'initialisation du réseau local, les tirages, les poids de perte
2/4 et les 8 192 pas du comparatif précédent. Les 58 guides de validation
restent les mêmes. L'essai mesure l'apport de l'aperçu avec le corpus
actuel, en particulier sur les objets adjacents. L'enrichissement du
corpus constituerait une variante distincte.

Les cinq tests passent, dont la cohérence des coordonnées entre deux
tuiles qui se recouvrent. Un essai de deux mises à jour sur CUDA confirme
que l'état initial reproduit le guide et que l'encodeur d'aperçu reçoit
un gradient. Les mesures par objet seront ajoutées après calcul.

Les 8 192 pas et les 58 évaluations sont terminés. Le checkpoint final,
le plan et le résultat du comparatif précédent correspondent à leurs
empreintes. Chaque comparaison reprend le même guide et les mêmes
scores du témoin classique. Les 174 vues de la planche sont présentes.

| Guide | IoU médiane, brut → sans aperçu → avec aperçu | F médian à 2 px, brut → sans aperçu → avec aperçu |
| --- | ---: | ---: |
| Peinture couvrante (25) | 80,7 → 74,1 → 79,6 % | 15,2 → 20,8 → 27,1 % |
| Tracé synthétique (25) | 76,3 → 69,2 → 74,2 % | 5,0 → 6,6 → 9,8 % |
| Tracé à main levée (4) | 76,3 → 72,7 → 75,7 % | 17,3 → 27,5 → 39,9 % |
| Peinture à main levée (4) | 32,2 → 35,0 → 31,0 % | 1,7 → 2,1 → 2,1 % |

Face au CNN local, l'IoU progresse sur 20 peintures couvrantes sur 25,
avec un gain médian apparié de 1,53 point. Face au guide brut, les
régressions d'IoU passent de 14 à 9 peintures et de 14 à 7 tracés.
Sur les peintures couvrantes, la hausse médiane de faux ajouts face
au guide passe de 24 143 à 5 783 pixels. Elle concerne encore 18
masques sur 25, contre 19 avant. Les parties manquantes augmentent
sur 10 masques, contre 8 avant, même si leur écart médian s'améliore.

Sur IMG_8379_DxO, l'IoU de deux personnes voisines progresse de
63,6 à 77,7 % et de 64,0 à 78,0 %. Sur la personne au vêtement fleuri,
la planche montre moins de débordement vers les voisines. Les deux
masques restent derrière le guide brut. La jetée de 3986 régresse de
65,0 à 63,7 %, pour un guide à 70,5 %. Les peintures à main levée restent
fragiles et ne couvrent que quatre objets.

Durée totale de 11 min 37 s. Inférence médiane de 0,87 s, contre 0,83 s
sans aperçu. Pics de 2,38 Gio pour le processus et 0,68 Gio d'allocations
CUDA. Garder l'aperçu comme candidat de développement. Le prochain
comparatif doit vérifier la tenue du gain avec des objets adjacents et
des ouvrages représentés dans un train élargi, et davantage de gestes
à main levée en validation.
[Mesures par objet](../raw/b5-guided-cutout-cnn-overview-result-v001-20261121T131909Z.json).
Planche locale `build-patch_detection/guided-cnn-overview-20261121T131909Z/run/index.html`.

### Préparation de l'extension du corpus — 21 novembre 2026

Le [lot d'annotation](../raw/b5-guided-cutout-extension-worklist-v001-20261121T133846Z.json)
retient 12 nouvelles captures et 23 cibles possibles. Les six premières
photos couvrent 14 cibles. Elles privilégient les personnes proches, une
prise, un ouvrage au premier plan, les branches sur ciel et le surplomb
rocheux au contact du grimpeur. Les six autres complètent les limites entre
eau, roche, ciel et végétation. La liste ne contient pas de jetée dédiée.

Les identifiants de capture, groupes déclarés et empreintes des sources
diffèrent du train courant, du lot de validation et des entrées réservées
pour lesquelles ces champs sont connus. Le voyage Canon 60D réservé reste
écarté. La vérification des événements et des prises voisines reste une
condition de l'admission des nouvelles annotations. Le catalogue de train
est manuel et stocke ses révisions dans un nouveau dossier.

Huit photos de validation reçoivent une file séparée de gestes à main
levée, un contour et une peinture couvrante sur un objet indiqué par photo.
L'annotateur affiche la source seule et conserve les brouillons séparément
des références relues. `export_guided_cutout_user_guides.py` vérifie
l'identité de la cible et les empreintes, puis exporte les gestes comme
entrées d'évaluation. Les deux catalogues et les lanceurs ont été vérifiés
localement. Un brouillon d'essai dans un dossier à part confirme que le
geste est associé au bon masque de référence.

La planche source et les consignes sont dans
`build-patch_detection/guided-extension-20261121T133846Z/index.html`.
Après relecture des nouvelles cibles, le comparatif reprendra le CNN avec
aperçu, les 8 192 pas et les mêmes 58 guides pour mesurer l'effet de
l'extension du train. Les nouveaux gestes utilisateur compléteront la
validation des deux modèles sur une même entrée. Les deux lots sont
actuellement prêts à recevoir les annotations.

### Premiers contours du lot d'apprentissage — 21 novembre 2026

Les 23 cibles des 12 photos sont disponibles dans l'annotateur au statut
`preannotated_ai`. Les six photos prioritaires comptent 14 masques. Quinze
contours utilisent SAM 2.1 tiny sur un recadrage local avec des points
d'inclusion et d'exclusion contrôlés visuellement. Cinq surfaces sont
tracées à partir de leurs limites visibles et trois masques exploitent la
séparation locale des couleurs entre le ciel, la végétation ou la roche.

Les PNG sont enregistrés aux dimensions des sources orientées. Le cyan
indique les pixels inclus et l'orange les pixels incertains. La relecture
doit porter en priorité sur les vêtements et les mains des personnes
proches, les membres sombrement éclairés du grimpeur sous le surplomb, les
ouvertures fines de la canopée de 6V1A0277 et les contours flous de la
végétation sur IMG_8509. Le petit détail sur IMG_8677 reste sans attribution
d'espèce. Seules les parties visibles sont visées.

L'API locale confirme 23 brouillons et zéro masque relu ou exportable.
Les 20 tests ciblés passent, dont celui qui limite l'import en résolution
native au lot d'apprentissage explicitement autorisé et vérifie la
conservation des pixels incertains. Le catalogue des gestes de validation
garde son empreinte. La rubrique **Objet existant** permet de reprendre
chaque contour et de l'enregistrer comme **Relu** après contrôle.
[Empreintes, sélections et révisions](../raw/b5-guided-cutout-training-drafts-v001-20261121T140312Z.json).
Planche locale `build-patch_detection/guided-extension-20261121T133846Z/drafts-assisted-v003/index.html`.

### Reprise de l'eau sur IMG_8709 — 21 novembre 2026

La relecture visuelle a signalé que le contour initial coupait l'eau au
premier plan. Sur cette photo, les rides de l'eau et les écarts locaux
entre canaux aident à séparer les trouées visibles des plantes défocalisées.
Les zones mêlées restent incertaines. Le masque conserve à l'identique la
berge du fond et les exclusions autour des cygnes. La révision 2 est
disponible sous le même objet, au statut `preannotated_ai`, avec la première
révision conservée dans l'historique.
[Contrôles et empreintes](../raw/b5-guided-cutout-img8709-water-refinement-v001-20261121T141443Z.json).

### Lot d'apprentissage relu — 22 novembre 2026

Les 23 dernières révisions des 12 nouvelles photos sont marquées **Relu**.
L'export vérifie les empreintes de chaque source et de chaque masque. Il
retient la révision 2 de « Grenouille verte » sur IMG_8677 et la dernière
version relue de l'eau sur IMG_8709.

L'essai préparé fait passer l'apprentissage de 47 à 70 masques. Il reprend
le CNN avec aperçu, les 8 192 pas, la même graine et les mêmes 58 guides de
validation. Les contrôles de séparation couvrent les identifiants, groupes
déclarés, empreintes et noms de capture. La vérification visuelle des trois
images dans le dossier partagé `Paysage` confirme des scènes distinctes
(toit et jardin, sous-bois, côte au clair de lune). Les gestes du nouveau
lot de validation restent à collecter. Aucun entraînement n'a été lancé
pour cette préparation.
[Plan et empreintes des références](../raw/b5-guided-cutout-cnn-expanded-plan-v001-20261122T111132Z.json).

### Comparaison à 70 masques — 22 novembre 2026

Les 8 192 pas et l'évaluation des 58 guides sont terminés. Le point de
contrôle final correspond à l'empreinte du résultat. Les scores du guide
brut et du traitement classique sont identiques pour les 58 paires. Les
valeurs IoU ci-dessous sont des médianes exprimées en pourcentage.

| Guide | Nombre | Brut | CNN avec 47 masques | CNN avec 70 masques | Médiane des écarts appariés |
| --- | ---: | ---: | ---: | ---: | ---: |
| Peinture couvrante synthétique | 25 | 80,68 | 79,61 | 83,80 | +0,75 pt |
| Contour synthétique | 25 | 76,34 | 74,20 | 75,80 | −0,27 pt |
| Contour manuel | 4 | 76,29 | 75,75 | 75,84 | −0,05 pt |
| Peinture manuelle | 4 | 32,23 | 31,03 | 31,73 | −0,11 pt |

La peinture couvrante synthétique progresse sur 17 cas sur 25. Le
nombre de résultats sous le guide brut passe de 9 à 6. Le score médian
de bordure à 2 px recule toutefois de 27,1 à 23,4 %. Les deux contours
d'ouvrages qui régressent le plus sont sur IMG_3986 (65,12 → 57,84 %)
et IMG_3951 (74,43 → 69,19 %). Des personnes proches progressent sur
IMG_8379_DxO et 7Y6A7618. Les gestes manuels restent trop peu nombreux
pour conclure sur l'usage en retouche. Les écarts entre médianes et
médianes des écarts appariés montrent l'hétérogénéité des gains.

Durée totale de 12 min. L'inférence médiane passe de 0,87 à 0,89 s.
Pics de 2,52 Gio pour le processus et 0,68 Gio d'allocations CUDA.
Conserver le modèle élargi comme candidat pour les peintures couvrantes.
Évaluer les gestes à main levée et les ouvrages avant de retenir un
modèle pour l'ensemble des usages. Ce comparatif repose sur une seule
graine et le même lot de validation.
[Mesures de la campagne](../raw/b5-guided-cutout-cnn-expanded-result-v001-20261122T111132Z.json)
et [écarts appariés](../raw/b5-guided-cutout-cnn-expanded-comparison-v001-20261122T120243Z.json).
Planche locale `build-patch_detection/guided-cnn-expanded-20261122T111132Z/run/index.html`.

### Comparatif des gestes utilisateur préparé — 22 novembre 2026

Huit photos attendent chacune deux gestes faits dans l'annotateur, un contour
fermé nommé `trace` et un passage de pinceau nommé `peinture`, sauvegardés en
brouillon. Les deux jetées, puis les personnes proches, sont prioritaires.
L'annotateur montre la photo source seule. Les masques relus sont déjà
enregistrés comme références de mesure et conservent leurs empreintes.

Le comparateur recharge les points de contrôle finaux des CNN à 47 et à
70 masques, sans entraînement. Pour chaque geste, il mesure le guide seul
et les deux sorties sur la même référence, avec IoU et précision des
bordures à 2 et 5 pixels. Il compte aussi les régressions face au guide seul.
Les deux modèles ont été chargés sur GPU et la génération de la planche
a été vérifiée sur un ancien geste. Le nouveau lot est à zéro geste sur 16
à la préparation. Il complète la validation de développement sur les
photos déjà connues, avec des gestes nouveaux.
[Plan et empreintes des modèles](../raw/b5-guided-cutout-user-gestures-plan-v001-20261122T121037Z.json).

### Comparatif des 16 gestes utilisateur — 22 novembre 2026

Les deux points de contrôle ont traité les huit contours et huit peintures
sauvegardés. Trois gestes doubles ont été rattachés à des références
existantes correspondant aux sujets visés, la personne en bleu sur
7Y6A7618, le ciel sur IMG_8116 et la personne sur IMG_8429_DxO. Les coups
de gomme sont conservés. Le masque reconstruit correspond pixel par pixel
au brouillon enregistré pour chaque geste. Le CNN reçoit la photo et le
masque du geste. Les clics enregistrés servent uniquement à l'annotation.

| Geste | IoU médiane du guide seul | CNN à 47 masques | CNN à 70 masques |
| --- | ---: | ---: | ---: |
| Contour manuel | 84,52 % | 73,64 % | 69,89 % |
| Peinture manuelle | 82,20 % | 74,00 % | 71,13 % |

Le CNN à 47 masques passe sous le guide sur 14 gestes sur 16, et le CNN
à 70 masques sur 16 sur 16. Pour le contour de la jetée IMG_3986,
l'IoU passe de 76,91 % à 70,93 % puis 61,01 %. Le modèle élargi perd
des parties de l'ouvrage et ajoute du fond. Sur les contours manuels,
le score médian de bordure à 2 px monte de 9,49 % à 14,41 % et 13,64 %
respectivement. Ce gain local accompagne une perte de fidélité du masque
dans son ensemble.

La correction automatique est écartée à ce stade. L'amélioration mesurée
sur les peintures couvrantes synthétiques ne se retrouve pas sur ces gestes
réels. Si l'étude se poursuit, constituer des paires geste/masque sur
d'autres photos pour apprendre des corrections plus petites et garder ces
16 gestes pour mesurer les régressions de développement. Les 16 gestes
viennent d'une seule personne, sur huit photos de validation déjà connues.
[Cibles effectivement sélectionnées](../raw/b5-guided-cutout-user-gestures-targets-v001-20261122T153915Z.json)
et [mesures par geste](../raw/b5-guided-cutout-user-gestures-result-v001-20261122T153915Z.json).
Planche locale `build-patch_detection/guided-user-gestures-20261122T153915Z/index.html`.

### Collecte de gestes d'apprentissage préparée — 22 novembre 2026

Huit photos de huit séances d'apprentissage ont chacune une cible relue
et deux gestes à enregistrer. Le premier groupe couvre un toit, deux
personnes proches et une poignée d'escalade avec une ouverture. Le
grimpeur sous le surplomb, l'eau entre les plantes, le ciel au-dessus de
la crête et la grenouille complètent le lot. Le catalogue sert uniquement
les sources, et la planche repère les deux petits objets avec un cercle.
Les empreintes, identifiants de capture et groupes des références sont
distincts de la validation et de la réserve connues.

Le stockage est distinct du lot des 16 gestes déjà évalués. Un essai
de sauvegarde et de lecture isolé confirme la conservation des coups
de gomme et l'affectation au train. Les 16 gestes de validation
s'exportent toujours dans leur ensemble. Le catalogue de collecte
et le plan ont été vérifiés. L'entraînement reste à préparer une
fois les gestes collectés.

Cette collecte forme un pilote de huit scènes. L'essai comparera
le guide seul, les points de contrôle existants, puis une correction
restreinte à une bande le long du contour. Il comparera également
le modèle existant et celui adapté aux gestes réels sous la même
restriction. La largeur de la bande sera définie sur l'apprentissage.
Sur les 16 gestes de validation, mesurer les gains appariés, les
régressions et les modifications éventuelles en dehors de la bande.
[Plan de collecte et de comparaison](../raw/b5-guided-cutout-training-gestures-plan-v001-20261122T154318Z.json).
Planche locale `build-patch_detection/guided-training-gestures-20261122T154318Z/index.html`.

### Corrections limitées au voisinage du contour — 22 novembre 2026

Les 16 gestes d'apprentissage ont été récupérés avec leur géométrie
enregistrée. Le modèle à 70 masques a été utilisé avec ses poids figés.
Cinq demi-largeurs de bande ont été essayées sur ces gestes, de 4 à 64
pixels natifs. Le critère fixé dans le plan retient 4 pixels de part et
d'autre du contour, avec un écart apparié médian de −0,15 point d'IoU sur
l'apprentissage. Le guide reste intact à l'extérieur de la bande, y
compris dans les ouvertures hors de portée de leurs bords.

| Validation | Guide seul, IoU médiane | CNN libre | CNN limité à 4 px | Écart apparié médian au guide | Cas améliorés |
| --- | ---: | ---: | ---: | ---: | ---: |
| Contours manuels | 84,52 % | 69,89 % | 80,86 % | −0,60 pt | 3 / 8 |
| Peintures manuelles | 82,20 % | 71,13 % | 79,44 % | −0,07 pt | 4 / 8 |

Les 16 scores des guides seuls concordent avec le précédent banc.
Aucun pixel hors bande n'a changé. Le score médian de bordure à 2 px
passe de 9,49 à 12,36 % sur les traces et de 21,69 à 23,54 % sur les
peintures. Neuf gestes perdent cependant en IoU, dont deux sur
IMG_8379_DxO de 5,93 et 6,39 points. La limite spatiale réduit les dégâts
du modèle libre sans rendre la correction automatique fiable. Le futur
essai d'adaptation devra apprendre à conserver le masque là où il est déjà
correct, puis démontrer son apport face au modèle figé sous la même
restriction. Aucun poids n'a été modifié et la réserve reste fermée.
[Plan du banc](../raw/b5-guided-cutout-boundary-plan-v001-20261122T162651Z.json)
et [mesures par geste](../raw/b5-guided-cutout-boundary-result-v001-20261122T162651Z.json).

### Adaptation aux gestes réels préparée — 22 novembre 2026

Le pilote fixe 512 pas, quatre scènes distinctes par lot et douze
tuiles échantillonnées par geste sur les 16 gestes d'apprentissage.
Les caractéristiques du CNN à 70 masques sont réutilisées. Seuls le
dernier bloc du décodeur et la couche de sortie sont entraînés. La
couche de sortie est remise à zéro pour que le modèle rende exactement
le guide au départ. La perte pénalise les modifications de pixels
corrects et ignore les références incertaines. À l'entraînement et à
l'évaluation, la bande est fixée à 4 pixels natifs. Le reste de la
sélection est conservé à l'inférence.

Le point de contrôle final sera comparé au guide seul et au modèle
figé limité à la même bande sur les 16 gestes de validation. Les
mesures portent sur l'IoU appariée, les régressions et la précision des
bordures à 2 et 5 pixels. Un contrôle GPU isolé de deux pas a vérifié
l'enregistrement du modèle, les 16 évaluations et l'absence de
modification hors bande. Le pilote de 512 pas reste à lancer.
[Configuration et empreintes](../raw/b5-guided-cutout-adaptation-plan-v001-20261122T163123Z.json).

### Résultat de l'adaptation de 512 pas — 22 novembre 2026

Les 512 pas et les 16 évaluations ont pris 42,8 s. Les moyennes de
perte de chaque bloc de 128 pas passent de 0,8009 à 0,6474. La sortie
adaptée change 215 343 pixels sur les 16 gestes, tous dans la bande
autorisée. Ces 512 pas suffisent pour rendre l'effet de l'adaptation
mesurable sur le pilote.

| Guide manuel | IoU médiane guide seul | CNN figé à 4 px | CNN adapté à 4 px | Médiane des écarts appariés au guide |
| --- | ---: | ---: | ---: | ---: |
| Contour | 84,52 % | 80,86 % | 83,75 % | +0,17 pt |
| Peinture | 82,20 % | 79,44 % | 82,02 % | −0,01 pt |

Le CNN adapté améliore 9 gestes sur 16 face au guide, contre 7 pour
le CNN figé. Les plus fortes pertes sur IMG_8379_DxO passent de
5,93 à 1,17 point pour le contour et de 6,39 à 1,01 point pour la
peinture. Le score de bordure à 2 px progresse par rapport au guide
seul, de 9,49 à 12,08 % sur les contours et de 21,69 à 23,95 % sur les
peintures. Sept gestes perdent encore en IoU. Les médianes par modèle
et les médianes d'écarts appariés répondent à deux questions distinctes.
Cette exécution teste une seule graine et huit scènes d'apprentissage.
Elle montre une meilleure conservation du geste, sans établir un gain
suffisant pour une correction automatique.
[Résultats et point de contrôle](../raw/b5-guided-cutout-adaptation-result-v001-20261122T163123Z.json).

### Adaptation prolongée à 2 048 pas — 22 novembre 2026

Le même entraînement a été rejoué depuis la même initialisation avec
la même graine. Les 512 premières pertes concordent à 2,4 × 10⁻⁷ près.
La perte moyenne des 128 derniers pas passe de 0,6474 à 0,5936.
L'entraînement et l'évaluation des 16 gestes ont pris 56,2 s. Aucun
pixel hors de la bande de 4 pixels n'a été modifié.

| Guide manuel | IoU médiane guide seul | Adaptation à 512 pas | Adaptation à 2 048 pas | Écart apparié médian à 512 pas |
| --- | ---: | ---: | ---: | ---: |
| Contour | 84,52 % | 83,75 % | 83,68 % | +0,02 pt |
| Peinture | 82,20 % | 82,02 % | 81,93 % | −0,01 pt |

L'entraînement prolongé améliore 8 gestes sur 16 face au guide, contre
9 à 512 pas. Le score médian de bordure à 5 px gagne 1,62 point sur
les contours et perd 3,50 points sur les peintures. Sur la personne
au vêtement fleuri d'IMG_8379_DxO, les pertes par rapport au guide
atteignent environ 1,50 point pour les deux gestes, contre 1,17 et
1,01 point à 512 pas. Conserver le point de contrôle à 512 pas comme
candidat. Allonger cette adaptation sur les mêmes huit scènes donne
une perte d'apprentissage plus faible avec un gain de validation
négligeable. La réserve reste fermée.
[Plan prolongé](../raw/b5-guided-cutout-adaptation-long-plan-v001-20261122T163658Z.json)
et [résultats par geste](../raw/b5-guided-cutout-adaptation-long-result-v001-20261122T163658Z.json).

### Essai d'abstention locale préparé — 22 novembre 2026

Le CNN adapté à 512 pas reste figé. Dans la bande de 4 pixels, un pixel
ne peut changer de classe que si la valeur absolue du logit dépasse
ou atteint le seuil. Ce score sert à classer les propositions de
correction. Il n'exprime pas une probabilité calibrée.

Les seuils 0,5, 1 et 2 sont comparés au modèle sans seuil sur les 16
gestes d'apprentissage. Un seuil est admissible s'il réduit le nombre
de régressions d'au moins 0,25 point d'IoU et s'il conserve au moins
deux améliorations de cette ampleur. Le seuil retenu, s'il en existe
un, est appliqué ensuite aux 16 gestes de validation. Pour conclure,
il faut réduire les régressions de cette ampleur face au modèle sans
seuil, conserver au moins deux améliorations et éviter une baisse
de l'écart médian apparié sur chaque type de geste.

Un contrôle GPU sur le premier geste de validation a retrouvé le
score précédent au seuil zéro et vérifié que la hausse du seuil
supprime des changements sans en ajouter. Ce contrôle a servi à
vérifier l'implémentation. Le comparatif complet reste à lancer.
[Seuils, critères et empreintes](../raw/b5-guided-cutout-abstention-plan-v001-20261122T164621Z.json).

### Résultat de l'abstention locale — 22 novembre 2026

Le seuil de logit 0,5 est retenu sur l'apprentissage. Il y réduit les
régressions d'au moins 0,25 point d'IoU de quatre à zéro et conserve
deux améliorations de cette ampleur. Sur les 16 gestes de validation,
le nombre de régressions de cette ampleur passe de quatre à trois.
Le nombre de gains d'au moins 0,25 point baisse de cinq à trois.
Le nombre total de gestes en régression reste à sept.

| Validation | Écart IoU apparié médian au guide, sans seuil | Seuil 0,5 |
| --- | ---: | ---: |
| Contour manuel | +0,172 pt | +0,097 pt |
| Peinture manuelle | −0,012 pt | −0,032 pt |

Le seuil conserve 150 994 modifications sur 215 343. Parmi les
modifications évaluables, les corrections justes passent de 118 573
à 82 204 et les corrections erronées de 65 365 à 46 803. La part de
corrections justes baisse d'environ 64,5 à 63,7 %. Sur IMG_8379_DxO,
la peinture perd 0,40 point face au guide au lieu de 1,01 point,
et le contour perd 0,83 point au lieu de 1,17 point. Le seuil réduit
l'ampleur de cette erreur tout en retirant des corrections utiles
ailleurs.

Le critère fixé avant l'essai échoue sur les deux écarts médians
appariés. La valeur absolue du logit ne suffit pas à distinguer
les corrections fiables dans ce pilote. Conserver le guide comme
comportement de référence pour IPR.
[Mesures par geste](../raw/b5-guided-cutout-abstention-result-v001-20261122T164621Z.json).

### Apprentissage direct des modifications — 22 novembre 2026

Le pilote apprend si chaque pixel doit changer de classe par rapport
au geste initial. La cible d'apprentissage est la différence entre
le geste et le masque relu. Les pixels incertains sont exclus de la
perte. Le CNN reprend les caractéristiques du modèle à 70 masques.
Le dernier bloc du décodeur et la tête sont entraînés pendant 512 pas,
dans la bande de 4 pixels, sur les mêmes 16 gestes d'apprentissage.
Les erreurs à corriger reçoivent un poids deux fois supérieur.
La décision consiste à inverser la classe si le logit est positif.

| Validation | IoU médiane du guide seul | Adaptation antérieure à 512 pas | Prédiction directe des modifications |
| --- | ---: | ---: | ---: |
| Contour | 84,52 % | 83,75 % | 75,98 % |
| Peinture | 82,20 % | 82,02 % | 74,93 % |

La campagne se termine en 44,6 s. Les 16 gestes régressent face au
guide. Le modèle change 1 477 315 pixels, environ 6,9 fois plus que
l'adaptation précédente, tous dans la bande autorisée. Les deux gestes
sur IMG_8379_DxO perdent plus de 15 points d'IoU. Le résultat écarte
cette configuration. Il ne permet pas d'isoler l'effet de la cible
de celui du poids de classe et de la règle de décision. Le comportement
de référence d'IPR reste le geste seul.
[Plan](../raw/b5-guided-cutout-flip-plan-v001-20261122T184756Z.json)
et [mesures](../raw/b5-guided-cutout-flip-result-v001-20261122T184756Z.json).

### Calibration par scènes exclues — 22 novembre 2026

Le modèle de modification directe a été réentraîné avec un coût
identique pour les changements et la conservation. Les huit scènes
ont été réparties en deux groupes. Le contour et la peinture d'une
même scène restent ensemble. Chaque modèle est entraîné pendant
512 pas sur quatre scènes et évalué sur les quatre autres. Les
quatre seuils sont comparés sur les 16 gestes ainsi évalués hors
entraînement.

| Seuil | Gains ≥ 0,25 pt d'IoU | Pertes ≥ 0,25 pt | Écart apparié médian au guide |
| ---: | ---: | ---: | ---: |
| −0,8 | 1 | 10 | −1,56 pt |
| −0,4 | 1 | 10 | −1,10 pt |
| 0 | 2 | 7 | −0,11 pt |
| 0,4 | 1 | 2 | ≈ 0,00 pt |

Aucun seuil ne satisfait les critères fixés avant l'essai. Le seuil
de 0,4 réduit les pertes fortes mais conserve un seul gain de
cette ampleur, et la médiane appariée des peintures reste légèrement
négative. L'expérience dure 71 s et s'arrête à la calibration.
Aucun nouveau point de contrôle final n'est retenu. Les 16 gestes de
validation et la réserve ne sont pas évalués dans cet essai. Les
caractéristiques du modèle initial à 70 masques ont vu les scènes
d'apprentissage sous forme de guides synthétiques. L'exclusion des
scènes concerne l'adaptation aux gestes réels.

Un diagnostic sur ces 16 gestes d'apprentissage remplace les pixels
connus par la référence dans la bande pour calculer un plafond. À
4 pixels, le gain médian possible est de 3,18 points d'IoU et un tiers
des erreurs sont à portée en médiane. À 8 pixels, le plafond atteint
4,74 points et 57 % des erreurs. La bande à 4 pixels contient donc
déjà des corrections utiles que les modèles ne sélectionnent pas de
façon fiable. Élargir la bande expose plus de pixels et ne répond pas
à ce défaut de décision. Le comportement de référence reste le geste
seul dans IPR.
[Calibration par geste](../raw/b5-guided-cutout-flip-calibration-result-v001-20261122T185138Z.json)
et [plafond des corrections locales](../raw/b5-guided-cutout-band-ceiling-v001-20261122T185428Z.json).

### Recalage des bords par contraste — 22 novembre 2026

Les travaux de segmentation interactive par graphe utilisent les
contrastes de l'image et des étiquettes imposées par le geste. Le
pilote IPR reprend ces deux principes avec des chemins locaux
concurrents. Dans une bande autour du contour, chaque pixel compare
le coût d'accès au fond et à l'objet fixés à l'extérieur. Un pas
coûte davantage lorsqu'il traverse un contraste RVB. Un pixel
garde sa classe initiale quand l'avantage est trop faible ou
qu'une des deux classes est inaccessible. Le pilote utilise un
voisinage à quatre pixels et un nombre borné d'itérations. Il ne
réimplémente pas l'optimisation de GrabCut.
[Article GrabCut](https://www.microsoft.com/en-us/research/publication/grabcut-interactive-foreground-extraction-using-iterated-graph-cuts/).

Sur les 16 gestes d'apprentissage, six réglages combinent une
demi-largeur de 4 ou 8 pixels et trois marges. Le réglage de 8
pixels et de marge 0,15 franchit le filtre fixé avant l'essai
avec six gains d'au moins 0,25 point d'IoU et aucune perte de
cette ampleur. Il améliore ensuite 15 des 16 gestes de validation.
Le gain apparié médian est de 0,021 point d'IoU. Le meilleur gain
est de 0,155 point et l'unique régression de 0,242 point concerne
le contour de la personne au vêtement fleuri sur IMG_8379_DxO.
Aucun geste ne franchit 0,25 point de gain en validation, ce qui
rend cette version utile comme témoin conservateur.
[Mesures par geste](../raw/b5-guided-cutout-geodesic-result-v001-20261122T190331Z.json).

### Bande de contraste élargie — 22 novembre 2026

Deux demi-largeurs supplémentaires de 12 et 16 pixels, chacune
avec deux marges, sont évaluées sur l'apprentissage. Le réglage
retenu est de 12 pixels et de marge 0,10, avec six gains d'au
moins 0,25 point et aucune perte de cette ampleur. Les 16 gestes
de validation sont ensuite rejoués. Le guide seul reproduit ses
mesures précédentes.

| Validation | Gain médian apparié d'IoU | Gestes améliorés | Gains ≥ 0,25 pt | Pertes ≥ 0,25 pt |
| --- | ---: | ---: | ---: | ---: |
| 8 px, marge 0,15 | +0,021 pt | 15 / 16 | 0 | 0 |
| 12 px, marge 0,10 | +0,081 pt | 14 / 16 | 2 | 1 |

À 12 pixels, les deux gains d'au moins 0,25 point concernent
des contours humains sur IMG_8379_DxO (+0,97 point) et 7Y6A7618
(+0,39 point). La perte de 0,28 point concerne la peinture sur
IMG_8379_DxO. Le gain médian apparié est de +0,11 point sur les
contours et de +0,08 point sur les peintures. Le contrôle d'intégrité
confirme l'absence de modification hors bande. Le gain est mesurable,
surtout sur deux contours. La condition de trois gains de cette
ampleur fixée pour la calibration n'est pas atteinte en validation.
Conserver 12 pixels comme candidat à la revue visuelle, et 8 pixels
comme témoin conservateur. Le lot de développement a été réutilisé.
La réserve reste fermée et l'intégration dans IPR reste en attente
d'une confirmation sur de nouveaux gestes.
[Résultats de la bande élargie](../raw/b5-guided-cutout-geodesic-wide-result-v001-20261122T190514Z.json).

### Revue visuelle à la résolution source — 22 novembre 2026

Six gestes illustrent des écarts observés sur les résultats précédents.
Chaque vignette de 192 × 192 pixels source compare le geste seul, les
bandes de 8 et 12 pixels et la référence relue. Les scores globaux
reproduisent les mesures déjà consignées. En vert, la carte montre les
pixels correctement repris par la bande de 12 pixels. En rose, elle
montre les nouvelles erreurs. Les zones agrandies sont choisies pour
illustrer les gains ou les pertes. Elles ne constituent pas un échantillon
aléatoire.

Sur le contour de 7Y6A7618, la bande de 12 pixels récupère une portion du
bas de pantalon au contact du fond. Dans le recadrage choisi, elle corrige
1 417 pixels et en dégrade 32. La bande de 8 pixels en corrige 92 sans
erreur locale. Sur IMG_8379_DxO, la bande large récupère mieux le bas du
vêtement à partir du contour. Avec la peinture, elle rogne ou étend des
parties du masque près du poignet, de la corde et du tapis. Dans
le recadrage le plus défavorable, elle corrige 180 pixels et en dégrade
643, contre 133 et 248 pour 8 pixels. Les deux gestes sont associés à la
même cible. Un contraste peut suivre une frontière voisine sans respecter
le sujet visé, notamment près d'une occlusion.

Sur les jetées, la reprise est locale. Le recalage atteint des portions
au contact de l'eau, avec peu d'effet sur le masque entier. La bande
de 12 pixels reste un candidat à vérifier pour les contours nets. Les
peintures et les occlusions demandent davantage de preuves avant toute
correction automatique.
[Coordonnées et mesures des vignettes](../raw/b5-guided-cutout-geodesic-review-v001-20261122T191325Z.json).
Planche locale `build-patch_detection/guided-cutout-geodesic-review-20261122T191325Z/index.html`.

### Jonctions, occlusions et préparation de la confirmation — 24 novembre 2026

Trois variantes conservent une modification à 12 pixels si elle
concorde avec le recalage à 8 pixels, avec le recalage à 12 pixels
après un lissage RVB léger (σ équivalent au rayon de 1,5 px du filtre
Pillow), ou avec les deux. Le banc ne change aucune valeur hors
bande. La variante utilisant le lissage seul est retenue sur les
16 gestes d'apprentissage. Les références et mesures antérieures
des bandes de 8 et 12 pixels sont reproduites exactement sur les
16 gestes de validation de développement.

| Méthode | Gain IoU apparié médian | Gestes améliorés | Gains ≥ 0,25 pt | Pertes ≥ 0,25 pt |
| --- | ---: | ---: | ---: | ---: |
| 8 pixels | +0,021 pt | 15 / 16 | 0 | 0 |
| 12 pixels | +0,081 pt | 14 / 16 | 2 | 1 |
| 12 pixels avec accord natif et lissé | +0,054 pt | 15 / 16 | 2 | 0 |

Sur IMG_8379_DxO, la peinture passe de −0,284 à +0,040 point d'IoU.
Le contour de la même personne conserve +0,395 point, contre +0,973
sans l'accord. La variante limite donc une erreur d'occlusion du
témoin à 12 pixels en échange d'une partie du gain sur un contour
net. Le développement reste en dessous des trois gains significatifs
visés pour la confirmation. La configuration avec accord est figée
pour la prochaine mesure sur les deux types de geste.
[Mesures sur les jonctions](../raw/b5-guided-cutout-junctions-result-v001-20261124T124007Z.json).

Huit photos de huit groupes distincts des groupes de développement
connus, couvrant personnes, ciel, petite voile et ouvrage derrière
des personnes, sont sélectionnées pour la confirmation. Les
empreintes et identifiants ne recoupent pas les sources de
développement renseignées. Les masques préparés avec SAM guidé ou
tracé visuel restent en brouillon. Les coups de pinceau et contours
sont collectés dans un autre dossier sur les photos sources. Le
comparateur exige les huit références relues et les 16 gestes.
Les deux catalogues s'ouvrent localement, et les 20 tests du corpus
passent. La réserve demeure fermée.
[Lot et empreintes](../raw/b5-guided-cutout-confirmation-preparation-v002-20261124T124510Z.json)
et [plan figé de confirmation](../raw/b5-guided-cutout-confirmation-plan-v001-20261124T124510Z.json).
Planche locale `build-patch_detection/guided-confirmation-20261124T124319Z/index.html`.

### Confirmation sur huit nouvelles scènes — 24 novembre 2026

Les huit références relues et les 16 gestes sont admis par le
comparateur. La variante figée à 12 pixels avec accord entre
l'image native et légèrement lissée est comparée au geste seul et
aux deux témoins. Chaque masque et chaque geste est lié à son
empreinte. Les critères quantitatifs de confirmation sont
atteints avec quatre gains d'au moins 0,25 point, aucune perte
de cette ampleur et un écart médian positif pour chaque geste.

| Méthode | Gain apparié médian d'IoU | Gestes améliorés | Gains ≥ 0,25 pt | Pertes ≥ 0,25 pt |
| --- | ---: | ---: | ---: | ---: |
| 8 pixels | +0,047 pt | 13 / 16 | 4 | 0 |
| 12 pixels | +0,101 pt | 12 / 16 | 4 | 0 |
| 12 pixels avec accord natif et lissé | +0,056 pt | 13 / 16 | 4 | 0 |

Pour le candidat, les gains médians appariés sont de +0,034 point
sur les contours et +0,063 point sur les peintures. Le score
médian de bordure à 2 pixels passe de 10,19 à 10,88 % sur les
contours et de 10,31 à 10,61 % sur les peintures. Les quatre gains
d'au moins 0,25 point sont concentrés sur la voile de kitesurf
IMG_6794 (+2,42 et +2,59 points) et la personne tenant la corde
sur IMG_5364 (+0,26 et +0,52 point).

La planche native permet de contrôler les zones de gain et de perte
sur les 16 gestes. Le recalage retire du ciel le long de la voile
et déplace la limite du pantalon vers le bord visible. Des erreurs
locales persistent dans les creux entre les mains et la roche sur
IMG_6203 et au voisinage des feuilles sur 6V1A9015-2. Aucun pixel
hors de la bande n'a changé et aucune bascule de cible n'est visible
dans les recadrages examinés. Ce constat reste limité à huit scènes.

Le prototype Python du candidat seul prend 3,85 s en médiane
et 6,66 s au maximum sur la machine hôte, hors décodage et rendu
de la planche. Le processus de revue culmine à 1,50 Gio. Cette
mesure de mémoire inclut les données de comparaison et la
génération de la planche. La confirmation autorise la préparation
d'un prototype moteur à la demande avec aperçu et annulation.
Avant le raccordement, optimiser le calcul sur la bande et vérifier
la parité pixel à pixel avec le banc, puis mesurer la latence et la
mémoire dans les conditions d'usage. Les défauts fins restent à
revoir visuellement avant livraison.
[Mesures de confirmation](../raw/b5-guided-cutout-confirmation-result-v001-20261124T180107Z.json)
et [recadrages et coûts](../raw/b5-guided-cutout-confirmation-review-v001-20261124T180424Z.json).
Planche locale `build-patch_detection/guided-confirmation-review-20261124T180424Z/index.html`.

### Prototype moteur natif et parité des masques — 24 novembre 2026

Le module C++17 `GuideRefinement` prend une image RGB8 dans le
repère source et un masque binaire. Le calcul repère le rectangle
de la frontière, puis propage les coûts uniquement sur les pixels
de la bande. Le lissage RGB8 garde le rayon et les arrondis du
banc. Il est calculé sur ce rectangle agrandi du support du
filtre et des ancrages. Le nombre d'itérations, les coûts et la
règle d'accord du candidat à 12 pixels restent identiques.
[Implémentation de référence du filtre Pillow](https://github.com/python-pillow/Pillow/blob/main/src/libImaging/BoxBlur.c).

Les 16 gestes du lot de confirmation reproduisent le masque Python
pixel par pixel. Aucun pixel hors bande n'a changé. Trente masques
synthétiques, couvrant notamment des bords d'image, des guides
uniformes et des images d'une ligne ou d'une colonne, reproduisent
également le résultat. Le test C++ vérifie les entrées invalides,
le guide vide, une frontière décalée et l'annulation sans retour de
masque partiel. Le test ciblé passe aussi avec la cible du projet
compilée en Release sous MSVC. Cette cible et celle compilée sous
MinGW produisent les mêmes empreintes pour les 16 masques.
[Parité MSVC et MinGW](../raw/b5-guided-cutout-native-msvc-parity-v001-20261124T185928Z.json).

| Calcul du masque sur la machine hôte | Python | C++ MinGW 13.1 |
| --- | ---: | ---: |
| Médiane sur 16 gestes | 3,89 s | 0,23 s |
| Maximum sur 16 gestes | 6,67 s | 0,74 s |

Le chronométrage couvre le recalage et le lissage, hors lecture,
écriture et décodage. Le pic de mémoire observé sur trois mesures
du processus natif, avec les tampons d'entrée, va de 94 à 367 Mio.
Cette plage décrit trois scènes sélectionnées de complexité
différente, pas le maximum de la campagne entière. Le module est
disponible pour un raccordement asynchrone avec aperçu et annulation.
La mesure dans l'application et le parcours de sauvegarde du masque
restent à qualifier.
[Parité et temps par geste](../raw/b5-guided-cutout-native-parity-v001-20261124T185446Z.json)
et [mesures mémoire](../raw/b5-guided-cutout-native-memory-v001-20261124T185757Z.json).

### Raccordement dans le panneau Masques — 24 novembre 2026

Le bouton **Affiner** prend comme guide une zone peinte au pinceau ou tracée
avec **Contour fermé**. Le contour se ferme au relâchement. Le calcul tourne
sur le développement source de pleine définition, dans son repère orienté,
avant les retouches et la géométrie de la recette. Dans l’interface, la
surimpression montre le résultat proposé. **Annuler** interrompt un calcul
en cours ou retire l’aperçu. Un changement d’image élimine la proposition.

**Appliquer** crée une étape d’historique. La recette conserve le guide et
ajoute une correction qui enregistre uniquement les pixels inclus ou exclus.
Les corrections sont ancrées dans le repère de la photo et suivent les
transformations géométriques. Le fichier `.ipr` format 14 conserve la
correction avec le masque. Le prototype s’exécute sur CPU.

Le build Windows MSVC Release passe les cinq tests ciblés
`guideRefinementTests`, `editorMasksTests`, `masksQmlTests`, `sidecarTests`
et `sidecarJsonTests`. Les tests vérifient notamment l’annulation pendant
le calcul et après l’aperçu, la confirmation en une seule étape, la rotation
d’un quart de tour, l’annulation et le rétablissement dans l’historique, ainsi
que la réouverture de la photo avec sa correction. Le contrôle visuel sur
les photos du corpus et le chronométrage du parcours complet dans IPR restent
à faire.

### Contrôle du premier geste au pinceau sur 6V1A9539 — 24 novembre 2026

La capture utilisateur montre un halo coloré sur le mur et plusieurs
extrémités de doigts partiellement désaturées. Le fichier `.ipr` associé
contient deux traits de pinceau suivis d’une correction raster appliquée.
Les 294 segments de la correction changent 593 pixels sur l’image source
de 4 639 × 6 959 pixels, dont 578 ajoutés et 15 retirés.

La bande de recherche est de 12 pixels source de chaque côté du seuil de
couverture à 0,5. Les deux traits utilisent un rayon source de 153 pixels
et un contour progressif de 50 %, soit une transition d’environ 77 pixels
pour un trait isolé. La correction stockée ne modifie que les pixels
reclassés. La couverture intermédiaire du pinceau reste donc visible
en dehors de ces changements, et une partie oubliée au-delà de la bande
ne peut pas être récupérée. L’audit confirme le raccordement et la
sauvegarde. Ce geste montre que le résultat au pinceau reste insuffisant
pour un détourage propre du bras et de la main.
[Données du contrôle](../raw/b5-guided-cutout-ipr-brush-audit-v001-20261124T195127Z.json).

### Frontière de l’objet et contrastes internes — 24 novembre 2026

Sur 6V1A9539, un deuxième essai avec **Contour fermé** laisse encore du mur
dans l’aperçu et coupe une partie du bras sombre. Le contour progressif
du pinceau ne suffit donc pas à expliquer le défaut. Le candidat relié à
IPR est la propagation géodésique à 12 pixels, guidée par les différences
de couleur. Il ne dispose pas d’un apprentissage de la frontière de l’objet.
Le tracé fermé enregistré a été copié dans le dossier de build local pour
rejouer exactement ce geste. Il précède l’application de la proposition.
L’empreinte SHA-256 de cette copie est
`b324c4f923fe225f8ac0e2792a251ae1a02d0dc9a87438b4ec5846a6a6fafa39`.

Le prochain essai reprend le CNN guidé par le geste. Un recadrage de
contexte couvre la zone visée et son voisinage, puis des tuiles en pixels
natifs affinent sa frontière. Comparer, avec les mêmes gestes, données et
budget, une supervision du masque seul à une supervision du masque et
d’une sortie de frontière. Les frontières sont dérivées des masques relus.
Les trous du mur, les ombres internes, les motifs des vêtements et les
prises voisines constituent des exemples de contrastes qui ne suivent pas
la frontière de la cible. Les zones d’annotation incertaine restent exclues
de la perte de frontière. La séparation entre contexte et détail local est
documentée par [FocalClick](https://openaccess.thecvf.com/content/CVPR2022/papers/Chen_FocalClick_Towards_Practical_Interactive_Image_Segmentation_CVPR_2022_paper.pdf).
La supervision explicite de frontière est documentée par
[Gated-SCNN](https://openaccess.thecvf.com/content_ICCV_2019/papers/Takikawa_Gated-SCNN_Gated_Shape_CNNs_for_Semantic_Segmentation_ICCV_2019_paper.pdf).

Comparer à chaque fois le geste brut et l’affinage IPR actuel. Pour
6V1A9539, préparer une référence relue du bras et de la main à partir de
la photo source, puis réserver le cas à la vérification. Sur les autres
scènes réservées, mesurer le score de contour en pixels natifs ainsi que
les ajouts erronés dans le fond et les pixels oubliés de l’objet. Examiner
en particulier les doigts et les ombres. L’IoU global complète ces mesures
locales. Aucune comparaison avec cette nouvelle supervision n’a encore été
effectuée.

### Essai CNN avec supervision du contour — 24 novembre 2026

Les deux variantes reçoivent le RGB, le geste, une distance signée au
tracé et un aperçu de contexte de 96 × 96. Le modèle affine des tuiles
natives de 192 × 192 à l’apprentissage. La bande de 64 pixels est
identique dans les deux variantes. La seconde ajoute une sortie
auxiliaire qui apprend le contour dérivé du masque relu. Le poids
de cette perte est de 0,25 et les groupes contour et hors contour
sont équilibrés. Les voisinages de pixels incertains sont ignorés.
Cette sortie sert à l’apprentissage, le masque reste la sortie
utilisée à l’inférence.

Les deux variantes partent de la même initialisation et voient les mêmes
tirages pendant 2 048 pas sur RTX 3060. La séance R6 Mark III du 13 octobre,
qui contient le cas de 6V1A9539 et des annotations utilisées dans les
anciens apprentissages, est mise en réserve. Il reste 38 objets et
19 captures d’apprentissage. Les 16 gestes relus du lot de confirmation
sont disjoints par capture, groupe de fuite et empreinte source.
[Plan masque seul](../raw/b5-guided-cutout-boundary-supervision-mask-plan-v001-20261124T200223Z.json)
et [plan masque et contour](../raw/b5-guided-cutout-boundary-supervision-mask-and-boundary-plan-v001-20261124T200223Z.json).

La comparaison automatique utilise le geste brut, l’affinage IPR à
12 pixels avec accord entre lectures native et lissée, et les deux CNN.
La supervision de contour doit améliorer
la F-mesure à 2 et 5 pixels face à IPR et au CNN masque seul sur les deux
types de geste, avec au plus deux régressions d’IoU de 0,25 point ou plus
face à IPR. Une revue des erreurs structurales et une référence indépendante
sur 6V1A9539 sont nécessaires avant de retenir une variante pour l’IHM.
[Plan de confirmation](../raw/b5-guided-cutout-boundary-supervision-confirmation-plan-v001-20261124T200223Z.json).

Pour 6V1A9539, le tracé fermé est rejoué sur le rendu IPR pleine
définition dans le même repère. Ce rendu de diagnostic applique le LCP,
avec l’aberration chromatique désactivée, alors qu’elle était active dans
la capture de l’utilisateur. Le même rendu est utilisé par tous les
comparateurs de la planche. Le premier tracé de référence est limité au
bras droit et aux doigts visibles, avec une zone incertaine sur la
frontière et une exclusion à la jonction de la manche. Cette référence
est à relire et ne sert à aucun score de confirmation.

Le contrôle visuel de 6V1A9539 élimine les deux variantes de cette
campagne pour un raccordement à l’IHM. Elles retirent de larges portions
de peau que le guide plaçait correctement dans le masque, en particulier
au-dessus du coude et sur les doigts. La supervision auxiliaire laisse
un peu plus de peau dans le masque du bras, avec des résidus de sélection
dans le mur. Cette lecture est qualitative. Planche locale
`build-patch_detection/guided-boundary-supervision-20261124T200223Z/diagnostic-9539/index.html`.

La confirmation sur 16 gestes échoue. La variante avec supervision
du contour perd au moins 0,25 point d’IoU face au candidat IPR actuel
sur les 16 gestes. Ses écarts médians appariés sont les suivants.
Les écarts sont donnés en points de score.

| Geste | IoU face à IPR | F de contour à 2 px face à IPR | F de contour à 5 px face à IPR | IoU face au CNN masque seul |
| --- | ---: | ---: | ---: | ---: |
| Contour fermé | −14,10 | −2,60 | −14,15 | −0,09 |
| Peinture | −12,58 | −5,31 | −10,95 | +0,32 |

L’entraînement et la validation intermédiaire prennent environ
4 min 50 s par variante. Le pic observé reste sous 2,5 Gio de RAM
et 700 Mio de mémoire GPU allouée par PyTorch. La confirmation
prend 58 s. Les six tests du banc CNN passent.
[Résultats masque seul](../raw/b5-guided-cutout-boundary-supervision-mask-result-v001-20261124T200223Z.json),
[masque et contour](../raw/b5-guided-cutout-boundary-supervision-mask-and-boundary-result-v001-20261124T200223Z.json)
et [confirmation par geste](../raw/b5-guided-cutout-boundary-supervision-confirmation-result-v001-20261124T200223Z.json).

Pour un nouvel essai, protéger le cœur du geste et apprendre le
déplacement local du bord sur des segments de contour cohérents.
Limiter la possibilité de détacher ou de trouer une partie déjà
sélectionnée. Mesurer d’abord si cette contrainte arrête les suppressions
observées sur 6V1A9539, puis vérifier que les bords faibles et les doigts
peuvent encore être récupérés sur des scènes réservées. Cet essai
reste à préparer.

### Déplacement du contour par segments — 24 novembre 2026

Le prototype raccorde les passages du contour entre lignes ou colonnes
voisines. Il choisit conjointement les déplacements sur chaque segment,
avec un maximum de 24 pixels natifs et une portée réduite à proximité d’un
autre bord. Les extrémités des segments restent ancrées dans le guide.
La combinaison applique seulement les modifications qui préservent la
connectivité locale du premier plan et de son complément. Elle empêche
notamment la création d’un trou et la rupture d’un pont d’un pixel,
vérifiées par les tests synthétiques. Cette contrainte conserve aussi
les trous ou les connexions erronés déjà présents dans le guide.

Le premier bras note les positions par contraste RGB. Le second apprend
à les classer en tenant compte de la variation le long du profil et de la
cohérence des couleurs des deux côtés. Sur les 14 gestes d’apprentissage
admissibles après exclusion de la séance de 6V1A9539, 11 apportent des
croisements exploitables, pour 1 208 observations. Les 16 gestes du lot
de comparaison restent hors apprentissage. Ils avaient déjà été utilisés
pour d’autres candidats et constituent un banc comparatif, pas un nouveau
jeu de test indépendant. [Plan figé](../raw/b5-guided-cutout-contour-displacement-plan-v001-20261124T202758Z.json).

| Candidat face à IPR | Écart médian d’IoU | Gains / pertes d’au moins 0,25 point | F à 5 px, contour fermé | F à 5 px, peinture |
| --- | ---: | ---: | ---: | ---: |
| Contraste | +0,38 pt | 10 / 1 | −0,10 pt | +1,19 pt |
| Classement appris | −0,08 pt | 6 / 4 | −0,43 pt | +0,57 pt |

Le classement appris échoue au critère chiffré. Le contraste donne le
signal le plus net pour le pinceau (+0,48 point d’IoU médian), mais recule
sur la précision à 5 pixels des contours fermés. Le test de bande ne
détecte aucune modification au-delà de la portée de 24 pixels. Le banc
tourne en 53,2 s sur CPU, avec un pic de 1,32 Gio de RAM. Les neuf tests
de contour et CNN passent.

Sur 6V1A9539, les deux variantes préservent le bras sélectionné et
évacuent les pertes massives observées avec les CNN. Les extrémités
des doigts restent partiellement hors du masque et une partie de la
prise verte reste incluse. La variante apprise ajoute 8 466 pixels
dans le recadrage bras/main, contre 2 474 pour le contraste et 1 075
pour IPR. Ces volumes décrivent les modifications. La référence locale
reste en brouillon et aucun score n’a été calculé sur cette scène.
Garder l’affinage IPR actuel. Conserver la protection topologique
comme brique à comparer avec une détection plus fiable des bords faibles.
[Mesures de l’essai](../raw/b5-guided-cutout-contour-displacement-result-v001-20261124T202758Z.json).
Planche locale `build-patch_detection/guided-contour-displacement-20261124T202758Z/index.html`.

### Récupération de parties absentes du tracé — 24 novembre 2026

Sur 6V1A9539, le retour utilisateur situe le défaut sur la partie sombre
du bras qui prolonge la sélection. Le protocole rejoue le tracé fermé
enregistré et utilise des omissions contrôlées sur les masques relus
du banc. Les omissions contiennent des pixels d’objet à plus de 24
pixels du guide. Une partie du corpus d’apprentissage présente des
masques complets pour pénaliser les extensions inutiles.

Le CNN part de zéro. Il reçoit des recadrages de 512 pixels natifs,
ramenés à 128 pour le contexte. Il apprend à proposer des ajouts
jusqu’à 96 pixels du tracé. Seuls les ajouts reliés au masque initial
sont appliqués. Une passe en résolution native ajuste le bord des
ajouts, et le guide d’origine reste inclus. L’épreuve mesure la
récupération lointaine, la précision des ajouts et les ajouts de fond
avec un guide déjà complet. Ce prototype couvre les omissions du
tracé. La suppression des débordements initiaux est un autre cas.

Le plan fixe 1 536 mises à jour sur RTX 3060, le seuil à 0,80 et les
critères avant l’évaluation. Le lot relu a déjà servi de banc comparatif
et n’est pas un nouveau test à l’aveugle. La séance de 6V1A9539 est
exclue de l’apprentissage. La planche de cette photo est qualitative.
Le premier lancement s’est arrêté en préparation sur un symbole
Python absent. La relance rétablit l’import et conserve le protocole.
[Plan de l’essai lancé](../raw/b5-guided-cutout-completion-plan-v002-20261124T204145Z.json).

Le premier essai couvre les 24 omissions prévues sur huit photos.
Après la passe native, la récupération médiane au-delà de 24 pixels
est de 34,4 %, contre 0 % pour l’affinage IPR actuel. Sur le total
des ajouts évaluables, 88,4 % correspondent à l’objet. Aucun pixel
du guide n’est supprimé par le prototype. Sur les guides complets,
la médiane des ajouts de fond est de 257,5 pixels par recadrage de
512 × 512. Le critère du banc est atteint. La campagne complète
prend 122 s sur la RTX 3060, avec un pic de 2,17 Gio de RAM et
500 Mio alloués par PyTorch sur la carte.

Sur 6V1A9539, la proposition finale ajoute 277 pixels au-delà de
24 pixels dans le recadrage bras/main. Ce nombre inclut toute
addition, quelle que soit sa justesse. Le bord sombre signalé par
l’utilisateur reste largement hors masque et du fond est ajouté près
de la main. Le résultat sur les omissions contrôlées ne suffit pas à
justifier un raccordement. [Résultats détaillés](../raw/b5-guided-cutout-completion-result-v002-20261124T204145Z.json).

La continuation reprend ce modèle pour 768 pas. La moitié du lot
d’apprentissage provient de gestes réels sur lesquels un morceau de
l’objet est visible au-delà de 24 pixels du guide. L’autre moitié
conserve les omissions contrôlées et les guides complets. Le seuil,
les cas évalués et la passe native sont identiques. Ce plan permet
de vérifier le transfert au geste réel, avec conservation de la
séance de 6V1A9539 en dehors de l’apprentissage.
[Plan de continuation](../raw/b5-guided-cutout-completion-real-plan-v001-20261124T204525Z.json).

La continuation utilise 35 recadrages de vrais gestes sur six
captures en plus des 304 recadrages contrôlés. Elle s’achève en
82 s. Les omissions contrôlées évaluées sont identiques au premier essai.

| Version après passe native | Récupération médiane au-delà de 24 px | Précision des ajouts | Ajouts de fond médians sur guide complet |
| --- | ---: | ---: | ---: |
| Omissions contrôlées | 34,4 % | 88,4 % | 257,5 px |
| Continuation avec gestes réels | 5,0 % | 59,1 % | 1 381,5 px |

Sur 6V1A9539, la continuation récupère visuellement une partie
sombre supplémentaire sous la manche. Une portion de la bande
sombre reste hors masque. Le mur, l’ombre et la prise près de la main
subissent des ajouts visibles. Le nombre d’ajouts à plus de 24 pixels
passe de 277 à 11 493 sur le recadrage. Ce volume ne distingue pas
les pixels d’objet et de fond. Aucun score n’est attribué à cette photo.
La continuation échoue au critère. Conserver le premier modèle
comme témoin expérimental. Les deux variantes restent sur le banc.
[Résultats de la continuation](../raw/b5-guided-cutout-completion-real-result-v001-20261124T204525Z.json).
Planche locale `build-patch_detection/guided-completion-real-20261124T204525Z/comparaison-9539.html`.

### Contrôle en pleine résolution des extensions — 24 novembre 2026

Les deux modèles de la campagne précédente sont rejoués avec leurs
poids figés. L’audit du bras distingue la portée de recherche,
la confiance du réseau, la connexion au tracé, la passe native
et le contrôle du nouveau bord. La référence du bras reste en
brouillon. Les comptages dans cette zone servent au diagnostic,
sans entrer dans le verdict de qualification.

Le contrôle projette les ajouts sur des segments de contour suivis
horizontalement ou verticalement. Il retient une bande ajoutée quand
elle rejoint le tracé et qu’une majorité du segment suit un
contraste natif cohérent, plus marqué que les variations du même côté
du bord. L’opération ne retire qu’une portion des nouveaux ajouts.
Les pixels compris dans le tracé initial restent inclus.

L’essai porte sur les 16 gestes réels relus du banc et sur les 24
omissions contrôlées déjà utilisées. Les scènes de comparaison restent
hors apprentissage pour les deux modèles. Le critère fixé demande
30 % de faux ajouts en moins sur les gestes réels et au moins 75 %
des récupérations au-delà de 24 pixels conservées, sur chacun des deux
lots. La mesure de récupération considère les pixels manquants entre
24 et 96 pixels du guide. La zone sombre de 6V1A9539 est un cas
diagnostique hors de ce critère.
[Plan figé](../raw/b5-guided-cutout-completion-segment-gate-plan-v001-20261124T205723Z.json).

Dans le recadrage sombre de 6V1A9539, les 9 229 pixels positifs
omis selon le brouillon sont dans la portée de recherche, dont
1 837 à plus de 24 pixels du guide. Le premier modèle donne une
probabilité d’au moins 0,50 à 38 de ces pixels, et aucun ne dépasse
le seuil d’application de 0,80. Le modèle continué en propose
4 440 au seuil. La passe native porte ce total à 4 648, dont 504
au-delà de 24 pixels. Le contrôle par segments rejette ces ajouts.
Le premier modèle échoue dès la proposition. Le second propose
une partie du bras, puis le contrôle la retire avec les débordements.
La référence provisoire limite la portée de ces comptages.

| Modèle | Faux ajouts sur gestes réels, avant → après | Récupérations au-delà de 24 px sur gestes réels | Récupérations au-delà de 24 px sur omissions contrôlées |
| --- | ---: | ---: | ---: |
| Omissions simulées | 173 008 → 988 | 6 → 0 | 24 956 → 668 |
| Continuation avec gestes réels | 343 995 → 3 674 | 6 980 → 0 | 28 208 → 2 |

Le contrôle échoue sur le taux de conservation des ajouts lointains.
Les guides sont préservés et les 14 tests ciblés passent. La campagne
dure 108 s, sans entraînement. Le pic de RAM est de 1,68 Gio.
Le cas du bras illustre la limite du contrôle par contraste absolu
ou relatif seul lorsque l’ombre atténue la frontière. Pour le prochain
essai, exploiter une continuité d’apparence le long de l’objet et
comparer le contexte de part et d’autre de la frontière proposée.
Conserver un bord faible s’il reste cohérent avec les portions
voisines. Une relecture de la référence de 6V1A9539 et de scènes
réelles réservées est nécessaire avant de retenir une règle pour l’IHM.
[Mesures par geste et audit du bras](../raw/b5-guided-cutout-completion-segment-gate-result-v001-20261124T205723Z.json).
Planche locale `build-patch_detection/guided-completion-segment-gate-20261124T205723Z/index.html`.

### Continuité du bord dans les ombres — 25 novembre 2026

L’essai reprend les deux modèles, les tracés et les mesures du
24 novembre. Aucun poids n’est réentraîné. Chaque intervalle de bord
faible doit être encadré par deux portions où le bord est visible.
La longueur autorisée est de 96 pixels le long du suivi en lignes ou
en colonnes. Entre les ancrages, la proposition doit rester proche
de leur trajectoire et présenter des couleurs cohérentes de chaque
côté du bord. Les couleurs sont comparées en chromaticité logarithmique
pour limiter l’effet d’une diminution multiplicative de l’éclairage.
La règle conserve uniquement des ajouts présents dans la proposition,
connectés au tracé initial. Les 16 gestes relus et les 24 omissions
contrôlées restent les témoins. Le critère précédent est reconduit.
[Plan figé](../raw/b5-guided-cutout-completion-continuity-plan-v001-20261125T114648Z.json).

Les résultats du tracé, de la proposition brute, de la passe native
et du contrôle par contraste reproduisent les mesures du 24 novembre
par geste. Le contrôle par continuité est la seule nouvelle variante.

| Modèle | Faux ajouts sur gestes réels, sans contrôle → continuité | Pixels récupérés à plus de 24 px, gestes réels, sans contrôle → contraste → continuité | Pixels récupérés à plus de 24 px, omissions contrôlées, même ordre |
| --- | ---: | ---: | ---: |
| Omissions simulées | 173 008 → 22 876 | 6 → 0 → 0 | 24 956 → 668 → 2 091 |
| Continuation avec gestes réels | 343 995 → 62 344 | 6 980 → 0 → 46 | 28 208 → 2 → 1 217 |

Sur 6V1A9539, 3 645 des 4 648 pixels de bras proposés selon le
brouillon appartiennent à des bandes suivies et connectées. Aucun
de ces pixels ne dispose du support des ancrages exigés. Le rejet
précède donc la comparaison des couleurs. Le contrôle ajoute
970 pixels dans le recadrage du modèle continué, sans récupérer
la partie ciblée dans le brouillon. Ces comptages servent à
localiser le défaut et ne constituent pas une mesure validée du bras.
[Audit du bras](../raw/b5-guided-cutout-completion-continuity-arm-audit-v001-20261125T114809Z.json).

Les deux modèles échouent au critère de conservation des récupérations
lointaines. Les guides sont préservés, les 16 tests ciblés passent et
la campagne prend 123 s, avec un pic de RAM de 1,72 Gio. La suite à
évaluer devra rechercher des ancrages dans l’image autour de la
proposition, puis relier ces ancrages par une nouvelle trajectoire.
Ce prototype de contrôle suppose que les ancrages sont déjà sur la
frontière proposée, ce que réfute le diagnostic de 6V1A9539.
[Mesures par geste](../raw/b5-guided-cutout-completion-continuity-result-v001-20261125T114648Z.json).
Planche locale `build-patch_detection/guided-completion-continuity-20261125T114648Z/index.html`.

### Recherche du bord autour de la proposition et apport du gris — 25 novembre 2026

Le nouveau banc cherche des ancrages dans un couloir de ±16 pixels en
résolution native autour du bord proposé. Il relie ces ancrages par un
chemin qui peut se déplacer entre les positions candidates. Le coût
combine l’écart entre les médianes de part et d’autre du bord, la
dispersion locale mesurée par l’écart absolu médian et un terme de
continuité du chemin. Les portées et seuils sont identiques pour les
trois variantes RGB, gris et combinaison. Les poids des réseaux et
les gestes du banc sont conservés.

La variante grise calcule la luma Rec.709 à partir des codes sRGB.
L’estimation utilise la plage locale de chaque côté du bord.
Une variation d’éclairage au sein de l’objet peut dépasser une plage
fixe. Deux surfaces de teintes différentes peuvent aussi produire
le même gris. Un test synthétique confirme dans ce second cas
que RGB et la combinaison retrouvent la frontière et que la
version grise ne la détecte pas. Un autre vérifie le recalage d’un
bord décalé de huit pixels sur une transition véritablement grise.
[Plan figé](../raw/b5-guided-cutout-completion-corridor-plan-v001-20261125T115536Z.json).

Les mesures des témoins précédents sont identiques par geste. Le
tableau présente le modèle continué avec des gestes réels, après
recherche en couloir. La dernière colonne porte sur les omissions
contrôlées.

| Signal | Faux ajouts sur les 16 gestes relus | Pixels récupérés à plus de 24 px sur les gestes relus | Pixels récupérés à plus de 24 px sur les 24 omissions |
| --- | ---: | ---: | ---: |
| RGB | 313 749 | 2 143 | 21 781 |
| Gris | 310 612 | 1 803 | 21 861 |
| RGB et gris | 323 808 | 2 478 | 22 563 |

La référence sans contrôle récupère 6 980 pixels lointains et
produit 343 995 faux ajouts sur les gestes relus. Les couloirs
récupèrent davantage que le contrôle par continuité précédent
(46 pixels lointains), mais restent sous la cible de conservation
et au-dessus de la limite de faux ajouts. Le gris seul retire
3 137 faux ajouts par rapport au RGB et perd 340 récupérations
lointaines. La combinaison gagne 335 récupérations lointaines et
ajoute 10 059 pixels de fond supplémentaires. Aucun des trois
signaux ne passe le critère, pour l’un ou l’autre modèle.

Dans le recadrage sombre de 6V1A9539, la référence provisoire situe
1 396 récupérations avec le RGB, 447 avec le gris et 1 408 avec la
combinaison. Les trois restent à zéro dans la portion située à
plus de 24 pixels du tracé. Visuellement, les trois reprennent une
petite portion du bras et laissent du fond inclus près de la prise.
Le gris est à conserver comme indice local pour des frontières de
clarté, avec la chromaticité et la cohérence du contour pour les cas
ambigus. Ces essais ne soutiennent pas un seuil de niveau de gris
comme critère de sortie du masque. La campagne prend 300,5 s avec
un pic de 1,92 Gio de RAM. Les 18 tests ciblés passent.
[Résultats par geste](../raw/b5-guided-cutout-completion-corridor-result-v001-20261125T115536Z.json).
Planche locale `build-patch_detection/guided-completion-corridor-20261125T115536Z/index.html`.

### Comparaison locale de l’objet et du fond — 25 novembre 2026

L’essai conserve les propositions natives des deux modèles. À chaque
pixel, il compare la chromaticité logarithmique, la clarté et la
texture locale à deux groupes de pixels voisins. Le premier groupe
provient de l’intérieur du tracé. Le second se situe à l’extérieur de
l’extension proposée. Les statistiques utilisent deux rayons, environ
112 et 192 pixels natifs. Le test de veto rejette un ajout quand les
deux voisinages le classent près du fond. La seconde variante demande
en plus un appui local en faveur de l’objet ou une forte confiance du CNN.
Les ajouts conservés doivent rester connectés au guide.

Les seuils sont figés avant l’évaluation. Le protocole reprend les
16 gestes relus et les 24 omissions contrôlées. Les critères sont
une baisse d’au moins 30 % des faux ajouts et la conservation d’au
moins 75 % des récupérations lointaines sur les deux lots. Il n’y a
aucun réentraînement. Les ancrages sont dérivés du guide et de la
proposition. Une omission de la proposition peut donc contaminer
les échantillons du fond. [Plan figé](../raw/b5-guided-cutout-completion-regional-plan-v001-20261125T121030Z.json).

Les deux variantes franchissent les critères numériques pour les
deux modèles. Les mesures témoins reproduisent la campagne du
contrôle par continuité pour chacun des 40 cas. Les valeurs
suivantes concernent le modèle continué avec des gestes réels.

| Contrôle | Faux ajouts sur les gestes relus | Récupérations au-delà de 24 px sur les gestes relus | Récupérations au-delà de 24 px sur les omissions contrôlées |
| --- | ---: | ---: | ---: |
| Proposition native | 343 995 | 6 980 | 28 208 |
| Veto du fond à deux échelles | 211 734 | 6 903 | 28 195 |
| Appui local ou forte confiance | 189 041 | 6 350 | 27 215 |

Le veto retire 38,4 % des faux ajouts et conserve 98,9 % des
récupérations lointaines sur les gestes relus. La variante plus
stricte retire 45,0 % des faux ajouts et conserve 91,0 % des
récupérations lointaines. Les faux ajouts diminuent sur chacun
des 16 gestes avec les deux variantes. Les récupérations lointaines
proviennent de trois photos, dont 6V1A9015-2 concentre 6 723 des
6 903 pixels du veto. La précision globale des ajouts du veto
reste de 35,9 %. Le seuil franchi sur ce banc justifie un essai
sur des gestes nouveaux, avec le veto comme candidat principal.

Sur 6V1A9539, le veto conserve visuellement la partie reprise sous
la manche et enlève une partie des débordements. Il laisse encore
une portion sombre du bras hors de la sélection et de la prise
dans le masque. Dans le brouillon, 4 559 des 4 648 pixels proposés
pour le bras restent sélectionnés, dont 442 des 504 à plus de
24 pixels. Ce relevé est diagnostique. La campagne dure 188 s,
avec un pic de 1,89 Gio de RAM. Les 20 tests ciblés passent.
Le raccordement à l’IHM reste à valider sur des gestes indépendants.
[Mesures par geste](../raw/b5-guided-cutout-completion-regional-result-v001-20261125T121030Z.json).
Planche locale `build-patch_detection/guided-completion-regional-20261125T121030Z/index.html`.

### Extension sous le bras près des ajouts acceptés — 25 novembre 2026

Le retour utilisateur cible précisément le bord inférieur du bras
qui reste hors sélection sur 6V1A9539. Le contrôle du fond
conserve 4 559 des 4 648 pixels proposés dans le brouillon du bras,
mais le brouillon contient 9 229 pixels de bras absents du tracé dans
cette zone. La majeure partie du manque résiduel est déjà absente
de la proposition native. Relâcher le seul contrôle du fond
rétablirait 89 pixels du brouillon sur les 4 670 encore manquants.

L’essai part des ajouts déjà acceptés avec une confiance d’au
moins 0,80. Il autorise une extension contiguë sur 32 pixels, où
les deux voisinages classent le pixel du côté objet. L’une des
variantes demande une confiance d’au moins 0,42. L’autre utilise
uniquement l’accord régional dans ce voisinage. Les ajouts restent
à moins de 96 pixels du guide. Le critère supplémentaire impose
qu’au moins 65 % des nouveaux ajouts appartiennent à l’objet sur
les gestes relus, sans multiplier les faux ajouts sur les omissions
contrôlées. Aucun poids n’est réentraîné. Le brouillon du bras
sert au diagnostic qualitatif de 6V1A9539.
[Plan figé](../raw/b5-guided-cutout-completion-rescue-plan-v001-20261125T123131Z.json).

Dans le brouillon de 6V1A9539, l’extension avec confiance
intermédiaire récupère 553 pixels supplémentaires. L’extension
par apparence en récupère 1 360 sur les 4 670 encore manquants,
dont 18 au-delà de 24 pixels du tracé. Seuls 1 424 de ces pixels
reçoivent un appui positif aux deux échelles. Les différences
visibles se répartissent en petites portions et ne reconstituent
pas la bande continue signalée sous le bras. Le brouillon reste
à relire. [Audit de la zone](../raw/b5-guided-cutout-completion-rescue-arm-audit-v001-20261125T123246Z.json).

Sur les gestes relus, pour le modèle continué, la variante avec
confiance intermédiaire ajoute 17 982 pixels d’objet et 28 779
pixels de fond au-delà de ce que conserve le veto régional.
L’apparence seule ajoute 73 630 pixels d’objet et 130 402 pixels
de fond. La précision des ajouts supplémentaires est de 38,5 %
et 36,1 %, respectivement, face à une cible de 65 %. Les deux
variantes échouent au critère. Les mesures témoins sont identiques
par geste à la campagne régionale. Les 21 tests ciblés passent.
L’essai dure 218 s et atteint 2,04 Gio de RAM. Le défaut résiduel
demande une proposition qui suive le bord inférieur du bras sur
une zone plus longue, avec des ancrages placés hors de l’ombre.
[Mesures par geste](../raw/b5-guided-cutout-completion-rescue-result-v001-20261125T123131Z.json).
Planche locale `build-patch_detection/guided-completion-rescue-20261125T123131Z/sous-le-bras.html`.

### Reconstruction du bord par raccords directionnels — 25 novembre 2026

L’essai relie deux portions sélectionnées en traversant une
concavité étroite. Il recherche des raccords dans plusieurs
directions et limite l’intervalle à 160 pixels natifs projetés
sur l’axe principal. Au moins une extrémité doit toucher un
ajout du modèle accepté avec une confiance de 0,80. Le raccord
doit longer une surface déjà sélectionnée du même côté sur
au moins 72 % de son trajet. Cette condition vise à protéger
les espaces entre des objets et les ouvertures. Le bord ajouté
est recalé en pleine résolution. Les deux versions testées
diffèrent par le rejet régional du fond après ce recalage.

Les poids, le tracé enregistré, les 16 gestes relus et les
24 omissions contrôlées sont conservés. Le critère de la
campagne précédente demande au moins 65 % d’ajouts corrects
parmi les nouveaux pixels des gestes relus. Les seuils sont
fixés avant la comparaison.
[Plan figé](../raw/b5-guided-cutout-completion-outline-plan-v001-20261125T124041Z.json).

Sur 6V1A9539, le raccord avec rejet du fond récupère 1 783 des
4 670 pixels encore absents selon le brouillon du bras. Les ajouts
à plus de 24 pixels dans ce recadrage passent de 442 à 639.
Le zoom montre un raccord plus continu sur une partie du bord
inférieur. Il reste du bras dans l’ombre hors sélection et des
ajouts près de la manche. Le brouillon reste à relire.

Sur les 16 gestes relus, pour le modèle continué, le raccord avec
rejet du fond ajoute 17 226 pixels d’objet et 45 769 pixels de
fond par rapport au veto régional. La précision des nouveaux
ajouts est de 27,3 %. Le raccord sans rejet atteint 18,4 %.
Sur les omissions contrôlées, la version avec rejet récupère
5 284 pixels lointains supplémentaires, avec 6 999 faux ajouts
supplémentaires. Les deux variantes échouent aux critères.
Les mesures témoins sont identiques à la campagne régionale.
Les 23 tests ciblés passent. La campagne dure 277 s, avec
un pic de 2,01 Gio de RAM.
[Mesures par geste](../raw/b5-guided-cutout-completion-outline-result-v001-20261125T124041Z.json).
Zoom local `build-patch_detection/guided-completion-outline-20261125T124041Z/bord-inferieur-du-bras.html`.

### Vues tonales pour la détection du bord sombre — 25 novembre 2026

Les poids du modèle continué et le contrôle régional sont figés.
Quatre vues servent à la proposition du modèle : neutre, +1,5 IL,
gain dans les ombres et niveau de noir relevé. Les deux vues avec
gain multiplient les trois canaux par le même facteur avant le
bornage et l’encodage sRGB. L’exposition applique un facteur
constant. Le gain pour les ombres vaut
`1 + 1,8 / (1 + (Y / 0,12)^2)`, où `Y` est la luminance
sRGB linéaire. Le niveau de noir ajoute 0,018 aux canaux linéaires.
Le recalage natif et la comparaison avec le fond utilisent
la même image neutre pour toutes les variantes. Les masques
sont affichés sur cette vue neutre pour distinguer un changement
de sélection d’un simple changement de clarté.

Le recadrage de 6V1A9539 est extrait par le serveur IPR du
développement en flottants Rec.2020 avant les retouches. Le profil
Camera Neutral et le LCP sont conservés et la correction
d’aberration chromatique est désactivée, comme dans les diagnostics
précédents. La conversion vers les vues du banc utilise une
matrice Rec.2020 vers sRGB puis un bornage par canal. Le brouillon
du bras reste réservé aux observations locales.

Les 16 gestes relus et les 24 omissions contrôlées reposent sur
des sources déjà encodées. Les transformations y commencent
après inversion de la courbe sRGB et ne peuvent pas restaurer
les détails perdus auparavant. Le critère demande au moins 128
récupérations lointaines supplémentaires sur les gestes relus,
aucune hausse du total de faux ajouts et au moins 95 % de la
récupération neutre sur les omissions contrôlées.
[Plan figé](../raw/b5-guided-cutout-completion-photometry-plan-v001-20261125T125340Z.json).

Le neutre des 40 cas reproduit le veto régional précédent par geste.
Sur le RAW de 6V1A9539, seuls 35 codes diffèrent de l’ancien neutre
dans le recadrage de travail, d’au plus un niveau par canal. Sur
145 paires de pixels à huit pixels de part et d’autre du bord
inférieur provisoire, l’écart médian de luma vaut 42 au neutre,
65 à +1,5 IL, 63 avec les ombres relevées et 25 après relèvement du
niveau de noir. Il s’agit d’une mesure locale de codes en 8 bits sur
un brouillon, avec des échantillons spatialement corrélés.
[Mesure du contraste](../raw/b5-guided-cutout-completion-photometry-arm-contrast-v001-20261125T125828Z.json).

| Vue | Récupérations à plus de 24 px, gestes relus | Faux ajouts, gestes relus | Récupérations à plus de 24 px, omissions contrôlées | Récupérations dans le brouillon du bras |
| --- | ---: | ---: | ---: | ---: |
| Neutre | 6 903 | 211 734 | 28 195 | 4 559 |
| Exposition +1,5 IL | 12 988 | 297 544 | 31 835 | 4 160 |
| Ombres relevées | 13 911 | 375 667 | 32 960 | 4 212 |
| Niveau de noir relevé | 9 338 | 401 129 | 38 088 | 971 |

Les variantes éclaircies gagnent en récupération sur le banc de
gestes relus, avec davantage de fond ajouté. Sur le bras, le contraste
visible augmente avec l’exposition et les ombres, mais les deux vues
font perdre des pixels d’objet au modèle par rapport au neutre.
Le relèvement du noir réduit le contraste et les récupérations.
Aucune variante ne franchit le critère. Le neutre reste l’entrée
du candidat. Un prochain essai peut employer les vues éclaircies
pour localiser un bord faible, avec le modèle de proposition et le
contrôle d’appartenance alimentés par le neutre. Cette fusion n’a
pas été évaluée ici.

Le serveur de recherche a été compilé en Release. Le test de
protocole vérifie une extraction flottante, un rectangle refusé
et l’appel de rendu existant après le refus. Les 26 tests guidés
et les neuf tests de parité du serveur passent. La campagne dure
458 s, avec un pic de 3,13 Gio de RAM.
[Résultats par geste](../raw/b5-guided-cutout-completion-photometry-result-v001-20261125T125340Z.json).
Planche locale `build-patch_detection/guided-completion-photometry-20261125T125340Z/index.html`.

### Vues éclaircies réservées au recalage du bord — 25 novembre 2026

La proposition du CNN est calculée une fois sur le neutre.
Le contrôle régional fournit un masque de fond commun à partir
du contour natif neutre. Les vues à +1,5 IL et avec les ombres
relevées sont ensuite utilisées uniquement pour recalculer
le contour de la proposition, dans la bande native de 12 pixels
près des ajouts. La variante d’accord utilise les deux recalages
quand ils prennent la même décision et que la luminance linéaire
est inférieure à 0,12. Les autres pixels suivent le contour neutre.
Les tracés d’origine et les seuils restent ceux de la campagne
tonale. Le protocole compare les 16 gestes relus et les 24
omissions contrôlées. Aucun poids n’est réentraîné.
[Plan figé](../raw/b5-guided-cutout-completion-tonal-edges-plan-v001-20261125T130517Z.json).

Le contrôle du recadrage sombre de 6V1A9539 situe 1 273 des
4 670 pixels encore absents selon le brouillon hors de la bande
native de recherche. Après le veto régional, 3 161 pixels restent
géométriquement atteignables. Ce nombre est une borne haute, sans
présumer qu’un bord détectable existe pour chacun. Le relevé
utilise le rendu de diagnostic antérieur, dont le neutre est
équivalent à un code près et donne les mêmes comptes de masque.
[Audit de portée](../raw/b5-guided-cutout-completion-tonal-edges-arm-ceiling-v001-20261125T130619Z.json).

Le neutre reproduit les comptes précédents sur chacun des 40 cas.
Les résultats suivants correspondent aux masques après recalage
et contrôle du fond.

| Vue du recalage | Récupérations à plus de 24 px sur gestes relus | Faux ajouts sur gestes relus | Récupérations à plus de 24 px sur omissions contrôlées |
| --- | ---: | ---: | ---: |
| Neutre | 6 903 | 211 734 | 28 195 |
| +1,5 IL | 6 901 | 212 622 | 28 432 |
| Ombres relevées | 6 901 | 211 924 | 28 119 |
| Accord dans les ombres | 6 902 | 211 893 | 28 223 |

Sur 6V1A9539, les quatre vues donnent 442 récupérations au-delà
de 24 pixels dans le brouillon du bras. Le neutre récupère
4 559 pixels dans le recadrage, l’exposition 4 557 et les deux
autres variantes 4 554. Les cartes en cyan et rose rendent
visibles les déplacements dispersés près du bord. Le contraste
révélé par les vues éclaircies ne suffit pas à déplacer le
contour avec le recalage géodésique actuel. Aucun candidat ne
franchit le critère. L’étape suivante doit évaluer un autre
critère de localisation du bord, avec des références relues
et des gestes réservés. Les 28 tests ciblés passent. La campagne
dure 247 s et atteint 3,14 Gio de RAM.
[Mesures par geste](../raw/b5-guided-cutout-completion-tonal-edges-result-v001-20261125T130517Z.json).
Planche locale `build-patch_detection/guided-completion-tonal-edges-20261125T130517Z/index.html`.

## 25 novembre 2026 — proposition globale, recalage natif et seuil de 85 %

L'objectif est de réduire de 85 % les erreurs du geste initial sur un
lot indépendant de gestes réels. Pour chaque couple geste et référence
relue, l'erreur est la somme des pixels d'objet oubliés et des pixels
de fond inclus. La correction vaut `(E_geste − E_masque) / E_geste`.
Les pixels incertains sont exclus du comptage. Un résultat négatif
indique une régression. Les mesures restent appariées par geste et
conservent les deux types d'erreur. La médiane, les résultats de la
peinture et du contour, et la fréquence des régressions complètent le
compte des gestes qui atteignent 85 %.

Les 16 gestes relus sur huit scènes servent au développement de ce
nouveau prototype. Le témoin IPR, qui recale le contour à 12 pixels,
corrige 0,68 % des erreurs en médiane. SAM 2.1 tiny reçoit le masque du
geste sur un recadrage qui contient l'objet entier. Dans une variante,
des points intérieurs et extérieurs sont calculés à partir du geste.
Une seconde passe au niveau natif fusionne les décisions sur des
tuiles recouvrantes le long de la frontière de la proposition globale.

| Méthode | Correction médiane | Gestes à 85 % | Régressions |
| --- | ---: | ---: | ---: |
| SAM, masque seul | −232,86 % | 0/16 | 14/16 |
| SAM, masque et points | 42,79 % | 0/16 | 2/16 |
| SAM, recalage natif avec garde intérieure | 42,70 % | 0/16 | 2/16 |
| SAM sur tuiles, vote majoritaire | 46,78 % | 1/16 | 2/16 |
| SAM sur tuiles, accord des votes | 45,94 % | 0/16 | 2/16 |

Le vote majoritaire corrige 47,16 % des erreurs en médiane au pinceau
et 41,79 % au contour. Le geste au pinceau sur IMG_6794 atteint 85,9 %.
Les deux régressions viennent du ciel de 6V1A9238-2. Le vote natif
atténue les deux régressions et leur ampleur reste importante.
6V1A9539 figure sur les planches à titre de diagnostic visuel. Sa
référence de travail reste un brouillon et n'entre pas dans le score.
[Plan global](../raw/b5-guided-sam-mask-plan-v001-20261125T131621Z.json) · [Mesures globales](../raw/b5-guided-sam-mask-result-v001-20261125T131621Z.json) · [Plan natif](../raw/b5-guided-sam-tiles-plan-v001-20261125T131904Z.json) · [Mesures natives](../raw/b5-guided-sam-tiles-result-v001-20261125T131904Z.json).

L'inventaire des seules métadonnées du lot indépendant trouve 20 scènes
sur dix groupes de prises, dont 16 vues du 60D et 4 du R6 Mark III.
Aucune de ces scènes ne dispose encore d'une paire exploitable avec
référence relue et geste réel distinct. La validation des 85 % reste
à faire sur ce lot après préparation de ces paires. Les pixels des
images et des masques réservés restent fermés à cette campagne.
[Audit de disponibilité](../raw/b5-cutout-85-test-readiness-v001-20261125T132057Z.json).

### Recalage appris et limites du guidage global

Le CNN de recalage natif reçoit le RVB, le geste et la proposition
globale de SAM avec leurs distances signées. L'apprentissage utilise
456 recadrages issus de gestes simulés et 140 issus de gestes réels.
Les groupes de prises, les vues et les empreintes sources sont
disjoints des 16 gestes de comparaison. Après 2 048 pas, le CNN
régresse sur les 16 gestes. Les ajouts de fond dominent l'erreur.
Une version qui conserve SAM quand le CNN hésite régresse encore sur
14 gestes. La correction médiane est de −454,17 % sans abstention
et −63,92 % avec abstention. Cette variante est écartée.
[Plan du recalage appris](../raw/b5-guided-sam-residual-plan-v001-20261125T132439Z.json) · [Mesures du recalage appris](../raw/b5-guided-sam-residual-result-v001-20261125T132439Z.json).

Éloigner les points de fond, remplacer le masque par une boîte ou
éclaircir les ombres avant SAM donne respectivement 41,95 %, −11,25 %
et 40,70 % de correction médiane. Un vote entre les quatre variantes
donne 42,19 %. Les masques du ciel de 6V1A9238-2 perdent surtout
des pixels de ciel qui figuraient dans le geste. Le meilleur guidage
alternatif y régresse encore de 145,59 % au pinceau et de 31,06 %
au contour. Le meilleur masque pixel par pixel, calculé avec la
référence et incluant le geste initial dans les possibilités, donne
une borne optimiste de 75,82 % en médiane et atteint 85 % sur 5 gestes.
Cette borne donne une raison de chercher de nouvelles propositions
de masque plutôt que de régler les poids de ce vote.
[Plan des variantes de guidage](../raw/b5-guided-sam-prompts-plan-v001-20261125T132703Z.json) · [Mesures et borne optimiste](../raw/b5-guided-sam-prompts-result-v001-20261125T132703Z.json).

### Apprentissage du guidage et contrôle du bas du bras

L'essai suivant met à jour 3,92 millions de paramètres du décodeur
SAM. L'encodeur d'image et celui des guides restent figés. Le modèle
reçoit le masque du geste et des points automatiques pendant
l'apprentissage. Les images apportent 76 gestes simulés et 14
gestes réels, avec les mêmes exclusions par séance que pour
le CNN. La perte d'apprentissage diminue et les trois points
de contrôle donnent 32,58 % à 128 pas, 10,82 % à 512 pas et
25,19 % à 1 024 pas sur les 16 gestes de développement, contre
42,79 % avant adaptation. Aucun point n'atteint 85 % sur un geste.
L'adaptation du décodeur avec ce corpus n'est pas retenue.
[Plan de l'adaptation](../raw/b5-guided-sam-adaptation-plan-v001-20261125T132910Z.json) · [Mesures de l'adaptation](../raw/b5-guided-sam-adaptation-result-v001-20261125T132910Z.json).

Le recadrage du bras de 6V1A9539 donne les mesures ci-dessous sur
une référence provisoire. Le dénominateur de 9 229 correspond à
tous les pixels d'objet du brouillon absents du tracé initial
dans le recadrage. Les 1 837 pixels éloignés sont à plus de 24
pixels du tracé. La planche affiche les masques en couleur et
leurs ajouts en cyan et retraits en rose sur un rendu commun.

| Masque | Pixels manquants récupérés | Dont à plus de 24 px | Fond ajouté | Objet retiré du tracé |
| --- | ---: | ---: | ---: | ---: |
| Affinage IPR | 106 | 0 | 51 | 84 |
| SAM global | 8 130 | 1 208 | 1 161 | 68 |
| SAM et tuiles avec vote majoritaire | 8 708 | 1 533 | 1 449 | 156 |
| SAM adapté à 1 024 pas | 9 229 | 1 837 | 3 246 | 98 |

La reconstruction globale retrouve le prolongement sombre du bras.
Les tuiles récupèrent davantage de pixels et le bord supérieur
ainsi que la jonction avec le vêtement présentent encore des
débordements. L'adaptation récupère la totalité de l'omission du
brouillon au prix d'un débordement plus marqué. Ces mesures
de recadrage ne valent que pour le diagnostic.
[Mesures du bras](../raw/b5-guided-sam-arm-result-v001-20261125T133145Z.json).
Planche locale `build-patch_detection/guided-sam-arm-20261125T133145Z/index.html`.

Le lot indépendant dispose d'un kit local pour les deux gestes et
les masques de référence. Il contient les 20 scènes dans deux
espaces d'annotation, sans préannotation. Les deux interfaces ont
été vérifiées sur les métadonnées. Aucune image du lot n'a été
lue par le banc ni fournie à un modèle.
[Préparation du kit](../raw/b5-guided-cutout-independent-kit-v001-20261125T133410Z.json).
Kit local `build-patch_detection/guided-independent-20261125T133410Z/LIRE.md`.

### Couverture combinée des propositions

Un recadrage plus serré et le premier point de contrôle adapté
complètent les masques du premier essai. Le vote natif reproduit
les résultats de la campagne précédente au pixel près dans les
comptages. Le vote auxiliaire corrige 41,95 % des erreurs en
médiane et le vote natif avec accord local 46,82 %, sans nouveau
geste à 85 %. Le plafond calculé pixel par pixel avec la
référence atteint maintenant 85,46 % en médiane, soit 8 gestes
sur 16 à 85 %. La couverture s'améliore, mais le choix de la
bonne proposition reste le problème. Un nouvel essai apprend ce
choix uniquement là où les propositions se contredisent.
[Plan de couverture](../raw/b5-guided-sam-coverage-plan-v001-20261125T133511Z.json) · [Mesures de couverture](../raw/b5-guided-sam-coverage-result-v001-20261125T133511Z.json).

### Arbitrage appris entre masques candidats

Le modèle arbitre uniquement les pixels sur lesquels deux
propositions au moins se contredisent. Il reçoit la position,
le geste, les votes des masques, la distance aux contours et des
indices locaux de couleur et de texture. L'échantillonnage
répartit la charge par capture. La perte corrige le suréchantillonnage
des erreurs pour préserver la fréquence réelle de conservation.

À 1 536 pas, la correction médiane est de 32,88 % avec l'arbitrage
libre, 30,78 % en conservant le résultat natif sous le seuil
de confiance de 0,75, et 25,57 % avec le seuil de 0,90.
Les trois variantes régressent sur trois gestes et aucune
n'atteint 85 %. Le vote par tuiles reste à 46,78 % avec deux
régressions et un geste au-dessus de 85 %. L'essai confirme
qu'une combinaison accessible avec la référence ne donne pas
à elle seule une règle d'arbitrage généralisable.
[Plan de l'arbitrage](../raw/b5-guided-sam-arbitration-plan-v001-20261125T133906Z.json) · [Mesures de l'arbitrage](../raw/b5-guided-sam-arbitration-result-v001-20261125T133906Z.json).

### Détails fins et position des contours

L'audit compare les masques au pas natif, sur les pixels dont
la référence est connue. Les détails fins sont approchés par
les pixels d'objet qui disparaissent après une ouverture
morphologique carrée de rayon 5. Ce proxy inclut certaines
pointes et angles et sa couverture varie selon la photo.
Les dénominateurs restent disponibles par geste. La distance
du contour utilise un voisinage carré de 2 ou 5 pixels.

| Résultat | Détails fins conservés | Précision du bord à 5 px | Rappel du bord à 5 px |
| --- | ---: | ---: | ---: |
| Geste initial | 37,22 % | 11,00 % | 25,35 % |
| SAM global | 21,74 % | 24,03 % | 33,39 % |
| SAM et tuiles majoritaires | 15,22 % | 26,49 % | 43,40 % |

Les tuiles rapprochent le contour de la référence et perdent
davantage de petits détails que le geste d'origine. Elles
retrouvent peu de portions entièrement omises à plus de
24 pixels sur les gestes du banc, malgré le gain sur le
recadrage du bras de 6V1A9539. L'amélioration des contours
les plus visibles cache donc une régression sur les éléments
minces. Le banc de développement ne qualifie aucun modèle
pour la cible de 85 %. Le lot indépendant est prêt à être
annoté. Les prochaines itérations doivent porter sur des
références de développement nouvelles et annotées pour
les éléments fins, avant d'ouvrir cette réserve pour un
candidat figé. Les 28 tests ciblés du banc passent.
[Plan de l'audit des détails](../raw/b5-guided-sam-details-plan-v001-20261125T221043Z.json) · [Mesures par geste](../raw/b5-guided-sam-details-result-v001-20261125T221043Z.json).

### Conservation des parties minces du geste

Deux variantes restaurent les parties minces du geste retirées par
le vote des tuiles. Une ouverture carrée de rayon 5 repère les parties
étroites. La variante restreinte conserve seulement celles qui se
trouvent à moins de 6 pixels du masque proposé. Les décisions utilisent
le geste et le masque prédit. La référence sert à la mesure.

La conservation étendue récupère 271 pixels d'objet et ajoute
3070 pixels de fond, en cumulant les écarts sur les 16 gestes.
Un seul pixel récupéré appartient à la mesure des détails fins.
La variante restreinte ne récupère aucun pixel fin selon cette
mesure. La correction médiane passe de 46,78 % à 46,00 % pour
la règle étendue et reste à 46,78 % pour la règle restreinte
après arrondi. Les trois variantes conservent 15,22 % des
détails fins en médiane. Les comptages du bras de 6V1A9539 sont
identiques, avec 8 708 pixels d'objet récupérés et 1 449 pixels
de fond ajoutés selon le brouillon.

La protection géométrique du geste est écartée. Les parties étroites
du geste correspondent rarement aux détails fins annotés. Il faut
générer de nouvelles propositions à partir de l'image pour retrouver
ces détails. Le lot indépendant contient toujours zéro cas complet
avec deux gestes et un masque relu.
[Plan de protection](../raw/b5-guided-sam-protection-plan-v001-20261125T225350Z.json) · [Mesures par geste et diagnostic du bras](../raw/b5-guided-sam-protection-result-v001-20261125T225350Z.json).

### Points de guidage sur les bords — 26 novembre 2026

Le banc compare jusqu'à huit recadrages natifs supplémentaires là
où le geste et le masque en tuiles se contredisent près d'un bord
de l'image. Les recadrages reçoivent le même masque et les mêmes
points de base. Une variante ajoute des points placés à proximité
des bords détectés sur le geste. La sélection des recadrages et
des points n'utilise pas le masque de référence.

| Méthode | Correction médiane | Gestes à 85 % | Détails fins conservés | Régressions |
| --- | ---: | ---: | ---: | ---: |
| Tuiles de référence | 46,78 % | 1/16 | 15,22 % | 2/16 |
| Recadrages additionnels | 46,02 % | 2/16 | 13,04 % | 2/16 |
| Recadrages et points de bord | 39,21 % | 0/16 | 16,30 % | 2/16 |

Pour le bras de 6V1A9539, les recadrages additionnels récupèrent
9 003 des 9 229 pixels manquants selon le brouillon et ajoutent
1 410 pixels de fond. Les tuiles de référence récupèrent 8 708
pixels et ajoutent 1 449 pixels de fond. Les points de bord
récupèrent 8 871 pixels et ajoutent 1 489 pixels de fond.
Le bénéfice des recadrages est local et le score médian
ainsi que les détails fins se dégradent sur le banc.
[Plan figé](../raw/b5-guided-sam-edge-points-plan-v001-20261125T225825Z.json) · [Mesures par geste](../raw/b5-guided-sam-edge-points-result-v001-20261125T225825Z.json).

Le programme d'évaluation indépendante mesure un seul candidat
figé, l'erreur initiale et finale, les débordements et les détails
fins. Le contrôle préalable refuse le lot incomplet avant la
lecture des photos. Le lot contient toujours zéro cas complet.
La campagne est interrompue pour la nuit à la demande de
l'utilisateur.

### Accord entre corrections locales — 26 novembre 2026

Les masques des recadrages sont reproduits avec les mêmes paramètres.
L'essai applique séparément les ajouts communs, les retraits communs
et les deux changements ensemble. Le calcul n'utilise aucune référence
pour décider d'un changement. Les résultats agrègent la correction
par geste et son écart apparié par rapport au masque en tuiles.

| Règle | Correction médiane | Écart apparié médian | Gestes moins bons que les tuiles | Détails fins conservés |
| --- | ---: | ---: | ---: | ---: |
| Ajouts communs | 46,41 % | +0,095 point | 5/16 | 16,30 % |
| Retraits communs | 46,75 % | −0,102 point | 10/16 | 13,04 % |
| Ajouts et retraits communs | 46,39 % | +0,011 point | 7/16 | 14,13 % |

Chaque règle donne deux régressions par rapport au geste initial
et un seul geste à 85 %. Sur 6V1A9539, l'accord complet récupère
8 871 pixels et ajoute 1 448 pixels de fond selon le brouillon,
contre 8 708 et 1 449 pour les tuiles. Ce gain reste local et
inférieur à celui des recadrages sans points de bord dans cette
zone. Le banc indépendant attend toujours les gestes réels et
leurs références. Le programme verrouille désormais les révisions
des gestes et de leur référence par empreinte et présente aussi la
réduction sur la somme des erreurs, en plus de la médiane par geste.
[Plan de l'accord](../raw/b5-guided-sam-agreement-plan-v001-20261126T095431Z.json) · [Mesures appariées](../raw/b5-guided-sam-agreement-result-v001-20261126T095431Z.json).

### Modèles spécialisés dans la correction de masque — 26 novembre 2026

FocalClick-XL décrit une séparation entre contexte, objet et détail
et évalue la correction de masques dégradés dans une seule interaction.
Ses résultats publiés concernent l'IoU sur ses jeux de données. La
présente étude mesure la réduction de l'erreur d'un geste réel.
Les poids d'une version dédiée aux masques grossiers n'ont pas été
localisés dans le dépôt officiel consulté.
[Article FocalClick-XL](https://arxiv.org/abs/2506.14686) · [Dépôt des auteurs](https://github.com/XavierCHEN34/ClickSEG).

CascadePSP accepte une image et un masque d'entrée. Il combine une
proposition globale avec des raffinements locaux à la résolution de
l'image. L'utilisateur a autorisé l'essai local. Les poids officiels
v1.0 et la source associée sont conservés dans le dossier de build.
L'empreinte MD5 correspond à celle du téléchargeur de l'auteur et
les SHA-256 sont consignés dans le plan. Le banc exécute le code
d'inférence versionné avec un chargement PyTorch limité aux poids
et compare les sorties avec les mêmes gestes de développement.
[Article CascadePSP](https://arxiv.org/abs/2005.02551) · [Version téléchargée](https://github.com/hkchengrex/CascadePSP/releases/tag/v1.0) · [Plan CascadePSP](../raw/b5-guided-cascadepsp-plan-v001-20261126T095908Z.json).

Sur 16 gestes, CascadePSP global corrige 28,25 % des erreurs en
médiane. La passe globale et native en corrige 29,41 %. Les deux
variantes régressent sur 6 gestes et aucune n'atteint 85 %.
La passe native conserve 61,96 % des détails fins en médiane,
contre 46,51 % pour la passe globale et 15,22 % pour SAM en
tuiles. Cette meilleure couverture des détails s'accompagne de
déplacements de forme importants, notamment sur le ciel de
6V1A9238-2. Sur le recadrage du bras de 6V1A9539, le modèle natif
récupère 9 191 pixels et ajoute 4 675 pixels de fond selon le
brouillon, contre 8 708 et 1 449 pour les tuiles SAM. Le calcul
a duré 377 s sur la RTX 3060, avec un pic d'allocation CUDA de
3,47 Gio. Un nouvel essai utilise la proposition SAM comme
entrée de CascadePSP et mesure l'intérêt de limiter ses
changements au voisinage du contour.
[Mesures CascadePSP](../raw/b5-guided-cascadepsp-result-v001-20261126T095908Z.json).

### CascadePSP après SAM — 26 novembre 2026

Le modèle reçoit le masque en tuiles de SAM comme point de
départ. Les deux variantes bornées conservent les pixels
au-delà de 24 ou de 64 pixels du contour SAM. Les entrées
des 16 gestes et les comptages du masque SAM reproduisent
les témoins des campagnes précédentes.

| Variante | Correction médiane | Détails fins conservés | Gestes dégradés face à SAM | Régressions face au geste |
| --- | ---: | ---: | ---: | ---: |
| SAM en tuiles | 46,78 % | 15,22 % | 0/16 | 2/16 |
| CascadePSP puis bande de 24 px | 41,43 % | 28,03 % | 12/16 | 4/16 |
| CascadePSP puis bande de 64 px | 39,11 % | 42,28 % | 13/16 | 5/16 |
| CascadePSP sans bande | 34,17 % | 42,28 % | 13/16 | 6/16 |

Aucune combinaison n'atteint 85 % sur un geste. Sur
6V1A9539, la bande de 24 pixels améliore de 480 pixels
la récupération du bras, avec 3 403 pixels de fond en
plus selon le brouillon. Le débordement se produit
donc principalement dans la bande, y compris près du
vêtement sombre. Borner les modifications conserve la
forme éloignée et préserve une partie des détails,
mais la combinaison est écartée pour ce banc. Le
calcul a duré 476 s. Le lot de validation indépendant
reste fermé et attend des paires d'annotations complètes.
[Plan de combinaison](../raw/b5-guided-cascadepsp-hybrid-plan-v001-20261126T100728Z.json) · [Mesures de combinaison](../raw/b5-guided-cascadepsp-hybrid-result-v001-20261126T100728Z.json).
Planche locale `build-patch_detection/guided-cascadepsp-hybrid-20261126T100728Z/index.html`.

### Couverture conjointe des propositions — 26 novembre 2026

L'audit reproduit les comptages des propositions SAM et CascadePSP
sur les 16 gestes de développement. Le calcul prend ensuite, pour
chaque pixel connu, la bonne classe si au moins une proposition ou le
geste la fournit. Il mesure une borne supérieure à partir de la
référence. Les prédictions sont conservées sous forme de masques
compactés dans le dossier de build pour les comparaisons suivantes.

| Propositions disponibles | Correction médiane maximale | Gestes pouvant atteindre 85 % | Détails fins accessibles en médiane |
| --- | ---: | ---: | ---: |
| Geste et variantes SAM | 85,46 % | 8/16 | 43,91 % |
| Geste, variantes SAM et CascadePSP | 87,16 % | 10/16 | 67,68 % |

Les erreurs globales incluent les pixels en dehors du recadrage
utilisé par les modèles. Les colonnes de détail concernent le
recadrage. Même avec le choix pixel par pixel, la récupération à
plus de 24 pixels reste nulle en médiane. Sur le brouillon local
de 6V1A9539, ajouter CascadePSP ne rend aucun pixel d'objet
supplémentaire accessible. Les propositions SAM couvrent déjà les
1 837 pixels manquants au-delà de 24 pixels dans ce recadrage.
[Plan de couverture](../raw/b5-guided-joint-coverage-plan-v001-20261126T101736Z.json) · [Mesures de couverture](../raw/b5-guided-joint-coverage-result-v001-20261126T101736Z.json).

Un second audit regroupe les pixels voisins qui reçoivent
exactement les mêmes votes. Il accorde au sélecteur la meilleure
classe disponible pour chaque région entière selon la référence.
En dessous de la taille minimale, le masque SAM en tuiles est
conservé. Les masques et leur provenance sont vérifiés depuis
le cache, sans relancer SAM ni CascadePSP.

| Taille minimale d'une région corrigée | Correction médiane maximale | Gestes pouvant atteindre 85 % |
| --- | ---: | ---: |
| 1 pixel | 79,99 % | 4/16 |
| 16 pixels | 76,99 % | 3/16 |
| 64 pixels | 73,72 % | 1/16 |

Pour ces régions, même un choix parfait d'après la référence ne
suffit pas à atteindre 85 % en médiane. Cette borne concerne
le regroupement par votes identiques, pas les approches capables
de créer une frontière différente à l'intérieur d'une région.
[Plan par région](../raw/b5-guided-region-ceiling-plan-v001-20261126T102717Z.json) · [Mesures par région](../raw/b5-guided-region-ceiling-result-v001-20261126T102717Z.json).

### Préparation visuelle de six scènes réservées — 26 novembre 2026

À la demande de l'utilisateur, Codex a préparé deux gestes
approximatifs et un masque détaillé par scène sur six photos de
séances différentes. Les cibles couvrent une grimpeuse, une tour
et son antenne, un rocher, un chien, un croissant de lune et un
ciel bordé d'arbres. Les gestes ont été figés avant le dessin
des références. Les contours partiellement visibles ou diffus
sont marqués incertains. La planche a été contrôlée visuellement
par Codex. La provenance des gestes et des masques est
consignée séparément de celle des annotations relues par
l'utilisateur.

Le contrôle des empreintes sources, des identités de capture et
des groupes de séance ne trouve aucun recouvrement avec les
manifestes d'apprentissage et les 16 gestes de développement
contrôlés. Les masques ont été vérifiés à la taille orientée
native. Les six scènes restent exclues de l'entraînement et du
choix du modèle. Aucune prédiction de SAM, de CascadePSP ou
d'un autre modèle du banc n'a été calculée sur ces images.
[Preuve des annotations](../raw/b5-guided-assistant-reserve-annotations-v001-20261126T102802Z.json).
Planche locale `build-patch_detection/guided-independent-20261125T133410Z/assistant-visual-20261126/references-v1/index.html`.

### Reconstruction par affinités d'image — 26 novembre 2026

Dans une bande de 96 pixels autour du contour SAM, chaque pixel
éditable part d'une combinaison du geste et des propositions SAM
et CascadePSP. La propagation sur quatre voisins recalcule sa classe
dans la zone de désaccord. Une variante utilise le même poids pour
toutes les transitions. L'autre réduit le poids lorsqu'un contraste
apparaît dans les canaux RVB à l'échelle native. Les pixels hors zone
conservent le masque SAM. L'évaluation reproduit les mêmes 16 gestes.

| Méthode | Réduction médiane des erreurs | Détails fins conservés | Gestes à 85 % | Régressions |
| --- | ---: | ---: | ---: | ---: |
| SAM en tuiles | 46,78 % | 15,22 % | 1/16 | 2/16 |
| Propagation uniforme | 46,94 % | 28,61 % | 0/16 | 2/16 |
| Propagation guidée par les contrastes | 47,36 % | 25,00 % | 0/16 | 2/16 |

La propagation guidée réduit le débordement sous le bras de
6V1A9539 de 1 449 à 1 310 pixels par rapport au brouillon, et
récupère 8 443 pixels sur 9 229, contre 8 708 pour les tuiles.
Le compromis local perd donc 265 pixels d'objet pour éviter
139 pixels de fond supplémentaires. La médiane du banc augmente
légèrement, mais la variante ne résout pas les omissions ou les
débordements assez régulièrement pour être retenue. L'apport du
contraste s'évalue par comparaison avec la propagation uniforme,
qui obtient un score médian presque identique.
[Plan de propagation](../raw/b5-guided-affinities-plan-v001-20261126T103027Z.json) · [Mesures par geste](../raw/b5-guided-affinities-result-v001-20261126T103027Z.json).

Le banc indépendant sait désormais charger les six scènes
annotées par Codex sous un mode déclaré dans le JSON de résultats.
Il vérifie les empreintes des douze gestes, la taille des masques
au moment de l'évaluation et le cloisonnement par séance et
capture. Le contrôle de préparation accepte les douze gestes et
rejette un recouvrement de capture simulé. Il ne calcule aucune
prédiction sur le lot réservé.

### Inversion du masque et protection des grandes zones — 26 novembre 2026

Le routage utilise la géométrie du geste. Il teste le détourage
de la zone complémentaire si le geste couvre entre 25 % et
93 % de l'image et atteint au moins deux bords sur 15 % de leur
longueur. Il compare les propositions avec les zones intérieures
et extérieures du geste qui sont à plus de 64 pixels de sa limite.
La règle automatique conserve la proposition dont l'écart à ces
zones est le plus faible, avec un seuil de décision de 0,5 point.

Quatre gestes de ciel déclenchent la règle. L'inversion dégrade
les quatre et n'est sélectionnée pour aucun. La protection de
la structure du geste ramène la pire régression sur 6V1A9238-2 de
−147,43 % à −18,21 % et relève la correction médiane du banc de
46,78 % à 47,16 %. Les deux gestes de cette scène restent en
régression. Le nombre de gestes à 85 % et la mesure des détails
fins restent identiques. Le geste du bras sur 6V1A9539 couvre
12,02 % de l'image sans atteindre de bord. La règle est inactive
et les comptages reproduisent le témoin SAM en tuiles.
[Plan d'inversion](../raw/b5-guided-inverse-plan-v001-20261126T103423Z.json) · [Mesures d'inversion](../raw/b5-guided-inverse-result-v001-20261126T103423Z.json).

Le banc de capacité compare ensuite Tiny et Large avec la même
image, le même masque et les mêmes points automatiques, ainsi que
le même affinage natif. Meta déclare 38,9 millions de paramètres
pour Tiny et 224,4 millions pour Large. Les poids officiels Large
ont été téléchargés à la demande de l'utilisateur. Le plan fixe
leur empreinte SHA-256 et la configuration de l'architecture.
La comparaison reste limitée au lot de développement.
[Modèles et licence Apache-2.0](https://github.com/facebookresearch/sam2#sam-21-checkpoints) · [Plan de capacité](../raw/b5-guided-sam-capacity-plan-v001-20261126T103710Z.json).

| Réseau | Correction globale médiane | Correction après tuiles | Détails fins après tuiles | Gestes à 85 % après tuiles |
| --- | ---: | ---: | ---: | ---: |
| Tiny | 42,79 % | 46,78 % | 15,22 % | 1/16 |
| Large | 45,51 % | 52,10 % | 3,26 % | 0/16 |

Large améliore 13 des 16 gestes en tuiles et les deux réseaux
laissent deux régressions. Le même ciel reste la principale
difficulté. L'une des deux régressions passe de −147,43 % à
−92,90 % en changeant de capacité. Sur le bras de 6V1A9539,
Large global récupère 9 064 pixels et ajoute 1 035 pixels
de fond d'après le brouillon. Large en tuiles récupère
9 149 pixels et ajoute 1 216 pixels de fond, contre
8 708 et 1 449 pour Tiny en tuiles. Le contrôle visuel
confirme que Large complète mieux le bord sombre du bras.
Les deux modes Large sont visibles sur la planche.
Le calcul des seize gestes et du diagnostic a duré 315 s.
[Mesures Tiny / Large](../raw/b5-guided-sam-capacity-result-v001-20261126T103710Z.json).
Planche locale `build-patch_detection/guided-sam-capacity-20261126T103710Z/index.html`.

### Croisement de la capacité globale et locale — 26 novembre 2026

Les propositions globales Tiny et Large viennent des masques
figés de la comparaison précédente. Pour chaque proposition,
la seule variable est le modèle chargé de l'affiner en tuiles.
Les deux témoins en tuiles ont été recalculés en comptages
depuis leurs masques conservés et reproduisent le banc précédent.

| Réseau global, puis réseau local | Correction médiane | Détails fins conservés | Gestes à 85 % | Régressions |
| --- | ---: | ---: | ---: | ---: |
| Tiny, puis Tiny | 46,78 % | 15,22 % | 1/16 | 2/16 |
| Large, puis Large | 52,10 % | 3,26 % | 0/16 | 2/16 |
| Large, puis Tiny | 50,63 % | 1,09 % | 2/16 | 2/16 |
| Tiny, puis Large | 47,40 % | 21,74 % | 0/16 | 2/16 |

Le choix du modèle global détermine largement la capacité à
récupérer les détails fins. Après un masque global Large, Tiny
en tuiles ne les rétablit pas. En revanche, Large conserve
davantage de détails à partir de Tiny qu'à partir de sa propre
proposition globale. Sur 6V1A9539, Large puis Tiny récupère
9 161 pixels manquants et ajoute 1 232 pixels de fond d'après
le brouillon. Tiny puis Large en récupère 8 973 et ajoute
1 277 pixels de fond. L'écart entre le meilleur résultat
du bras et les performances sur d'autres scènes reste important.

Large en tuiles donne la meilleure réduction médiane de ces
essais. Le déficit sur les éléments fins empêche de figer cette
chaîne pour la qualification. Les six scènes réservées annotées
n'ont été soumises à aucun modèle. Le banc indépendant peut
charger les poids correspondant au candidat sélectionné et
déclare chaque étape utilisée dans son résultat.
[Plan croisé](../raw/b5-guided-sam-cross-capacity-plan-v001-20261126T104338Z.json) · [Mesures croisées](../raw/b5-guided-sam-cross-capacity-result-v001-20261126T104338Z.json).

### Tuiles recalculées depuis le geste — 26 novembre 2026

Les tuiles Tiny reçoivent le tracé initial indépendamment
du masque global Large. L'essai compare les modifications
dans une bande de 96 pixels autour du masque Large en tuiles.
La règle à double accord utilise Tiny global pour confirmer
les changements. La variante limitée aux ajouts vérifie aussi
leur proximité avec le geste.

| Variante | Correction médiane | Détails fins conservés | Gestes à 85 % | Régressions |
| --- | ---: | ---: | ---: | ---: |
| Large en tuiles | 52,10 % | 3,26 % | 0/16 | 2/16 |
| Remplacement par les tuiles issues du geste | 40,51 % | 24,22 % | 0/16 | 0/16 |
| Ajouts et retraits confirmés | 49,21 % | 17,39 % | 0/16 | 1/16 |
| Ajouts confirmés uniquement | 53,57 % | 17,39 % | 0/16 | 1/16 |

Les ajouts confirmés maintiennent les 9 149 pixels d'objet
retrouvés par Large sur le recadrage de 6V1A9539. Ils ajoutent
1 253 pixels de fond selon le brouillon, soit 37 de plus que Large.
Sur ce banc, les tuiles issues du geste préservent mieux certains
détails, mais elles récupèrent peu de zones entièrement absentes
du geste. La borne pixel par pixel limitée aux variantes de cet
essai atteint 70,16 % en médiane. Elle ne couvre pas les autres
propositions déjà étudiées.
[Plan de réinitialisation des tuiles](../raw/b5-guided-sam-local-reset-plan-v001-20261126T105212Z.json) · [Mesures par geste](../raw/b5-guided-sam-local-reset-result-v001-20261126T105212Z.json).

### Adaptation de l'entrée du masque — 26 novembre 2026

L'essai suivant apprend une petite correction du masque fourni
à l'encodeur de guidage. SAM Large reste figé dans son intégralité.
La correction est nulle à l'initialisation et sa magnitude reste
bornée. Le banc compare les sorties globales à 128, 512 et 1 024
pas sur des séances distinctes de l'entraînement. L'évaluation
initiale vérifie l'identité de la prédiction avec le modèle Large
sans adaptation. Le lot indépendant reste réservé.
[Plan d'adaptation de l'entrée](../raw/b5-guided-sam-prompt-adapter-plan-v001-20261126T105524Z.json).

L'adaptateur contient 737 paramètres. Il a été entraîné
sur 76 gestes simulés et 14 gestes réels déjà disponibles.
Le contrôle avant entraînement reproduit exactement les
comptages de Large global. Le lot indépendant est exclu
par séance et identité de capture. Le calcul complet a
duré 205 s sur la RTX.

| Pas d'apprentissage | Correction médiane globale | Détails fins conservés | Gestes à 85 % | Régressions |
| --- | ---: | ---: | ---: | ---: |
| 0 | 45,51 % | 2,21 % | 0/16 | 2/16 |
| 128 | 51,51 % | 2,21 % | 0/16 | 3/16 |
| 512 | 51,32 % | 1,13 % | 0/16 | 3/16 |
| 1 024 | 51,31 % | 1,13 % | 0/16 | 3/16 |

Le gain sur le masque global apparaît dès 128 pas. Il
s'accompagne d'une régression supplémentaire et n'améliore
pas la couverture des détails fins. Le point à 1 024 pas
retrouve 9 203 pixels sur le bras de 6V1A9539 et ajoute
1 203 pixels de fond selon la référence provisoire. Sans
adaptateur, Large global retrouve 9 064 pixels pour
1 035 pixels de fond ajoutés. Les résultats justifient
un contrôle de la première étape avant affinage natif.
Le meilleur résultat automatique reste la médiane de
53,57 % avec les ajouts confirmés issus du geste.
[Mesures de l'adaptateur](../raw/b5-guided-sam-prompt-adapter-result-v001-20261126T105524Z.json).

### Adaptateur suivi du recalage natif — 26 novembre 2026

L'adaptateur figé à 128 pas est utilisé uniquement pour la
proposition globale Large. Les tuiles Large utilisent les
poids d'origine et le masque global comme guide. Les ajouts
confirmés par Tiny utilisent le geste initial comme dans
la campagne précédente. Une variante protège les zones
intérieures et extérieures des gestes qui couvrent une
grande partie de l'image.

| Variante | Correction médiane | Détails fins conservés | Gestes à 85 % | Régressions |
| --- | ---: | ---: | ---: | ---: |
| Large officiel en tuiles | 52,10 % | 3,26 % | 0/16 | 2/16 |
| Large officiel et ajouts confirmés | 53,57 % | 17,39 % | 0/16 | 1/16 |
| Large adapté en tuiles | 58,25 % | 3,26 % | 0/16 | 2/16 |
| Large adapté et ajouts confirmés | 58,08 % | 17,39 % | 0/16 | 1/16 |
| Large adapté, ajouts confirmés et protection | 58,28 % | 17,39 % | 0/16 | 1/16 |

L'adaptation garde donc son gain après tuilage. La
protection réduit aussi la régression du geste au
pinceau sur le ciel de 6V1A9238-2, de −72,50 % avec les
ajouts et les poids officiels à −8,48 % avec la chaîne
adaptée et protégée. Sur le recadrage du bras, la chaîne
retenue récupère 9 150 des 9 229 pixels manquants selon
le brouillon, contre 9 149 avec les ajouts et les poids
officiels. Elle ajoute 1 292 pixels de fond, contre 1 253.
Le changement est peu marqué sur le comparatif visuel.

Seize gestes réels d'une campagne antérieure ont été
retrouvés et vérifiés dans les archives. Ils couvrent
cinq séances et sont disjoints de l'apprentissage de
l'adaptateur, du banc de développement courant et des
séances réservées. Ils ont déjà servi au développement
d'autres versions du module. La chaîne adaptée et
protégée est figée pour mesurer sa généralisation sur
ce second banc de développement.
[Plan des tuiles adaptées](../raw/b5-guided-sam-adapter-tiles-plan-v001-20261126T110055Z.json) · [Mesures sur le banc courant](../raw/b5-guided-sam-adapter-tiles-result-v001-20261126T110055Z.json) · [Audit du lot historique](../raw/b5-guided-historical-gesture-readiness-v001-20261126T110218Z.json) · [Plan du lot historique](../raw/b5-guided-historical-plan-v001-20261126T110824Z.json).
Planche locale `build-patch_detection/guided-sam-adapter-tiles-20261126T110055Z/index.html`.

### Généralisation sur les gestes historiques — 26 novembre 2026

La variante choisie sur le premier banc a ensuite été mesurée
sur les 16 gestes historiques. La réduction médiane descend à
7,00 %, contre 5,47 % pour Large officiel. Sur la somme des
erreurs, la variante augmente de 5,36 % le nombre de pixels
mal classés par rapport aux gestes historiques, contre une
augmentation de 9,99 % pour Large officiel. Le nombre de
régressions passe de sept à quatre. Aucun geste historique
n'atteint 85 %. Les détails fins conservés augmentent de
5,72 % à 8,89 % en médiane.
[Résultat historique](../raw/b5-guided-historical-result-v001-20261126T110824Z.json).

| Mesure | Banc courant | Banc historique |
| --- | ---: | ---: |
| IoU médiane du geste initial | 94,22 % | 84,01 % |
| Variation des pixels d'objet oubliés | −121 304 | +1 063 711 |
| Variation des pixels de fond inclus | −746 063 | −484 013 |

Le lot historique commence avec des gestes moins précis. Sur
IMG_8116, 73,79 % des erreurs au pinceau et 70,65 % des erreurs
au contour sont à plus de 96 pixels du geste. Elles restent
dans le recadrage global. Les deux gestes sélectionnent le
ciel derrière un réseau dense de branches, donc une grande
partie des ouvertures a été laissée hors du tracé initial.
La chaîne adaptée y ajoute 828 856 erreurs nettes sur les
deux gestes. Le total des erreurs des quatorze autres
gestes baisse de 8,98 %. Ce sous-total sert à localiser le
défaut et le score complet conserve les seize gestes.
[Audit des distributions](../raw/b5-guided-historical-shift-v001-20261126T121854Z.json).

### Reconstruction photométrique derrière les branches — 26 novembre 2026

Une surface polynomiale estime la couleur du ciel ou d'une
autre grande zone claire à partir des pixels intérieurs du
geste. L'estimation utilise la luminance logarithmique et
deux écarts de chroma. Les pixels voisins peuvent être ajoutés
si leur couleur et leur luminosité rejoignent la surface
estimée. Le calcul n'utilise aucune classe sémantique pour
décider d'appliquer le traitement. L'essai compare une
condition préalable de deux bords du cadre à un seul bord.

Avec deux bords requis, les deux gestes du ciel de nuit
d'IMG_8116 restent hors du traitement. Avec un bord requis,
ils deviennent éligibles et le modèle corrige 60,05 % des
erreurs du pinceau et 53,00 % de celles du contour. Les
nombres de pixels de ciel oubliés passent respectivement
de 4 152 454 à 1 543 035 et de 3 822 749 à 1 668 064.
Le traitement ajoute aussi du fond, surtout près des branches.
Sur les deux gestes d'un autre ciel, 6V1A9015-2, le même
traitement régresse de 39,18 % et 96,33 %. Les quatre
gestes sont les seuls à satisfaire les conditions de la
variante à un bord sur les 32 gestes contrôlés.

La reconstruction par couleur est donc utile dans un cas
de grande omission où SAM échoue. La condition actuelle
ne distingue pas le cas favorable de celui qui déborde.
La méthode reste une piste pour les grandes zones occluses.
Le recadrage du bras de 6V1A9539 reste hors du traitement,
puisque son geste ne touche aucun bord. Le lot réservé
reste intact. Le script de la première version est
archivé localement pour reproduire son empreinte.
[Plan à deux bords](../raw/b5-guided-photometric-occlusion-plan-v001-20261126T122051Z.json) · [Mesures à deux bords](../raw/b5-guided-photometric-occlusion-result-v001-20261126T122051Z.json) · [Plan à un bord](../raw/b5-guided-photometric-occlusion-plan-v002-20261126T122216Z.json) · [Mesures à un bord](../raw/b5-guided-photometric-occlusion-result-v002-20261126T122216Z.json).

### Occultations opposées autour des pixels proposés — 26 novembre 2026

La proposition photométrique à un bord est conservée. Pour
filtrer les ajouts, le test cherche un pixel extérieur à la
proposition de chaque côté du pixel candidat. Le contrôle
parcourt l'horizontale, la verticale et les deux diagonales.
Il compare une portée de 48 ou 192 pixels natifs le long de
l'axe, un accord sur un ou deux axes et une variante limitée
aux obstacles supprimés par une ouverture carrée de 25 pixels.
Le masque initial n'est jamais érodé dans cette épreuve.
Les recherches directionnelles ont été contrôlées contre
120 calculs directs et deux configurations à axes croisés.

| Scène et geste | Ajout photométrique seul | Ajout entre deux obstacles à 192 px | Pixels utiles perdus par le filtre | Pixels de fond évités |
| --- | ---: | ---: | ---: | ---: |
| IMG_8116, pinceau | +59,75 % | +52,14 % | 327 160 | 7 202 |
| IMG_8116, contour | +52,94 % | +48,13 % | 196 116 | 11 325 |
| 6V1A9015-2, pinceau | −39,24 % | −88,89 % | 96 363 | 8 577 |
| 6V1A9015-2, contour | −96,34 % | −105,73 % | 12 173 | 2 557 |

Les autres gestes restent identiques à leur tracé de départ.
À 192 pixels, la protection des détails fins du ciel de nuit
reste à 108 et 109 pixels sur 262 selon le geste. À 48 pixels,
elle tombe à 80 et 77 pixels. Sur le ciel au coucher du soleil,
les pixels de fond ajoutés survivent davantage au filtre que
les vrais pixels de ciel. Exiger deux axes ou isoler les
obstacles minces ne résout pas ce problème. Le taux calculé
sur tous les pixels du lot courant recule de −8,77 % pour
l'ajout seul à −13,64 % au mieux parmi les filtres. Sur le
lot historique, le taux passe de +42,01 % à +37,35 % au mieux
parmi les filtres, gain porté par les deux gestes d'IMG_8116
et à lire avec la médiane de 0 %. Aucun geste n'atteint 85 %.

Critère écarté pour le choix automatique du masque. Une
prochaine épreuve peut examiner ce qui distingue le fond
ajouté des véritables ouvertures en tenant compte de la
position et de l'apparence des zones déjà incluses dans le
geste, puis vérifier cette distinction sur d'autres images.
Les mesures portent sur le développement. Le lot réservé
n'a pas été ouvert et 6V1A9539 n'est pas une scène éligible à
cette variante destinée aux grandes zones atteignant le cadre.
[Plan](../raw/b5-guided-occlusion-brackets-plan-v001-20261126T122656Z.json) · [Mesures par geste](../raw/b5-guided-occlusion-brackets-result-v001-20261126T122656Z.json).

### Répartition des ajouts photométriques par région — 26 novembre 2026

Le banc précédent est repris à l'identique et les comptes
de pixels sont vérifiés contre son JSON. Sur les quatre
gestes éligibles, on réunit les pixels ajoutés qui se touchent
par un côté. Deux plafonds utilisent ensuite le masque relu
pour mesurer le potentiel du filtre. Le premier accepte une
région entière si elle réunit plus de pixels utiles que de
fond. Le second accepte chaque pixel utile individuellement.
Les pixels d'incertitude sont exclus des deux comptes.

| Scène et geste | Tous les ajouts | Plafond par région entière | Plafond par pixel |
| --- | ---: | ---: | ---: |
| IMG_8116, pinceau | +59,75 % | +59,98 % | +62,07 % |
| IMG_8116, contour | +52,94 % | +53,21 % | +56,05 % |
| 6V1A9015-2, pinceau | −39,24 % | +10,35 % | +67,13 % |
| 6V1A9015-2, contour | −96,34 % | +18,73 % | +20,42 % |

Au coucher du soleil, quatre grandes régions du contour
contiennent ensemble 71 497 pixels de fond ajoutés et seulement
1 312 pixels utiles. Les retirer serait possible en bloc.
Avec le pinceau de la même photo, les deux plus grandes
régions contiennent chacune plus de 38 000 pixels de fond
et plus de 54 000 pixels utiles. Une décision par région
entière perd alors une part importante du ciel. Dans le
ciel nocturne, les régions de grande taille contiennent
aussi la majorité du débordement. Le plafond par région
laisse 87 615 et 108 521 pixels de fond selon le geste.

L'expérience montre deux besoins distincts. Découper les
régions mixtes peut réduire les débordements, mais même un
tri parfait laisse environ 38 % à 80 % des erreurs d'origine
sur ces quatre gestes. Il faut produire de nouvelles
propositions de forme ou d'étendue pour viser 85 %. Un
réglage supplémentaire du filtre actuel ne peut pas
combler ce manque. Les 28 autres gestes n'ont reçu aucun
ajout. Le lot indépendant et le cas du bras restent hors
de cette mesure. Un exemple contrôlé a vérifié la
connexité, l'exclusion des pixels incertains et les deux
plafonds.
[Plan](../raw/b5-guided-photometric-components-plan-v001-20261126T123000Z.json) · [Mesures par geste et par taille](../raw/b5-guided-photometric-components-result-v001-20261126T123000Z.json).

### Dix propositions SAM à partir du même geste — 26 novembre 2026

SAM 2.1 Large reçoit le geste sous quatre formes. La première
reprend le masque et les points du chemin standard. La deuxième
demande ses trois sorties avec les mêmes entrées. Les deux
dernières divisent l'intensité du masque d'entrée par quatre.
L'une déplace les points négatifs vers l'extérieur et l'autre
ne transmet que les points positifs. Les gestes de développement
sont évalués sur l'image entière. Le diagnostic du bras garde
son recadrage. Aucun poids n'est modifié.

| Variante | Médiane récente | Médiane historique |
| --- | ---: | ---: |
| Large, réponse unique en plein cadre | +24,76 % | −1,98 % |
| Sélection par confiance et respect du cœur du geste | +29,83 % | −1,66 % |
| Vote majoritaire | +22,94 % | −2,99 % |
| Meilleur masque entier choisi après comparaison à la référence | +40,88 % | +13,32 % |
| Plafond par pixel, geste compris | +86,10 % | +70,06 % |

Même un choix parfait entre les dix masques entiers
n'atteint 85 % sur aucun geste. Lorsque le tri par pixel
emploie le masque relu, neuf gestes récents et deux gestes
historiques franchissent le seuil. Ces chiffres mesurent
la couverture des propositions. Les résultats de la sélection
automatique restent sous ceux de la recette adaptée par tuiles,
qui obtient 58,28 % et 7,00 % sur ces mêmes groupes. La
sélection automatique conserve 23,91 % des détails fins en
médiane sur le groupe récent et 5,49 % sur l'historique.

Dans IMG_8116 au pinceau, la proposition sans points négatifs
récupère 3 547 383 pixels de ciel mais ajoute aussi 3 198 840
pixels de fond par rapport au geste. Aux pixels que les
variantes proposent au total correspond un plafond de 96,55 %
pour le pinceau et de 70,50 % pour le contour. La fusion des
propositions peut donc réduire les omissions. La confiance
interne seule ne localise pas les zones à conserver.

Dans le bras de 6V1A9539, la meilleure proposition
à masque affaibli récupère 8 275 des 9 229 pixels de bras
oubliés et retire 6 562 pixels de fond par rapport au geste,
soit une réduction totale de 77,41 %. Le sélecteur retient
la proposition standard et atteint 55,83 %. Le tri par pixel
sur la référence provisoire atteint 85,00 %, un plafond de
banc qui ne constitue pas un résultat du modèle. La marge
observée justifie un choix local dans les zones où les
propositions divergent. Le lot indépendant reste réservé.
[Plan](../raw/b5-guided-sam-multi-proposal-plan-v001-20261126T123218Z.json) · [Mesures par geste et par proposition](../raw/b5-guided-sam-multi-proposal-result-v001-20261126T123218Z.json).

### Fusion des propositions guidée par les contrastes locaux — 26 novembre 2026

Les dix sorties de SAM Large sont recalculées avec le
même geste. Une moyenne donne soit le même poids à
chaque sortie, soit le même poids à chacune des quatre
familles d'entrées. Une seconde version de chaque moyenne
diffuse les votes entre voisins, avec un poids faible
quand la couleur change brusquement. Le terme de fidélité
retient la moyenne de départ. Les zones où les dix sorties
s'accordent sont protégées. La diffusion agit à 1 024 pixels
de côté maximum avant retour à la résolution de la photo.
Le masque standard reproduit exactement les comptes de
l'épreuve précédente. Le vote brut est rééchantillonné
avant seuillage, ce qui le distingue du vote précédent,
calculé après rééchantillonnage de chaque sortie.

| Variante | Correction médiane récente | Correction médiane historique |
| --- | ---: | ---: |
| Vote brut | +25,05 % | −1,81 % |
| Vote avec contrastes locaux | +36,07 % | −0,13 % |
| Poids égaux par famille | +23,61 % | −2,43 % |
| Poids égaux par famille avec contrastes locaux | +37,56 % | −0,09 % |

Le vote diffusé à poids égaux corrige 26,13 % de la
somme des erreurs sur le groupe récent et en ajoute
7,06 % sur l'historique. Sur le ciel de 6V1A9015-2,
la variante diffusée réduit la régression du pinceau
de 51,55 % à 0,81 % et celle du contour de 139,42 %
à 64,33 %. Sur IMG_8116, le gain est faible. La meilleure
variante récente conserve 29,35 % des détails fins en
médiane, contre 8,54 % sur le groupe historique.

Dans 6V1A9539, la diffusion récupère 54 pixels de bras
supplémentaires par rapport au vote brut et retire
231 pixels de fond de moins. La correction totale
baisse de 54,41 % à 53,49 %. Le meilleur masque entier
mesuré lors de l'épreuve précédente reste à 77,41 %
sur le contour provisoire. Le manque de précision de la
fusion en plein cadre reste donc visible dans les comptes.

Les 32 gestes sont des données de développement. Aucun
n'atteint 85 % avec cette fusion. Un contrôle sur champs
synthétiques vérifie la conservation des votes certains,
l'invariance d'un champ constant et l'effet d'une
frontière de couleur. L'intérêt du contraste local est
mesurable, mais il ne suffit pas à déterminer quels votes
sont corrects. Le banc indépendant reste réservé.
[Plan](../raw/b5-guided-sam-vote-affinity-plan-v001-20261126T123909Z.json) · [Mesures par geste](../raw/b5-guided-sam-vote-affinity-result-v001-20261126T123909Z.json).

### Fusion apprise à partir des dix propositions — 26 novembre 2026

Le réseau convolutif de 14 209 paramètres reçoit la
photo RGB, le geste et les dix cartes de score de SAM
Large à 512 pixels de côté maximum. SAM reste figé.
Le réseau apprend une correction du vote simple. Les
patchs sont majoritairement centrés sur les désaccords.
La perte ignore les pixels incertains et pondère les
désaccords et les bords. Un seul état, fixé à 768 pas,
est évalué. La variante gardée bloque les décisions
dans les zones de consensus quasi total.

L'apprentissage utilise 76 gestes simulés sur 19 captures
et 14 gestes réels sur sept captures. Les clés de capture,
de séance et, lorsque présente dans les données
d'évaluation, l'empreinte du fichier séparent les bancs.
Le premier lancement s'est arrêté avant l'apprentissage,
car les gestes simulés ne déclarent pas l'empreinte du
fichier de geste. Le plan corrigé enregistre l'empreinte
de leur masque rasterisé. Le calcul et l'évaluation
prennent 197 secondes sur la machine d'essai.

| Variante | Médiane récente | Médiane historique | Somme récente | Somme historique |
| --- | ---: | ---: | ---: | ---: |
| Vote à 512 pixels | +29,71 % | −1,14 % | +14,83 % | −7,90 % |
| Fusion apprise | −51,38 % | −10,85 % | −100,93 % | −6,15 % |
| Fusion apprise avec consensus protégé | −51,38 % | −10,84 % | −100,39 % | −6,13 % |

Sur le lot récent, la version gardée retire 99 339
pixels de fond de plus que le vote, mais crée
2 306 076 omissions supplémentaires. Elle régresse
sur 13 gestes sur 16. Sur le lot historique, elle
récupère une partie des omissions du pinceau d'IMG_8116
et augmente la conservation médiane des détails fins
de 4,88 % à 8,12 %. Le gain en nombre total de pixels
sur ce lot masque une régression sur dix gestes sur seize.
Aucun geste n'atteint le seuil de 85 %.

Sur le repère provisoire du bras de 6V1A9539, la
fusion apprise corrige 73,81 % des erreurs, contre
54,66 % pour le vote. Elle récupère 8 547 pixels de
bras et retire 5 600 pixels de fond par rapport au
geste. Le meilleur masque entier de l'épreuve
précédente atteint 77,41 % sur la même référence.

L'essai établit qu'un correcteur appris peut améliorer
ce bras tout en dégradant le banc. Les écarts sont
dominés par des retraits de pixels du sujet. Le
correcteur global est écarté. Une nouvelle version
doit vérifier la qualité des ajouts et des retraits
séparément et mesurer l'effet des différences entre
gestes simulés et gestes réels. Le banc indépendant
est resté réservé. Les 28 tests de segmentation
guidée passent. Les contrôles synthétiques vérifient
l'initialisation au vote, les labels ignorés, la
propagation du gradient et le remplissage des patchs.
[Plan corrigé](../raw/b5-guided-sam-learned-fusion-plan-v002-20261126T124440Z.json) · [Mesures et traces de l'apprentissage](../raw/b5-guided-sam-learned-fusion-result-v002-20261126T124440Z.json).

### Apprentissage séparé des ajouts et des retraits — 26 novembre 2026

Le même corpus et les mêmes propositions servent à
entraîner deux sorties de décision. La première peut
ajouter du sujet aux votes minoritaires. La seconde
peut retirer du fond aux votes majoritaires. Les zones
unanimes restent protégées. La perte équilibre les
classes de chaque sortie et double le coût des changements
erronés dans cet équilibre. En plus des deux sorties
prises séparément, on mesure leur combinaison aux seuils
fixés de 0,50 et de 0,75. Le réseau compte 14 226
paramètres et l'essai complet a duré 226 secondes.

| Variante | Médiane récente | Total récent | Médiane historique | Total historique |
| --- | ---: | ---: | ---: | ---: |
| Vote à 512 pixels | +29,71 % | +14,83 % | −1,14 % | −7,90 % |
| Ajouts seuls | −85,01 % | −115,78 % | −12,43 % | +5,86 % |
| Retraits seuls | −31,79 % | −36,75 % | −7,51 % | −8,80 % |
| Les deux, seuil 0,50 | −141,23 % | −167,36 % | −20,24 % | +4,96 % |
| Les deux, seuil 0,75 | −39,06 % | −32,33 % | −9,14 % | +8,06 % |

La tête d'ajout au seuil de 0,50 récupère 991 701
pixels initialement manquants du vote sur le lot récent,
mais ajoute 3 493 218 pixels de fond. Sur l'historique,
la conservation médiane des détails fins passe de 4,88 %
à 61,59 %, avec un débordement multiplié par 3,19.
La tête de retrait crée plus d'un million de nouvelles
omissions sur le lot récent. Ces deux erreurs se cumulent
lorsque les têtes sont appliquées ensemble. Le seuil de
0,75 réduit leur coût global, mais laisse treize
régressions sur seize gestes récents. Aucun des 32
gestes n'atteint 85 %.

Sur le bras de 6V1A9539, la tête de retrait seule
atteint 70,57 % de correction et retire 4 465 pixels
de fond par rapport au geste. La tête d'ajout récupère
les 9 229 pixels manquants, avec 11 475 nouveaux
pixels de fond. Le seuil de 0,75 ne résout pas ce
débordement sur le bras. La référence reste provisoire.

Le vote de départ reproduit le résultat du banc
précédent et la variante à deux têtes est écartée.
L'échantillon d'apprentissage réel représente sept
captures. Ce test ne permet pas de dissocier l'effet
de cette couverture limitée de celui de la calibration
des deux sorties. La prochaine démarche doit améliorer
la précision des décisions dans les grandes régions de
désaccord et leur contrôle sur des gestes comparables.
Le lot indépendant reste réservé. Les 28 tests passent.
Les contrôles synthétiques vérifient la séparation
des décisions, la perte des pixels connus et le
respect du consensus. Le script précédent est archivé
avec les fichiers de sa campagne pour préserver son
empreinte.
[Plan](../raw/b5-guided-sam-edit-fusion-plan-v001-20261126T124950Z.json) · [Mesures](../raw/b5-guided-sam-edit-fusion-result-v001-20261126T124950Z.json).

### Extension ciblée des gestes dessinés — 26 novembre 2026

Quatorze gestes sont dessinés sur quatre photos
d'entraînement, soit sept sujets avec un contour
et un pinceau par sujet. Les photos couvrent une
canopée, une branche au premier plan, trois personnes,
une prise d'escalade et un chien. Les gestes viennent
de l'examen visuel des photos sources, puis sont
figés avant la lecture des pixels des masques relus.
Une correction de coordonnées place les points
situés exactement sur la limite du cadre au dernier
pixel inclus. Les gestes sont attribués à l'assistant.
Les masques de référence associés portent le statut
relu dans le corpus existant.

Les empreintes des sources et des masques correspondent
au corpus. Aucune des quatre captures ou séances ne
recoupe les lots de développement ou le lot réservé.
Les gestes dessinés couvrent onze captures, sept pour
l'utilisateur et quatre pour l'assistant. Le corpus total conserve 76 gestes
simulés et comporte 28 gestes dessinés, dont 14 par
l'utilisateur. Sur les gestes ajoutés, l'IoU initiale
médiane est de 79,88 % pour les contours et de 70,88 %
pour le pinceau. Ces valeurs décrivent le corpus
d'apprentissage.

Le même protocole à deux têtes est relancé, avec
768 pas, la même proportion de gestes simulés et
dessinés, et le même seuil de 0,75. Le vote est
reproduit et le lot indépendant n'est pas ouvert.

| Fusion prudente | Avant ajout | Après ajout |
| --- | ---: | ---: |
| Correction médiane, lot récent | −39,06 % | −20,64 % |
| Correction sur la somme, lot récent | −32,33 % | −19,02 % |
| Correction médiane, lot historique | −9,14 % | −3,63 % |
| Correction sur la somme, lot historique | +8,06 % | +7,71 % |
| Détails fins conservés, lot historique | 61,59 % | 44,24 % |
| Correction du bras de 6V1A9539 | −11,72 % | +3,32 % |

La fusion réduit le nombre de régressions récentes de
13 à 12 sur 16. Le nouveau jeu aide à couvrir les
pixels manquants du ciel. Dans IMG_8116, la fusion
prudente corrige 15,33 % et 3,92 % selon le geste.
Les débordements restent majoritaires sur le lot
récent et aucun des 32 gestes n'atteint 85 %. Sous le
bras, la fusion prudente récupère les 9 229 pixels
manquants et ajoute 8 592 pixels de fond. Les retraits
seuls corrigent 59,77 %, contre 70,57 % avant l'ajout.
Le meilleur masque entier à 77,41 % reste le témoin
sur la référence provisoire du bras.

L'élargissement déplace les compromis sans produire
un modèle qualifiable. L'effet mesuré appartient à
ce corpus et à cette graine. Il reste à distinguer le
rôle des formes de départ, des grandes erreurs d'étendue
et des défauts de bord. Les 28 tests de segmentation
guidée passent. Le script précédent est archivé pour
préserver son empreinte.
[Gestes et audit](../raw/b5-guided-assistant-training-gestures-v002-20261126T125723Z.json) · [Plan](../raw/b5-guided-sam-edit-fusion-expanded-plan-v001-20261126T125747Z.json) · [Mesures](../raw/b5-guided-sam-edit-fusion-expanded-result-v001-20261126T125747Z.json).

### Choix du contour par contraste à résolution native — 26 novembre 2026

On compare la sortie standard de SAM Large et la
première sortie obtenue en affaiblissant le masque de
geste. Cette deuxième proposition était la meilleure
sortie entière sur le bras de 6V1A9539. Pour éviter de
confondre le relief du sujet avec son bord, l'essai
compare le contraste entre ses deux côtés aux
variations sur chacun de ces côtés. Quatre directions
sont mesurées à cinq pixels du bord. Les scores sont
moyennés dans des tuiles de 384 pixels, avec un pas
de 192. Une pondération progressive réduit l'influence
du bord de tuile. Le choix se fait dans les zones où
les deux masques divergent. Il est aussi mesuré pour
les ajouts seuls et pour les retraits seuls.

| Variante | Médiane récente | Total récent | Médiane historique | Total historique |
| --- | ---: | ---: | ---: | ---: |
| SAM Large standard | +24,76 % | −0,14 % | −1,98 % | −9,54 % |
| Première proposition à masque affaibli | −102,67 % | −180,27 % | −6,08 % | −11,01 % |
| Choix local par contraste | −1,74 % | −47,12 % | −1,98 % | −9,44 % |
| Ajouts seuls par contraste | +24,80 % | +0,36 % | −1,98 % | −9,20 % |
| Retraits seuls par contraste | −1,74 % | −47,61 % | −1,98 % | −9,77 % |

Le choix local évite 37 820 pixels de fond par rapport
à SAM Large standard sur le lot récent, mais retire
937 749 pixels du sujet. Les ajouts évitent cette
érosion et ne changent que peu le score. Aucun geste
n'atteint 85 % et la conservation médiane des détails
fins ne progresse pas.

Dans 6V1A9539, 17 des 156 tuiles décisives favorisent
la proposition à masque affaibli. Cette sélection ne
change aucun compte sur la zone mesurée du bras, qui
reste à 55,83 % de correction. La sortie affaiblie
entière corrige 77,41 % sur l'annotation provisoire,
mais produit 13 régressions sur les 16 gestes récents.
Elle ne constitue donc pas un réglage par défaut.

Le signal de contraste seul ne retrouve pas la bonne
zone d'échange entre les deux propositions. Il favorise
trop souvent des frontières marquées à l'intérieur
du sujet. Le test a duré 460 secondes sur la machine
d'essai. Les 28 tests de segmentation guidée passent.
Un bord contrôlé vérifie le sens de la sélection et le
respect du masque commun. Les deux entrées reproduisent
exactement les comptes du banc précédent et le lot
indépendant reste réservé.
[Plan](../raw/b5-guided-sam-native-edge-choice-plan-v001-20261126T130524Z.json) · [Mesures](../raw/b5-guided-sam-native-edge-choice-result-v001-20261126T130524Z.json).

### Affinité du sujet dans les caractéristiques de SAM — 26 novembre 2026

L'encodeur de SAM Large fournit une grille de
caractéristiques de 64 × 64. Les zones où le geste
et les dix propositions s'accordent servent de
repères de sujet et de fond. Pour chaque cellule,
la moyenne des cinq similarités cosinus les plus
fortes est calculée pour chaque type de repère.
Une marge fixée à 0,12 autorise un ajout ou un
retrait quand au moins une proposition le soutient.
Les deux opérations sont aussi mesurées séparément.
Aucun apprentissage supplémentaire n'intervient.

| Variante | Médiane récente | Total récent | Médiane historique | Total historique |
| --- | ---: | ---: | ---: | ---: |
| Vote des propositions | +25,05 % | +10,83 % | −1,81 % | −8,12 % |
| Ajouts par affinité | −13,54 % | −88,08 % | −6,85 % | −5,00 % |
| Retraits par affinité | +24,60 % | +10,02 % | −1,81 % | −8,38 % |
| Ajouts et retraits | −16,94 % | −88,88 % | −6,85 % | −5,26 % |

Sur le lot récent, les ajouts récupèrent 455 539
pixels du sujet, avec 2 349 843 nouveaux pixels de
fond. Sur le lot historique, ils récupèrent
596 858 pixels du sujet en ajoutant 259 280 pixels
de fond. Le bilan agrégé de ce lot s'améliore, mais
la médiane recule et dix gestes sur seize régressent.
Le ciel d'IMG_8116 se rapproche du tracé initial
sans le dépasser. Aucun geste n'atteint 85 %.

Dans 6V1A9539, l'affinité récupère 45 pixels de bras
de plus que le vote et introduit 61 pixels de fond.
La correction globale passe de 54,41 % à 54,33 %
sur la référence provisoire. La présence de repères
dans les 32 gestes montre que l'absence de gain ne
vient pas d'un manque de cellules éligibles. La
similarité des caractéristiques à cette résolution
sert mieux à proposer une zone qu'à vérifier sa
frontière au pixel près.

Les contrôles synthétiques distinguent le fond et
le sujet et vérifient l'abstention si les repères
sont absents. Les 28 tests de segmentation guidée
passent. Tous les comptes du masque SAM standard
sont reproduits. Le lot indépendant reste réservé.
[Plan](../raw/b5-guided-sam-embedding-affinity-plan-v001-20261126T131502Z.json) · [Mesures par geste](../raw/b5-guided-sam-embedding-affinity-result-v001-20261126T131502Z.json).

### Points de guidage dérivés des caractéristiques de SAM — 26 novembre 2026

Les caractéristiques de l'encodeur servent à choisir
des points, puis le décodeur SAM recalcule le masque.
Au maximum quatre points de sujet sont pris hors du
geste et quatre points de fond dans le geste. Chacun
doit être soutenu par les propositions et par une
différence de similarité supérieure à 0,12. Les
points de même polarité sont espacés d'au moins cinq
cellules. Le même masque d'entrée affaibli et les
mêmes points d'origine servent pour le témoin et
pour les essais d'ajout ou de retrait. La réponse
unique du décodeur est utilisée.

| Variante | Médiane récente | Total récent | Médiane historique | Total historique |
| --- | ---: | ---: | ---: | ---: |
| Masque d'entrée affaibli seul | +38,52 % | +23,90 % | +2,72 % | −3,14 % |
| Points positifs supplémentaires | +6,38 % | −166,79 % | −20,04 % | −26,32 % |
| Points négatifs supplémentaires | +22,20 % | −4,15 % | −0,27 % | −6,38 % |
| Deux polarités | +6,38 % | −149,18 % | −23,69 % | −24,50 % |

Les points positifs sont utilisés pour dix gestes
récents et douze historiques. Sur le groupe récent,
ils récupèrent 93 702 pixels du sujet par rapport au
masque affaibli seul et ajoutent 3 745 893 pixels
de fond. Les points négatifs font perdre 573 986
pixels du sujet pour 36 721 pixels de fond évités.
Le défaut de sélection des zones persiste donc
lorsque l'information passe par des points.

Dans 6V1A9539, les quatre points positifs récupèrent
51 pixels du bras et conservent 585 pixels de fond
de plus que le témoin affaibli. La correction baisse
de 56,28 % à 53,50 % sur la référence provisoire.
Aucun geste de développement n'atteint 85 %.
Parmi les variantes de cette épreuve, le masque
d'entrée affaibli seul reste le meilleur sur
les deux groupes. La règle de génération de points
est écartée. Elle ne concerne que ce choix de
repères automatiques.

Les 28 tests de segmentation guidée passent. Le
contrôle synthétique vérifie l'espacement, le changement
de coordonnées et le cas sans repère. L'empreinte
du script de l'essai précédent est préservée dans
son archive. Le lot indépendant reste réservé.
[Plan](../raw/b5-guided-sam-embedding-feedback-plan-v001-20261126T131839Z.json) · [Mesures](../raw/b5-guided-sam-embedding-feedback-result-v001-20261126T131839Z.json).

### Affinage natif du masque d'entrée affaibli — 26 novembre 2026

Le masque global de SAM Large, obtenu avec la
pondération affaiblie du tracé, est conservé comme
point de départ. La passe locale utilise SAM Tiny
sur des tuiles de 640 pixels à la résolution originale,
avec un pas de 448 et un contexte de 128 pixels.
Le banc mesure le vote local, l'accord strict, les
ajouts seuls et la protection du cœur du tracé pour
les grandes zones qui touchent plusieurs bords.
Les comptes du masque Large reproduisent ceux de
l'épreuve des points automatiques.

| Variante | Médiane récente | Total récent | Médiane historique | Total historique |
| --- | ---: | ---: | ---: | ---: |
| Large seul, masque d'entrée affaibli | +38,52 % | +23,90 % | +2,72 % | −3,14 % |
| Affinage Tiny par tuiles | +49,52 % | +33,95 % | +3,50 % | −3,45 % |
| Accord strict des tuiles | +44,89 % | +30,19 % | +3,35 % | −3,24 % |
| Ajouts seuls | +42,35 % | +30,35 % | +3,65 % | −2,52 % |
| Tuiles avec protection des grandes formes | +60,35 % | +38,94 % | +3,50 % | −2,31 % |

La protection des grandes formes donne la meilleure
médiane récente mesurée à ce jour avec cette famille
de propositions. Elle réduit les régressions sur
ce lot de cinq à deux par rapport à Large seul.
Elle réduit aussi le nombre de pixels manquants
de 211 909 et ceux de fond de 76 011. En revanche,
la conservation médiane des détails fins passe de
21,74 % à 17,39 %. Sur l'historique, sept gestes sur
seize régressent encore et le nombre d'erreurs
augmente au total. Le pinceau sur IMG_8116 gagne
3,82 % mais le contour perd 14,59 %. Aucun des
32 gestes n'atteint 85 %.

Dans 6V1A9539, la passe native conserve 103 pixels
de bras de moins que Large seul et 16 pixels de
fond de plus. La réduction baisse de 56,28 % à
55,66 %. La meilleure proposition entière mesurée
précédemment reste à 77,41 % sur cette référence
provisoire. Le lot indépendant reste réservé.
Les 28 tests passent et l'essai d'application locale
a duré 262 secondes sur la machine de référence.
[Plan](../raw/b5-guided-sam-weak-native-plan-v001-20261126T132332Z.json) · [Mesures par geste](../raw/b5-guided-sam-weak-native-result-v001-20261126T132332Z.json).

### Récupération des détails fins avec CascadePSP — 26 novembre 2026

La base associe le masque Large affaibli, les tuiles
Tiny et la protection des grandes formes. CascadePSP
reçoit le geste d'origine. Parmi les pixels qu'il
propose et que la base écarte, une ouverture carrée
de rayon cinq sépare le cœur des ajouts de leur
périphérie. Le filtre accepte la périphérie à
moins de 32 pixels de la base. Une seconde version
exige aussi que le tracé soit à moins de 48 pixels.
Le masque de départ est conservé en entier.

| Variante | Correction médiane récente | Détails fins récents | Correction médiane historique | Détails fins historiques |
| --- | ---: | ---: | ---: | ---: |
| Base avec protection des grandes formes | +60,35 % | 17,39 % | +3,50 % | 7,77 % |
| Récupération à moins de 32 pixels | +51,48 % | 45,50 % | +4,38 % | 25,81 % |
| Récupération avec proximité du geste | +51,48 % | 45,50 % | +4,38 % | 25,81 % |

Sur le lot récent, le filtre avec proximité du geste
récupère 106 872 pixels du sujet et ajoute 158 597
pixels de fond. Il laisse deux gestes en régression
et la correction sur la somme des erreurs baisse de
38,94 % à 36,24 %. Sur l'historique, il récupère
130 648 pixels du sujet pour 58 765 pixels de fond
ajoutés et ramène les régressions de sept à six. La
somme des erreurs augmente encore de 1,64 % par
rapport aux gestes initiaux. Aucun des 32 gestes
n'atteint 85 %.

Dans 6V1A9539, le filtre récupère 99 pixels de bras
au prix de 866 pixels de fond supplémentaires. La
correction totale baisse de 55,66 % à 51,66 % sur
la référence provisoire. La proximité du tracé
change peu les résultats. La récupération des
détails fins est réelle, mais le gain n'est pas
assez sélectif pour activer le filtre par défaut.

Les 28 tests passent. Le contrôle synthétique vérifie
la portée, le filtrage des régions épaisses, la
préservation de la base et le cas sans ajout.
Durée de l'épreuve, 847 secondes. Aucun pixel du
lot indépendant n'a servi à ces mesures.
[Plan](../raw/b5-guided-sam-thin-rescue-plan-v001-20261126T132934Z.json) · [Mesures par geste](../raw/b5-guided-sam-thin-rescue-result-v001-20261126T132934Z.json).

Les publications fournissent deux autres façons de
traiter ce défaut. FocalClick préserve une partie
du masque en limitant la fusion à la zone à corriger.
Son protocole repose sur des clics successifs et ne
donne pas directement une mesure pour un geste IPR
unique. HR-SegRefiner affine un masque grossier par
diffusion discrète et publie des poids haute résolution.
Le code est annoncé sous Apache-2.0. L'environnement
de référence utilise Python 3.8, PyTorch 1.12.1
et MMCV 1.7.1. Une vérification des conditions
attachées aux poids et un environnement isolé
resteraient nécessaires pour un essai local.
[Article FocalClick](https://openaccess.thecvf.com/content/CVPR2022/html/Chen_FocalClick_Towards_Practical_Interactive_Image_Segmentation_CVPR_2022_paper.html) · [Article SegRefiner](https://papers.nips.cc/paper/2023/hash/fc0cc55dca3d791c4a0bb2d8ddeefe4f-Abstract-Conference.html) · [Dépôt SegRefiner](https://github.com/MengyuWang826/SegRefiner).

### Audit du potentiel de sélection entre masques entiers — 26 novembre 2026

Les résultats de neuf campagnes sont rapprochés par
identifiant du sujet, type de geste et empreintes du
geste et du masque relu. Les comptes du tracé doivent
coïncider exactement. On choisit ensuite, après
comparaison à la référence, le meilleur masque
entier parmi 30 sorties mesurées sur le lot récent
et 25 sur le lot historique. Le geste d'origine
est également admissible. Ce calcul donne la
meilleure performance de sélection possible sur
ces sorties disponibles. Il ne produit pas un
sélecteur utilisable dans IPR.

| Lot de développement | Correction médiane du meilleur masque par geste | Correction sur la somme | Gestes à 85 % |
| --- | ---: | ---: | ---: |
| Récent, 16 gestes | +61,93 % | +55,32 % | 0 |
| Historique, 16 gestes | +28,36 % | +47,75 % | 0 |

Le meilleur masque entier laisse environ 473 000
omissions et 383 000 pixels de fond sur le lot récent.
Sur l'historique, il laisse 4,06 millions d'omissions
et 1,59 million de pixels de fond. Les deux gestes
du ciel d'IMG_8116 expliquent 2,29 millions de pixels
à corriger en plus pour atteindre 85 % sur ces deux
gestes. Dans le cas du pinceau, le choix idéal par
pixel parmi les dix propositions SAM atteint 96,55 %.
Sur le contour, ce plafond n'est que de 70,50 %.
Les plafonds par pixel mesurés pour les familles
antérieures ne couvrent pas l'union de toutes les
sorties listées ici.

La lecture des masques relus montre des défauts
distincts. Pour IMG_8109, le sujet est l'arbre et les
erreurs du geste sont surtout les interstices de
ciel peints entre les branches. Même le tri par pixel
parmi les dix sorties SAM plafonne à 18,31 % au
pinceau. Dans 6V1A9946, le muret bas vu en perspective
doit rester hors des personnes, du sol et de la tour.
Dans IMG_5364, le sujet est la personne, la corde
reste au fond. Ces exemples distinguent une erreur
de bord d'une erreur sur l'étendue ou le contenu du
sujet. Le contrôle du bras conserve sa référence
provisoire et reste séparé de cette comparaison.

Le lot indépendant reste réservé. L'audit permet
d'écarter le simple choix du meilleur masque entier
comme chemin suffisant vers 85 %. Il justifie de
travailler la couverture et la séparation du fond
au niveau des régions et des détails, sans modifier
le score ni les masques relus.
[Plan](../raw/b5-guided-complete-masks-audit-plan-v001-20261126T134544Z.json) · [Mesures et plafonds](../raw/b5-guided-complete-masks-audit-result-v001-20261126T134544Z.json).

### Premier banc local HR-SegRefiner — 26 novembre 2026

L'utilisateur a autorisé le téléchargement pour
un essai local. Le point de contrôle de 474 603 251
octets provient du lien des auteurs. Son SHA-256
est b20a7d64d881c994be288f75ad9da7e355ad53d444804aa226897c0750ba10be.
Le code source est épinglé au commit 53419a2d.
La licence du dépôt est Apache-2.0. Aucun texte
distinct applicable à la redistribution des poids
n'a été identifié. Le fichier est réservé au banc
local. Les photos et masques restent sur la machine.
[Dépôt amont](https://github.com/MengyuWang826/SegRefiner/tree/53419a2d38ea3da0b6e2be77e5b45e139195a0b3) · [Poids publiés par les auteurs](https://drive.google.com/file/d/143kerk4WOerGZMqR-cAETb7rOcoQ0CQ_/view?usp=sharing).

Le banc charge les tenseurs sans désérialisation
arbitraire et vérifie strictement les paramètres
du réseau. Deux tenseurs du calcul de perte de
texture sont exclus de l'inférence. Le réseau,
l'échantillonnage et la fusion de tuiles proviennent
du code épinglé. L'adaptateur fournit les interfaces
de registre et de suppression des boîtes redondantes
avec PyTorch et TorchVision. La taille des lots
internes est bornée à deux. Cette adaptation n'a
pas encore été comparée au bit près avec MMCV.
Le contrôle synthétique reproduit exactement le
masque à graine fixe et réduit 4 972 erreurs à 238.

| Photo et geste | Correction HR-SegRefiner | Meilleur masque entier précédent |
| --- | ---: | ---: |
| 6V1A9946, pinceau | +51,19 % | +42,42 % |
| 6V1A9946, contour | +28,33 % | +29,60 % |
| IMG_5364, pinceau | +14,43 % | +43,79 % |
| IMG_5364, contour | −40,33 % | +11,97 % |
| IMG_8116, pinceau | +13,86 % | +59,75 % |
| IMG_8116, contour | +12,59 % | +52,94 % |
| IMG_8109, pinceau | +14,50 % | 0,00 % |
| IMG_8109, contour | −2,98 % | +7,85 % |

HR-SegRefiner fournit la meilleure sortie entière
mesurée pour deux gestes. Sur le muret de 6V1A9946,
il récupère 65 053 pixels omis et retire 30 201
pixels de fond par rapport au pinceau. Sur les
branches d'IMG_8109, il retire 62 758 pixels de
fond et récupère 13 476 pixels du sujet. Pour le
bras de 6V1A9539, il récupère 9 148 pixels du bras
et ajoute 4 694 pixels de fond, soit 23,24 % de
correction sur la référence provisoire. Le témoin
précédent atteignait 77,41 %.

Le pic de mémoire allouée GPU mesuré est de 1,69 Gio.
L'inférence prend entre 3,6 s et 17,7 s par geste
photographique sur la RTX 3060. Le pilote couvre
uniquement quatre photos de développement et le bras.
Il démontre une complémentarité sur certains gestes.
Aucune de ses sorties n'atteint 85 % et le lot
indépendant n'a pas été ouvert. Les 28 tests passent.
[Plan et empreintes](../raw/b5-guided-hr-segrefiner-plan-v001-20261126T135142Z.json) · [Mesures par geste](../raw/b5-guided-hr-segrefiner-result-v001-20261126T135142Z.json).

### Diffusion locale HR-SegRefiner à partir de SAM — 26 novembre 2026

On conserve le masque initial de SAM Large obtenu
avec le geste affaibli. HR-SegRefiner exécute seulement
son dernier pas de diffusion sur des tuiles natives
de 256 pixels espacées de 160 pixels. Le vote est
pondéré pour réduire l'effet du bord des tuiles.
Les corrections sont ensuite limitées à une bande
de 12 ou 32 pixels de part et d'autre du masque.
Ce protocole local diffère du chemin officiel
complet. Le masque SAM reproduit le témoin déjà
mesuré. Les huit gestes photographiques sont ceux
du premier pilote HR-SegRefiner.

| Variante | Correction médiane des huit gestes | Régressions | Détails fins conservés en médiane | Correction du bras |
| --- | ---: | ---: | ---: | ---: |
| SAM Large affaibli seul | −4,69 % | 5/8 | 37,66 % | +56,28 % |
| Diffusion locale, bande de 12 pixels | +2,41 % | 3/8 | 36,13 % | +57,34 % |
| Diffusion locale, bande de 32 pixels | −1,05 % | 4/8 | 36,13 % | +57,34 % |

La bande de 12 pixels récupère 260 913 pixels du
sujet et ajoute 22 487 pixels de fond par rapport
au masque SAM de départ. Le pinceau sur le muret
de 6V1A9946 passe de −4,94 % à +16,87 %. Le contour
de cette photo s'améliore de −44,95 % à −17,65 %.
Le ciel d'IMG_8116 et les branches d'IMG_8109
gardent des omissions ou du fond loin de la bande
locale. Aucun geste n'atteint 85 %.

Sur la référence provisoire de 6V1A9539, la
diffusion retire 217 pixels de fond et perd
15 pixels de bras comparée au masque SAM de
départ. L'amélioration est faible et reste sous
les 77,41 % de la meilleure proposition entière.
La passe mobilise entre 3,2 et 15,2 secondes
par geste dans ce pilote. Le pic de mémoire
allouée GPU atteint 2,57 Gio en incluant SAM.

Le contrôle synthétique vérifie le tuilage,
l'absence de modification des zones fixes et la
largeur du masque éditable. Les 28 tests passent.
Le lot indépendant reste réservé. Cette passe
locale réduit certaines erreurs de bord mais
ne répond pas seule au défaut de couverture
diagnostiqué sur le lot historique.
[Plan et empreintes](../raw/b5-guided-hr-segrefiner-local-plan-v001-20261126T135518Z.json) · [Mesures par geste](../raw/b5-guided-hr-segrefiner-local-result-v001-20261126T135518Z.json).

### Découpe d'une silhouette à partir de la couleur du fond — 26 novembre 2026

L'essai estime la couleur du fond dans les photos où
le geste touche le cadre et couvre entre 4 % et 55 %
de l'image. Une surface polynomiale est ajustée dans
l'extérieur du geste. Un damier spatial réserve des
pixels pour vérifier la stabilité de cette surface.
La méthode utilise les deux canaux les plus lumineux
du fond et mesure leur atténuation dans le geste.
Elle teste le retrait des ouvertures claires seul,
puis ce retrait associé à la récupération de
silhouettes sombres au voisinage du geste.

Sur IMG_8109, le masque de référence sélectionne
les branches et exclut les interstices de ciel.
L'essai corrige 64,38 % des erreurs du pinceau
et 68,68 % de celles du contour. Selon le geste, il
retire entre 352 983 et 445 398 pixels de fond.
Il perd cependant 14 476 et 21 077 pixels de branche
par rapport aux gestes. La revue visuelle montre
les ouvertures retrouvées et des contours résiduels
autour de la ramure. Le masque relu de cette photo
a lui aussi été préparé à l'aide du contraste local
du canal rouge. Cette proximité de signal limite
la portée d'une évaluation sur cette seule photo.

Le premier filtre autorise aussi le muret de
6V1A9946 et dégrade fortement ses deux masques.
La variante rétrospective v002 exige une séparation
sujet-fond d'au moins deux fois la dispersion
mesurée des pixels de fond réservés. Elle garde
les deux résultats sur l'arbre et s'abstient sur
le muret. Sur les 32 gestes, les deux seuls cas
actifs de cette variante viennent d'IMG_8109.
La règle n'a pas été ajustée à nouveau après ce
choix. Le bras ne touche aucun bord du cadre et
ne déclenche pas cette méthode.
[Plan initial](../raw/b5-guided-exterior-silhouette-plan-v001-20261126T135854Z.json) · [Mesures initiales](../raw/b5-guided-exterior-silhouette-result-v001-20261126T135854Z.json) · [Plan avec marge relative](../raw/b5-guided-exterior-silhouette-plan-v002-20261126T140003Z.json) · [Mesures avec marge relative](../raw/b5-guided-exterior-silhouette-result-v002-20261126T140003Z.json).

### Vérification sur d'autres silhouettes et ciels relus — 26 novembre 2026

La variante v002 est reprise sans modifier ses
conditions. Elle est testée sur 16 gestes
supplémentaires portant sur six photos, avec
masques humains relus. Douze gestes sont simulés
à partir des références et quatre sont dessinés
par l'assistant. Les captures, séances et sources
sont distinctes des deux jeux de développement
précédents et le lot indépendant reste réservé.
Les masques relus servent à mesurer les pixels et
ne sont pas transmis au modèle de fond.

La règle s'abstient sur tous les gestes. Dix ne
passent pas les conditions géométriques. Les
six autres échouent au contrôle photométrique.
Le gain sur IMG_8109 reste donc un résultat de
cas particulier. Cette variante ne peut pas
être activée comme correction générale sur
les preuves disponibles. Les 28 tests passent.
[Plan](../raw/b5-guided-exterior-additional-plan-v001-20261126T182253Z.json) · [Mesures par geste](../raw/b5-guided-exterior-additional-result-v001-20261126T182253Z.json).

### Remontée en résolution guidée par la photo — 26 novembre 2026

On conserve la carte de score du masque Large
obtenu avec le geste affaibli. L'interpolation
bilinéaire fournit le témoin. Le nouveau filtre
ajuste localement la probabilité par une fonction
affine de la luminance ou des trois canaux RVB à
512 pixels au maximum. Les coefficients sont
interpolés puis appliqués aux couleurs à résolution
native. Une variante limite les modifications à
24 pixels du bord obtenu par interpolation.
[Fast Guided Filter, He et Sun](https://arxiv.org/abs/1505.00996).

| Variante | Correction médiane récente | Correction médiane historique | Détails fins récents | Correction du bras |
| --- | ---: | ---: | ---: | ---: |
| Interpolation bilinéaire | +38,52 % | +2,72 % | 21,74 % | +56,28 % |
| Filtre de luminance limité | +26,26 % | +1,74 % | 38,04 % | +61,64 % |
| Filtre RVB limité | +30,70 % | +3,17 % | 25,00 % | +59,94 % |

Le filtre RVB limité récupère 131 371 pixels
du sujet sur le lot récent par rapport au
témoin, en ajoutant 146 206 pixels de fond.
La correction sur la somme passe de +23,90 %
à +23,13 %. Sur le lot historique, le même
filtre ramène le surplus d'erreurs de 3,14 %
à 1,57 %. La médiane de détails fins conservés
recule de 12,45 % à 7,38 %. Aucun geste n'atteint
85 %.

Dans 6V1A9539, le filtre de luminance récupère
43 pixels du bras et retire 983 pixels de fond
de plus que l'interpolation. Il reste sous
77,41 %, le meilleur masque entier mesuré sur
la même référence provisoire. Les deux modalités
améliorent le bras, mais leurs résultats sur les
autres gestes écartent une application globale
sans contrôle supplémentaire. Le lot indépendant
reste réservé. Les 28 tests passent. Les
contrôles synthétiques vérifient la conservation
d'une probabilité constante, l'alignement et la
finitude des coefficients.
[Plan](../raw/b5-guided-fast-upsampling-plan-v001-20261126T182522Z.json) · [Mesures](../raw/b5-guided-fast-upsampling-result-v001-20261126T182522Z.json).

### Propositions générées depuis l'image avant le geste — 26 novembre 2026

SAM Large génère des propositions à partir d'une grille
de 12 × 12 points sur une image de 768 pixels de côté
maximum. Le geste sert ensuite à rechercher le masque
avec le meilleur recouvrement, ou à réunir des
propositions qui améliorent ce recouvrement. Les
propositions dont moins de 35 % sont à l'intérieur
du geste sont écartées. Un plafond calculé avec les
masques relus mesure la correction possible en
choisissant pixel par pixel parmi les propositions
éligibles et le geste.

| Variante | Correction médiane récente | Correction médiane historique | Gestes à 85 % récent / historique |
| --- | ---: | ---: | ---: |
| Meilleur recouvrement avec le geste | −14,03 % | −8,72 % | 0 / 0 |
| Union selon le recouvrement | −7,21 % | −8,72 % | 0 / 0 |
| Plafond sur les pixels éligibles | +88,52 % | +41,97 % | 9 / 0 |

L'union entraîne dix régressions sur le lot récent
et onze sur l'historique. La conservation médiane
des détails fins s'établit à 29,40 % et 8,55 %.
Le potentiel local est plus important que ne le
montre l'union, mais le recouvrement avec le geste
ne permet pas de choisir les bons pixels. Dans
IMG_8116, le plafond de 7,11 % au pinceau et de
3,02 % au contour montre que le générateur ne
propose pas l'étendue du ciel recherchée.

Sur le bras de 6V1A9539, le masque le mieux classé
se limite à une partie du sujet et perd 60 082
pixels du premier plan par rapport au geste. L'union
récupère 9 126 des 9 229 pixels omis et ajoute
2 455 pixels de fond. Elle corrige 34,81 % des
erreurs totales. Le plafond atteint 99,77 % sur
la référence provisoire, ce qui prouve que cette
fois les pixels manquants ou excédentaires sont
accessibles à une fusion. Le plafond utilise
la référence et ne représente aucun modèle.

L'essai dure 127 secondes. Les 28 tests passent.
Les contrôles synthétiques vérifient le recouvrement,
l'union de régions et le repli au geste. Le lot
indépendant reste réservé.
[Plan](../raw/b5-guided-image-proposals-plan-v001-20261126T182959Z.json) · [Mesures](../raw/b5-guided-image-proposals-result-v001-20261126T182959Z.json).

### Propositions automatiques comme indices locaux — 26 novembre 2026

Le masque Large affaibli reste le point de départ.
Chaque région automatique fournit une indication de
sujet si elle recouvre au moins 75 % du cœur commun
entre geste et masque. Elle fournit une indication
de fond si au moins 95 % de sa surface est extérieure
à leur union. Seules les indications qui dépassent
un seuil et dominent l'indication opposée peuvent
modifier la bande de 96 pixels du masque. Le cœur
commun est protégé contre les retraits. Le témoin
Large et tous les masques automatiques déjà mesurés
sont reproduits exactement.

| Variante | Médiane récente | Somme récente | Médiane historique | Somme historique |
| --- | ---: | ---: | ---: | ---: |
| Large affaibli seul | +38,52 % | +23,90 % | +2,72 % | −3,14 % |
| Indices d'ajout | +39,70 % | +34,98 % | +9,39 % | +1,11 % |
| Indices de retrait | +38,52 % | +23,90 % | +2,72 % | −3,14 % |
| Deux types d'indices | +39,70 % | +34,98 % | +9,39 % | +1,11 % |

Sur l'historique, les ajouts récupèrent 492 758
pixels du sujet pour 33 271 pixels de fond ajoutés.
La conservation médiane des détails fins passe de
12,45 % à 14,61 %. Le nombre de régressions tombe
de sept à quatre. Sur le lot récent, il passe de
cinq à trois. Les retraits modifient trop peu de
pixels pour apporter un gain. Aucun geste de
développement n'atteint 85 %.

Dans 6V1A9539, la règle propose trois régions de
sujet et dix-huit de fond. Les ajouts ne récupèrent
aucun des pixels de bras qui manquaient encore
dans le masque Large et ajoutent 4 019 pixels de
fond par rapport à ce masque. La correction
recule de 56,28 % à 35,31 %. La régression du
bras écarte ce réglage comme règle par défaut,
malgré le gain global sur le lot historique.

Les 28 tests passent. Des masques synthétiques
vérifient les indications contradictoires et le
maintien des pixels du cœur commun. Le lot
indépendant reste réservé.
[Plan](../raw/b5-guided-region-evidence-plan-v001-20261126T183345Z.json) · [Mesures par geste](../raw/b5-guided-region-evidence-result-v001-20261126T183345Z.json).

### Stabilité du masque sous miroir et rotation — 26 novembre 2026

La même photo et le même geste sont présentés à
SAM Large dans cinq orientations. Les scores
sont remis dans le repère natif avant comparaison.
On mesure la majorité, la moyenne des scores
bornés et une variante qui ne change la sortie
initiale que quand quatre prédictions sur cinq
s'accordent. Le témoin dans l'orientation
d'origine reproduit les comptes précédents.

| Variante | Médiane récente | Médiane historique | Détails fins récents | Correction du bras |
| --- | ---: | ---: | ---: | ---: |
| Orientation d'origine | +38,52 % | +2,72 % | 21,74 % | +56,28 % |
| Majorité | +33,25 % | −0,91 % | 29,35 % | +59,04 % |
| Moyenne des scores bornés | +35,77 % | −0,76 % | 30,43 % | +58,06 % |
| Quatre sorties concordantes | +37,76 % | +0,14 % | 26,09 % | +56,53 % |

Les transformations modifient le détail mais le
vote ne sait pas quelles différences sont des
corrections. Sur le lot historique, la majorité
ajoute deux régressions et conserve moins de
détails fins. Sur le lot récent, le demi-tour
seul conserve 52,93 % des détails en médiane
mais réduit la correction globale à 23,88 %.
Les prédictions restent donc sensibles à la
présentation de la photo. Aucun geste ne
franchit 85 % avec une règle automatique.

Sur le bras de 6V1A9539, le quart de tour droit
récupère 41 pixels de bras et retire 1 428 pixels
de fond de plus que l'orientation d'origine.
Il atteint 63,95 % sur la référence provisoire,
contre 77,41 % pour le meilleur masque entier
précédent. Le plafond par pixel des cinq
orientations n'est que de 74,78 % sur ce bras.

Les 33 fichiers de masques compactés ont été
vérifiés contre leurs empreintes et permettent
de réutiliser les sorties sans relancer SAM.
L'essai a pris 309 secondes. Le contrôle
synthétique vérifie les inverses de toutes les
transformations sur des images et masques
rectangulaires. Les 28 tests passent et le lot
indépendant reste réservé.
[Plan](../raw/b5-guided-orientation-consistency-plan-v001-20261126T183923Z.json) · [Mesures et empreintes des masques](../raw/b5-guided-orientation-consistency-result-v001-20261126T183923Z.json).

### Apprentissage à résolution native sur les masques SAM — 26 novembre 2026

Le correcteur reprend le U-Net de 500 234 paramètres
avec aperçu global et supervision des bords. Il reçoit
la photo et le masque Large affaibli à la résolution
originale. Les patchs de 128 pixels sont pris près du
bord, avec une bande éditable de 32 pixels. Les
captures, séances et empreintes disponibles sont
vérifiées contre les lots de développement et
la réserve. Après exclusion des masques SAM sans
frontière, l'entraînement utilise 71 gestes simulés
et 28 gestes dessinés. Il comprend 1 024 mises à
jour et le point de contrôle est archivé.

| Variante | Médiane récente | Détails fins récents | Médiane historique | Détails fins historiques |
| --- | ---: | ---: | ---: | ---: |
| Large affaibli seul | +38,52 % | 21,74 % | +2,72 % | 12,45 % |
| Correcteur natif | −11,78 % | 68,16 % | −6,12 % | 85,43 % |

Le correcteur ne réalise que des ajouts sur ce banc.
Sur le lot récent, il récupère 556 150 pixels du
sujet et introduit 1 098 385 pixels de fond. Les
régressions passent de cinq à neuf. Sur
l'historique, il récupère 822 791 pixels du sujet,
avec 538 111 pixels de fond supplémentaires. La
somme des erreurs s'améliore sur ce lot par rapport
à Large, mais la médiane recule et les régressions
passent de sept à onze. Aucun geste n'atteint 85 %.

Dans 6V1A9539, le réseau récupère les 100 derniers
pixels du bras omis par le masque de départ et
ajoute 3 190 pixels de fond par rapport à ce masque.
La correction passe de 56,28 % à 40,16 % sur la
référence provisoire. L'amélioration de la conservation
des détails est donc obtenue par extension large,
avec un débordement incompatible avec l'objectif.

L'apprentissage et les mesures ont duré 218 secondes
avec un pic CUDA de 1,42 Gio. Le contrôle synthétique
vérifie les patchs natifs, l'identité avant entraînement
et des gradients finis. Les 28 tests passent et
l'empreinte du point de contrôle a été vérifiée.
Le lot indépendant reste réservé.
[Plan](../raw/b5-guided-native-sam-refiner-plan-v001-20261126T184652Z.json) · [Mesures et apprentissage](../raw/b5-guided-native-sam-refiner-result-v001-20261126T184652Z.json).

### Fiabilité des ajouts du correcteur natif — 26 novembre 2026

Le point de contrôle du correcteur natif et les
masques Large archivés sont chargés par empreinte.
Les mêmes prédictions sont mesurées pour des
seuils de score sigmoïde de 0,50, 0,75 et 0,90.
Une variante n'accepte un ajout qu'avec l'accord
de la majorité des cinq orientations de SAM.
Les rangs de score sont mesurés sur les seuls
nouveaux pixels dont la référence est connue.

| Variante | Correction médiane récente | Correction médiane historique | Détails fins récents | Détails fins historiques |
| --- | ---: | ---: | ---: | ---: |
| Large affaibli seul | +38,52 % | +2,72 % | 21,74 % | 12,45 % |
| Ajouts au seuil de 0,50 | −11,78 % | −6,12 % | 68,16 % | 85,43 % |
| Ajouts au seuil de 0,75 | +11,17 % | −5,11 % | 51,67 % | 48,92 % |
| Ajouts au seuil de 0,90 | +28,75 % | +3,72 % | 37,68 % | 20,68 % |
| Ajouts confirmés par les orientations | +37,34 % | +3,24 % | 29,35 % | 12,81 % |

Sur le lot récent, parmi les ajouts dont le score
dépasse 0,90, seuls 45,67 % sont réellement du sujet.
Sur l'historique, leur précision est de 59,56 %,
contre 60,61 % dans l'intervalle juste inférieur.
Le score ne peut donc pas servir de probabilité
calibrée. Au seuil le plus strict, l'ajout est
encore défavorable au lot récent et n'améliore
que légèrement la somme du lot historique.

Sur le bras, le seuil de 0,90 ajoute 19 pixels
de sujet et aucun pixel connu de fond. Il modifie
aussi 5 320 pixels classés incertains dans la zone
complète de contrôle. L'accord entre orientations
ajoute 42 pixels de bras et 13 pixels de fond.
La correction monte respectivement de 56,28 % à
56,38 % et 56,43 % sur la référence provisoire.
Le seuil de 85 % reste hors d'atteinte pour les
32 gestes mesurés.

L'essai reproduit les résultats bruts du réseau
et vérifie les empreintes des masques archivés.
Les 28 tests passent. Les contrôles synthétiques
vérifient l'inclusion des seuils et la distinction
entre pixels de sujet, de fond et incertains.
Le lot indépendant reste réservé.
[Plan](../raw/b5-guided-native-score-calibration-plan-v001-20261126T185232Z.json) · [Mesures et intervalles de score](../raw/b5-guided-native-score-calibration-result-v001-20261126T185232Z.json).

### Équilibrage des quatre états de correction à résolution native — 26 novembre 2026

Le même U-Net, la même graine, les mêmes 99 gestes
et les mêmes 1 024 mises à jour sont conservés. La
seule modification concerne le calcul de la perte.
On moyenne séparément les pixels de fond ou de
sujet bien classés, les omissions et les
débordements. Chaque classe de pixels déjà corrects
pèse deux fois plus que chaque classe à corriger.
Les petites classes sont amorties sous 16 pixels
par lot. Les labels incertains restent ignorés.

| Sortie | Médiane récente | Somme récente | Médiane historique | Somme historique |
| --- | ---: | ---: | ---: | ---: |
| Large affaibli seul | +38,52 % | +23,90 % | +2,72 % | −3,14 % |
| Correcteur précédent | −11,78 % | −4,41 % | −6,12 % | −0,51 % |
| Correcteur avec perte équilibrée | −15,54 % | −1,84 % | −8,56 % | −2,93 % |
| Perte équilibrée, ajouts seuls | −4,22 % | +8,07 % | −1,89 % | −0,98 % |
| Perte équilibrée, retraits seuls | +23,87 % | +13,99 % | −7,65 % | −5,08 % |

L'équilibrage produit bien des retraits. Sur le
lot récent, les retraits seuls éliminent 81 329
pixels de fond, mais effacent 271 111 pixels du
sujet par rapport à Large. Sur le lot historique,
la conservation médiane des détails fins atteint
64,21 % avec les deux corrections, contre 85,43 %
avec le correcteur précédent et 12,45 % avec Large.
La nouvelle moyenne d'entraînement ne suffit pas
à contrôler le déplacement du contour.

Sur le bras de 6V1A9539, les retraits seuls retirent
1 968 pixels de fond et effacent 875 pixels du bras
par rapport à Large. La correction passe de 56,28 %
à 61,98 % sur la référence provisoire. Les deux
corrections ensemble reculent à 45,70 %. Aucun des
32 gestes n'atteint le seuil demandé et le
meilleur masque entier du bras reste à 77,41 %.

L'empreinte du point de contrôle et l'identité des
deux listes d'apprentissage ont été vérifiées.
Le contrôle synthétique vérifie le sens des
gradients, la pondération des quatre états et
l'absence de signal sur des pixels inconnus.
Les 28 tests passent. Le lot indépendant reste
réservé.
[Plan](../raw/b5-guided-native-balanced-loss-plan-v001-20261126T185642Z.json) · [Mesures](../raw/b5-guided-native-balanced-loss-result-v001-20261126T185642Z.json).

### Extension de la réserve annotée par l'assistant — 26 novembre 2026

Quatre nouvelles photos réservées sont préparées à
partir des images seules. Elles couvrent une paroi
dans la brume, un ciel au coucher de soleil, une
grimpeuse partiellement masquée par la roche et un
îlot avec estran. Les contours et les peintures de
départ sont figés avant la préparation des
références détaillées. L'inspection visuelle
affine le contour du vêtement à droite et précise
l'incertitude sur le bord supérieur de l'îlot.
Le brouillard et les occultations ambiguës portent
la valeur 128 et sont exclus du score.

Le manifeste combiné couvre **dix photos, huit
séances et vingt gestes**, dont les deux types
de geste pour chaque photo. Le chargeur a vérifié
les empreintes des sources, des gestes et des
masques de référence, leur orientation et leurs
dimensions. Les clés de capture, de séance et de
source ont été contrôlées contre les deux lots
de développement et les données d'apprentissage
inventoriées. Un test avec une capture délibérément
en commun est refusé.

Toutes les annotations de cette réserve ont été
dessinées et relues par l'assistant. Le manifeste
porte explicitement le statut sans vérification
humaine. Aucun moteur n'a produit de prédiction
sur ces dix photos. Elles restent hors des
décisions de sélection et d'entraînement. Ce
lot prépare une épreuve autonome complémentaire.
Il ne fournit pas encore la preuve de qualification
sur gestes humains relus. Le bras de 6V1A9539
conserve sa référence provisoire séparée.
[Preuve d'intégrité et empreintes](../raw/b5-guided-assistant-reserve-annotations-v002-20261126T190514Z.json).

## Contrôle du banc de qualification indépendant — 26 novembre 2026

Le banc exécute désormais le même candidat pour chaque geste et pour
le cas 6V1A9539. Il conserve séparément les pixels de fond ajoutés ou
retirés, les pixels du sujet récupérés ou perdus et les mesures de
bordure et de détails fins. La réduction globale est calculée sur la
somme des erreurs initiales et finales.

Un rejeu sur un exemple de développement et sur la zone du bras
retrouve exactement les nombres de pixels de fond et de sujet mesurés
précédemment. Sur le bras, le candidat corrige **55,66 %** des erreurs,
récupère **9 026 pixels** de premier plan et réduit le débordement net
de **1 642 pixels**. La référence du bras est provisoire. Aucun contour
de référence n'est mesurable aux tolérances du banc sur cette région.
Ces chiffres ne qualifient donc pas la précision de son bord.

La vérification préalable accepte les **20 gestes annotés par
l'assistant**. Le contrôle d'admission des annotations humaines
compte **0 couple admissible sur 20 photos** et refuse une exécution
sur un lot vide. Aucun candidat n'a été exécuté sur les photos
réservées au cours de ce contrôle.
[Preuve de rejeu et de vérification du banc](../raw/b5-guided-independent-harness-preflight-v001-20261126T191028Z.json).

### Erreurs résiduelles et bord incertain du bras — 26 novembre 2026

Le candidat Large suivi des tuiles Tiny laisse 1 169 497 pixels
erronés dans les 16 gestes récents et 11 072 280 dans les 16
historiques. Pour atteindre une réduction cumulée de 85 % sur
chaque lot de développement, il faudrait corriger encore 75,44 %
et 85,34 % de ces erreurs, respectivement, sans en créer. Dans le
lot récent, une correction parfaite d'un seul type d'erreur
serait insuffisante. Dans le lot historique, la récupération
des portions omises du sujet représente le principal levier.

Sur le bras, 8 295 des 8 498 erreurs résiduelles sont des
débordements. À omissions constantes, il faudrait éliminer au
moins 5 624 pixels de fond supplémentaires pour atteindre 85 %
sur cette référence provisoire. La récupération seule ne peut
plus produire un gain de cette ampleur.
[Erreurs par geste et budgets résiduels](../raw/b5-guided-residual-budget-v001-20261126T191313Z.json).

Un contrôle complémentaire vérifie les lignes et colonnes où le
fond et le sujet certains encadrent une bande d'incertitude.
On exige un passage unique entre les deux extrémités. Avec une
bande d'au plus 24 pixels, le tracé satisfait 181 des 747
passages mesurables et le candidat en satisfait 414. Sur les
30 passages où l'incertitude ne dépasse pas 12 pixels, ni le
tracé ni le candidat ne satisfont ce critère. Ces observations
locales ne désignent pas le pixel exact du bord, et des lignes
voisines comptent souvent le même segment de contour. Les
comptages de pixels certains restent identiques au rejeu
précédent. Les quatre contrôles synthétiques et les 28 tests
du banc passent. Le lot indépendant reste fermé.
[Preuve et mesures par axe](../raw/b5-guided-independent-harness-preflight-v002-20261126T191254Z.json).

### Localisation des débordements sur 6V1A9539 — 26 novembre 2026

Le rejeu retrouve les 8 295 pixels de débordement à l'identique.
Ils se répartissent en deux composantes connexes à huit voisins.
La jonction sombre en bas à gauche rassemble 5 443 pixels
(RVB médian 2, 1, 1 sur 255). La bande près du bord supérieur du
bras en rassemble 2 852 (89, 58, 25 sur 255). Aucune troisième
composante ne correspond à une prise distincte dans cette fenêtre.

Même en relevant la luminosité pour l'inspection, la séparation entre
vêtement sombre, ombre et mur est incertaine dans une partie de la
jonction basse. Écarter cette fenêtre dans un calcul exploratoire
fait passer le score de 55,66 % à 72,16 %. La référence de
qualification n'a pas été changée. Dans la fenêtre supérieure,
le débordement passe de 1 649 à 2 852 pixels. La récupération
du bas du bras masque donc une dégradation localisée du bord supérieur.
Cela justifie de mesurer cette frontière séparément des ombres dans
un prochain essai. Aucune photo indépendante n'a été ouverte
pour cette mesure.
[Composantes et coordonnées](../raw/b5-guided-arm-residual-components-v001-20261126T191539Z.json) ·
[Sensibilité au périmètre](../raw/b5-guided-arm-reference-sensitivity-v001-20261126T191621Z.json).

### Recalage local du bord par contraste — 26 novembre 2026

Sur le masque Large suivi des tuiles Tiny, on autorise seulement
un retrait vers l'intérieur du masque dans les 24 pixels qui
précèdent une frontière. Les contrastes comparent des moyennes de
six pixels de part et d'autre. Le déplacement doit dépasser le
contraste du bord initial de 25 % et rester cohérent sur quatre
lignes voisines. On compare la luminance seule à la luminance
complétée d'écarts entre canaux, avec une décision sur un axe ou
un accord sur les deux axes. Le calcul voit uniquement l'image et
le masque candidat. Les fenêtres d'analyse servent à la mesure.

Sur le bord supérieur, la luminance sur un axe retire 95 des
2 852 pixels de débordement et préserve le bras dans la fenêtre.
Sur le recadrage complet, elle perd aussi quatre pixels du bras.
Le score passe de 55,66 % à 56,14 % et le nombre de passages
corrects dans la bande d'incertitude de 24 pixels reste à 414.
L'ajout de chroma sur un axe retire davantage de fond (146 pixels),
mais efface 360 pixels supplémentaires du bras. Le score recule
à 54,54 %. Les variantes à deux axes sont moins actives.
Aucune variante ne corrige la jonction sombre.

L'essai sur un bord synthétique vérifie le déplacement exact à
neuf pixels. Un aplat reste intact et les 28 tests du banc passent.
Le résultat est propre à cette fenêtre de développement et ne
justifie pas une campagne sur le lot indépendant.
[Mesures par variante et par fenêtre](../raw/b5-guided-arm-edge-contraction-v001-20261126T191747Z.json).

### Gestes humains archivés et épreuve externe au pinceau — 26 novembre 2026

L'audit compare les empreintes et identifiants de capture de la
réserve aux annotations conservées dans sept dossiers locaux.
Il ne retrouve aucun couple admissible sur les 20 photos.
Six des sept gestes du prototype initial pointent vers des
sources déjà répertoriées en développement. Le septième est
également enregistré en développement et porte le statut
sans relecture indépendante. Les gestes des trois campagnes
d'entraînement ou de comparaison figurent déjà dans
l'inventaire du développement.

Les contours grossiers de Jain et Grauman sont une piste de
comparaison. Le formulaire public anonyme a répondu HTTP 500.
DIG décrit une étude utilisateur avec de vrais gestes et un
banc distribué avec des gestes synthétisés. Pour éprouver la
peinture humaine, DAVIS publie des traits dessinés sur des
images de séquence et des masques pixel par pixel.
[Audit local et sources](../raw/b5-guided-real-gesture-archive-audit-v001-20261126T192150Z.json) ·
[Jeu de Jain et Grauman](https://vision.cs.utexas.edu/projects/annotation_effort/) ·
[Article DIG](https://openaccess.thecvf.com/content/WACV2024/papers/Myers-Dean_Interactive_Segmentation_for_Diverse_Gesture_Types_Without_Context_WACV_2024_paper.pdf) ·
[Documentation DAVIS Interactive](https://interactive.davischallenge.org/challenge/).

Le banc local prélève huit images 480p du jeu officiel DAVIS et
les masques associés. Le premier fichier de gestes de chaque
séquence fournit 11 sélections humaines, rasterisées avec un
pinceau de sept pixels. Les poids et la recette Large suivie des
tuiles Tiny sont ceux du banc IPR. Le candidat corrige **32,11 %**
des erreurs cumulées. Deux sélections sur onze atteignent 85 %
(chameau et chien). Cinq régressent. Les traits clairsemés
éprouvent la capacité à retrouver un sujet avec très peu
d'indications. Le résultat dépend du diamètre fixé pour
rasteriser les traits et ne couvre ni le lasso ni les contours
en pleine définition. L'épreuve reste extérieure à la réserve IPR.
[Téléchargements officiels DAVIS](https://davischallenge.org/davis2017/code.html) ·
[Mesures par geste](../raw/b5-guided-davis-human-paint-v001-20261126T192437Z.json).

### Encodage du pinceau clairsemé par points — 26 novembre 2026

On prélève un point proche du centre du trait, puis jusqu'à trois
points éloignés les uns des autres sur ce même trait. SAM Large
reçoit ces coordonnées positives sur l'image entière. Le masque
est choisi par le score prédit par SAM. L'essai de développement
compare aussi un point seul et un filtre de couverture du trait
à 90 %. Les gestes, annotations et poids restent identiques.

| Épreuve DAVIS | Masque de pinceau fourni en entrée | Quatre points sur le trait | Gestes à 85 % avec quatre points |
| --- | ---: | ---: | ---: |
| Développement, 11 gestes | 32,11 % | 90,64 % | 6/11 |
| Confirmation, 18 gestes sur huit autres séquences | −10,77 % | 93,05 % | 17/18 |

La confirmation fige l'encodage à quatre points, sans le filtre
de couverture, avant l'inférence. Aucune des 18 sélections ne
régresse. Les omissions passent de 900 280 à 32 781 pixels et
les détails fins conservés de 18 à 5 387 sur 9 027. Le
débordement augmente de 330 à 23 745 pixels. Le cas le plus
faible de cette confirmation, color-run objet 2, atteint 59,66 %.
Le premier rejeu reproduit les scores publiés et corrige un
décompte du paragraphe précédent. Le masque initial présentait
six régressions sur 11.

Le résultat montre qu'un trait positif clairsemé fournit un
meilleur signal sous forme de points dans ces séquences.
Les références proviennent de DAVIS en 480p. Un trait mince
sur une grande région laisse beaucoup de pixels à retrouver,
ce qui augmente le dénominateur de la réduction d'erreur.
Le même résultat reste à vérifier sur les gestes au pinceau
d'IPR et sur les débordements à pleine définition. Les lassos,
la réserve IPR et le cas du bras sont hors de cette épreuve.
Les contrôles d'échantillonnage et les 28 tests du banc passent.
[Développement](../raw/b5-guided-davis-point-encoding-v001-20261126T192615Z.json) ·
[Confirmation sur huit autres séquences](../raw/b5-guided-davis-point-confirmation-v001-20261126T192728Z.json).

### Transfert des quatre points vers les gestes IPR — 26 novembre 2026

L'essai reprend les huit gestes au pinceau de chacun des deux lots
IPR de développement. Les quatre points sont prélevés sur les
coups de pinceau positifs et doivent rester dans le masque après
la gomme. Un second bras fournit jusqu'à deux points négatifs
issus des passages de gomme. Les images sont réduites à 1 024
pixels sur le grand côté pour l'entrée de SAM Large. Les masques
sont ensuite mesurés à la définition native. Le témoin est la
recette Large avec masque et tuiles Tiny déjà mesurée sur les
mêmes empreintes d'image, de geste et de référence.

| Réduction cumulée des erreurs | Récent, 8 gestes | Historique, 8 gestes |
| --- | ---: | ---: |
| Masque Large et tuiles Tiny | +46,70 % | +4,48 % |
| Quatre points positifs | −1 506,39 % | −1,09 % |
| Quatre points positifs et gomme | −208,66 % | −1,53 % |

Le résultat récent est dominé par des débordements massifs avec
les seuls points positifs, notamment sur IMG_6203. La gomme
ramène le débordement cumulé à 140 863 pixels, mais la variante
laisse encore plus de trois millions de pixels du sujet omis.
Aucun des 16 gestes ne dépasse 85 % avec ces variantes. Les
points ne constituent donc pas un remplacement général du
masque peint. Le succès sur DAVIS reste circonscrit à une
entrée très clairsemée, où quelques points doivent indiquer un
objet entier. Sur IPR, les contours déjà renseignés par la
peinture et l'intention de sélectionner une partie d'objet
peuvent être importants pour lever l'ambiguïté.

Le contrôle synthétique vérifie que les points prélevés
respectent le masque restant après la gomme. Les 28 tests du
banc passent. Ce transfert est un essai de développement
limité au pinceau et la réserve demeure fermée.
[Mesures par geste et détails fins](../raw/b5-guided-ipr-paint-point-transfer-v001-20261126T193001Z.json).

### Masque peint et points issus du geste — 26 novembre 2026

Le même SAM Large reçoit ensemble le masque rasterisé et
quatre points positifs tirés des gestes réels. On compare un
masque faiblement pondéré, avec ou sans les deux points de
gomme, et un masque de poids standard avec gomme. Le même
recadrage et les mêmes empreintes sont utilisés pour les 16
gestes au pinceau. Les témoins sont Large seul avec ses points
calculés depuis le masque, puis la variante avec tuiles Tiny.

| Réduction cumulée | Récent | Historique |
| --- | ---: | ---: |
| Large seul, masque faiblement pondéré | 28,19 % | 3,51 % |
| Large et tuiles Tiny | 46,70 % | 4,48 % |
| Masque faible et points du trait | 30,72 % | 11,66 % |
| Masque faible, points du trait et gomme | 31,68 % | 12,58 % |
| Masque standard, points du trait et gomme | 17,05 % | −4,11 % |

Les vrais points avec masque faible font reculer les omissions
historiques de 4 611 443 à 797 431 pixels face au témoin avec
tuiles, mais le débordement grimpe de 741 841 à 4 101 933.
Sur le lot récent, cette variante est moins précise que le
témoin. Aucun geste n'atteint 85 %. Cette sortie constitue
une proposition de récupération à examiner avec un contrôle
des ajouts. Elle ne convient pas comme masque directement
applicable. Les 28 tests du banc passent et l'audit de la
réserve compte toujours zéro couple humain admissible.
[Mesures par geste](../raw/b5-guided-ipr-paint-joint-point-mask-v001-20261126T193217Z.json).

### Distance des ajouts issus du masque peint et des points — 26 novembre 2026

On part du premier masque Large et on n'ajoute que les pixels
proposés par le masque faible avec points du trait et gomme.
Les ajouts sont autorisés à 32, 128, 512 ou 2 048 pixels du
pinceau en distance de Tchebychev. Les deux masques de départ
reproduisent les comptages antérieurs. Les ajouts sont
comptés séparément sur le sujet, le fond et les zones incertaines.

| Réduction cumulée | Récent, 8 gestes | Historique, 8 gestes |
| --- | ---: | ---: |
| Large seul | 28,19 % | 3,51 % |
| Ajouts à 32 px | 37,07 % | 8,95 % |
| Ajouts à 128 px | 37,35 % | 14,44 % |
| Ajouts à 512 px | 37,34 % | 19,76 % |
| Ajouts sans limite | 37,30 % | 12,59 % |
| Large et tuiles Tiny | 46,70 % | 4,48 % |

Le gain historique à 512 pixels est concentré dans IMG_8116,
une scène qui représente environ trois quarts des erreurs
initiales de ce groupe. Sa correction passe de 4,04 % à 26,35 %.
Sur les sept autres gestes, le même seuil passe de 1,93 % à
−0,01 %, contre 6,45 % avec les tuiles Tiny. Sur IMG_8116,
la tranche de 128 à 512 pixels récupère 1 793 118 pixels du
sujet et ajoute aussi 1 494 986 pixels de fond. La distance
seule ne sépare donc pas les ajouts utiles des débordements.

Même en choisissant rétrospectivement la meilleure variante
par image à l'aide des références, la réduction cumulée
ne dépasse pas 49,38 % sur le lot récent et 21,48 % sur
l'historique. Aucun geste n'atteint 85 %. Les 28 tests et
le contrôle des bandes synthétiques passent. Aucune image
de la réserve n'a servi à cette épreuve.
[Mesures et bandes par geste](../raw/b5-guided-joint-addition-distance-v001-20261126T193426Z.json).

### Le score brut de SAM ne sépare pas les ajouts utiles du fond — 27 novembre 2026

Les deux campagnes rejouent le masque Large seul et la proposition
Large issue du masque peint avec points du trait et gomme. On ajoute
au premier masque les pixels dont le score brut dépasse un seuil.
La première campagne couvre 0 à 8. La seconde détaille la plage
de 0 à 2 où se concentre presque toute la décision. Les références
servent uniquement à compter les pixels.

| Réduction cumulée | Récent, 8 gestes | Historique, 8 gestes |
| --- | ---: | ---: |
| Large seul | 28,19 % | 3,51 % |
| Ajouts avec score supérieur à 0 | 37,30 % | 12,59 % |
| Ajouts avec score supérieur à 0,125 | 35,38 % | 9,95 % |
| Ajouts avec score supérieur à 0,5 | 31,43 % | 3,61 % |
| Ajouts avec score supérieur à 2 | 28,38 % | 3,51 % |
| Large et tuiles Tiny | 46,70 % | 4,48 % |

Sur l'historique, relever le seuil à 0,125 retire 137 255 pixels
de fond au prix de 285 262 pixels du sujet. Le rang du score sur
les pixels certains ajoutés, estimé par bandes avec une demi-victoire
en cas d'égalité, donne une aire ROC de 0,60 sur le lot récent et
0,45 sur le lot historique. Hors IMG_8116, elle descend à 0,39 sur
le lot historique. Cette statistique cumulée pondère les grandes zones
par leur surface. Elle montre surtout que le même seuil ne se
transfère pas entre les lots. L'escalade de seuil n'est pas retenue.

Les comptages du masque initial sont reproduits et le contrôle
synthétique vérifie les valeurs aux bornes des intervalles et le
traitement des pixels incertains. Les 28 tests passent. Aucun geste
ne franchit 85 % et la réserve IPR n'a pas été ouverte.
[Seuils larges](../raw/b5-guided-joint-addition-confidence-v001-20261126T193616Z.json) ·
[Seuils fins](../raw/b5-guided-joint-addition-confidence-v002-20261126T193717Z.json).

### Atténuation du contexte éloigné du geste — 27 novembre 2026

SAM reçoit l'image entière et le même masque affaibli. Le
script conserve les 32 premiers pixels autour du geste à
l'échelle de son entrée de 1 024 pixels. Au-delà, il floute
progressivement le contexte ou l'assombrit jusqu'à 55 %.
Une troisième variante accepte un changement uniquement
si les deux versions modifiées sont d'accord. Cette
campagne compare sur CPU les trois sorties et le témoin
SAM Tiny sur l'image intacte. Les tentatives CUDA se
sont arrêtées à la barrière de 92 % de RAM et leurs
scores intermédiaires n'ont pas été utilisés.

| Réduction cumulée | Récent, 16 gestes | Historique, 16 gestes | Bras, référence provisoire |
| --- | ---: | ---: | ---: |
| Tiny intact | +20,12 % | −3,48 % | +36,19 % |
| Flou du contexte | +19,22 % | −4,89 % | +34,82 % |
| Assombrissement | +24,41 % | −2,38 % | +36,31 % |
| Accord des deux modifications | +22,12 % | −4,17 % | +36,46 % |

Sur le lot récent, l'assombrissement récupère 127 399
pixels du sujet mais ajoute 45 130 pixels de fond.
Il conserve 436 des 3 450 pixels fins contre 435 pour le
témoin. Sur les scènes historiques, le nombre de pixels
récupérés à plus de 24 pixels du geste recule de 117 247
à 111 843. Aucun geste ne franchit 85 %. Le meilleur
résultat du bras dans cette étude reste inférieur à la
recette Large et tuiles Tiny, qui atteignait 55,66 %.
Le contrôle synthétique du dégradé et les 28 tests du
banc passent. La réserve est restée fermée.
[Mesures par geste et diagnostic du bras](../raw/b5-guided-sam-context-attenuation-v001-20261127T104645Z.json).

### Découpe par graphe à partir des propositions SAM — 27 novembre 2026

La découpe répartit l'image sur une grille de 112 cellules au
maximum sur le grand côté. Elle combine les propositions SAM
archivées, le geste et la fréquence des couleurs dans les
zones où le sujet et le fond sont suffisamment distincts.
Une pénalité dépendant de la différence de couleur décourage
de couper entre deux cellules similaires. On reporte seulement
les changements de classe sur la grille à la définition native.
Le principe s'inspire des coupes de graphe de GrabCut. Les
termes d'apparence et les propositions utilisés ici diffèrent.
[Publication GrabCut](https://www.microsoft.com/en-us/research/publication/grabcut-interactive-foreground-extraction-using-iterated-graph-cuts/).

| Réduction cumulée des erreurs | Récent, 16 gestes | Historique, 16 gestes | Bras, référence provisoire |
| --- | ---: | ---: | ---: |
| SAM Large seul | +23,90 % | −3,14 % | +56,28 % |
| Coupe, régularisation 0,35 | +8,66 % | −0,71 % | +56,28 % |
| Coupe, régularisation 1,0 | +1,18 % | −1,64 % | +56,28 % |

La coupe s'applique sur 26 gestes sur 32. À 0,35 sur le
lot récent, elle récupère 116 264 pixels du sujet mais
ajoute 408 278 pixels de fond. Les détails fins conservés
passent de 386 à 419 sur 3 450. Sur le bras, les deux
variantes produisent des masques différents, avec les
mêmes comptes sur la partie certaine de la référence
(8 279 pixels ajoutés au fond et 100 pixels du bras omis).
Le modèle de couleur global ne suffit pas à départager les
grandes régions de même apparence. Aucun geste ne franchit
85 % et cette grille n'est pas retenue.

Les empreintes des masques SAM archivés et les comptages du
témoin ont été vérifiés. Sur un petit graphe synthétique,
les trois énergies minimales concordent avec une énumération
exhaustive et une image sans amorce s'abstient. Les 28 tests
du banc passent. La réserve reste fermée.
[Mesures natives par geste et diagnostic du bras](../raw/b5-guided-sam-region-cut-v001-20261127T105006Z.json).

### Écart entre gestes simulés et gestes humains — 27 novembre 2026

L'audit rejoue les entrées admissibles de l'apprentissage précédent
et les deux lots de développement. Il compare les masques natifs
par type de geste. Les pixels incertains n'entrent pas dans la
mesure. Les ajouts, omissions et omissions à plus de 24 pixels du
tracé sont rapportés à la surface certaine du sujet dans chaque
image, puis agrégés par médiane. Les 14 gestes humains
d'entraînement sont comptés séparément des 14 gestes de l'assistant.

| Provenance du pinceau | Gestes | IoU initial médian | Sujet omis | Sujet omis à plus de 24 px | Traits positifs médians |
| --- | ---: | ---: | ---: | ---: | ---: |
| Entraînement simulé | 38 | 24,5 % | 72,5 % | 61,1 % | 4 |
| Entraînement dessiné par l'assistant | 7 | 70,9 % | 15,7 % | 6,6 % | 4 |
| Entraînement humain | 7 | 88,0 % | 2,2 % | moins de 0,1 % | 10 |
| Développement humain historique | 8 | 82,2 % | 5,2 % | 1,0 % | 10,5 |
| Développement humain récent | 8 | 93,1 % | 1,1 % | 0,1 % | 13 |

Le contour fermé simulé omet aussi davantage de surface que le
contour humain utilisé à l'entraînement (10,3 % contre 2,1 %)
et déborde presque dix fois plus en surface relative médiane
(18,4 % contre 1,9 %). Les pinceaux simulés n'ont aucun passage
négatif, contre quatre des sept masques humains d'entraînement.
Ce simulateur expose surtout le modèle à la reconstruction
de grandes régions. Un essai comparatif doit lui fournir des
gestes couvrants et des erreurs de contour localisées, puis
mesurer l'apport de ces données à architecture et budget
d'entraînement constants. Les dossiers de développement ne
servent pas à ajuster les distributions d'apprentissage.

Le contrôle synthétique vérifie les ajouts et omissions
éloignés ainsi que l'exclusion des pixels incertains.
Les 28 tests passent. L'audit n'a produit aucune prédiction
dans la réserve.
[Quantiles, gestes et empreintes](../raw/b5-guided-gesture-distribution-v001-20261127T105232Z.json).

### Masques d'entraînement simulés plus couvrants — 27 novembre 2026

On conserve les 38 références des 76 gestes simulés précédents.
On perturbe le contour avec des variations spatiales corrélées.
Les cibles d'omission et de débordement sont appariées à partir
des sept gestes humains d'entraînement de chaque type. Les
pixels incertains ne servent jamais de fond certain. Les
masques binaires sont enregistrés et vérifiés à la définition
native. Les gestes réels restent issus de leurs données
d'origine.

| Médiane | Pinceau simulé précédent | Pinceau simulé dense | Pinceau humain d'entraînement |
| --- | ---: | ---: | ---: |
| IoU initial | 24,5 % | 88,0 % | 88,0 % |
| Sujet omis | 72,5 % | 2,2 % | 2,2 % |
| Ajout rapporté à la surface du sujet | 6,3 % | 2,1 % | 2,1 % |
| Sujet omis à plus de 24 px du geste | 61,1 % | 0,13 % | 0,03 % |

Le contour fermé simulé dense atteint 93,45 % d'IoU médiane.
Le volume d'erreur est étalonné par construction. La
géométrie des traits et l'ordre réel des coups de pinceau
ou de gomme ne sont pas reproduits. Le contrôle synthétique
vérifie la reproductibilité, les budgets en pixels et
l'exclusion de l'incertitude. Les 76 masques binaires et les
empreintes du plan d'entraînement ont été vérifiés.

Le plan comparatif reprend le même U-Net résiduel, le SAM
figé, les données humaines et assistant, la graine et
1 024 pas d'optimisation. L'évaluation reprend les deux lots
de développement et le bras de 6V1A9539. La réserve reste
fermée. Aucun résultat de qualité ne découle de la seule
conformité des nouvelles entrées.
[Mesures des masques simulés](../raw/b5-guided-dense-synthetic-v001-20261127T105434Z.json) ·
[Plan d'entraînement](../raw/b5-guided-dense-refiner-plan-v001-20261127T105559Z.json).

### Entraînement comparatif avec les masques simulés denses — 27 novembre 2026

Le U-Net de 500 234 paramètres est réentraîné en 1 024 pas.
Les deux campagnes partent du même inventaire de photos et
des 28 gestes libres. Le premier SAM produit 74 masques
simulés exploitables avec les nouveaux gestes, contre 71
auparavant. Les masques vides ou pleins n'entrent pas dans
l'apprentissage. Le nombre de masques exploitables et leur
contenu changent donc ensemble. Les 32 mesures de départ et
la référence provisoire du bras sont reproduites.

| Réduction cumulée | Récent, 16 gestes | Historique, 16 gestes | Bras |
| --- | ---: | ---: | ---: |
| SAM Large seul | +23,90 % | −3,14 % | +56,28 % |
| U-Net avec anciens gestes simulés | −4,41 % | −0,51 % | +40,16 % |
| U-Net avec gestes simulés denses | +36,32 % | +0,26 % | +49,94 % |
| Large et tuiles Tiny | +38,94 % | −2,31 % | +55,66 % |

Par rapport à SAM Large seul, la variante dense ramène les
régressions de cinq à deux sur le lot récent et de sept à
cinq sur l'historique. Elle conserve 445 pixels fins sur
3 450 dans le lot récent, contre 386 pour Large seul et
605 avec l'ancien entraînement. Le résultat dense et la
variante ajouts seuls coïncident dans les mesures. Les
retraits seuls reproduisent Large. Sur le bras, le modèle
ajoute 1 216 pixels de fond sans récupérer les 100 pixels
de sujet encore omis par Large. Le nouvel entraînement
améliore les résultats de développement du U-Net,
mais sa capacité à retirer du fond reste à travailler.

La campagne prend 218 s, avec un pic CUDA de 1,53 Go.
L'empreinte du point de contrôle correspond au résultat.
Les 28 tests passent, aucun geste n'atteint 85 % et
la réserve indépendante reste fermée.
[Résultat comparatif par geste](../raw/b5-guided-dense-refiner-result-v001-20261127T105559Z.json).

### Perte équilibrée sur les gestes denses — 27 novembre 2026

L'apprentissage reprend exactement les mêmes 74 masques simulés
exploitables, 28 gestes libres, 1 024 pas et paramètres du modèle
dense. La seule modification est la moyenne séparée des quatre
états sujet ou fond à préserver, ajouter ou retirer. Les états à
préserver pèsent deux fois plus. La comparaison vérifie les mêmes
comptages du masque de départ pour les 32 gestes et le bras.

| Réduction cumulée | Récent, 16 gestes | Historique, 16 gestes | Bras, référence provisoire |
| --- | ---: | ---: | ---: |
| Large seul | +23,90 % | −3,14 % | +56,28 % |
| Dense, perte standard | +36,32 % | +0,26 % | +49,94 % |
| Dense, perte équilibrée | +8,03 % | −2,04 % | +47,30 % |
| Perte équilibrée, ajouts seuls | +22,68 % | +0,13 % | +40,16 % |
| Perte équilibrée, retraits seuls | +9,25 % | −5,32 % | +63,41 % |

La nouvelle perte déclenche effectivement des retraits. Sur
le bras, les retraits seuls enlèvent 1 782 pixels de fond
mais omettent 415 pixels supplémentaires du sujet. Sur le
lot récent, ils retirent 168 781 pixels de fond et font perdre
449 482 pixels de sujet. Le gain local sur le bras ne se
transfère donc pas aux scènes complètes. La perte équilibrée
est écartée comme correcteur général.

L'identité des deux ensembles d'apprentissage et du nouveau
point de contrôle est vérifiée. Le test synthétique confirme
le sens du gradient des quatre états et l'exclusion des pixels
incertains. Les 28 tests passent. Aucun geste ne franchit 85 %
et la réserve reste fermée.
[Plan](../raw/b5-guided-dense-balanced-plan-v001-20261127T110053Z.json) ·
[Mesures par geste](../raw/b5-guided-dense-balanced-result-v001-20261127T110053Z.json).

### Échantillonnage séparé des omissions et débordements — 27 novembre 2026

Sur les mêmes 102 gestes exploitables, les quatre patchs natifs
comprennent deux patchs de frontière, un centré sur un débordement
et un sur une omission, quand ces classes existent près du bord.
Le prélèvement précédent choisissait les deux erreurs dans une
liste commune. Il est rejoué pour mesurer l'exposition des deux
classes sans changer l'état aléatoire transmis à l'entraînement.
La perte standard, la graine et les 1 024 pas sont conservés.

| Sur les 408 patchs avant tirage des mini-lots | Ancien | Séparé |
| --- | ---: | ---: |
| Patchs avec du fond à retirer | 237 | 258 |
| Pixels de fond à retirer | 266 527 | 275 301 |
| Pixels du sujet à ajouter | 473 289 | 420 957 |

Le nombre de patchs avec débordement monte de 8,9 %, mais
la quantité de pixels à retirer monte de 3,3 %. Le réseau
reste en pratique un modèle d'ajout. La correction cumulée
récente passe de 36,32 % à 36,07 %, et l'historique de
+0,26 % à −0,78 %. Le détail fin conservé passe de 445
à 395 pixels dans le lot récent. Sur le bras, le score
remonte de 49,94 % à 54,73 %, car le modèle ajoute 297
pixels de fond sur le masque Large, contre 1 216 auparavant.
Les omissions du bras restent à 100 et Large seul reste
devant à 56,28 %. Aucun geste n'atteint 85 %.

Les signatures des entraînements et du nouveau point de
contrôle sont vérifiées. Le test synthétique distingue
les deux classes d'erreur et ignore les pixels incertains.
Les 28 tests passent et le lot indépendant reste fermé.
[Plan](../raw/b5-guided-dense-directed-plan-v001-20261127T110616Z.json) ·
[Exposition des classes](../raw/b5-guided-dense-directed-exposure-v001-20261127T110616Z.json) ·
[Mesures par geste](../raw/b5-guided-dense-directed-result-v001-20261127T110616Z.json).

### Plafond d'une correction confinée au bord de SAM — 27 novembre 2026

Le U-Net actuel ne peut modifier que les pixels situés dans
une bande de 32 pixels autour du premier masque Large.
L'audit calcule ce qui arriverait si chaque erreur certaine
accessible dans cette bande était corrigée parfaitement.
Les erreurs hors bande restent comptées. Les masques SAM
archivés reproduisent les comptages précédents. Les rayons
supérieurs à 32 sont des scénarios de portée, sans exécution
du U-Net. La référence sert à calculer le plafond.

| Rayon natif | Plafond cumulé récent | Plafond cumulé historique | Plafond du bras |
| --- | ---: | ---: | ---: |
| 32 px | 89,25 % | 17,67 % | 99,55 % |
| 64 px | 93,14 % | 26,58 % | 100 % |
| 128 px | 96,45 % | 38,19 % | 100 % |
| 256 px | 99,98 % | 53,35 % | 100 % |
| 512 px | 100 % | 75,18 % | 100 % |

À 32 pixels, douze gestes récents et huit historiques
pourraient théoriquement franchir 85 %. Sur le lot historique,
le ciel d'IMG_8116 concentre 2 603 746 des 2 686 616 pixels
encore erronés à 512 pixels, en totalisant le tracé et le
pinceau. Agrandir la bande ne suffit donc pas à couvrir
les grandes omissions. Une proposition d'ensemble doit
d'abord retrouver ces régions. Sur le bras, la bande de
32 pixels donne déjà accès à presque toutes les erreurs
certaines, dont l'essentiel du fond excédentaire. Il reste
à faire choisir la bonne frontière au modèle sur cette
référence provisoire.

Le test synthétique vérifie la limite spatiale, une
composante omise isolée et l'exclusion des pixels inconnus.
Les 28 tests passent et le lot indépendant reste fermé.
[Plafonds et erreurs résiduelles par geste](../raw/b5-guided-native-band-ceiling-v001-20261127T111222Z.json).

### Reconstruction d'ensemble par surface lumineuse — 27 novembre 2026

Pour les grandes sélections qui atteignent le cadre, un premier
modèle ajusté au geste estime la luminance et la chroma attendues.
On l'étend avec des échantillons dans les quantiles lumineux 72
à 90 de cellules de l'image compatibles avec ce premier ajustement.
L'estimation peut ainsi s'étendre au-delà du voisinage du geste
tout en s'appuyant sur les couleurs observées dans la scène.
Quatre gestes sur 32 satisfont les conditions d'activation. Le
bras est hors du périmètre de cette proposition.

| Réduction des erreurs | Surface depuis le geste | Surface enrichie, ajouts seuls |
| --- | ---: | ---: |
| IMG_8116, pinceau | +54,66 % | +67,94 % |
| IMG_8116, contour | +41,83 % | +61,22 % |
| 6V1A9015-2, pinceau | −2 352,82 % | −2,78 % |
| 6V1A9015-2, contour | −4 183,87 % | −35,23 % |

Sur le ciel de nuit d'IMG_8116, la variante avec ajouts seuls
ramène les omissions à 1 174 041 pixels pour le pinceau et à
1 353 754 pour le contour. Elle ajoute du fond aux abords
des branches. Sur le ciel de 6V1A9015-2, qui comprend des
régions beaucoup plus sombres que les échantillons retenus,
une sélection fondée entièrement sur l'apparence retire
plus de quatre millions de pixels du ciel. Garder le geste
initial évite cet effacement mais laisse des débordements.
La proposition améliore le cas d'omission important tout en
laissant le choix automatique du traitement à résoudre.
Aucun geste ne franchit 85 %. La réserve reste fermée.

Le contrôle synthétique couvre une surface lumineuse uniforme
et l'abstention sur une petite région. Les 28 tests passent.
[Mesures par geste et paramètres ajustés](../raw/b5-guided-optical-surface-v001-20261127T111525Z.json).

### Contrôle spatial avant reconstruction d'ensemble — 27 novembre 2026

On divise la région peinte ou tracée en damier de huit cellules
par axe. Deux réajustements testent la compatibilité lumineuse
et chromatique sur une moitié des cellules à la fois, laissées
hors de l'ajustement. Le même modèle doit expliquer au moins
80 % des points testés, avec un dixième percentile des taux
par cellule d'au moins 60 %. Les tolérances photométriques
proviennent de la proposition précédente, calculée à partir
du geste entier. Aucune référence précise n'entre dans la décision.

| Photo | Compatibilité des points masqués | Dixième percentile des cellules | Décision |
| --- | ---: | ---: | --- |
| 6V1A9015-2, pinceau et contour | 70,03 à 70,67 % | 39,35 à 39,87 % | Pas de reconstruction |
| IMG_8116, pinceau et contour | 97,77 à 98,49 % | 92,48 à 97,23 % | Reconstruction autorisée |

Le rejeu des mesures sélectionne la surface lumineuse pour
les deux gestes d'IMG_8116 et le candidat Large et tuiles Tiny
pour les trente autres gestes. Sur le lot historique, la
réduction cumulée passe de −2,31 % à +49,53 %, et la médiane
de +3,50 % à +9,50 %. Le gain cumulé est concentré dans une
seule photo. Les erreurs récentes restent à leur niveau
précédent, soit 38,94 % de correction cumulée. Aucun geste
n'atteint 85 %. Le bras ne relève pas de ce traitement.
La règle n'a été éprouvée que sur deux photos éligibles, déjà
utilisées en développement. Elle reste à vérifier sur d'autres
scènes avant de qualifier cette combinaison. Les 28 tests
passent et le lot indépendant reste fermé.
[Compatibilité spatiale par cellule](../raw/b5-guided-optical-spatial-gate-v001-20261127T111724Z.json) ·
[Rejeu des mesures combinées](../raw/b5-guided-optical-dispatch-replay-v001-20261127T111752Z.json).

### Transfert du contrôle spatial à d'autres scènes — 27 novembre 2026

Le modèle et les seuils 80 % et 60 % sont figés. On teste
76 masques simulés denses, 14 gestes dessinés par l'assistant et
14 gestes humains issus des corpus d'entraînement antérieurs.
Ces sources sont distinctes des deux lots utilisés pour mettre
au point la règle. Elles servent ici à éprouver le filtre,
sans ouvrir la réserve de qualification.

Le filtre accepte cinq gestes, tous répartis sur deux photos.
Sur le ciel d'IMG_5949, il corrige **74,04 % des erreurs du
pinceau humain et 68,75 % du contour humain**. Il récupère
93 825 et 54 141 pixels du ciel, sans ajouter de fond certain.
Les deux simulations de la même photo progressent également.

Sur le contour simulé d'IMG_5870, le contrôle annonce une
compatibilité de **99,74 %** et accepte l'extension. Le
modèle récupère 231 095 pixels du sujet mais ajoute 626 202
pixels de fond, soit une régression de **43,09 %**. La revue
de la photo montre un horizon brumeux autour des montagnes.
L'accord photométrique dans le geste peut donc rester très
élevé quand les couleurs du sujet et du fond se prolongent
au-delà de la frontière cherchée. La règle doit encore
vérifier la séparation à proximité de cette frontière.
Aucun geste accepté ne franchit 85 % et les 28 tests passent.
[Mesures, refus et provenance](../raw/b5-guided-optical-gate-transfer-v001-20261127T112020Z.json).

### Limite d'horizon pour les ajouts photométriques — 27 novembre 2026

Le contrôle cherche un changement de couleur horizontal près
du bord du geste dans seize bandes verticales. Il exige au
moins douze bandes cohérentes et un geste qui couvre au moins
65 % du bord supérieur. La frontière calculée limite seulement
les pixels ajoutés par la reconstruction. Le pilote couvre les
sept gestes acceptés par les essais précédents sur trois photos.
Il a été conçu après l'observation du débordement d'IMG_5870.

Sur IMG_5870, quinze bandes concordent. Sans marge sous
l'horizon, le nombre de pixels de fond ajoutés passe de
626 202 à 10 643. Le modèle conserve 231 065 des 231 095 pixels
de ciel récupérés par la reconstruction. La correction nette
passe de −43,09 % à +24,04 % sur le contour simulé. Le geste
initial contient toujours un débordement certain de 685 666
pixels, hors de la portée de ce filtre. Donner une marge de
2 % de la hauteur sous la frontière ramène le gain à 15,98 %.

Le filtre s'abstient sur les quatre gestes d'IMG_5949 et les
deux d'IMG_8116, dont les masques conservent leurs gains.
Le contrôle synthétique localise une transition simple et
s'abstient en l'absence de contraste ou de couverture
supérieure. Les 28 tests passent. L'essai limite un défaut
identifié sur une seule scène et ne qualifie pas encore le
filtre sur de vrais gestes indépendants. La réserve reste
fermée.
[Mesures et bandes de détection](../raw/b5-guided-optical-horizon-cap-v001-20261127T112311Z.json).

### Retrait de fond sous l'horizon — 27 novembre 2026

La même détection d'horizon est évaluée sur les 136 gestes
des lots récents, historiques et d'entraînement. Cette fois,
le filtre peut retirer des pixels du geste initial. La
combinaison conserve les ajouts photométriques acceptés
seulement au-dessus de la frontière estimée.

Le filtre s'active sur six gestes de trois photos. Les deux
gestes simulés d'IMG_5870 progressent. Au contour, le
retrait seul corrige 37,98 % des erreurs, et la combinaison
avec la reconstruction corrige **62,02 %**. Elle abaisse
le nombre de pixels de fond sélectionnés de 685 666 à
348 056 et les omissions du sujet de 231 248 à 183.

Sur les quatre gestes humains activés, le retrait seul
dégrade les deux gestes de 6V1A9238-2 (−19,49 % et −7,85 %)
et les deux de 6V1A9015-2 (−4,45 % et −24,38 %).
L'existence d'une frontière horizontale ne suffit pas
pour conclure qu'elle borde le sujet choisi. Les
conditions photométriques précédentes auraient écarté ces
quatre retraits, mais aucune scène humaine n'a alors testé
leur combinaison avec une coupe de l'horizon. Le pilote
reste fondé sur une seule photo pour le gain combiné.

Le test synthétique vérifie que le retrait respecte la
géométrie et n'ajoute aucun pixel. Les 28 tests passent,
aucun geste ne franchit 85 % et la réserve reste fermée.
[Mesures par geste et motifs d'abstention](../raw/b5-guided-horizon-removal-transfer-v001-20261127T112503Z.json).

### Combinaisons des propositions sur le bras de 6V1A9539 — 27 novembre 2026

Les dix masques SAM Large sont recalculés et leurs comptages
reproduisent le témoin. On teste les 45 paires par union et
intersection. La référence sert à classer les 90 résultats
pour établir un diagnostic. Le classement n'est pas une
décision automatique de l'application.

Le meilleur masque seul corrige **77,41 %** des erreurs.
La meilleure intersection atteint **77,44 %**. Elle retire
six pixels de fond supplémentaires, laisse 954 pixels du
bras omis et ne change pas le nombre de passages corrects
dans les bandes d'incertitude (310 sur 747, contre 181
pour le tracé initial). Ce gain marginal ne justifie pas
de sélectionner automatiquement cette intersection.

Même en choisissant le bon masque séparément pour chaque
pixel avec la référence provisoire, les dix propositions
et le tracé laissent **2 874 pixels de fond**. C'est
exactement le nombre maximal d'erreurs admissible pour
85 % de correction sur les 19 166 erreurs initiales.
Il n'y a donc aucune marge dans ces propositions telles
quelles. Un signal de bord indépendant doit pouvoir
corriger des pixels sur lesquels toutes les propositions
se trompent.

Le test synthétique couvre les deux opérations et
l'exclusion de l'incertitude. Les 28 tests passent.
Aucune image indépendante n'a été ouverte.
[Les 90 combinaisons, les contours et le plafond](../raw/b5-guided-arm-pairwise-proposals-v001-20261127T112713Z.json).

### Comparaison locale des couleurs de part et d'autre du bras — 27 novembre 2026

Dans la fenêtre du bras, on estime la luminance logarithmique
et les écarts entre canaux à l'intérieur et à l'extérieur
du masque SAM. Les échantillons sont pris à plus de dix
pixels du bord. On compare leurs médianes et leur dispersion
dans des voisinages locaux. Le calcul ne modifie que la
bande de 32 pixels où ces deux groupes sont assez distincts.
La référence provisoire ne sert pas au calcul de couleur.
Cette étude utilise un recadrage connu et deux masques SAM,
dont le meilleur masque précédemment identifié avec la référence.

| Correction mesurée | Masque SAM standard | Meilleur masque seul |
| --- | ---: | ---: |
| Masque initial SAM | 55,83 % | 77,41 % |
| Retraits fondés sur la couleur | 57,32 % | 77,22 % |
| Ajouts fondés sur la couleur | 46,74 % | 76,15 % |
| Ajouts et retraits | 48,23 % | 75,96 % |

Les retraits du masque standard éliminent 536 pixels de fond
et perdent 252 pixels du bras. Le nombre de passages corrects
dans les bandes d'incertitude recule de 298 à 278. Sur le
meilleur masque, le filtre enlève 209 pixels de fond et 246
du bras. Le léger gain de surface du masque standard ne
correspond donc pas à un meilleur contour. Cette comparaison
de couleurs ne fournit pas la marge recherchée.

Le contrôle synthétique vérifie la correction d'un bord
chromatique simple et l'abstention sur une image uniforme.
Les 28 tests passent. Le banc indépendant reste fermé.
[Mesures et passages de contour](../raw/b5-guided-arm-local-color-v001-20261127T112903Z.json).

### Suivi continu du contour du bras — 27 novembre 2026

Le script suit les transitions du masque SAM d'une ligne
à la suivante. Il cherche un déplacement d'au plus 32
pixels, favorise les contrastes RVB et pénalise les
variations brusques du déplacement. Le calcul parcourt
séparément les deux axes. Les épreuves portent sur le
recadrage du bras et les deux mêmes masques SAM qu'à
l'étape précédente.

Sur le meilleur masque SAM, la correction par parcours
vertical retrouve 633 pixels du bras mais ajoute 956
pixels de fond. Les passages corrects dans les bandes
d'incertitude passent de 310 à 420. Le score de surface
recule de 77,41 % à 75,73 %. Le parcours horizontal
obtient 422 passages corrects, avec davantage de
débordement. Ces mesures montrent que le bord peut
mieux s'aligner à certains endroits tout en s'étendant
à tort ailleurs.

En autorisant uniquement les retraits soutenus par les
deux axes, le score passe à **77,72 %**. Le modèle
retire 59 pixels de fond, garde les 954 omissions et
conserve les 310 passages corrects. Ce meilleur résultat
sur la référence provisoire reste sous 85 % et ne valide
pas la méthode sur une scène entière.

Les contrôles synthétiques comparent le chemin avec une
énumération exhaustive des petits cas, vérifient la
position d'un bord contrasté et l'abstention sur un aplat.
Les 28 tests passent. Le lot indépendant reste fermé.
[Mesures des trajets et passages](../raw/b5-guided-arm-contour-path-v001-20261127T113035Z.json).

### Vue voisine du bras et du fond sombre — 27 novembre 2026

La photo 6V1A9540 montre le même mur deux secondes après
6V1A9539. Le grimpeur s'est déplacé et découvre le mur
dans la majeure partie de la jonction sombre. On aligne
les aperçus JPEG natifs des deux RAW sur onze repères
fixes de la paroi. L'erreur médiane sur ces repères est
de 0,33 pixel à 800 pixels de haut, soit environ 2,85
pixels natifs. La plus grande erreur mesurée sur ces
repères vaut 0,77 pixel à cette échelle. Ces erreurs
décrivent les points de recalage, pas un contrôle
indépendant de la paroi sous le bras.

Dans la jonction sombre, la première vue descend autour
de 2 à 6 niveaux sur 255 dans les fenêtres les plus
corrélées, contre 66 à 68 dans la vue suivante.
Le meilleur score de corrélation de gradient locale
n'atteint que 0,22 après recherche d'un petit décalage.
Le déplacement dégage le mur, mais cette mesure ne
distingue pas assez sûrement le vêtement d'une ombre
portée dans la première vue. Cette autre prise apporte
du contexte pour la relecture, sans pouvoir certifier
une nouvelle référence pixel par pixel. Le masque
provisoire du bras et les scores précédents sont conservés.
La réserve indépendante n'a pas été ouverte.
[Alignement local et empreintes](../raw/b5-guided-arm-adjacent-reference-v001-20261127T113338Z.json).
Planche locale `build-patch_detection/arm-9539-neighbour/registered-arm.jpg`.

### Vérification de la jonction sombre en RAW linéaire — 27 novembre 2026

Le serveur de rendu IPR extrait les régions de 6V1A9539
et 6V1A9540 en Rec.2020 linéaire flottant, sans corrections
optiques. Le recalage d'aperçu sert de point de départ.
La planche utilise le même relèvement logarithmique
sur les deux images. On distingue mieux le bord de la
manche et du bras. La texture de la zone sombre reste
très faible par rapport au bruit.

La corrélation locale du signal passe-haut sur seize
fenêtres sombres a une médiane de 0,24, avec un maximum
de 0,30 après recherche de petits décalages. Trois
fenêtres de paroi prises comme témoins n'atteignent
qu'une médiane de 0,26. Ce contrôle ne caractérise
donc pas suffisamment le recalage local ni la
conservation de la texture pour étiqueter ces pixels.
La nouvelle vue aide à lire visuellement la manche
et le bras, mais la jonction entre ombre et vêtement
reste impropre à une mesure certaine.

La référence provisoire ne change pas. Le diagnostic
n'évalue aucun nouveau candidat et n'ouvre pas la
réserve. Les deux extractions sont finies et les
processus de rendu de cette comparaison sont fermés.
[Mesures et empreintes des extraits](../raw/b5-guided-arm-raw-shadow-reference-v001-20261127T113744Z.json).
Planche locale `build-patch_detection/arm-9539-neighbour/raw-shadows-registered.jpg`.

### SAM sur une vue d'ombres produite depuis le RAW — 27 novembre 2026

On remplace localement la zone du bras par une vue calculée
depuis le développement Rec.2020 linéaire de 6V1A9539. La
compression logarithmique conserve les rapports RVB en
linéaire avant l'encodage sRGB. Un fondu de 96 pixels
raccorde la vue au reste de la photo. L'entrée SAM conserve
le même cadrage général, la même orientation et le même
tracé. Les dix propositions du neutre reproduisent les
mesures antérieures.

| Proposition | Neutre | Relèvement k=8 | Relèvement k=64 |
| --- | ---: | ---: | ---: |
| Masque SAM standard | 55,83 % | 72,12 % | 85,32 % |
| Premier masque affaibli | 77,41 % | 89,48 % | 88,92 % |
| Premier masque guidé par le sujet seul | 72,50 % | 89,07 % | 90,01 % |

Avec le masque standard et k=64, les pixels de fond passent
de 8 195 à 2 293, tandis que les omissions du bras montent de
270 à 521. Le seuil de 85 % est franchi sur le recadrage
provisoire. Le meilleur résultat exploratoire atteint
90,01 %, mais sa vue et sa proposition sont identifiées à
l'aide de cette même référence. Les retraits communs au
neutre et à la vue k=64 du masque standard satisfont 263
passages sur 747 dans la bande incertaine, contre 298 pour
le masque standard neutre. Le score de surface et la
précision locale du bord n'évoluent donc pas dans le même
sens.

Les deux forces de relèvement, la courbe et le fondu ont
été vérifiés. Les 28 tests du banc passent. Le geste et la
fenêtre ont servi à développer cette piste. Le résultat
n'est ni un choix de paramètre validé ni une mesure sur
l'ensemble indépendant, qui reste fermé.
[Mesures des dix propositions et de l'accord](../raw/b5-guided-sam-arm-raw-lift-v001-20261127T114024Z.json).

## 28 novembre 2026 — Candidat de détourage figé pour la bêta

L'utilisateur valide l'état actuel pour la bêta et reporte l'amélioration des
contours à la stable. Le candidat est SAM 2.1 Tiny adapté pendant 8 192 pas
avec la graine 2718. La graine est choisie d'après les résultats de
développement au clic (IoU médiane 0,9246 et F de contour médian 0,5957),
avant toute évaluation sur la réserve. La vue d'ombres relève du moteur
préparé par Claude. Elle ne fait pas partie de cette mesure d'export.

Les graphes ONNX opset 17 sont exportés avec le contrat `ObjectSegmenter`
du commit `028e97a`. ONNX Runtime CPU et PyTorch concordent sur un clic, un
guide de peinture et un guide de contour synthétiques. L'écart absolu maximal
vaut 0,0000178 sur les caractéristiques de l'encodeur et 0,000292 sur les
logits des masques. Les deux guides denses affectent effectivement la sortie.
Le manifeste local donne l'identifiant et les empreintes SHA-256 des graphes.
Les graphes restent dans le dossier de build.
[Mesure de parité ONNX](../raw/b5-beta-adapted-sam-onnx-v001-20261128T094133Z.json).

L'audit de la réserve compte 0 paire admissible sur 20 photos en attente de
référence humaine. La cible de 85 % de correction des erreurs du geste reste
à évaluer sur la stable. Le prochain contrôle de qualité utilisera des
références humaines figées et mesurera les omissions récupérées, les
débordements et les détails fins sur les mêmes gestes. Le recadrage de
6V1A9539 reste un diagnostic de développement.

## 28 novembre 2026 — Vue d'ombres relevée : pas de gain général

Le 27 novembre, sur le bras de 6V1A9539, SAM lisait mieux une vue relevée
depuis le RAW (`log1p(kY) / (Y log1p(k))` sur le RVB linéaire, k = 8 ou 64
choisis à la main, fenêtre locale) : 56 % puis 85 à 90 % de correction sur la
référence provisoire. Avant de rendre ce relèvement automatique dans l'éditeur,
Claude l'a mesuré sur les 32 gestes de développement du banc (16 récents,
16 historiques), sans ouvrir la réserve.

Les RAW de ces scènes ne sont pas sur le poste (seuls 6V1A9539 et 6V1A9946 y
sont) : le relèvement porte sur le JPEG décodé en linéaire, sur toute la zone
montrée à SAM. L'essai mesure donc l'effet tonal, pas la précision supplémentaire
des ombres du RAW. Cinq vues sont comparées : neutre, k = 8, k = 64, et deux
règles automatiques qui choisissent le plus petit k amenant le 25ᵉ centile de la
luminance de la zone à 0,10 (ou le 10ᵉ à 0,05), sans relèvement si c'est déjà le
cas. Chaque vue reçoit l'invite du geste (masque et points, ou masque affaibli)
de SAM 2.1 tiny et Large officiels, avec le post-traitement du banc.

| Modèle et invite | Neutre (cumul / médiane) | Meilleure règle | Mieux / moins bien que le neutre |
| --- | ---: | --- | ---: |
| Tiny, masque et points | −2,1 % / 13,7 % | 10ᵉ centile : 1,2 % / 12,5 % | 13 / 17 |
| Tiny, masque affaibli | 1,4 % / 5,1 % | 10ᵉ centile : 5,1 % / 1,1 % | 14 / 16 |
| Large, masque et points | −3,6 % / 17,4 % | 10ᵉ centile : 1,7 % / 19,2 % | 15 / 15 |
| Large, masque affaibli | −45,1 % / −11,0 % | 10ᵉ centile : −58,9 % / −5,7 % | 13 / 17 |

Aucune vue ne l'emporte de façon régulière : selon la vue, entre 10 et 16
gestes progressent et entre 13 et 21 reculent, et les écarts cumulés restent de
quelques points. Sur les 20 gestes dont la zone est sombre (k automatique ≥ 20),
le gain médian du 10ᵉ centile reste entre −1,4 et +0,4 point. Le gain du bras
venait d'une fenêtre locale sur une jonction très sombre, et de la précision du
RAW, non d'un relèvement global de la zone.

**Décision pour la bêta** : pas de relèvement automatique dans l'éditeur. La
piste reste ouverte pour la stable sous une forme locale (zone sombre près du
bord proposé) et avec les RAW des scènes, à mesurer avec le modèle adapté sur
des références humaines.
[Mesures par geste, vue et modèle](../raw/b5-gesture-shadow-view-v001-20261128T095052Z.json) ·
script `tests/detection/study_gesture_shadow_view.py` (banc de Codex importé en lecture seule).

## 28 novembre 2026 — Invite et réponse retenues pour « Affiner » avec le modèle

Le bouton **Affiner** du panneau Masques passe désormais par le modèle de
détection lorsque la préférence l'autorise et que le modèle se charge :
`MaskRefinement::propose` construit l'invite du geste (`GesturePrompt`), analyse
la zone et enregistre la réponse comme correction raster de Codex ; sans modèle,
ou s'il échoue, l'affinage de bord `GuideRefinement` reste utilisé. L'aperçu
indique « Aperçu de l'affinage par le modèle de détection ».

Pour choisir l'invite et la réponse, les modèles ONNX exportés (le modèle bêta
`sam21-tiny-ipr-2718-step8192` et SAM 2.1 tiny officiel) ont été exécutés avec
ONNX Runtime CPU sur les 32 gestes de développement (réserve fermée), avec les
deux invites du banc et quatre règles de réponse : masque unique, masque unique
sauf instabilité, première alternative (règle du banc pour le masque affaibli),
alternative de meilleur IoU prédit. Le score est la part des erreurs du geste
corrigée, pixels incertains exclus.

| Modèle, invite, réponse | Cumul | Médiane | Régressions | Gestes ≥ 50 % |
| --- | ---: | ---: | ---: | ---: |
| Bêta, masque et points, unique | 1,3 % | 12,6 % | 9 | 5 |
| Bêta, masque et points, meilleure alternative | 2,1 % | 13,0 % | 8 | 4 |
| Bêta, masque affaibli, unique | 2,2 % | 6,2 % | 11 | 4 |
| Bêta, masque affaibli, première alternative | −53,2 % | −15,8 % | 20 | 2 |
| Officiel, masque et points, meilleure alternative | 3,4 % | 16,0 % | 5 | 8 |
| Officiel, masque affaibli, meilleure alternative | 4,2 % | 18,2 % | 5 | 9 |

Le gain de SAM guidé par le geste reste modeste sur ces gestes : quelques
points en cumul, 13 à 18 % en médiane pour les meilleures règles, contre 0,68 %
pour le témoin de recalage de bord à 12 pixels (25 novembre). La règle du banc
pour le masque affaibli est la plus mauvaise. Le modèle bêta, adapté au clic,
ne dépasse pas SAM 2.1 tiny officiel pour le geste.

**Retenu pour la bêta**, avec le modèle validé : invite « masque et points »
et alternative de meilleur IoU prédit (le moins de régressions pour ce modèle).
Décision de l'utilisateur du 28 novembre : le modèle bêta de Codex reste le seul livré,
y compris pour le geste ; sa précision suffit pour la bêta.
[Mesures par geste, invite et réponse](../raw/b5-gesture-prompt-choice-v001-20261128T100223Z.json) ·
script `tests/detection/study_gesture_prompt_choice.py`.

## 28 novembre 2026 — B6 : choisir un objet d'un clic et le retoucher

Le choix d'un objet au clic est raccordé dans les onglets Masques et Retouche
(branche `patch_detection_engine`, commits `d586890` et `6310a16`). Le modèle
bêta analyse une fois le canevas de la sélection, tel que la photo apparaît
avant toute retouche, réduit à 2 048 pixels au plus sur son grand côté. Chaque
série de clics donne ensuite les pixels de l'objet sur ce canevas : un clic
gauche garde une région, un clic droit ou Alt+clic l'exclut. La proposition
s'affiche comme zone, et rien ne change avant « Valider ».

- **Masques :** « Objet (IA) » crée un masque dont la zone est l'objet, ou
  ajoute, soustrait ou intersecte un objet dans la zone du masque en main.
- **Retouche :** « À partir d'un objet (IA) » crée un effacement, une
  correction ou un tampon dont la zone est l'objet, élargi d'une marge
  réglable (0,3 % du grand côté par défaut, distance euclidienne exacte et
  fondu d'un pixel). Des coups de pinceau peuvent compléter la zone.
- **Recette :** l'objet est rangé dans `.ipr-data`, comme les masques
  d'objet, et la recette n'en garde que l'empreinte et la marge (format 17).
  Les formats 1 à 16 restent lus ; un objet perdu est signalé, et sa
  retouche ignorée.

| Contrôle | Résultat |
| --- | --- |
| Clic au centre d'un rectangle clair de synthèse (320 × 240) | IoU 0,996 |
| Effacement d'un objet choisi au clic, dans l'éditeur | objet retiré, rien ailleurs ; retrouvé à la réouverture |
| Tests C++ et Python de la branche | 90 et 511 réussis (29 ignorés) |

Ces contrôles valident le raccordement, pas la qualité du choix sur de vraies
photos. La qualification du clic sur le corpus (IoU selon le nombre de clics,
choix de la sortie, seuil d'abstention) et la grille des cas de retouche
reviennent à Codex, selon le partage du 28 novembre.

## 28 novembre 2026 — Sélection au clic du modèle bêta pour B6

Le modèle `sam21-tiny-ipr-2718-step8192` est vérifié contre les empreintes du
manifeste livré. Le banc réutilise 25 objets sur 12 photos de la validation
de développement, avec références préparées par IA puis relues. L'IoU
exclut les zones incertaines et se mesure sur des images dont le grand
côté est limité à 1 024 pixels. Aucun geste de la réserve indépendante
n'est utilisé.

| Clics | Population | IoU médiane du moteur | IoU médiane avec le meilleur des quatre masques d'après la référence | Choix du moteur incompatible avec au moins un clic |
| --- | --- | ---: | ---: | ---: |
| 1 enregistré | 25 objets, 12 photos | 0,902 | 0,924 | 0 / 25 |
| 2 enregistrés | 2 objets, 1 photo | 0,971 | 0,974 | 0 / 2 |
| 3 enregistrés | 1 objet, 1 photo | 0,948 | 0,960 | 0 / 1 |
| 2, dont une correction simulée | 25 objets, 12 photos | 0,881 | 0,906 | 10 / 25 |
| 3, dont deux corrections simulées | 25 objets, 12 photos | 0,904 | 0,919 | 17 / 25 |

Les corrections simulées cliquent à l'intérieur d'une omission ou d'un
débordement connu d'après la vérité terrain. Elles révèlent que le choix
actuel de la sortie unique stable peut ignorer une correction. Après un
clic, quatre masques ont une IoU inférieure à 0,50. Un plancher de score
de 0,90 écarte deux cas, mais conserve deux de ces erreurs. À 0,95, ces deux
erreurs restent présentes. Ces scores ne justifient pas un seuil dur.

Pour B6, conserver le choix du moteur s'il est non vide et respecte les
clics positifs et négatifs. Sinon, proposer le masque admissible de score
maximal parmi les quatre. Avec deux clics simulés, au moins un masque
respecte tous les clics dans 21 cas sur 25. Avec trois, c'est 16 sur 25.
Lorsque tous les masques sont vides ou incompatibles, s'abstenir et inviter
à corriger le clic ou à peindre la zone. Toujours montrer le masque avant
de confirmer la Retouche. Ces règles restent à vérifier dans l'IHM B6.

Quatre cas synthétiques générés par PyTorch donnent le même masque final
et le même index dans `objectSegmenterModelCaseTests`, sur CPU et DirectML.
L'IoU est égale à 1 pour les huit comparaisons. La fixture fournit les
coordonnées normalisées et dans la vue 1 024, les scores, les logits et
les masques attendus. La grille de retouche comporte cinq cibles
synthétiques, à compléter dans l'IHM avec le manuel et l'export.
[Preuve B6](../raw/b6-beta-click-v002-20261128T122944Z.json) ·
[Grille B3/B6](analyse-retouche.md)

### 29 novembre — Politique de clic et parité sur le candidat livré

Le moteur de `v0.9.153-beta` (`5befd7b`) privilégie le meilleur score des
sorties 1 à 3 au premier clic. Après plusieurs clics, il retient d'abord la
sortie 0 si sa stabilité atteint 0,98, avec une bande de logits de ±0,05.
Ces paramètres classent les propositions. La stabilité élevée d'une sortie
peut coexister avec un clic négatif couvert par le masque.

La règle proposée pour B6 juge l'admissibilité sur le masque final, dont un
pixel appartient à l'objet si son logit interpolé dépasse 0. Le choix du
moteur est conservé si le masque est non vide et satisfait tous les clics.
Sinon, rechercher le meilleur score parmi les quatre sorties admissibles.
S'abstenir si cet ensemble est vide. Sur ce lot, le score d'IoU prédit ne
justifie aucun plancher supplémentaire. La confirmation utilisateur reste
requise même avec un masque admissible. Le filtrage reste à intégrer au moteur.

Le test `objectSegmenterModelCase` est visible dans CTest depuis la racine du
projet quand les deux graphes ONNX et `IPR_SEGMENTATION_REFERENCE_CASE` sont
configurés. Les quatre cas de référence avec le modèle bêta correspondent à
PyTorch en CPU et DirectML. Le test vérifie l'index de sortie, l'IoU avant et
après remise à l'échelle et l'annulation.
[Résultats du candidat livré](../raw/b6-retouch-grid-v001-20261129T124325Z.json) ·
[Suivi B6](https://github.com/KimntexX/IPR/issues/43)

### 29 novembre — Règle d'admissibilité intégrée au moteur

La règle proposée ci-dessus est intégrée à `ObjectSelection` : le choix du
moteur est gardé si son masque final est non vide et respecte tous les
clics (un clic positif dans le masque, un négatif dehors, au pixel du clic
dans la vue analysée). Sinon, le moteur propose la réponse qui les respecte
avec le meilleur IoU prédit parmi les quatre. Si aucune ne les respecte, il
s'abstient et invite à déplacer ou retirer un clic, ou à peindre la zone.
Aucun plancher de score n'est ajouté. La confirmation par « Valider » reste
requise.

Contrôles : règle et admissibilité sur des masques synthétiques ; avec le
modèle livré, deux clics contradictoires au même point donnent une
abstention, et un clic négatif sur le fond est respecté. Le test de parité
`objectSegmenterModelCase` passe avec les cas de référence de Codex
(`b6-beta-click-v002`). 95 tests C++ et 511 tests Python réussissent.

## 3 décembre 2026 — Refus du redressement sur les photos de l'utilisateur (#30)

L'utilisateur n'obtenait que des refus, par exemple sur `6V1A0101.CR3`, une jetée penchée d'environ 3°. Deux causes :

- **Contours faibles.** Un contour devait dépasser trois fois le gradient médian de toute l'image. Au-dessus d'herbe ou de rochers,
  un horizon marin qui traverse la photo restait sous ce seuil. Une seconde lecture, à 1,5 fois la médiane, prend ce que la première a laissé.
- **Lignes courtes.** Une ligne de moins de 12 % du grand côté ne comptait pas : les cinq bords de pilier de la jetée ne donnaient qu'un vote.
  Les lignes verticales d'au moins 5 % confirment maintenant la direction d'une ligne longue. Elles n'en élisent aucune. Les lignes couchées
  en sont exclues, à cause des vagues et du sol.

| Corpus | Refus de niveau avant | Seconde lecture | Retenu | Écarté : preuve assouplie |
| --- | ---: | ---: | ---: | ---: |
| Sortie en bord de mer, 22 photos | 13 | 8 | 7 | 3 |
| `tests/image/base`, 40 photos | 37 | 37 | 36 | 35 |
| `base-hors-protocole`, 75 photos | 57 | 54 | 53 | 48 |

Les planches des nouvelles propositions ont été relues. Les horizons marins et les piliers sont droits ; `6V1A0101` reçoit −3,2°.
Trois photos de salle d'escalade ne permettent pas de juger. Assouplir la preuve demandée aux grands angles a été écarté :
le voilier `6V1A0007` était redressé sur son mât, et son horizon penchait de 6°. La détection passe d'environ 30 à 45 ms.
L'utilisateur a essayé le réglage retenu et l'a accepté le 3 décembre.

Restent refusées d'autres vues de la même jetée (`6V1A0102`, `0103`, `0105`, `0107`), et la stabilité sur les façades n'a pas été reprise.
[Mesures](../raw/line-straightening-refusals-v001-20261203T172238Z.json)
