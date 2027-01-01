# Annoter les objets de référence pour B5

Cet outil de banc est séparé d'IPR. Il sert à tracer ce qui doit être sélectionné,
sans afficher les prédictions d'un modèle. Il ne lance aucun entraînement et ne
modifie jamais la photo. [Protocole](../protocols/protocole-detection.md),
[rapport](../analyses/analyse-detection.md).

## Démarrer et retrouver les données

Dans le worktree `patch_detection`, le lanceur local est
`build-patch_detection/Start-B5-Annotation.cmd`. Il ouvre l'annotateur dans le
navigateur. Le service écoute uniquement sur `127.0.0.1`, avec un jeton local ;
aucun compte, poids ou accès Internet n'est nécessaire pour annoter.
Le lien du navigateur n'est pas une URL publique et ne fonctionne que sur ce PC.

La commande équivalente, depuis le worktree, est :

```powershell
powershell.exe -NoProfile -File tests/start_segmentation_bench.ps1 -Catalog build-patch_detection/annotation-catalog-v002.json -OutputDirectory C:/Users/victo/Documents/Projet/Programmation/IPR/tests/image/annotations/b5 -OpenBrowser
```

Le serveur existant est réutilisé quand catalogue et dossier de sortie correspondent.
Le dossier `tests/image/annotations/b5` du dépôt principal conserve les références
manuelles et une copie du catalogue. **Ce dossier n'est pas un cache de build :
il faut le préserver et le sauvegarder.** Les révisions sont ajoutées, jamais
écrasées ; les images originales restent à leur emplacement.
Le fichier `build-patch_detection/annotation-latest.json` indique le PID du
service pour l'arrêter après usage ; fermer l'onglet ne l'arrête pas.

## Première prise en main : quelques objets

Commencer par cinq objets du lot **development**, pas par toute la série.
Choisir des cibles sans ambiguïté et nommer précisément ce qui appartient à
l'objet : « personne entière » diffère de « pull ». Une image peut contenir
plusieurs objets de référence : choisir « Nouvel objet » pour chacun.

1. Choisir une photo, nommer l'objet et renseigner sa difficulté.
2. Avec **Contour à remplir (G)**, cliquer autour de l'objet. **Entrée** ferme
   et remplit le contour ; **Échap** annule le contour en cours.
3. Avec **Pinceau objet (F)**, compléter le vert. **Effacer / fond (B)** retire
   les débordements ou ouvre les espaces entre des parties de l'objet.
4. Avec **Bord incertain (U)**, marquer en orange uniquement les pixels dont
   l'appartenance est réellement ambiguë. Ne pas cacher systématiquement tous
   les bords difficiles : la proportion incertaine est conservée dans les données.
5. Avec **Clic dans l'objet (P)**, placer au moins un point que le modèle recevra.
   **Clic dans le fond (N)** ajoute une exclusion facultative. Les clics positifs
   doivent tomber dans le vert, les négatifs dans le fond, jamais dans l'orange.
6. Vérifier la référence à un zoom adapté, cocher **Contour complet vérifié**,
   puis **Sauvegarder** ou **Ctrl+S** (Cmd+S sur macOS).

Le masque visible est vert pour l'objet, transparent pour le fond et orange
pour l'incertitude. Une source avec ICC est convertie vers sRGB ; elle est
orientée comme dans le banc et transmise localement sans recompression avec
perte. Le masque enregistré garde la taille originale orientée, jusqu'à 40 Mpx.
Le raster du fichier est calculé à partir des gestes ; l'aperçu du pinceau peut
différer légèrement à sa limite d'un pixel. Marquer les véritables ambiguïtés
et conserver les gestes permet une relecture et une reprise.

## Navigation, historique et reprise

- **Ajuster** affiche toute la photo ; **100 %** montre un pixel par pixel.
  Les boutons +/− règlent le zoom. **Déplacer (V)** permet de faire glisser la vue.
- **Ctrl+Z** annule le dernier geste ou clic ; dans un champ de texte, l'annulation
  habituelle du texte est conservée. Une modification décoche la vérification.
- Une sauvegarde sans case cochée conserve un **brouillon**, même sans clic positif.
- Changer de photo ou d'objet sauvegarde les changements en brouillon. Un contour
  non fermé doit d'abord être terminé ou annulé pour éviter une perte silencieuse.
- « Objet existant » recharge la dernière révision d'un objet. Une révision
  plus récente en brouillon retire cet objet de l'export tant qu'il n'est pas
  déclaré terminé à nouveau.
- Fermer l'onglet avec des modifications non sauvegardées déclenche l'avertissement
  du navigateur. L'outil n'a pas encore de rétablissement Ctrl+Maj+Z ; les révisions
  déjà sauvegardées restent intactes sur disque.

Le service refuse une source modifiée depuis son ouverture, un masque hors
budget ou un clic incompatible avec une référence déclarée complète. Les
écritures incomplètes ne sont pas publiées comme révisions utilisables : le JSON
de chaque révision est écrit en dernier. La modification concurrente d'un même
objet depuis plusieurs serveurs n'est pas qualifiée ; utiliser le lanceur commun.

## Exporter vers le banc

**Exporter les objets terminés · développement** crée un nouveau JSON horodaté qui référence les
dernières révisions **terminées**, avec leurs masques, clics, empreintes,
boîtiers et séances. Les brouillons ne deviennent pas des références de qualité.
La vérification personnelle de l'opérateur n'est pas une relecture indépendante.
Le bouton de réserve produit un fichier séparé ; il ne déclenche aucune évaluation.

Le catalogue propose 75 photos de développement et 20 de réserve, regroupées
en 38 et 10 séances. Cette répartition vient des métadonnées ; vérifier encore
les séances liées et la diversité des objets avant de figer une évaluation.
Deux grands panoramas de 95,7 Mpx sont écartés du choix initial pour borner la RAM.
Les séances déjà examinées dans le pilote restent en développement.

Un manifeste contenant la réserve est **refusé par défaut** par
`tests/click_segmentation.py`. Le drapeau `--allow-reserve` est réservé à
l'évaluation finale convenue, après fixation des paramètres. Ne pas l'activer
pour essayer des variantes. Le traitement ne montre pas les prédictions pendant
l'annotation, y compris pour la réserve.

Une fois la prise en main confirmée, répartir environ cent objets entre les
difficultés et les séances. Ce premier lot sert à comparer les approches ; sa
taille ne suffit pas à déclarer un futur entraînement depuis zéro qualifié.

Pour le corpus d'apprentissage décidé le 16 novembre, utiliser désormais le
[guide de constitution du corpus](constituer-corpus-segmentation.md) et son
lanceur dédié. Il ajoute intention, catégories, correction d'une proposition,
relecture humaine, inventaire des objets par photo et séparation apprentissage /
validation / test. Les références historiques de ce comparatif restent intactes.
