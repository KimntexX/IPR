# Protocole — Réduction de bruit

Version 1 — 10 octobre 2026. Fusion du protocole initial et de la revalidation
v2. Statut : recette prête ; historique v2 fonctionnel, qualité à poursuivre.
Appliquer le [socle commun](protocole-commun.md).

## Corpus et conditions

0043/0327 pour détail faible ISO ; 0624 pour pelage/sangle ; 9890 pour aplats
bruités ; 0112 pour ciel sombre ; 9421/1020 ISO 3200, 9734 ISO 8000 pour peau,
textile et lumière mixte. Contrôler disponibilité et bruit du neutre à 100 %,
pas l'ISO seul. 9950/1020 sont les identifiants confirmés des anciens noms
annoncés 1050/9920. ISO 6400 exact n'est pas obligatoire.

Photo complémentaire utile : même scène fixe à ISO 1600/3200/6400/12800,
trépied, même ouverture/cadrage/lumière, temps ajusté sans bougé ; aplat,
ombre non noire, tissu/cheveux, bord net et plages colorées voisines. Pas de
débruitage longue pose qui changerait la capture. Ces prises ne donnent pas
automatiquement une vérité sans bruit.

## Séries

Neutre : luminance 0, couleur 0, gain de netteté 0, IA inactive.
Luminance seule puis chrominance seule : **0/25/50/100** dans le générateur
courant ; 75 en complément manuel. Sur 0043/9890,
ajouter 1/5/10 pour l'activation. Paramètres LR secondaires fixes et enregistrés.
Tester ensuite séparément composantes combinées et couplage bruit/netteté.
Une série LR IA ou un DNG déjà amélioré est une autre approche, pas un témoin
de curseur classique ; absence de balise IA ne prouve pas l'absence d'IA.

Après correctif, exporter un nouveau neutre et vérifier ses différences avec
l'ancien avant d'attribuer un changement au débruitage. Vérifier aperçus,
exports pleine résolution, restauration et toutes les valeurs de support.

## Mesure native

Pixels adjacents 16 bits, pas décimation spatiale ni image redimensionnée.
L'analyseur unifié travaille sur des ROI natives adjacentes, jusqu'à 256×256.
Sans ROI déclarées, il prépare une grille 4×4 de candidats puis retient jusqu'à
six faibles gradients et trois détails distincts selon le neutre. Les coordonnées
sont fixes par référence, pas nécessairement homologues entre moteurs. Ces
choix ne sont pas ceux de l'ancien analyseur (80 candidats, six aplats/quatre
détails) : ne pas comparer leurs agrégats comme s'il s'agissait d'une même méthode.
Les aplats automatiques restent à confirmer visuellement.

Convertir sRGB linéaire ; Y Rec.709, `Co=R−B`, `Cg=G−(R+B)/2`.
Proxy haute fréquence :

```text
HH = (p00 − p01 − p10 + p11)/2
sigma = median(|HH − median(HH)|)/0,67448975
sigma_C = sqrt((sigma_Co² + sigma_Cg²)/2)
```

Le détail Haar est de norme quadratique unité ; le MAD normalisé suppose une
distribution gaussienne. Dématriçage et débruitage corrèlent le bruit : ce proxy
de sortie n'est pas une mesure exacte du capteur. Mesurer ratios au neutre
propre, dérive Y/Co/Cg, gradient et détail par ROI. Le gradient après deux
flous `[1,4,6,4,1]/16` sur masque fort du neutre (quantile 85 %) aide au diagnostic,
mais une diminution peut enlever bruit ou texture : vérifier à 100 %.

Critères : effet/progressivité du curseur, neutralité à zéro, réduction du
proxy sans perte visuelle inacceptable de texture, halos, saignement chromatique
ni désaturation excessive. Fixer les tolérances de qualité avant mesure.
Pas de PSNR/fidélité absolue sans référence propre ; MAE au neutre mesure le
changement, pas l'erreur. Les ROI automatiques par moteur ne sont pas homologues :
pas de MAE pixel-à-pixel LR/IPR ni de classement absolu sur leurs seuls ratios.

## Outils / mappings

```bash
python tests/analyse_bruit.py --base tests/image/base --strict --data-version 1
```

Les valeurs IPR proviennent des rendus en mémoire déclarés, les valeurs LR du
XMP. Chaque série doit avoir une référence propre au moteur. Références ambiguës,
géométrie différente ou état non auditable :
corriger l'entrée ou fournir un mapping explicite à l'analyseur.
Les ROI automatiques ne remplacent pas une sélection sémantique de zones
planes/texturées ; annoter les régions dans le mapping si nécessaire.
Les mémoires des campagnes précédentes restent des preuves, pas une API
de compatibilité à utiliser pour les nouveaux exports.
Rapport unique courant : [analyse Bruit](../analyses/analyse-bruit.md).
Clôture et nettoyage : socle commun. La [netteté](protocole-nettete.md)
est une recette distincte, puis un test de couplage.

## Étude exploratoire — cinq médianes directionnelles

Complément du 20 octobre 2026, séparé des verdicts sur photographies :
`tests/study_directional_noise.py` examine un plan de luminance linéaire
synthétique, ses huit voisins et cinq fenêtres 3×3 dans une empreinte 5×5.
Comparer une version directe à une version conditionnelle (résidu supérieur
à 2,5 σ et six voisins concordants), à une médiane 3×3 et à un filtre gaussien.
Lire les définitions et limites dans le [rapport unique Bruit](../analyses/analyse-bruit.md).

```powershell
python -m unittest discover -s tests -p test_study_directional_noise.py
python tests/study_directional_noise.py --output docs/validation/raw/etude-bruit-directionnel-v002-HORODATAGE.json
```

Remplacer `HORODATAGE` par l’heure UTC d’exécution ; le programme refuse un
fichier de résultat déjà existant. Cette entrée n’est pas un générateur de TIFF
et ne lit/modifie aucune photo. Les mesures JSON conservent scènes, graines,
modèle de bruit, seuils, versions, empreinte de l’analyseur, erreurs et comptes
de détection. Contrôler aplats, rampes, contours, lignes fines et texture ;
rejeter une variante qui dégrade les vrais détails même si elle réduit le bruit
des aplats. Aucun classement absolu LR/IPR ne découle de ce banc.

