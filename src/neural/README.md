# Module neuronal RAW — intégration bêta-1

État au 11 novembre 2026 : service CFA raccordé sur `patch_noise_cfa`, préférence
désactivée par défaut, force et identifiant dans la recette, installation du modèle
vérifiée par SHA-256. Le réseau reste un candidat en qualification ; aucune
livraison dans `dev` n'est implicite. Les graphes de contrôle ne sont pas des
modèles de débruitage.

## Contrat avec le développement RAW

`BayerPlanes` contient quatre plans contigus **R, G1, G2, B**, chacun de
`width × height` flottants. Les dimensions sont celles des plans, pas celles de
la mosaïque. Les valeurs signées et supérieures à un sont conservées. Le
diviseur de normalisation et les coefficients `a`, `b` proviennent du RAW et
du catalogue de bruit : aucune constante propre au R6 III dans le module.

Le modèle reçoit `planes` et `sigma`, chacun de forme `[1,4,H,W]`, et retourne
`corrected` dans les mêmes unités. La moyenne 5 × 5 de l'observation exclut les
positions hors image, comme `avg_pool2d(count_include_pad=False)` du banc Python.
Cette carte est calculée une seule fois sur l'image complète, avant tuilage.
Chaque tuile comprend un cœur de 1024 cellules et une marge de 192 ; les
positions extérieures sont réfléchies sans répéter le pixel de bord. Seul le
cœur est recopié, sans moyenne entre tuiles. La sortie garde les dimensions
d'origine, y compris si elles ne sont pas multiples de huit.

La force appartient à `[0,1]`. Zéro copie exactement la source sans charger le
modèle ni exiger une loi de bruit ; les autres valeurs interpolent la prédiction.
Une annulation retourne un statut et aucune image partiellement corrigée.
Le callback est consulté avant et après chaque inférence, pas pendant un appel
ONNX : le délai d'annulation comprend donc au plus une inférence de tuile.

## Dépendance facultative

Le module compile sans ONNX Runtime. `IPR_ENABLE_ONNX_RUNTIME=ON` active le
runtime ; sous Windows, `IPR_NEURAL_DIRECTML=ON` essaie DirectML puis le CPU.
`engine()` rapporte le fournisseur sélectionné après le premier traitement.
Le chargement est paresseux ; un modèle absent ne perturbe pas la force zéro.
Les appels d'une même session sont sérialisés. Aucun téléchargement implicite
au lancement de l'application ou lors de la configuration CMake.

Acquisition explicite des paquets officiels épinglés :

```powershell
python scripts/neural_assets.py runtime --output build-patch_noise-neural/runtime
```

Le manifeste `packaging/neural-runtime.json` fixe les URLs et SHA-256.
La dépendance DirectML possède ses propres conditions Microsoft, distinctes
de la licence MIT d'ONNX Runtime ; leurs textes sont conservés sous `licenses/`.
DirectML.dll doit accompagner onnxruntime.dll ; le pilote seul ne remplace pas
cette dépendance du paquet. Aucun toolkit CUDA n'est requis pour cette voie.

Le modèle d'environ 33 Mo reste hors Git. Le manifeste
`packaging/neural-model.json` épingle l'identifiant et l'empreinte du candidat ;
l'acquisition distante reste refusée tant que l'URL de release manque. Un
chemin local peut être fourni directement à `SessionOptions` en développement.

## Banc autonome

Le sous-répertoire possède un point d'entrée CMake utilisable sans Qt et sans
le moteur historique du worktree :

```powershell
cmake -S src/neural -B build-patch_noise-neural/check -DBUILD_TESTING=ON
cmake --build build-patch_noise-neural/check
ctest --test-dir build-patch_noise-neural/check --output-on-failure
```

Pour le runtime, fournir `IPR_ENABLE_ONNX_RUNTIME`, `IPR_ONNXRUNTIME_ROOT` et
`IPR_DIRECTML_ROOT`. Le générateur `tests/make_neural_identity.py` produit deux
graphes ONNX : identité et, avec `--filter`, moyenne spatiale suivie d'une
soustraction de sigma. Les variables `IPR_NEURAL_TEST_MODEL` et
`IPR_NEURAL_SPATIAL_TEST_MODEL` les raccordent aux tests. Le second vérifie
réellement la cohérence du voisinage et de la carte sigma entre tuiles.

Qualification locale : GCC 13.1 / MinGW, C++17 ; le SDK DirectML demande
`-D_Maybenull_=` pour son annotation SAL absente de ce SDK MinGW. Cette option
n'est pas imposée à la construction MSVC, validée ensuite par Claude sans ce
drapeau. Sur une vraie vue ISO 6400, Claude mesure une erreur maximale
ONNX/PyTorch d'environ 7,5e-8 CPU et 6,0e-8 DirectML. Les autres ISO, les scènes
réelles et les ressources pleine définition restent des qualifications partielles.

## Préférences, recettes et installation

La préférence « Autoriser le débruitage IA (U-Net) » est désactivée par défaut.
Elle ne lance aucun traitement et ne modifie aucune photo. Les clés INI sont
`neural/enabled` et `neural/modelPath` ; il n'y a plus de force globale.
Le chemin local peut aussi être fourni par `IPR_NEURAL_MODEL`. Sinon le service
lit `<appdir>/models/<model_id>.onnx`.

