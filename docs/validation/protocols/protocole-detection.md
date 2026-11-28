# Protocole B5 — lignes et segmentation

État au 15 novembre 2026 : D1 intégré ; banc D2 disponible, qualification naturelle
non acquise. [Plan](../../architecture/detection-objets.md),
[rapport unique](../analyses/analyse-detection.md), [socle commun](protocole-commun.md).
Les JSON sous `../raw/` font autorité. Ce protocole ne lance aucun téléchargement.

**Priorité au 21 novembre 2026.** Le prochain banc mesure l'affinage d'un
tracé ou d'une zone peinte. Le protocole au clic ci-dessous permet de relire
les campagnes précédentes. [Plan du détourage guidé](../../architecture/detection-objets.md#plan-daction-du-détourage-guidé--21-novembre-2026).

Le geste nominal indique déjà l'essentiel de l'objet, avec une frontière
approximative et quelques oublis ou débordements. Comparer en priorité les
tracés et les peintures couvrantes. Traiter une peinture très partielle
comme une épreuve de récupération. Présenter les gestes tracés à main levée
séparément des guides simulés à partir des références.

## 1. Séparer les tâches

Pour D1, conserver les contrôles des lignes et les limites du rapport : une
rotation connue mesure la répétabilité, pas la bonne orientation d'une scène.
Pour D2, comparer les masques d'un même objet à partir des mêmes clics. La
reconnaissance d'une classe et la reconstruction de la zone supprimée sont
des tâches distinctes. Un objet ou une partie d'objet doivent être nommés avant
les mesures : « personne entière » et « vêtement » ne désignent pas la même cible.

## 2. Corpus et annotation

Utiliser les photos autorisées, localement. L'inventaire JPEG du banc lit les
en-têtes ; il ne qualifie ni les RAW ni un rendu neutre IPR. Il regroupe par
boîtier et jour EXIF, sans utiliser la date de modification comme remplacement.
Les variantes d'un même jour restent ensemble, même dans plusieurs dossiers.
Avant une évaluation indépendante, vérifier manuellement les regroupements :
des scènes liées sur plusieurs jours doivent aussi rester dans le même lot.

Prévoir environ cent objets pour le comparatif initial, en couvrant fonds
simples, faible contraste, textures, cheveux/feuillage, éléments fins, occlusions
et faible lumière. Ce volume ne constitue pas une justification suffisante pour
entraîner un réseau de segmentation depuis zéro. Réserver des séances entières
avant les choix de paramètres ; les six scènes exploratoires déjà regardées
ne sont pas une réserve. Garder la répartition par boîtier visible dans les résultats.

Une référence est un PNG mono-canal à la taille de la source **orientée** :
0 = arrière-plan, 255 = objet, 128 = annotation incertaine. Peindre sans suivre
la prédiction du candidat évalué. Identifier l'objet voulu et ses ambiguïtés ;
faire relire les bords difficiles. Le banc ignore les pixels incertains dans
l'IoU et écarte leur voisinage pour la mesure de frontière. Vérifier les clics
positifs/négatifs sur la référence avant de figer le manifeste.

L'[annotateur manuel local](../tools/annotateur-segmentation.md) prépare ces
références, conserve les brouillons et exporte le manifeste. Il n'affiche aucun
résultat du modèle. Commencer par cinq objets de développement pour qualifier
la prise en main. Une réserve proposée par les métadonnées n'est pas encore une
réserve relue par scène ; aucune analyse de ses images ne doit servir au réglage.

## 3. Entrées et témoins gelés

Le banc redresse l'orientation EXIF, convertit un profil ICC déclaré vers sRGB
par LittleCMS, puis réduit au maximum à 1 024 pixels sur le grand côté, par
Lanczos. Sans ICC, l'hypothèse sRGB est déclarée. Tous les candidats reçoivent
la même image RGB ; cette entrée n'est pas le master linéaire Rec.2020 d'IPR.

Les clics sont normalisés dans `[0,1[`, après orientation ; étiquettes 1 =
positif et 0 = négatif, avec au moins un positif. Déclarer la liste avant
l'évaluation ; toute correction de clic crée une nouvelle campagne et demeure
exploratoire si elle suit la lecture des résultats.

Trois témoins sont fournis : plage de luminance linéaire sRGB (demi-largeur
0,08), plage de couleur (rayon 0,12 dans `RGB linéaire − luminance`), et leur
intersection. Chaque clic fournit un centre de plage ; les plages positives
s'unissent, les négatives sont soustraites. Garder ensuite les composantes
4-connexes touchant les clics positifs. Ces paramètres ne sont pas optimisés
par photo. Ce témoin n'est pas une copie certifiée des plages de production.
Son parcours Python n'est pas une référence de vitesse du moteur C++.

SAM 2.1 tiny est un étalon préentraîné, pas un modèle IPR appris sur ces photos.
Choisir parmi ses trois propositions celle dont le score prédit est le plus
haut, sans consulter la référence. Ce score n'est pas une probabilité calibrée.
Désactiver le post-traitement adaptatif et les corrections de trous/îlots pour
la première série, en le déclarant. Aucun seuil d'abstention qualité n'est encore
qualifié ; il devra être fixé sur le lot de développement avant la réserve.

## 4. Mesures et contrôles

Conserver par objet et par candidat : sources et empreintes, clics, résolution,
domaine couleur, logiciel/modèle/configuration, session/boîtier, IoU, F de
frontière et temps. La frontière utilise quatre voisins, avec une tolérance
de deux pixels à la résolution d'analyse, donc une fenêtre de correspondance
de cinq pixels. Une référence vide ne devient pas une réussite parfaite.
Sans annotation, enregistrer `metrics: null` : une belle planche ne mesure pas l'IoU.

Séparer chargement du modèle, encodage initial et réponse au clic. Sur CPU,
fixer PyTorch à huit threads et un thread d'interopération ; fixer aussi les
variables OMP/MKL/OpenBLAS à huit avant le processus. Mesurer trois réponses
au même clic avec l'encodage conservé et vérifier la stabilité du masque.
Conserver chaque durée, la médiane, la mémoire résidente et le pic processus.
Le pic inclut lecture JPEG et rétention de l'allocateur ; il n'est pas la seule
taille du réseau. Refuser le démarrage neuronal avec moins de 3 Gio disponibles.

La cible existante de réponse au clic est 250 ms, distincte du coût d'analyse.
Les premiers essais hors IPR ne qualifient ni l'IHM ni ONNX/DirectML.
Publier les distributions par difficulté et séance, sans remplacer les échecs
par une moyenne. Contrôler aussi le maintien des détails fins et le nombre de
clics nécessaires sur des séquences prédéfinies.

## 5. Reproduction du banc local

Environnement dédié, Python 3.14 dans la première campagne Windows, poids
autorisés déjà présents dans `build-patch_detection/models/`. Le code officiel
SAM2 est épinglé à `2b90b9f5ceec907a1c18123530e92e794ad901a4` dans le dossier
local ignoré `build-patch_detection/vendor/sam2`. Installer les versions de
`tests/segmentation-requirements.txt`, puis le code local avec
`SAM2_BUILD_CUDA=0`, sans les extras notebooks/démo et sans paquet OpenCV.
Les autres environnements et le moteur d'IPR restent inchangés.

```powershell
./build-patch_detection/venv/Scripts/python.exe -m unittest discover -s tests -p test_click_segmentation.py
./build-patch_detection/venv/Scripts/python.exe tests/make_segmentation_fixtures.py build-patch_detection/synthetic-NOUVEAU
$env:OMP_NUM_THREADS='8'; $env:MKL_NUM_THREADS='8'; $env:OPENBLAS_NUM_THREADS='8'
$env:HF_HUB_OFFLINE='1'
./build-patch_detection/venv/Scripts/python.exe tests/click_segmentation.py chemin/manifeste.json docs/validation/raw/b5-click-vNNN-HORODATAGE.json --checkpoint build-patch_detection/models/sam2.1_hiera_tiny.pt --preview-dir build-patch_detection/revue-NOUVELLE
```

Le manifeste UTF-8 porte `threads`, `max_side`, `data_version`, `campaign` et
`cases`. Chaque cas contient `id`, `image`, `points`, `labels`, `session`,
`camera`, `split` et `difficulty` ; `truth` désigne facultativement la référence.
Les chemins relatifs sont résolus par rapport au manifeste. Sans `--checkpoint`,
seuls les témoins sont évalués. Le banc ne remplace aucun fichier existant ;
les planches restent locales et leur suppression appartient à l'utilisateur.
Les cas `split: reserve` sont refusés sans `--allow-reserve`, à réserver à la
campagne finale autorisée. Les clics sont confrontés au masque original avant
sa réduction : un clic sur le mauvais label ou une incertitude arrête la mesure.

## 6. Passage au jalon suivant

Les contrôles synthétiques vérifient les métriques et illustrent des compromis,
sans qualifier une segmentation naturelle. D2 reste ouvert jusqu'aux annotations,
à la réserve indépendante et à la décision de qualité. D3 doit réutiliser ONNX
Runtime livré par B4, avec des adaptateurs RGB/coordonnées propres, un cache
d'encodage borné et une annulation ; il ne doit pas réutiliser les hypothèses
Bayer du débruitage. L'apprentissage du modèle IPR reste une étape à décider
avec les données et annotations appropriées ; aucun entraînement n'est lancé
par ce banc de comparaison.

## 7. Préparation du banc d'apprentissage — 16 novembre 2026

La cible utilisateur sépare délimitation d'une zone désignée et association
aux catégories. Les parcours IHM à préparer sont sélection interactive et
préfiltres ciel / arrière-plan / humains / animaux. La sélection textuelle
reste reportée après la version stable. Le
[guide utilisateur détaillé](../tools/constituer-corpus-segmentation.md) décrit
le parcours d'annotation, les prises et les estimations de taille.

### Contrat d'annotation

Conserver par objet : nom d'instance, étendue visible attendue, catégorie connue
ou non classée, difficulté, source et empreinte, repère original orienté,
masque 0/128/255, clics, boîte dérivée, provenance du brouillon, auteur et état
de relecture. Les pixels incertains sont exclus de la perte, jamais imputés
au fond par défaut. Les parties cachées ne sont pas reconstruites comme vérité.

Une prédiction brute n'entre pas dans un export d'apprentissage. Les états
brouillon et corrigé restent exclus ; le masque relu exige une confirmation
humaine explicite. Les copies de provenance des propositions sont conservées
avec le corpus. La relecture par l'opérateur n'est pas présentée comme un
contrôle indépendant.

Une catégorie n'est admissible à la détection que lorsque son inventaire est
confirmé exhaustif dans la photo : toutes les instances relues ou absence
vérifiée. Toute révision invalide cet inventaire. Conserver aussi les photos
négatives vérifiées sans fabriquer de masque d'objet vide. Un sujet principal
désigné définit un arrière-plan relatif ; les identifiants sont enregistrés,
sans générer encore de masque de fond ni de proposition automatique de sujet.

### Répartition et contrôle avant entraînement

Viser un pilote de 120 photos distinctes et au moins 240 masques relus ; c'est
une estimation de préparation, pas la preuve qu'un entraînement depuis zéro
sera suffisant. Commencer par 12 à 20 photos pour valider les consignes.
Apprentissage / validation / test sont verrouillés par groupe, jamais par
masque ou recadrage aléatoire. Les scènes déjà utilisées pour les essais vont
dans l'apprentissage ; le test final n'importe pas de proposition du candidat.

Avant toute optimisation des poids : auditer les quasi-doublons, les scènes
communes à plusieurs dates, les empreintes, les repères et les catégories par
ensemble ; relire un échantillon de contours difficiles. L'outil refuse les
copies identiques entre ensembles exportés et les changements d'affectation
après annotation, mais ne détecte pas toute parenté visuelle. Le catalogue
initial reste une proposition de répartition à auditer.

L'export est un manifeste de préparation avec objets, inventaires et ensembles.
Il ne vaut ni qualification automatique du banc ni chargeur d'entraînement.
Le futur chargeur devra vérifier les exclusions incertaines, l'absence de fuite,
les transformations des clics/cadres et la séparation des catégories partielles.

### Aides de proposition et comparaison

Le prototype de sélection accepte un cadre normalisé et la réinjection des
sorties intermédiaires de la proposition choisie. Enregistrer leur utilisation
effective, le résultat parent et l'indice sélectionné. Annuler un point ou
modifier le cadre repart des indications courantes, sans ancienne correction.
Le test de fonctionnement ne prouve pas un gain de qualité : comparer ces aides
sur des intentions et références fixes, avec le même budget de gestes. Ne pas
comparer le masque d'une autre personne à la référence de la personne initiale.

### Préannotations déléguées — complément du 17 novembre 2026

Un masque préparé par IA porte l'état `preannotated_ai`, sans relecteur humain,
sans certification d'exhaustivité et sans éligibilité à l'export de références.
Conserver la version du modèle, la source et ses empreintes, les indications,
la méthode du contour et les exclusions utilisées. Un refus ou une exclusion
manquante reste une omission à examiner, jamais une référence vide.

Pour les séries d'escalade, les personnes sont des instances visibles ; les
prises excluent leur silhouette. Le mur comprend ses prises : ce recouvrement
parent/enfant est intentionnel. Ne pas en faire une carte de classes exclusives.
Le tapis n'est pas un sol dur caché ; les fragments hors cadre ne permettent
pas de reconstruire un corps. L'arrière-plan complémentaire reste relatif aux
sujets désignés. Réviser leurs contours impose de relire ses dépendances.

Compter séparément fichiers rendus et prises : un JPEG et un PNG du même RAW
ne deviennent pas deux observations indépendantes. L'identité proposée utilise
boîtier, horodatage et nom de prise ; deux fichiers d'une rafale à la même seconde
restent distincts. Refuser une famille de rendus répartie entre ensembles,
préserver les groupes existants et réserver leur audit humain avant entraînement.
Les aperçus JPEG embarqués servent au repérage, pas de sources neutres de calcul.


### Transfert et distillation — préparation du 20 novembre 2026

Le CNN appris sur huit photos ajuste les références sans généraliser assez.
Avant toute nouvelle adaptation, figer modèle intact témoin, paramètres dégélés,
budget, perte, requêtes, sélection des propositions et partitions. L'historique
d'exposition de toute une séance, de ses rendus et de ses rafales fait partie
du contrôle de fuite. La nouvelle liste est candidate, pas indépendante par
simple absence du dernier manifeste de pilote. Aucun train historique ne devient
rétroactivement une référence de test.

Comparer les mêmes requêtes et mêmes règles d'inférence sur les deux états de
SAM ; ne pas noter le meilleur candidat choisi après lecture de la vérité.
Mesurer au minimum IoU sur grille commune et native orientée, respect des clics,
F-score de contour avec tolérance explicitement déclarée, scores par photo et
groupe, latence et mémoire. Le score interne est un indicateur, pas une vérité
de contour. Présenter tous les états finaux et toutes les graines prévues.

Une cible de distillation porte `origin=teacher`, empreinte du modèle enseignant,
source/groupe/capture, requêtes, proposition choisie, score et filtres appliqués.
Elle n'est pas `human_verified` et ne rejoint pas l'export de références relues.
Les cas vides, quasi pleins ou incompatibles avec les guides sont refusés ou
quarantainés ; les scores/stabilités ne garantissent pas la justesse des autres.
Les erreurs de petites prises et de trous doivent être auditées avant extension.
Conserver les ancrages humains train, les refus et les motifs. Générer les
pseudo-masques uniquement dans les groupes train autorisés ; ne jamais utiliser
les groupes validation/test ni leurs alias dans l'apprentissage de l'élève.

Un premier lot de cinquante photos train et 200–400 requêtes est un contrôle de
pipeline, pas un volume suffisant garanti pour qualifier un réseau. Une extension
vers 500–1 000 photos doit suivre son bilan. Le test final reste fermé jusqu'au
gel d'une comparaison convenue ; les vingt photos déjà réservées ne sont pas
ouvertes par la préparation des données.


### Confirmation d'un événement multi-dates — 20 novembre 2026

Quand l'utilisateur confirme qu'un voyage/événement couvre plusieurs dates,
évaluer la fuite au niveau de cet événement, pas du seul boîtier/jour. S'il
contient une source réservée au test, écarter les autres membres des nouveaux
train/validation jusqu'à une décision de répartition explicitement tracée.
Conserver les anciennes affectations comme histoire et ajouter un overlay
d'exclusion, sans réécrire les preuves ni prétendre réparer rétroactivement
une exposition. Aucune image test n'est ouverte pour résoudre cette correction.

Un lot de validation manuelle peut porter `manual_only` : ne proposer ni importer
des sorties du candidat pour définir sa vérité. Les sources seules peuvent être
inspectées pour la curation, à distinguer explicitement d'une mesure du modèle.
Les petits scores de contour restent rapportés même quand l'IoU de surface est
haute ; la grille native ne doit pas être confondue avec un raffinement natif.