## Étude luminance — neuf voisinages et fusion d’estimateurs

Extension exécutée le 20 octobre 2026 : `tests/study_luminance_ensemble.py`.
Luminance seule ; cinq supports 3×3 sans le centre et quatre demi-lignes
cardinales de trois pixels. Comparer médiane, précision heuristique, Huber,
candidat directionnel et conservation de l’entrée, puis moyenne simple et
fusion convexe optimisée par les erreurs **sur calibration seulement**.

```powershell
python -m unittest discover -s tests -p test_study_luminance_ensemble.py
python tests/study_luminance_ensemble.py --output docs/validation/raw/etude-luminance-ensemble-v001-HORODATAGE.json
```

Le JSON conserve les poids, la matrice des seconds moments des erreurs,
les scènes/graines distinctes de calibration et de validation, les métriques
par cas et les constantes du modèle. Inclure du bruit corrélé et dépendant
du signal, des lignes et textures tournées. Juger les poids sur validation,
selon le même critère que leur optimisation, sans cacher les régressions
locales par une seule moyenne. Une fusion pondérée n’est pas une probabilité
ni une garantie de meilleur rendu. Le premier essai est **non validé pour
production** ; voir le [rapport unique](../analyses/analyse-bruit.md).

## Étude luminance — fusion locale et abstention

`tests/study_local_luminance.py` ajoute les quatre demi-lignes diagonales aux
neuf supports existants et compare, avec les mêmes six candidats, des poids
globaux, des poids par régime observable et une abstention sur le régime incertain.
Les classes utilisent uniquement le signal bruité (tenseur de structure et
soutien par paires opposées). Les poids sont réglés sur calibration uniquement.

```powershell
python -m unittest discover -s tests -p test_study_local_luminance.py
python tests/study_local_luminance.py --output docs/validation/raw/etude-luminance-locale-v001-HORODATAGE.json
```

Distinguer calibration, régressions déjà connues et nouveau holdout. Le jeu
de graines 401/419 a maintenant été observé ; ne pas le réutiliser comme test
aveugle après réglage. Mesurer MSE par bruit et par structure, amplitude et nombre
de régressions et taux d’abstention. Exiger que le gain sur les impulsions ne
masque pas une dégradation du bruit diffus. Préserver les motifs isolés sans
supposer que toute abstention améliore le résultat. Le
[rapport unique](../analyses/analyse-bruit.md) consigne le verdict négatif pour
la fusion locale et l’abstention de cette campagne, et le gain du candidat
directionnel sur les lignes diagonales historiques. Pas d’intégration de production.

## Étude luminance — détecteur et décision fondée sur le risque

`tests/study_noise_risk.py` utilise les régimes locaux et trois tranches de
résidu pour définir 12 cellules. Comparer l’entrée, une correction diffuse
faible et deux corrections robustes, puis des sélecteurs par risque moyen,
score conservateur par scènes et garde séparée du bruit diffus. Le score
« moyenne + 2 SE » est un diagnostic, pas une borne certifiée. Regrouper les
graines et variantes d’une même scène pour la marge ; conserver les comptes.

```powershell
python -m unittest discover -s tests -p test_study_noise_risk.py
python tests/study_noise_risk.py --output docs/validation/raw/etude-bruit-risque-v001-HORODATAGE.json
```

Inclure explicitement des contrôles sans bruit ajouté et du bruit gaussien
avec impulsions, pas seulement des impulsions sur une image propre. Évaluer
les cinq états séparément : propre, gaussien, corrélé, dépendant du signal,
mélange gaussien/impulsions. Les étiquettes du détecteur désignent uniquement
la contamination impulsionnelle supplémentaire. Conserver tous les compteurs
de confusion aux seuils prévus et les métriques par scène/structure.

Le holdout 601/617 a été observé et devient une régression. Le
[rapport unique](../analyses/analyse-bruit.md) relève un progrès moyen sur le
bruit diffus, mais encore huit cas dégradés et un compromis insuffisant entre
impulsions et détails réels. La table de fréquences n’est pas un posterior
calibré ; aucun seuil ni politique ne sont validés pour production.

## Ajustement exploratoire signal–variance depuis l’audit

```powershell
python -m unittest discover -s tests -p test_study_noise_ptc.py
$noiseStamp = [DateTime]::UtcNow.ToString('yyyyMMddTHHmmssZ')
python tests/study_noise_ptc.py --audit docs/validation/raw/audit-paires-bruit-v005-20261022T173747Z.json --output "docs/validation/raw/etude-ptc-exploratoire-v003-$noiseStamp.json"
```

Cet outil lit uniquement le JSON d’audit, pas les images. Il utilise les paires
sans fichier partagé, les zones acceptées et un noir empirique au même ISO,
puis compare ajustement non négatif et libre de `v=a×signal+b`. Conserver
les exclusions, plages, valeurs à la borne et résultats du retrait d’une paire
entière. Pondérer par paire, pas par nombre arbitraire de zones.

Le premier résultat est prometteur pour la pente mais ne qualifie pas le pied
de courbe. Un `b=0` imposé par la contrainte ne prouve pas une absence de bruit
de lecture. Compléter les faibles niveaux éclairés et les paires noires ;
ne pas convertir en électrons ou paramètres DNG sans vérifier les unités du
décodeur. La validation croisée sur les mêmes prises n’est pas un test indépendant
sur un autre corpus. Voir le [rapport consolidé](../analyses/analyse-bruit.md).

## Audit des paires et prises complémentaires pour la caractérisation

### Rejouer l’audit sans modifier les images

```powershell
python -m unittest discover -s tests -p test_audit_noise_pairs.py
$noiseStamp = [DateTime]::UtcNow.ToString('yyyyMMddTHHmmssZ')
python tests/audit_noise_pairs.py --corpus "CHEMIN/tests/image/colorimétrie" --output "docs/validation/raw/audit-paires-bruit-v005-$noiseStamp.json"
```

`--previous CHEMIN/ancien-audit.json` est optionnel : il trace les changements
de chemin par SHA-256, sans effectuer de déplacement. L’outil lui-même ne range
ni ne supprime de fichiers. Examiner les champs ISO/exposition, géométrie,
proximité du blanc, dérive, structure de la différence et identité des prises.
Les alternatives de paires ne sont pas nécessairement indépendantes. Ne pas
confondre « sombre d’après les pixels » et « prise avec bouchon confirmée ».