Le panneau Réduction du bruit expose « Débruitage IA » par photo et une intensité
0–100, initialisée à 50 à l'activation. Les prises non éligibles affichent une
case grisée et la raison renvoyée par le service. Le calcul affiche
« Débruitage IA en cours… » et conserve l'image précédente.

La recette contient `neuralStrength` et `neuralModelId` seulement lorsque le
réseau s'est réellement appliqué. Le callback du service confirme ce fait ;
une abstention supprime l'IA de la recette et affiche sa raison. Les recettes
anciennes et les nouvelles photos sont désactivées par défaut. Les réglages
IA suivent le copier/coller et l'historique. Une recette enregistrée avec un
ancien modèle (décision du 12 novembre 2026) se développe avec le modèle installé, à
la même force ; l'éditeur l'annonce (« Débruitage IA mis à jour ») et la recette
prend le nouvel identifiant au prochain enregistrement. L'export par lot fait de même.

Lorsque l'IA est confirmée, la luminance classique et la barre commune sont
grisées ; le rendu ignore la luminance classique sans effacer sa valeur. La
couleur reste disponible. À l'arrêt de l'IA, la valeur classique reprend effet.
Une révocation de l'autorisation ne modifie pas le rendu déjà affiché ; elle
interdit de nouvelles activations et inférences. Une recette non appliquée lors
d'une ouverture ultérieure ne sera pas réenregistrée comme appliquée.

Un changement explicite d'activation ou de force sur l'image ouverte redéveloppe
le RAW. Le cache distingue la force et le modèle ; le raccourci DCP ne réutilise
pas un signal débruité pendant une transition. Le préchargement spéculatif est
suspendu lorsque le neuronal est autorisé. L'annulation est rattachée à la factory
au moment du chargement ; les exports pleine résolution et par lot utilisent cet
étage. Le catalogue de cette bêta-1 concerne le R6 Mark III. La balance automatique
empruntant encore un chemin qui peut ignorer cet étage, son association au
neuronal est temporairement refusée explicitement.

`IPR_NEURAL_MODEL` est disponible en CMake même sans les tests. L'installation
vérifie le SHA-256 et copie le modèle sous son identifiant. Le lanceur CI accepte
`--neural-sdk-dir <SDK> --neural-model <ONNX>` : il transmet les chemins CMake et
les répertoires de DLL, sans téléchargement implicite ni dépendance obligatoire
pour les autres constructions.

Sources : [paquets C++ officiels](https://onnxruntime.ai/docs/get-started/with-cpp),
[contraintes DirectML](https://onnxruntime.ai/docs/execution-providers/DirectML-ExecutionProvider.html).

## Segmentation d'objets (B5)

`ObjectSegmenter` analyse une photo une fois (encodeur), puis répond à chaque
invite (décodeur) : clics, masque d'entrée, ou les deux. Les quatre propositions
gardent les logits **bruts** : SAM les agrandit avant de les borner, et seule la
copie renvoyée comme masque précédent est bornée à ±32 (comme
`SAM2ImagePredictor`).

`GesturePrompt` transforme un geste (zone peinte ou tracée) en invite :
recadrage autour du geste (`gestureArea`), vue 1024 × 1024 avec bords étendus,
masque grossier en logits, points d'ancrage par éloignement maximal à
l'intérieur et autour, variante « masque affaibli ». `gestureMask` ramène la
réponse à la photo. La construction est celle du banc de détourage guidé de
Codex (`patch_detection`) : `tests/detection/make_gesture_prompt_reference.py`
importe ce banc en lecture seule, écrit les cas et les empreintes de ses
sources, et `gesturePromptReference` vérifie l'identité de la vue, du masque
d'entrée, des points et du masque final.

Dans l'application, `SegmentationService` (`src/editor/SegmentationModel`)
porte le segmenteur et le cache des analyses (64 Mio, quatre photos). La
préférence « Autoriser la détection d'objets (IA) » (`segmentation/enabled`)
est désactivée par défaut et n'analyse rien d'elle-même ; le volet indique le
moteur (DirectML ou CPU) après la première analyse. Le modèle livré est décrit
par `packaging/segmentation-model.json` (identifiant et SHA-256 de l'encodeur
et du décodeur, contrat d'entrées et de sorties) et installé sous
`<appdir>/models/<id>-encoder.onnx` et `-decoder.onnx` ; ses empreintes sont
vérifiées au premier usage, hors du fil de l'interface. Le modèle de la bêta
est `sam21-tiny-ipr-2718-step8192` (SAM 2.1 tiny, têtes adaptées par Codex,
graine 2718, 8 192 pas ;
[preuve](https://github.com/KimntexX/IPR/blob/2ad7986d97f36341e0c610c692e4674c3bf23eab/docs/validation/raw/b5-beta-adapted-sam-onnx-v001-20261128T094133Z.json)).
À la construction, `-DIPR_SEGMENTATION_MODEL_DIR=<dossier>` (fichiers
`encoder.onnx` et `decoder.onnx`) vérifie les empreintes du manifeste et copie le
modèle sous son identifiant, à côté de l'exécutable et dans l'installation. Un
dossier de développement (clé INI `segmentation/modelDir` ou variable
`IPR_SEGMENTATION_MODEL_DIR` à l'exécution) remplace le modèle livré, annoncé
comme non vérifié. Inférence sur au plus
8 fils, un fil laissé à l'interface.
