# Prototype interactif de sélection B5

Ce prototype permet d'essayer SAM 2.1 tiny au clic. Il est distinct d'IPR et de
l'[annotateur manuel](annotateur-segmentation.md) : ses résultats sont des
prédictions, jamais de nouvelles vérités de référence. Il ne modifie ni les
photos, ni leurs masques manuels, et n'entraîne aucun réseau.

## Ouvrir le prototype

Dans le worktree `patch_detection`, ouvrir
`build-patch_detection/Start-B5-Selection.cmd`. Il démarre ou retrouve le service
local et ouvre le navigateur. Le lien n'est utilisable que sur ce PC.
Les sept objets annotés de développement sont proposés ; la réserve est refusée.
L'annotateur reste accessible par son propre lanceur `Start-B5-Annotation.cmd`.

Commande équivalente depuis le worktree :

```powershell
powershell.exe -NoProfile -File tests/start_segmentation_bench.ps1 -Mode review -Catalog build-patch_detection/received-human-manifest-v001.json -OutputDirectory C:/Users/victo/Documents/Projet/Programmation/IPR/tests/image/segmentation-reviews/b5 -Checkpoint build-patch_detection/models/sam2.1_hiera_tiny.pt -ModelSha256 7402e0d864fa82708a20fbd15bc84245c2f26dff0eb43a4b5b93452deb34be69 -OpenBrowser
```

Le service écoute sur `127.0.0.1` avec un jeton local ; aucune photo ne part
sur Internet. Le modèle est chargé seulement au premier choix de photo, sur
CPU à huit threads en F32. Ce premier chargement prend quelques secondes.
Les clics suivants réutilisent l'analyse de l'image ; une seule image est
gardée en cache. Fermer l'onglet n'arrête pas le service. Son PID et ses journaux
se trouvent dans `build-patch_detection/review-latest.json` et `review-ready-*`.

## Essayer une sélection

1. Choisir une photo et lire l'objet voulu, par exemple « Humain » pour la
   personne entière. Attendre « Photo prête ».
2. Cliquer dans l'objet avec **+ Ajouter à l'objet (P)**. Trois propositions
   apparaissent ; l'une est suggérée par le score du modèle.
3. Cliquer sur la vignette qui correspond à l'objet souhaité. Le masque cyan
   s'affiche sur la grande photo. **Le score n'est pas un pourcentage de fiabilité** :
   une proposition moins bien classée peut mieux correspondre à votre intention.
4. Si le masque prend seulement un vêtement, ajouter un clic positif sur le
   visage ou une autre partie de la personne. Pour retirer une zone indésirable,
   choisir **− Exclure (N)**, ou faire **Maj+clic** sur cette zone.
5. Les trois propositions sont recalculées après chaque modification. Rechoisir
   au besoin la bonne vignette. Le choix précédent est utilisé comme un
   masque d'entrée lorsque **Affiner la proposition choisie au prochain clic**
   est coché : ses sorties intermédiaires sont réinjectées, avec les clics.
6. **Annuler le clic (Ctrl+Z)** retire le dernier point ; **Recommencer** efface
   tous les clics. Un négatif seul ne déclenche pas de sélection : il faut au
   moins un positif. Le maximum est de 32 clics.

Pour un sujet ambigu, **Encadrer la zone (C)** permet de tracer un rectangle
autour de l'objet avant de cliquer dedans. Le cadre guide le réseau ; il ne
coupe pas strictement les pixels hors du rectangle. **Retirer le cadre** le
supprime. Recommencer efface aussi le cadre. Un cadre seul ne lance pas de
prédiction dans ce prototype : ajouter au moins un clic positif.

Le raffinement est activé par défaut et conserve les sorties intermédiaires
de la proposition choisie, pas seulement son masque binaire. Décocher la case
permet de repartir des clics et du cadre seuls. Annuler un clic ou changer de
cadre repart aussi de ces indications, pour ne pas conserver une correction
qu'on vient d'annuler. Après une série de clics très rapide, si aucun résultat
récent n'était disponible, le prochain calcul peut repartir des indications
seules. Les fichiers d'essai consignent le cadre et la réutilisation effective.

Ces aides sont disponibles pour préparer les annotations, sans gain universel
de qualité encore démontré. Le recadrage/réencodage local reste à étudier.

Les points positifs sont blancs, les négatifs roses. **Déplacer (V)** fait
glisser l'image ; les boutons de zoom et **Ajuster** règlent l'affichage.
« 100 % de l'analyse » correspond aux pixels de l'aperçu d'analyse, dont le
grand côté est au plus 1 024 pixels, pas aux pixels du fichier original.

## Comparer puis enregistrer un essai

La référence manuelle est cachée au départ. Cocher **Comparer à la référence
manuelle** pour afficher son masque vert, les incertitudes orange, l'IoU de
surface et le F de frontière du masque choisi. Ces métriques sont des
comparaisons de développement sur les annotations disponibles, pas une
validation indépendante. Le fait de consulter la référence est conservé
dans la session, même après de nouveaux clics.

**Enregistrer cet essai** crée un dossier dans
`tests/image/segmentation-reviews/b5` du dépôt principal, avec :

- `prediction-analysis.png`, le masque prédit à la taille d'analyse ;
- `review.json`, les clics, le choix, les scores, les durées, les versions et
  empreintes, ainsi que l'éventuelle consultation de la référence.

Ce dossier est séparé de `tests/image/annotations/b5`. Ne pas mélanger ces
prédictions avec les masques manuels pour un apprentissage. Un essai enregistré
n'est pas appliqué à l'image dans IPR et ne constitue pas un export de production.

Pour préparer les données du futur modèle, utiliser ensuite le
[prototype de corpus](constituer-corpus-segmentation.md). Il permet d'importer
une proposition comme brouillon, de la corriger à la définition originale et
de la relire avant toute admission dans un export d'apprentissage.
Les écritures ajoutent des dossiers uniques ; aucun fichier existant n'est écrasé.

## Limites et contrôles

Le temps affiché de réponse mesure l'appel du modèle ; l'affichage, l'encodage
des superpositions et le transport local s'ajoutent. Il n'est pas une mesure
de latence d'IPR. Un changement de photo invalide les anciennes réponses ; les
requêtes de clics portent une révision pour refuser les arrivées hors ordre.
Le calcul CPU déjà engagé n'est pas interrompu au milieu d'un noyau : son
résultat peut être ignoré, sans revendiquer l'annulation fine prévue pour D3.

Le prototype est testé sous Windows/Edge, avec doubles de test puis vrai SAM.
Les coordonnées après transformations photographiques d'IPR, ONNX/DirectML et
les autres OS restent hors de ce jalon. Les sept objets ne qualifient pas D2.
Le [rapport de détection](../analyses/analyse-detection.md) conserve les preuves.