### Matériel et réglages

Utiliser le boîtier visé, un trépied, un déclencheur/retardateur et une surface
mate uniforme éclairée de façon stable, idéalement panneau diffusant ou source
continue à faible scintillement. Éviter un écran, les reflets et les LED à PWM
non contrôlées. Défocaliser légèrement la surface ; garder cadre, focale et
diaphragme fixes. Une mire colorimétrique n’est pas nécessaire pour ce modèle
de variance ; une surface colorée peut compléter les niveaux par canal.

Mode manuel, ISO fixe, mise au point manuelle, RAW pleine définition ; préférer
RAW non C-RAW pour établir une première caractérisation, puis caractériser
séparément les autres modes si utilisés. Garder le même mode d’obturateur,
la même profondeur et les mêmes traitements boîtier. Désactiver réduction de
bruit pose longue/hauts ISO et fonctions automatiques lorsqu’elles sont
désactivables ; noter toute option imposée. Ne pas appliquer LR, DCP, WB,
netteté ou correction optique aux données utilisées pour l’ajustement RAW.

### Série à réaliser par ISO et par boîtier

1. Laisser la température se stabiliser et noter les conditions. Fixer l’ISO
   et l’ouverture. Viser **8 à 12 niveaux d’exposition**, des faibles niveaux
   au proche blanc sans saturation d’aucun canal. Faire varier uniquement la pose.
2. À chaque niveau, déclencher **deux RAW consécutifs strictement identiques**
   (A/B). Ne rien modifier entre eux. Préférer quatre prises pour former deux
   paires indépendantes : une pour l’ajustement, une pour le contrôle.
3. Garder assez de surface uniforme pour plusieurs zones. Vérifier chaque
   canal dans le RAW : un histogramme JPEG non écrêté ne garantit pas l’absence
   de saturation du capteur. Si la source scintille, utiliser un éclairage plus
   stable et des poses adaptées ; ne pas raccourcir arbitrairement jusqu’à
   introduire des variations entre A et B.
4. Poser un bouchon opaque et prendre **au moins deux noirs au même ISO et à
   la même pose**, au début/à la fin de la série. Pour le premier raccord au
   corpus actuel, deux noirs à **1/200 s** donnent une répétition comparable.
   Pour couvrir les poses longues, ajouter des paires noires aux poses
   correspondantes ; ne pas supposer le bruit thermique constant.
5. Conserver les CR3 originaux et toutes leurs métadonnées dans les dossiers
   ISO existants. Fournir un court mémo des réglages, ordre des niveaux,
   identité des noirs, mode RAW/obturateur, éclairage et température approximative.
   Ne pas renommer les anciens fichiers ni les écraser. Aucune exportation TIFF
   ou traitement Lightroom n’est nécessaire pour cette étape.

Les paires enlèvent idéalement le motif fixe de la mesure de variance temporelle ;
elles ne caractérisent pas à elles seules tous les défauts fixes ou les corrélations.
Pour évaluer ces composantes, prévoir des répétitions supplémentaires, puis
examiner le spectre, les lignes/colonnes et la covariance des différences.

### Compléments identifiés sur le corpus du 20 octobre 2026

- **ISO 100** : reprendre prioritairement les trois niveaux des paires
  9652/9653, 9654/9655 et 9656/9657, instables. Les trois niveaux bas suivants
  passent le diagnostic ; viser néanmoins 8–12 niveaux valides au total.
- **ISO 1600, 3200, 6400** : six niveaux éclairés complets candidats par ISO.
  Ajouter au minimum une nouvelle paire noire à 1/200 s par ISO, puis deux
  niveaux éclairés non saturés pour atteindre huit niveaux si l’uniformité
  des images actuelles est confirmée.
- **ISO 16000** : cinq niveaux éclairés candidats ; ajouter une paire noire
  à 1/200 s et au moins trois niveaux pour atteindre huit.
- **ISO 51200** : seulement deux paires passent sur les douze zones/plans,
  deux autres restent partielles. Refaire les niveaux proches du blanc et
  compléter jusqu’à huit niveaux complets ; ne pas supprimer les parties
  utilisables. Une paire sombre candidate existe déjà à 1/200 s, à confirmer.
- Confirmer si **9626/9727** (ISO 100) et **9617/9738** (ISO 51200) ont bien
  été réalisées avec bouchon. Sinon refaire ces paires noires aussi.

Ces quantités servent la caractérisation robuste, pas un seuil réglementaire
universel. Les noirs nouveaux ne résoudront pas à eux seuls l’incohérence des
métadonnées noir/blanc du lecteur : ce raccordement doit être investigué côté
analyse avant de convertir les mesures en coefficients normalisés ou électrons.
Le [rapport unique](../analyses/analyse-bruit.md) conserve les résultats et limites.

## Analyse par plans, zones et résidus

Le banc `tests/study_noise_planes.py` compare une fusion médiane Haar/Laplacien/
DCT globale à des cartes sur fenêtres chevauchantes 32 et 64 pixels. La PCA
reste un diagnostic. Les trois composantes synthétiques ne prétendent pas
reproduire le développement couleur du boîtier. Contrôler séparément niveaux,
désaccord, admissibilité et résidus, sur les motifs propres et chaque bruit.
Ni l’accord entre méthodes ni un score de résidu ne constitue une probabilité
qu’un pixel soit bruité ; mesurer fausses alertes et impulsions manquées.

```powershell
python -m unittest discover -s tests -p test_study_noise_planes.py
$noiseStamp = [DateTime]::UtcNow.ToString('yyyyMMddTHHmmssZ')
python tests/study_noise_planes.py --corpus "CHEMIN/tests/image/colorimétrie" --output "docs/validation/raw/etude-bruit-plans-v002-$noiseStamp.json"
```

Lire les RAW réels sans écrire de TIFF ni altérer les mesures PTC existantes.
Inventorier les CR3, puis sonder le premier fichier par dossier ISO sur quatre
plans CFA centraux ; ne pas présenter ce sondage comme une analyse exhaustive
des 130 fichiers ou comme un passage dans le moteur IPR. Copier les données
utiles avant fermeture du décodeur, consigner versions, empreintes et géométrie.
Avant tout ajustement physique, vérifier la cohérence entre données, noir et
blanc, la validité des paires et le bruit déjà appliqué. Des résultats historiques
présents sur disque ne valent pas audit de leurs unités ni validation.

La campagne courante est détaillée dans le [rapport consolidé](../analyses/analyse-bruit.md).
Elle ne valide pas l’intégration du détecteur local. Le DCP couleur et le modèle
de bruit doivent rester distincts : un éventuel `NoiseProfile` du DNG peut servir
de point de départ, sans être supposé présent dans les fichiers Canon.

## Estimation du niveau de bruit — sonde native et comparatif isolé

Comparer la fonction C++ actuelle aux prototypes, sans changer la production :

```powershell
cmake -S tests/noise-estimator-probe -B build-patch_noise-probe -DOpenCV_DIR=C:/opencv/build/x64/vc16/lib
cmake --build build-patch_noise-probe --config Release --parallel 4
python -m unittest discover -s tests -p test_study_noise_level.py
python tests/study_noise_level.py --probe build-patch_noise-probe/Release/noiseEstimatorProbe.exe --opencv-bin C:/opencv/build/x64/vc16/bin --output docs/validation/raw/etude-niveau-bruit-v003-HORODATAGE.json
```

Adapter les chemins OpenCV et l’horodatage UTC à l’environnement ; utiliser un
nouveau numéro de version lors d’une correction, en actualisant également
les champs de version/provenance du script. Le script refuse d’écraser un
JSON existant. La sonde inclut le fichier de production pour appeler sa fonction
privée ; elle n’ajoute aucune API à l’application. L’échange temporaire porte
sur des tableaux numériques synthétiques, pas sur des exports photographiques.

Inclure les aplats, contours, lignes fines, textures tournées/périodiques et
aléatoires, valeurs négatives/HDR et une bordure fixe non bruitée. Croiser avec
le contrôle propre, trois amplitudes blanches, le bruit corrélé, dépendant du
signal et contaminé par impulsions. Conserver tous les résultats par scène,
les graines, effectifs/supports, paramètres et empreintes de l’exécutable,
des sources et de la DLL OpenCV. Vérifier le port float32, la médiane supérieure,
l’exclusion exacte et le pas de sondage contre le C++ natif, y compris sur un
plan assez grand pour déclencher le sous-échantillonnage.

Pour les bordures, distinguer cible sur le domaine actif et RMS sur tout le
plan. Pour les impulsions, distinguer sigma diffus et dispersion totale. Pour
le bruit corrélé, mesurer la réponse du bruit injecté au filtre Haar en plus
de son amplitude pixel. Les contrôles de quantification gardent comme cible
le sigma **préquantification**, qui n’est pas une loi gaussienne garantie après
arrondi. Ne pas assimiler le proxy haute fréquence à un sigma universel.

DCT et PCA sont ici des prototypes distincts des publications : documenter
leurs réglages, calibrer le facteur PCA uniquement sur les plans blancs
indépendants, et conserver les échecs plutôt que choisir une méthode sur sa
seule moyenne. La campagne v003 et ses limites figurent dans le
[rapport unique](../analyses/analyse-bruit.md). Aucun estimateur de remplacement
n’est validé pour production ; les scènes/graines observées deviennent des
régressions pour les futures études.

## Complément de conception : détection et fusion probabiliste

Avant une nouvelle campagne, séparer la détection d’anomalies de l’estimation
de la luminance propre. Définir les hypothèses de structure, le bruit attendu
et les fausses alarmes acceptables. Les cinq fenêtres se recouvrent : calibrer
leur biais et leur covariance sur des données distinctes de la validation,
avec exclusion du centre testé et examen de la corrélation résiduelle.
Comparer moyenne/médiane/GLS/robuste/posterior à détecteur constant, puis les
détecteurs à fusion constante. Ne pas interpréter une p-valeur comme une
probabilité de bruit, ni ajuster une gaussienne sur seulement cinq valeurs
en les supposant indépendantes. Les travaux de Choqueuse sur la détection
sous bruit corrélé et les détecteurs de synchronisation radio alimentent
la conception, sans constituer une validation en imagerie.
Modèles, équations et références dans le complément du
[rapport unique](../analyses/analyse-bruit.md). Étape non exécutée à ce stade.

## Références de la méthode consolidée

Références conservées du protocole initial (pas une nouvelle revue documentaire) :

- Donoho et Johnstone, *Ideal spatial adaptation by wavelet shrinkage*, 1994,
  [DOI](https://doi.org/10.1093/biomet/81.3.425). Le proxy Haar ne réimplémente
  pas à lui seul cet algorithme complet.
- [Adobe — débruitage manuel et IA](https://blog.adobe.com/en/publish/2023/04/20/lowdown-using-high-iso-settings-in-photography),
  pour la distinction des approches ; les possibilités exactes du logiciel
  utilisé doivent être auditées dans la campagne, pas déduites d'un article ancien.

## Reprise du 22 octobre 2026 — noirs partagés et affectation ISO

L'audit courant lit aussi `protocole/blacks` et affecte les prises aux six
groupes par **ISO des métadonnées CR3**, sans déplacement physique. Le booléen
`storage_folder_iso_matches` conserve l'anomalie de rangement éventuelle.
Dix RAW stockés sous `iso-3200` sont à ISO 1600/6400 ; le
[rapport Bruit](../analyses/analyse-bruit.md#bruit-20261022-reprise)
donne leurs noms et les paires défectueuses.

Deux noirs déclarés par l'utilisateur sont présents et stables à chaque ISO.
L'ajustement utilise leur moyenne empirique et conserve leur variance comme
contrôle, sans forcer cette variance à devenir l'interception b. Les alternatives
partageant un fichier ou son empreinte ne sont pas des répétitions indépendantes.
Les plans sans paire noire stable sont exclus explicitement.

L'[audit v005](../raw/audit-paires-bruit-v005-20261022T173747Z.json) et la
[PTC v003](../raw/etude-ptc-exploratoire-v003-20261022T173823Z.json) remplacent
les anciennes références pour cette reprise. La v004 et la PTC v002 gardent
la première passe avant réaffectation des ISO. Ne pas écraser ces preuves.

La liste de prises à compléter du 20 octobre est **historique** : les nouvelles
paires noires sont reçues, et sept des huit nouvelles paires éclairées ISO 51200
passent les douze contrôles. Ne pas demander de refaire ces sept paires.
9803/9804 reste partielle ; certaines reprises d'autres ISO sont instables.
Reprendre seulement les niveaux réellement nécessaires après revue des zones.

Le seuil de dérive actuel porte sur les DN avec piédestal ; une future
qualification des très faibles signaux devra aussi considérer le signal utile.
Le décalage entre noir déclaré par le décodeur et noir empirique reste une limite
du banc. Aucune conversion en électrons, normalisation DNG ou calibration de
production n'est validée par ces nouvelles prises.

## Approfondissement du 22 octobre 2026 — modèles et transfert

`tests/study_noise_transfer.py` prend `--ptc`, `--audit`, `--output` et
éventuellement `--previous`. Il vérifie l'empreinte de l'audit source de la PTC,
refuse l'écrasement et ne lit/écrit aucune photographie. Ses entrées courantes
sont la PTC v003 et l'audit v005 ci-dessus. Il conserve les points retenus,
ajuste cinq modèles expérimentaux et valide par retrait d'une paire entière,
d'un temps de pose et d'une journée de prises. Les noirs restent communs :
ne pas qualifier cette validation d'indépendante vis-à-vis des noirs.

Comparer affine absolu, affine à noir fixé, affine relatif, relatif robuste
et quadratique non négatif. Chaque paire a le même poids total, réparti entre
ses zones ; la métrique publiée est une erreur relative de **variance**,
pas un écart de pixel ni une qualité de débruitage. Conserver les prédictions,
plages d'entraînement et drapeaux d'extrapolation, ainsi que les sensibilités
aux seuils de dérive RAW et rapportée au signal utile.

La [mémoire transfert v002](../raw/etude-transfert-bruit-v002-20261022T183811Z.json)
et le [rapport unique](../analyses/analyse-bruit.md#bruit-20261022-transfert)
documentent les résultats et limites. `tests/plot_noise_transfer.py --input
CHEMIN_JSON --output-dir DOSSIER` régénère les deux SVG dérivés ; Matplotlib
est requis pour les figures, pas pour l'ajustement.

Cette campagne ne valide ni la détection d'un pixel bruité, ni une conversion
directe des coefficients RAW vers le proxy Haar/MAD de production. Les nouvelles
métriques spatiales robustes nécessitent de relire les RAW conservés.

## Prototype du 23 octobre 2026 — revue visuelle à effectuer

Sur le build `patch_noise`, ouvrir une scène existante, cliquer sur
**Estimer le bruit**, puis comparer **Réduction globale** à 0/25/50/75/100.
Le bouton seul ne doit changer ni l'image ni les réglages. Les deux contrôles
avancés restent indépendants ; une restauration/copie de valeurs différentes
ne doit pas les remplacer par le minimum affiché du global.

Examiner une ombre uniforme, une texture fine, une frontière de couleur et
des valeurs HDR si disponibles. Utiliser `Ctrl+1` pour le pixel de l'aperçu,
Espace pour l'origine temporaire lorsque la vue a le focus, `Ctrl+Maj+Y`
pour le comparatif. Le zoom de l'aperçu ne remplace pas l'examen d'un export
pleine résolution : ce dernier est estimé à sa propre résolution.

Vérifier changement d'image pendant une analyse, retouche amont, sauvegarde
`Ctrl+S`, fermeture/réouverture et réinitialisation à zéro. Une ancienne
estimation ne doit pas être publiée sur la nouvelle cible. Le build ne modifie
aucun fichier source ; les retouches utilisent la sauvegarde normale `.ipr`.
La [campagne d'intégration](../analyses/analyse-bruit.md#bruit-20261023-prototype)
ne vaut pas validation de ces scènes ni calibration du capteur.

## Qualification d'un boîtier pour la v1 — 30 novembre 2026

Le contrat `paired-cfa-v1` mesure la variance temporelle de chaque site
de la mosaïque Bayer, avant dématriçage et balance des blancs. L'ajustement
utilise `Var(s) = a × max(s, 0) + b`, avec `s` et `a` en DN et `b`
en DN². L'ordre des quatre sites est la lecture du motif visible de gauche
à droite, de haut en bas. Pour un diviseur `D` en DN, les coefficients
normalisés deviennent `a / D` et `b / D²`.

### Prises de vues

1. Préparez un dossier par boîtier et par mode RAW. Commencez par le
   CR2 natif du 60D et le CR3 plein cadre du R6 Mark III. Gardez les
   recadrages et le C-RAW dans des séries distinctes.
2. À chaque ISO, prenez **8 RAW noirs** avec le bouchon fermé, à
   **1/200 s**, en mode manuel. Gardez la température aussi stable
   que possible et réservez la dernière paire. Désactivez le mode
   HDR, les corrections intégrées facultatives et la réduction de
   bruit à pose longue. Gardez un seul mode d'obturation.
3. Sur trépied, remplissez le cadre avec un mur clair mat ou une grande
   feuille blanche éclairée par une source continue stable. Défocalisez
   légèrement, coupez l'AF et laissez l'ouverture fixe. Évitez les LED
   avec variateur, les ombres de branches et les reflets. Une surface
   légèrement beige convient si ses quatre sites Bayer restent exposés.
4. Prenez **8 niveaux éclairés** en changeant la vitesse. À chaque
   niveau, prenez deux photos d'affilée avec les mêmes réglages.
   Couvrez de la pénombre jusqu'à un aplat clair, en gardant de la marge
   dans tous les canaux. Réservez au moins une paire intermédiaire
   avant de regarder les résultats. Un ISO demande donc **24 RAW**.
   Pour une première séance, commencez par le plus bas ISO natif,
   ISO 1600 et ISO 6400. Une fois ces points exploitables, complétez
   les ISO intermédiaires qui seront couverts par la loi.

### Seuils de refus proposés pour l'assistant

| Étape | Condition pour retenir les données |
| --- | --- |
| Identité | Marque, modèle, mode, dimensions, motif CFA, réglages d'origine et niveaux noir/blanc cohérents. Les huit noirs et les aplats doivent être des captures différentes, identifiées par empreinte. Un groupe incompatible ou indécodable est refusé. |
| Noirs | Au moins 3 paires d'ajustement et 1 paire réservée. Pour chaque paire, estimer la variance temporelle par `Var(A − B) / 2` sur la zone Bayer centrale, puis prendre la médiane des paires d'ajustement comme variance de lecture. Écart relatif de chaque paire d’ajustement à cette valeur au plus 25 %. |
| Aplats | Au moins 6 niveaux distincts d'ajustement et 1 niveau réservé. Paires à même ISO, vitesse et ouverture. Par site, mesurer la dérive moyenne et l'uniformité de quatre sous-zones. Par tuile, contrôler la saturation à 95 % du signal utile, la dérive supérieure à 1 % et le rapport de texture après retrait d'un plan. |
| Couverture | Au moins 32 tuiles de 64 × 64 par site CFA et par niveau restants. Étendue des niveaux d'ajustement ≥ 20 % de la marge entre noir et blanc. Les niveaux réservés doivent tomber dans cette étendue. |
| Ajustement | Variance de lecture fixée par les noirs, pente strictement positive. Ajustement aux moindres carrés relatifs sur les médianes par niveau et erreur RMS relative ≤ 20 %. |
| Vérification | Écart relatif absolu médian de variance ≤ 25 % sur les niveaux éclairés réservés et sur les paires de noirs réservées, pour chacun des quatre sites. |

Un ISO qui échoue reçoit un motif précis. Les ISO passés et refusés
restent distincts dans le rapport. Une loi locale s'applique uniquement
au mode déclaré et à son domaine de signal et d'ISO qualifié. Les
coefficients et les contrôles historiques servent de témoins. Une
nouvelle séance indépendante doit confirmer le passage des seuils v1.
Ces seuils concernent la composante temporelle du bruit. Les différences
de deux prises effacent la partie fixe commune et ne qualifient pas à
elles seules le débruitage visuel.

### Préparer une séance avant la mesure des paires — 2 décembre 2026

La [référence de session](../../../tests/noise_bench/session.py) ouvre un dossier
non récursif, calcule le SHA-256 de chaque RAW local et demande au lecteur les
champs ci-dessous. `plan_session` permet de rejouer le même tri à partir de ces
champs. Le plan retourne la liste des fichiers (rôle, ISO et éventuel refus)
et, par ISO, les noms de chaque paire d'ajustement ou de réserve.

| Champ du lecteur | Convention |
| --- | --- |
| `make`, `model`, `format`, `mode` | Marque et boîtier comparés après retrait des espaces aux extrémités et sans distinction de casse. Format et mode sont les valeurs canoniques du schéma v1. Le mode CR3 provient des métadonnées du boîtier, y compris pour le C-RAW. |
| `dimensions_hw`, `bayer` | Hauteur et largeur visibles, avant orientation, et motif 2 × 2 à leur origine. |
| `black_dn`, `white_dn` | Quatre niveaux absolus par prise en ordre CFA, avec `0 ≤ noir < blanc ≤ 65535`. Tous les blancs doivent coïncider site par site à un ISO donné. Le noir peut varier entre prises. |
| `iso`, `sequence` | ISO entier de 25 à 409600. Ordre natif de capture ou date de prise incluant les sous-secondes si disponibles. Le nom départage deux ordres égaux. |
| `shutter`, `aperture` | Rationnels EXIF positifs `[numérateur, dénominateur]` sur 32 bits non signés, réduits avant comparaison. Vitesse en secondes et nombre d'ouverture. |
| `role`, `signal_dn` | Rôle `dark` ou `flat` confirmé par l'utilisateur, facultatif. En son absence, quatre moyennes signées après soustraction du noir dans la zone centrale décrite ci-dessous. Proposer noir si les quatre valeurs absolues sont au plus 20 DN, aplat sinon. Vérifier la proposition sur les aplats très sombres avant de lancer la qualification. |

1. Retirer les fichiers dont les métadonnées ou la géométrie sont invalides
   (`metadata_missing` ou `mosaic_unsupported`). Pour deux empreintes égales,
   garder la première prise dans l'ordre de capture et marquer les suivantes
   `duplicate_input`. La comparaison couvre aussi les noms ou ISO différents.
2. Refuser un dossier avec plusieurs identités boîtier, format, mode,
   dimensions ou CFA (`different_camera_or_mode`). Une incohérence des
   blancs à identité constante refuse seulement l'ISO concerné.
3. Pour chaque ISO et rôle, comparer les prises successives dans l'ordre
   de capture. Exiger vitesse et ouverture égales pour les deux prises,
   1/200 s pour les noirs et une seule ouverture pour tous les aplats de
   l'ISO. Un écart donne `exposure_drift`. Si les deux prises suivantes
   concordent, écarter seulement la première. Une dernière prise sans
   partenaire est signalée par `dark_count` ou `level_count`.
4. Réserver la dernière paire noire si au moins deux paires existent.
   Trier les niveaux éclairés par durée croissante et réserver le niveau
   médian inférieur, avec toutes ses paires, s'il y a au moins trois
   niveaux. L'affectation est fixée avant de mesurer le bruit. Un niveau
   inutilisable après mesure réduit la couverture. Les paires réservées
   gardent leur affectation.
5. Attendre au minimum trois paires noires d'ajustement, une noire réservée,
   six niveaux éclairés d'ajustement et un réservé. Vérifier ensuite les
   pixels avec `measure_pair`, puis ajuster avec `qualify_plane`. Le tri
   détecte les écarts EXIF et le contrôle de paire détecte les variations
   d'éclairage à réglages identiques.

Les [dix vecteurs synthétiques de parité](../../../tests/fixtures/noise-session-parity-v1.json)
fixent les exclusions, les regroupements et la séparation ajustement/réserve.
Le test de dossier vérifie l'empreinte sur les octets source et le traitement
d'un RAW illisible. Le lecteur cède au rapport uniquement les empreintes
calculées. Un fichier inaccessible avant hachage doit être signalé localement.

### Mesure d'une paire de mosaïques — 1er et 3 décembre 2026

La [référence Python](../../../tests/noise_bench/paired_cfa.py) reçoit deux
mosaïques visibles Bayer U16 de mêmes dimensions, dans l'orientation du
capteur. Le lecteur a déjà retiré les marges optiquement masquées et vérifié
le motif CFA et les métadonnées de la paire. Il fournit séparément le noir
et le blanc de chaque prise pour les quatre sites `(0,0), (0,1), (1,0),
(1,1)`, en ordre ligne puis colonne. Les limites sont en DN absolus,
avec `0 ≤ noir < blanc ≤ 65535`. Soustraire le noir du site à chaque prise
en flottants signés. Les valeurs sous le noir restent dans le calcul.

**Zone centrale.** Pour une mosaïque de largeur `W` et de hauteur `H`,
retenir les `w = floor(W/2)` colonnes et `h = floor(H/2)` lignes de
cellules Bayer complètes. Écarter la dernière ligne ou colonne impaire.
Dans ces coordonnées, avec origine `(0,0)` en haut à gauche, utiliser les
intervalles semi-ouverts `[floor(w/10), w − floor(w/10))` et
`[floor(h/10), h − floor(h/10))`. La même fenêtre s'applique aux quatre
sites. Elle doit avoir au moins deux cellules dans chaque direction.

**Paire noire.** Sur toute la zone centrale d'un site, prendre comme signal
la moyenne de `M = (A+B)/2`. Pour `D = A−B`, mesurer
`Σ (D − moyenne(D))² / (2 (N−1))`, où `N` est le nombre de cellules
de la zone. La variance nulle est refusée. Les tuiles et le retrait d'un
plan sont réservés aux aplats.

**Paire éclairée.** Procéder dans cet ordre sur chaque site.

1. Sur la zone centrale, calculer `s_A = moyenne(A)`, `s_B = moyenne(B)`
   et `s = (s_A+s_B)/2`. Les deux signaux doivent être strictement positifs.
2. Couper la zone centrale au milieu de chaque axe, à l'entier inférieur
   depuis son bord haut et gauche. Pour les quatre quadrants, mesurer
   la moyenne de `M` avant tout retrait de plan. Ajouter l'avertissement
   `quadrant_nonuniformity` si l'écart entre la plus forte et la plus faible
   dépasse `0,05 × s`.
3. Refuser une dérive `|s_A−s_B|/s > 0,01`. Aucun recalage d'intensité
   n'est appliqué aux prises. Conserver l'avertissement de quadrants en
   cas de refus par la dérive ou par la mesure des tuiles.
4. Parcourir les tuiles non chevauchantes de **64 × 64 cellules par site**
   depuis le coin haut gauche de la zone. Écarter les bandes incomplètes
   en bas et à droite. Rejeter une tuile dès qu'une prise contient un
   échantillon `≥ 0,95 × (blanc − noir)` après soustraction du noir.
   Refaire le contrôle de signal positif et de dérive sur chaque tuile.
5. Ajuster sur chacune des deux cartes `M` et `D` un plan indépendant
   `c + p x + q y` par moindres carrés, avec les axes de la tuile centrés
   sur `31,5`. Noter `E_M` et `E_D` les sommes des résidus au carré.
   Refuser si `E_D ≤ 0` ou si `4 E_M ≥ 2 E_D`.
   Chaque tuile restante contribue par son signal moyen `moyenne(M)`
   avant retrait du plan et sa variance temporelle
   **`E_D / (2 × (4096 − 3))`**. Les trois degrés de liberté retirés
   correspondent à la constante et aux deux pentes.
6. Si le site conserve au moins **32 tuiles**, calculer séparément
   la médiane des signaux et la médiane des variances temporelles
   en DN². Avec un nombre pair, prendre la moyenne des deux valeurs
   centrales. Ces deux médianes et le nombre de tuiles alimentent
   `qualify_plane`. Une dérive de 1 % passe et un écart de quadrants
   de 5 % exactement ne déclenche aucun avertissement. À 95 % du signal
   utile ou avec un rapport de texture égal à 2, la tuile est refusée.

Une paire est exploitable si les quatre sites passent. La sortie garde le
verdict de chaque site et remonte comme motif de la paire le premier refus
dans l'ordre CFA. Elle fournit la zone `[x,y,largeur,hauteur]` en cellules,
les deux statistiques par site et, pour les aplats, les nombres de tuiles
candidates, retenues et refusées par cause. En cas de refus, les deux
statistiques du site valent `null`. Les détails de l'aplat distinguent
`nonpositive_signal`, `mean_drift` et `insufficient_tiles`. Chaque
site contient un tableau `warnings`, vide pour les noirs et les sites
sans avertissement. Pour un aplat, `quadrant_nonuniformity` peut
accompagner des mesures valides ou un motif de refus. Les codes résumés
restent compatibles avec `noise-qualification-v1`. Une géométrie ou une
représentation non admise donne `mosaic_unsupported`. Une table de
niveaux invalide donne `metadata_missing`.

Les [23 vecteurs synthétiques de parité](../../../tests/fixtures/noise-paired-cfa-parity-v1.json)
décrivent les valeurs U16 par coefficients entiers, sans générateur
aléatoire. Ils fixent notamment les conventions de bord, les degrés de
liberté, la médiane et l'égalité aux seuils. Ils couvrent la mesure de la
paire, notamment un aplat accepté avec avertissement et deux aplats
encore refusés pour texture ou dérive. Les neuf vecteurs d'ajustement
existants couvrent l'étape suivante.

### Contrats de données pour le portage et le site

- [Rapport local v1](../../../packaging/noise-qualification-v1.schema.json)
  et [contribution v1](../../../packaging/noise-contribution-v1.schema.json)
  utilisent JSON Schema Draft 2020-12. Le validateur du rapport charge
  les deux fichiers ensemble pour résoudre les références relatives.
- Le formulaire #35 reçoit uniquement `ipr.noise.contribution`, version 1,
  UTF-8, **96 Kio maximum avant analyse**. Il refuse champs inconnus,
  clés dupliquées, nombres non finis, doublons d'ISO et plages de signal
  incohérentes. Le corps contient l'identité du boîtier et du mode,
  les quatre lois par ISO et leurs contrôles agrégés. Les noms de RAW,
  empreintes de fichiers, chemins, numéros de série, coordonnées GPS et
  notes libres ne font pas partie du paquet. Le firmware peut être inconnu.
- [Validateur de référence](../../../scripts/validate_noise_contribution.py)
  pour le service. Une contribution validée par le schéma entre en revue.
  Le paquet ne remplace pas la vérification de la provenance et des prises.
- [Cas de parité](../../../tests/fixtures/noise-qualification-parity-v1.json)
  pour le futur port C++. Ils prennent les statistiques issues des tuiles
  et vérifient la pente, la variance, la conversion normalisée et les refus.
  Le calcul Python de référence se trouve dans
  [qualification.py](../../../tests/noise_bench/qualification.py).

### Assistant de l'application — 2 décembre 2026

Le menu **Préférences → Qualifier le bruit d'un boîtier…** ouvre l'assistant.
Il rappelle les prises de vues, puis lit le dossier choisi. Il affiche le
plan par ISO et les fichiers écartés avec leur motif. **Mesurer et qualifier**
mesure les paires et ajuste les quatre sites de chaque ISO. Les deux étapes
sont annulables entre deux fichiers. Un ISO qualifié peut être enregistré
comme profil local. Le rapport et la contribution #35 s'exportent en JSON.
La fenêtre gère aussi les profils locaux : import, export, désactivation et
suppression. Elle liste les boîtiers du catalogue IPR.

Conventions de lecture et de mesure
([NoiseAssistant](../../../src/raw/NoiseAssistant.h),
[lecteur](../../../src/raw/RawDecoder.h)) :

- Le lecteur garde la mosaïque visible utilisée par le développement d'IPR.
  Les noirs sont ceux de la lecture du noir optique d'IPR, par couleur et
  ramenés aux quatre positions du motif. Le blanc vient de LibRaw.
- La vitesse et l'ouverture deviennent les rationnels qu'écrit un boîtier :
  `1/n` sous la seconde si `n` est entier, sinon en dixièmes réduits.
  L'ordre de prise est l'heure de prise à la seconde. Le nom départage
  deux prises de la même seconde. Le firmware reste inconnu.
- Le rôle noir/aplat est proposé par la moyenne des quatre sites dans la
  zone centrale, avant la planification.
- Un niveau éclairé de plusieurs paires prend, par site, la médiane des
  signaux et des variances de ses paires, et leur plus petit nombre de tuiles.
- Un niveau d'ajustement inutilisable à un site en est retiré, ce qui réduit
  la couverture. Un niveau réservé inutilisable garde son rôle et refuse le
  site. Une paire noire illisible ou de variance nulle refuse aussi le site.
- Le noir de la loi est la moyenne des noirs des prises mesurées de l'ISO.
  Le blanc retenu est le plus petit des quatre sites.
- Un ISO est qualifié quand ses quatre sites le sont. Sinon, ses motifs
  réunissent ceux des paires et des sites. Une séance annulée ne qualifie
  rien et n'est pas enregistrée.
- Chaque paire refusée est listée sous son ISO comme prise à refaire, avec
  la cause mesurée. Une dérive d'exposition, un manque de zones unies ou
  un fichier devenu illisible peuvent entraîner ce refus. Un écart de plus
  de 5 % entre quadrants est un avertissement : l'assistant compte, sous
  chaque ISO, les paires mesurées malgré un éclairage inégal, et le
  signale à côté de la cause pour une paire refusée.
- Une erreur interne pendant la lecture ou la mesure, par exemple un manque
  de mémoire, rend la main à l'étape précédente avec un message. Rien n'est
  enregistré et la séance peut être relancée.
- Le planificateur lit au plus quatre RAW à la fois, et la moitié des
  cœurs au plus. La mesure lit les paires une à une.

Les [tests de la chaîne](../../../tests/noise_assistant_test.cpp) génèrent
des séances synthétiques de loi connue, dont un niveau saturé et un fichier
devenu illisible. Ceux du [service](../../../tests/noise_qualification_service_test.cpp)
et de la [fenêtre](../../../tests/noise_qualification_qml_test.cpp) couvrent
les étapes, l'annulation et les profils. La validation sur une séance réelle
reste à faire ([issue #34](https://github.com/KimntexX/IPR/issues/34)).

**Essai à blanc sur le corpus existant, 2 décembre 2026.** Les 184 noirs
et les 15 aplats ISO 1600 du R6 Mark III du corpus colorimétrie ont été
réunis dans un dossier. La chaîne C++ les lit, les planifie et les mesure
en 122 s. Tous les ISO sont refusés. Seul ISO 1600 a des aplats, et ses
sept paires échouent aux seuils alors appliqués. Six dépassent l'écart
de 5 % entre quadrants et une dépasse la dérive de 1 %. Il reste donc
moins de six niveaux d'ajustement.
Les autres ISO n'ont que des noirs. Ce corpus précède le protocole v1 :
il faut de nouvelles prises pour qualifier le boîtier
([mémoire](../raw/noise-assistant-dry-run-v001-20261202T212431Z.json)).

### Rejeu des seuils sur les corpus historiques — 3 décembre 2026

Le [rapport de sensibilité](../analyses/analyse-bruit.md#476-sensibilité-des-seuils-de-lassistant-de-qualification--3-décembre-2026)
examine les deux boîtiers avec les mêmes paires réservées dans toutes
les variantes. L’écart global entre quadrants décrit l’uniformité de
l’éclairage. Un gradient stable peut coexister avec une bonne mesure
locale de la variance. Le 3 décembre, l'utilisateur a validé le passage
du refus à un avertissement au-delà de 5 %. La référence Python applique
cette décision. La dérive reste limitée à 1 % sur la zone centrale et
par tuile. Il faut toujours six niveaux éclairés d'ajustement plus un
niveau réservé, et les mesures réservées gardent leurs propres contrôles.
Une séance indépendante reste nécessaire pour valider cette évolution.

Le nom `paired-cfa-v1` désigne la qualification, avec les mêmes
mesures et le même ajustement. Les vecteurs de la mesure de paire
identifient la nouvelle règle par `paired-cfa-v1/pair-measurement-v2`.
L'avertissement est un diagnostic par paire et par site, destiné à
l'assistant. Le rapport local et le paquet de contribution gardent
leur schéma et leur identifiant `paired-cfa-v1`.
