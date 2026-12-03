# Revue des messages affichés dans IPR

30 novembre 2026 · P7 · Référence `dev` (`708137c`).

Première passe statique sur les erreurs, avertissements, refus et états visibles. **414 occurrences** sont inventoriées, avec **108 réécritures ou harmonisations**. Les autres formulations sont proposées telles quelles. Les passages qui composent leurs messages à l’exécution nécessitent une revue dans l’IHM.

## Choix à relire en priorité

- **IA.** Identifier la cause réelle avant d’afficher l’action à entreprendre. Distinguer modèle absent, photo incompatible, loi estimée, ressources et calcul interrompu.
- **Histogramme.** Employer « Exposition » avec une valeur signée en EV. Les bandes de luminance décrivent l’aperçu et donnent des repères de lecture.
- **Ouverture.** Indiquer si l’aperçu du boîtier est déjà visible et quel développement se poursuit. Si une modification RAW échoue, dire quel rendu reste affiché.
- **Export et assemblage.** Nommer l’étape et préciser la cause exploitable, comme le manque d’espace dans le dossier temporaire.

## Application — 3 décembre 2026

Les principes ci-dessus ont été validés par l'utilisateur le 3 décembre, et les 108 réécritures
appliquées sur `dev` (branche `patch_messages`). Les textes ont été retrouvés par leur contenu, car
le découpage d'`ImageEditor` et P5 les avaient déplacés depuis `708137c`. Trois propositions ont été
adaptées à la forme actuelle du texte :

- l'infobulle de l'histogramme garde son retour à la ligne initial ;
- l'avertissement du profil d'objectif garde son espace finale, car ces avertissements se suivent ;
- la note sur le boîtier non qualifié garde le renvoi vers *Préférences → Qualifier le bruit d'un boîtier…*.

Pour les lignes « détail au journal », `UserMessage::logged` écrit le texte technique d'origine
dans le journal et renvoie la phrase traduite. L'anglais de ces phrases suit le vocabulaire
de la traduction de Codex (P5).

## Messages composés à l’exécution

Préférences RAW, Masques, Retouche, Assemblage et le bandeau d’ouverture affichent aussi des motifs transmis par le moteur. Afficher une phrase traduisible liée à l’opération et conserver le diagnostic détaillé dans le journal. Vérifier en particulier les chemins de refus ONNX Runtime, LibRaw et Qt. Les dialogues natifs de l’OS suivent la langue du système.

Chaque remplacement conserve les paramètres Qt (`%1`, `%n`) et les pluriels. Les messages composés doivent être relus dans leur fenêtre après application.

### Repères pour les contrôleurs E5 — 1er décembre 2026

L'inventaire ci-dessous reste référencé sur `708137c`. Appliquer les propositions
de redressement aux emplacements suivants sur le palier E5 (`7a0cf75`).

| Entrée de l'inventaire | Emplacement dans E5 | Contexte Qt |
| --- | --- | --- |
| Image en cours de chargement | `src/editor/GeometryControls.cpp:110` | `GeometryControls` |
| Trop peu de lignes pour la correction | `src/editor/GeometryControls.cpp:120` | `GeometryControls` |
| Lignes incohérentes | `src/editor/GeometryControls.cpp:123` | `GeometryControls` |
| Pas assez de lignes droites | `src/editor/GeometryControls.cpp:127` | `GeometryControls` |
| Proposition de redressement et nombre de lignes | `src/editor/GeometryControls.cpp:131` | `GeometryControls` |

Le nom généré « Masque %1 » vient de `src/editor/MaskControls.cpp:47` sous
le contexte `MaskControls`. Conserver cette formulation. Le message sur
les retouches laissées sans effet est émis par le rendu dans
`src/editor/imageeditor.cpp:446` sous le contexte `ImageEditor`.

## Rendu, recettes et fichiers

| Emplacement | Contexte | Texte actuel | Proposition | Action |
| --- | --- | --- | --- | --- |
| [ColorPipeline.cpp:18](../../src/core/ColorPipeline.cpp#L18) | Motif remonté | L'image source est vide. | L'image source est vide. | Conserver |
| [ColorPipeline.cpp:28](../../src/core/ColorPipeline.cpp#L28) | Motif remonté | Impossible de convertir l'image en RGBA flottant. | IPR n’a pas pu préparer le rendu couleur de cette image. Les détails sont dans le journal. | Reformuler si affiché. Détail au journal |
| [ColorPipeline.cpp:56](../../src/core/ColorPipeline.cpp#L56) | Motif remonté | Impossible de convertir l'image vers Rec.2020 linéaire. | IPR n’a pas pu préparer le rendu couleur de cette image. Les détails sont dans le journal. | Reformuler si affiché. Détail au journal |
| [ColorPipeline.cpp:146](../../src/core/ColorPipeline.cpp#L146) | Motif remonté | L'image source contient des valeurs non finies. | IPR n’a pas pu préparer le rendu couleur de cette image. Les détails sont dans le journal. | Reformuler si affiché. Détail au journal |
| [ColorPipeline.cpp:172](../../src/core/ColorPipeline.cpp#L172) | Motif remonté | Les données RAW RGB linéaires sont invalides. | IPR n’a pas pu préparer le rendu couleur de cette image. Les détails sont dans le journal. | Reformuler si affiché. Détail au journal |
| [ColorPipeline.cpp:189](../../src/core/ColorPipeline.cpp#L189) | Motif remonté | La compression de gamut attend une image RGBA linéaire finie. | IPR n’a pas pu préparer le rendu couleur de cette image. Les détails sont dans le journal. | Reformuler si affiché. Détail au journal |
| [ColorPipeline.cpp:198](../../src/core/ColorPipeline.cpp#L198) | Motif remonté | La conversion de sortie a produit des valeurs non finies. | IPR n’a pas pu préparer les couleurs de cette image. Les détails sont dans le journal. | Résumé à l’écran, détail au journal |
| [ColorPipeline.cpp:364](../../src/core/ColorPipeline.cpp#L364) | Motif remonté | La balance température/nuance attend une image RGB flottante. | La balance température/nuance attend une image RGB flottante. | Conserver |
| [ColorPipeline.cpp:371](../../src/core/ColorPipeline.cpp#L371) | Motif remonté | La température et sa référence doivent être comprises entre 2000 et 50000 K, et la nuance entre -150 et 150. | La température et sa référence doivent être comprises entre 2000 et 50000 K, et la nuance entre -150 et 150. | Conserver |
| [ColorPipeline.cpp:416](../../src/core/ColorPipeline.cpp#L416) | Motif remonté | L'image de travail est vide. | L'image de travail est vide. | Conserver |
| [ColorPipeline.cpp:422](../../src/core/ColorPipeline.cpp#L422) | Motif remonté | L'image de travail doit être en RGBA flottant 32 bits. | IPR n’a pas pu préparer le rendu couleur de cette image. Les détails sont dans le journal. | Reformuler si affiché. Détail au journal |
| [ColorPipeline.cpp:427](../../src/core/ColorPipeline.cpp#L427) | Motif remonté | L'image de travail n'est pas en Rec.2020 linéaire. | IPR n’a pas pu préparer le rendu couleur de cette image. Les détails sont dans le journal. | Reformuler si affiché. Détail au journal |
| [ColorPipeline.cpp:432](../../src/core/ColorPipeline.cpp#L432) | Motif remonté | L'image de travail contient des valeurs non finies. | IPR n’a pas pu préparer le rendu couleur de cette image. Les détails sont dans le journal. | Reformuler si affiché. Détail au journal |
| [ColorPipeline.cpp:443](../../src/core/ColorPipeline.cpp#L443) | Motif remonté | Impossible de quantifier l'image de travail. | Impossible de quantifier l'image de travail. | Conserver |
| [ColorPipeline.cpp:461](../../src/core/ColorPipeline.cpp#L461) | Motif remonté | Impossible de convertir l'image sRGB au format demandé. | Impossible de convertir l'image sRGB au format demandé. | Conserver |
| [ImageExporter.cpp:58](../../src/core/ImageExporter.cpp#L58) | Motif remonté | Impossible de créer le fichier DNG. | Impossible de créer le fichier DNG. | Conserver |
| [ImageExporter.cpp:115](../../src/core/ImageExporter.cpp#L115) | Motif remonté | Impossible d'écrire les métadonnées DNG. | IPR n’a pas pu enregistrer le fichier. Vérifiez le format et la destination. Les détails sont dans le journal. | Reformuler si affiché. Détail au journal |
| [ImageExporter.cpp:134](../../src/core/ImageExporter.cpp#L134) | Motif remonté | Impossible d'écrire les pixels DNG. | Impossible d'écrire les pixels DNG. | Conserver |
| [ImageExporter.cpp:145](../../src/core/ImageExporter.cpp#L145) | Motif remonté | Impossible de terminer l'écriture du DNG. | IPR n’a pas pu enregistrer le fichier. Vérifiez le format et la destination. Les détails sont dans le journal. | Reformuler si affiché. Détail au journal |
| [ImageExporter.cpp:248](../../src/core/ImageExporter.cpp#L248) | État ou détail transmis | Échec de l'export : aucun nom de fichier disponible. | Échec de l'export : aucun nom de fichier disponible. | Conserver |
| [ImageExporter.cpp:251](../../src/core/ImageExporter.cpp#L251) | État ou détail transmis | Image exportée (DNG linéaire) : %1 | Image exportée (DNG linéaire) : %1 | Conserver |
| [ImageExporter.cpp:255](../../src/core/ImageExporter.cpp#L255) | État ou détail transmis | Échec de l'export (publication de %1) : %2 | Échec de l'export (publication de %1) : %2 | Conserver |
| [ImageExporter.cpp:258](../../src/core/ImageExporter.cpp#L258) | État ou détail transmis | Échec de l'export : noms occupés par un autre processus, réessayez. | Échec de l'export : noms occupés par un autre processus, réessayez. | Conserver |
| [ImageExporter.cpp:273](../../src/core/ImageExporter.cpp#L273) | État ou détail transmis | Échec de l'export (création du temporaire) : %1 | Échec de l'export (création du temporaire) : %1 | Conserver |
| [ImageExporter.cpp:281](../../src/core/ImageExporter.cpp#L281) | État ou détail transmis | Échec de l'export %1 : %2 | Échec de l'export %1 : %2 | Conserver |
| [ImageExporter.cpp:301](../../src/core/ImageExporter.cpp#L301) | État ou détail transmis | Échec de l'export (création du temporaire) : %1 | Échec de l'export (création du temporaire) : %1 | Conserver |
| [ImageExporter.cpp:314](../../src/core/ImageExporter.cpp#L314) | État ou détail transmis | Échec de l'export DNG : %1 | Échec de l'export DNG : %1 | Conserver |
| [ImageExporter.cpp:322](../../src/core/ImageExporter.cpp#L322) | État ou détail transmis | Échec de l'export (écriture du temporaire) : %1 | Échec de l'export (écriture du temporaire) : %1 | Conserver |
| [ImageExporter.cpp:337](../../src/core/ImageExporter.cpp#L337) | État ou détail transmis | Échec de la conversion couleur : %1 | Échec de la conversion couleur : %1 | Conserver |
| [ImageExporter.cpp:341](../../src/core/ImageExporter.cpp#L341) | État ou détail transmis | Échec de l'export : %1 | Échec de l'export : %1 | Conserver |
| [ImageExporter.cpp:344](../../src/core/ImageExporter.cpp#L344) | État ou détail transmis | Échec de l'export (validation du temporaire) : %1 | Échec de l'export (validation du temporaire) : %1 | Conserver |
| [ImageImporter.cpp:200](../../src/core/ImageImporter.cpp#L200) | Motif remonté | L'import n'a pas fourni un master Rec.2020 linéaire RGBA fini. | L'import n'a pas fourni un master Rec.2020 linéaire RGBA fini. | Conserver |
| [MaskAssets.cpp:43](../../src/core/MaskAssets.cpp#L43) | Motif remonté | A photo and a mask of one 8-bit channel are required | A photo and a mask of one 8-bit channel are required | Conserver |
| [MaskAssets.cpp:48](../../src/core/MaskAssets.cpp#L48) | Motif remonté | Not enough memory for the mask | Not enough memory for the mask | Conserver |
| [MaskAssets.cpp:56](../../src/core/MaskAssets.cpp#L56) | Motif remonté | The mask could not be encoded | The mask could not be encoded | Conserver |
| [MaskAssets.cpp:64](../../src/core/MaskAssets.cpp#L64) | Motif remonté | The folder %1 could not be created | The folder %1 could not be created | Conserver |
| [MaskAssets.cpp:69](../../src/core/MaskAssets.cpp#L69) | Motif remonté | The mask could not be written to %1 | The mask could not be written to %1 | Conserver |

## Ouverture, réglages et export

| Emplacement | Contexte | Texte actuel | Proposition | Action |
| --- | --- | --- | --- | --- |
| [imageeditor.cpp:302](../../src/editor/imageeditor.cpp#L302) | Bandeau d’état | Aperçu du boîtier affiché — développement IPR en cours… | Aperçu du boîtier affiché. IPR développe le RAW… | Réécrire |
| [imageeditor.cpp:318](../../src/editor/imageeditor.cpp#L318) | Motif remonté | Vue Avant sans débruitage IA indisponible : %1 | Vue Avant sans débruitage IA indisponible : %1 | Conserver |
| [imageeditor.cpp:341](../../src/editor/imageeditor.cpp#L341) | Bandeau d’état | « %1 » a été supprimée, déplacée ou renommée hors d'IPR. | « %1 » a été supprimée, déplacée ou renommée hors d'IPR. | Conserver |
| [imageeditor.cpp:352](../../src/editor/imageeditor.cpp#L352) | État ou détail transmis | En attente de libération de mémoire : %1 Gio requis, %2 Gio disponibles. Images anciennes déchargées ; fermer d'autres applications si l'attente persiste. | En attente de libération de mémoire : %1 Gio requis, %2 Gio disponibles. Images anciennes déchargées ; fermer d'autres applications si l'attente persiste. | Conserver |
| [imageeditor.cpp:357](../../src/editor/imageeditor.cpp#L357) | Bandeau d’état | Mémoire libérée : traitement repris. | Mémoire libérée. IPR reprend le traitement. | Réécrire |
| [imageeditor.cpp:393](../../src/editor/imageeditor.cpp#L393) | Motif remonté | ressources insuffisantes ou traitement interrompu | ressources insuffisantes ou traitement interrompu | Conserver |
| [imageeditor.cpp:402](../../src/editor/imageeditor.cpp#L402) | Bandeau d’état | Vue pleine résolution indisponible : %1 | Vue pleine résolution indisponible : %1 | Conserver |
| [imageeditor.cpp:410](../../src/editor/imageeditor.cpp#L410) | Motif remonté | ressources insuffisantes ou traitement interrompu | ressources insuffisantes ou traitement interrompu | Conserver |
| [imageeditor.cpp:444](../../src/editor/imageeditor.cpp#L444) | Bandeau d’état | Vue pleine résolution indisponible : %1 | Vue pleine résolution indisponible : %1 | Conserver |
| [imageeditor.cpp:460](../../src/editor/imageeditor.cpp#L460) | Motif remonté | Échec du rendu : ressources insuffisantes ou traitement interrompu. | Le rendu a été interrompu. Relancez le traitement si nécessaire. | Réécrire |
| [imageeditor.cpp:483](../../src/editor/imageeditor.cpp#L483) | Motif remonté | %n retouche(s) laissée(s) sans effet : la zone est trop grande pour être reconstruite, ou sa source sort de l'image. | %n retouche(s) laissée(s) sans effet : la zone est trop grande pour être reconstruite, ou sa source sort de l'image. | Conserver |
| [imageeditor.cpp:499](../../src/editor/imageeditor.cpp#L499) | État ou détail transmis | Réglages appliqués à %n image(s). | Réglages appliqués à %n image(s). | Conserver |
| [imageeditor.cpp:505](../../src/editor/imageeditor.cpp#L505) | Bandeau d’état | Export par lot : %1 / %2… | Export par lot : %1 / %2… | Conserver |
| [imageeditor.cpp:513](../../src/editor/imageeditor.cpp#L513) | État ou détail transmis | Export par lot annulé : %n image(s) exportée(s). | Export par lot annulé : %n image(s) exportée(s). | Conserver |
| [imageeditor.cpp:514](../../src/editor/imageeditor.cpp#L514) | État ou détail transmis | Export par lot terminé : %n image(s) exportée(s). | Export par lot terminé : %n image(s) exportée(s). | Conserver |
| [imageeditor.cpp:524](../../src/editor/imageeditor.cpp#L524) | État ou détail transmis | Échec de l'export : ressources insuffisantes ou traitement interrompu. | Échec de l'export : ressources insuffisantes ou traitement interrompu. | Conserver |
| [imageeditor.cpp:538](../../src/editor/imageeditor.cpp#L538) | Motif remonté | Ressources insuffisantes ou échec du décodeur. | IPR n’a pas pu ouvrir cette photo. Le journal indique le motif. | Réécrire |
| [imageeditor.cpp:774](../../src/editor/imageeditor.cpp#L774) | État ou détail transmis | Profil enregistré indisponible : %1 | IPR ne retrouve pas le profil « %1 ». Choisissez un profil dans Développement RAW. | Réécrire |
| [imageeditor.cpp:833](../../src/editor/imageeditor.cpp#L833) | État ou détail transmis | Corrections optiques disponibles pour les RAW. | Ouvrez un RAW compatible pour régler les corrections optiques. | Réécrire |
| [imageeditor.cpp:841](../../src/editor/imageeditor.cpp#L841) | État ou détail transmis | Correction chromatique latérale appliquée. | La correction des franges latérales est appliquée. | Réécrire |
| [imageeditor.cpp:842](../../src/editor/imageeditor.cpp#L842) | État ou détail transmis | Correction chromatique latérale non appliquée (données LCP absentes). | Le profil d’objectif ne fournit pas de correction des franges latérales. | Réécrire |
| [imageeditor.cpp:849](../../src/editor/imageeditor.cpp#L849) | État ou détail transmis | Ouvrez un RAW pour choisir son profil. | Ouvrez un RAW pour choisir son profil. | Conserver |
| [imageeditor.cpp:853](../../src/editor/imageeditor.cpp#L853) | État ou détail transmis | Attention : %1  | Attention : %1  | Conserver |
| [imageeditor.cpp:854](../../src/editor/imageeditor.cpp#L854) | État ou détail transmis | Profil utilisé : %1  | Profil utilisé : %1  | Conserver |
| [imageeditor.cpp:856](../../src/editor/imageeditor.cpp#L856) | État ou détail transmis | Normalisation désactivée. | Normalisation désactivée. | Conserver |
| [imageeditor.cpp:858](../../src/editor/imageeditor.cpp#L858) | État ou détail transmis | Non appliquée : choisissez un manifeste de calibration. | Choisissez un fichier de calibration compatible pour cette photo. | Réécrire |
| [imageeditor.cpp:860](../../src/editor/imageeditor.cpp#L860) | État ou détail transmis | Normalisation appliquée — blanc %1, base %2 EV. %3 | Normalisation appliquée — blanc %1, base %2 EV. %3 | Conserver |
| [imageeditor.cpp:865](../../src/editor/imageeditor.cpp#L865) | État ou détail transmis |  Compensation de rendu du profil : %1 EV ; base effective %2 EV. %3 |  Compensation de rendu du profil : %1 EV ; base effective %2 EV. %3 | Conserver |
| [imageeditor.cpp:873](../../src/editor/imageeditor.cpp#L873) | État ou détail transmis | Non appliquée : désactivez la balance des blancs automatique. | Choisissez la balance des blancs du boîtier pour appliquer la calibration RAW. | Réécrire |
| [imageeditor.cpp:912](../../src/editor/imageeditor.cpp#L912) | Motif remonté | Manifeste invalide ou supérieur à 1 Mio. | Choisissez un fichier de calibration valide de 1 Mio maximum. | Réécrire |
| [imageeditor.cpp:1028](../../src/editor/imageeditor.cpp#L1028) | Motif remonté | Le dossier sélectionné n'est pas un dossier local. | Le dossier sélectionné n'est pas un dossier local. | Conserver |
| [imageeditor.cpp:1037](../../src/editor/imageeditor.cpp#L1037) | Bandeau d’état | %n image(s) trouvée(s) dans %1. | %n image(s) trouvée(s) dans %1. | Conserver |
| [imageeditor.cpp:1044](../../src/editor/imageeditor.cpp#L1044) | Motif remonté | Le fichier sélectionné n'est pas local. | Le fichier sélectionné n'est pas local. | Conserver |
| [imageeditor.cpp:1050](../../src/editor/imageeditor.cpp#L1050) | Motif remonté | Le fichier sélectionné est introuvable. | Le fichier a été déplacé ou supprimé. Choisissez-le de nouveau. | Réécrire |
| [imageeditor.cpp:1173](../../src/editor/imageeditor.cpp#L1173) | Bandeau d’état | Application des réglages à %n image(s)… | Application des réglages à %n image(s)… | Conserver |
| [imageeditor.cpp:1233](../../src/editor/imageeditor.cpp#L1233) | État ou détail transmis | Échec pour %n image(s) : %1 | Échec pour %n image(s) : %1 | Conserver |
| [imageeditor.cpp:1240](../../src/editor/imageeditor.cpp#L1240) | Motif remonté | Choisissez un dossier local pour l'export par lot. | Choisissez un dossier local pour l'export par lot. | Conserver |
| [imageeditor.cpp:1244](../../src/editor/imageeditor.cpp#L1244) | Motif remonté | Format d'export non pris en charge : %1 | Format d'export non pris en charge : %1 | Conserver |
| [imageeditor.cpp:1248](../../src/editor/imageeditor.cpp#L1248) | Motif remonté | Un export est déjà en cours. | Attendez la fin de l’export en cours. | Réécrire |
| [imageeditor.cpp:1262](../../src/editor/imageeditor.cpp#L1262) | Bandeau d’état | Export par lot : 0 / %1… | Export par lot : 0 / %1… | Conserver |
| [imageeditor.cpp:1482](../../src/editor/imageeditor.cpp#L1482) | Motif remonté | Le fichier sélectionné n'est pas local. | Le fichier sélectionné n'est pas local. | Conserver |
| [imageeditor.cpp:1556](../../src/editor/imageeditor.cpp#L1556) | État ou détail transmis | Débruitage IA réservé aux images RAW. | Débruitage IA réservé aux images RAW. | Conserver |
| [imageeditor.cpp:1557](../../src/editor/imageeditor.cpp#L1557) | État ou détail transmis | Autorisez le débruitage IA dans les préférences. | Autorisez le débruitage IA dans les préférences. | Conserver |
| [imageeditor.cpp:1708](../../src/editor/imageeditor.cpp#L1708) | Bandeau d’état | Paramètres copiés. Ouvrez une autre image pour les coller. | Paramètres copiés. Ouvrez une autre image pour les coller. | Conserver |
| [imageeditor.cpp:1753](../../src/editor/imageeditor.cpp#L1753) | Bandeau d’état | Réglages enregistrés : %1.ipr | Réglages enregistrés : %1.ipr | Conserver |
| [imageeditor.cpp:1832](../../src/editor/imageeditor.cpp#L1832) | Bandeau d’état | Un masque d'objet est introuvable dans %1 : il est ignoré. | Un masque d'objet est introuvable dans %1 : il est ignoré. | Conserver |
| [imageeditor.cpp:2248](../../src/editor/imageeditor.cpp#L2248) | État ou détail transmis | Impossible de calculer l’affinage. | Impossible de calculer l’affinage. | Conserver |
| [imageeditor.cpp:2342](../../src/editor/imageeditor.cpp#L2342) | État ou détail transmis | Autorisez la détection d'objets (IA) dans les préférences pour choisir un objet d'un clic. | Autorisez la détection d'objets (IA) dans les préférences pour choisir un objet d'un clic. | Conserver |
| [imageeditor.cpp:2382](../../src/editor/imageeditor.cpp#L2382) | Motif remonté | Impossible d'analyser l'image pour la détection. | IPR n’a pas pu analyser cette photo pour créer le masque. Vous pouvez tracer la zone au pinceau. | Réécrire |
| [imageeditor.cpp:2456](../../src/editor/imageeditor.cpp#L2456) | Motif remonté | Le modèle de détection n'a pas répondu. | Le modèle de détection n’a proposé aucun masque. Essayez un autre clic ou utilisez le pinceau. | Réécrire |
| [imageeditor.cpp:2482](../../src/editor/imageeditor.cpp#L2482) | État ou détail transmis | Impossible d'enregistrer l'objet : %1 | Impossible d'enregistrer l'objet : %1 | Conserver |
| [imageeditor.cpp:2497](../../src/editor/imageeditor.cpp#L2497) | État ou détail transmis | Le masque a changé pendant la sélection : choisissez l'objet de nouveau. | Le masque a changé pendant la sélection : choisissez l'objet de nouveau. | Conserver |
| [imageeditor.cpp:2761](../../src/editor/imageeditor.cpp#L2761) | Motif remonté | L'image n'est pas prête : aucune proposition. | Attendez la fin du chargement avant de demander un redressement. | Réécrire |
| [imageeditor.cpp:2770](../../src/editor/imageeditor.cpp#L2770) | Motif remonté | Trop peu de lignes pour une correction aussi grande : aucune proposition. | Trop peu de lignes pour une correction aussi grande : aucune proposition. | Conserver |
| [imageeditor.cpp:2773](../../src/editor/imageeditor.cpp#L2773) | Motif remonté | Les lignes de cette photo ne s'accordent pas : aucune proposition. | Les lignes de cette photo ne s'accordent pas : aucune proposition. | Conserver |
| [imageeditor.cpp:2777](../../src/editor/imageeditor.cpp#L2777) | Motif remonté | Pas assez de lignes droites dans cette photo : aucune proposition. | Pas assez de lignes droites dans cette photo : aucune proposition. | Conserver |
| [imageeditor.cpp:2781](../../src/editor/imageeditor.cpp#L2781) | Bandeau d’état | Redressement proposé d'après %n ligne(s) : à vérifier, il ne connaît pas la scène. | Redressement calculé à partir de %n ligne(s). Vérifiez les verticales et l’horizon. | Réécrire |
| [imageeditor.cpp:2820](../../src/editor/imageeditor.cpp#L2820) | Motif remonté | Attendez la fin du développement RAW avant l'export. | Attendez la fin du développement RAW avant l'export. | Conserver |
| [imageeditor.cpp:2824](../../src/editor/imageeditor.cpp#L2824) | Motif remonté | Ouvrez une image avant de l'exporter. | Ouvrez une image avant de l'exporter. | Conserver |
| [imageeditor.cpp:2829](../../src/editor/imageeditor.cpp#L2829) | Motif remonté | La destination d'export doit être un fichier local. | Choisissez une destination accessible sur cet ordinateur. | Réécrire |
| [imageeditor.cpp:2833](../../src/editor/imageeditor.cpp#L2833) | Motif remonté | Un export est déjà en cours. | Attendez la fin de l’export en cours. | Réécrire |
| [imageeditor.cpp:2846](../../src/editor/imageeditor.cpp#L2846) | Bandeau d’état | Export en cours : reconstruction pleine résolution… | Export en cours : reconstruction pleine résolution… | Conserver |
| [imageeditor.cpp:2846](../../src/editor/imageeditor.cpp#L2846) | Bandeau d’état | Export en cours… | Export en cours… | Conserver |
| [imageeditor.cpp:2863](../../src/editor/imageeditor.cpp#L2863) | État ou détail transmis | Échec de la reconstruction pleine résolution : %1 | Échec de la reconstruction pleine résolution : %1 | Conserver |
| [imageeditor.cpp:3110](../../src/editor/imageeditor.cpp#L3110) | Motif remonté | rendu de la tuile impossible | rendu de la tuile impossible | Conserver |
| [imageeditor.cpp:3231](../../src/editor/imageeditor.cpp#L3231) | Motif remonté | mesure de l'image entière impossible | mesure de l'image entière impossible | Conserver |
| [imageeditor.cpp:3239](../../src/editor/imageeditor.cpp#L3239) | Motif remonté | rendu de la tuile impossible | rendu de la tuile impossible | Conserver |
| [imageeditor.cpp:3263](../../src/editor/imageeditor.cpp#L3263) | État ou détail transmis | Format d'export non pris en charge : %1 | Format d'export non pris en charge : %1 | Conserver |
| [imageeditor.cpp:3266](../../src/editor/imageeditor.cpp#L3266) | État ou détail transmis | Échec du rendu avant export. | Échec du rendu avant export. | Conserver |
| [imageeditor.cpp:3279](../../src/editor/imageeditor.cpp#L3279) | Motif remonté | Échec du rendu avant export. | Échec du rendu avant export. | Conserver |
| [imageeditor.cpp:3294](../../src/editor/imageeditor.cpp#L3294) | Motif remonté | Le débruitage neuronal expérimental nécessite la balance des blancs du boîtier. | Choisissez la balance des blancs du boîtier pour utiliser le débruitage IA. | Réécrire |
| [imageeditor.cpp:3302](../../src/editor/imageeditor.cpp#L3302) | Motif remonté | Le débruitage IA ne s’est pas appliqué à ce développement. | Le débruitage IA n’a pas été appliqué à cette photo. Le journal indique la cause. | Réécrire |
| [imageeditor.cpp:3342](../../src/editor/imageeditor.cpp#L3342) | Motif remonté | Le modèle neuronal enregistré ne correspond pas au modèle installé. | Cette photo utilise une autre version du modèle. Installez cette version ou désactivez le débruitage IA. | Réécrire |
| [imageeditor.cpp:3504](../../src/editor/imageeditor.cpp#L3504) | État ou détail transmis | Le LCP enregistré est absent ou modifié : corrections optiques non appliquées.  | Le profil d’objectif enregistré manque ou a changé. Choisissez à nouveau un profil pour appliquer les corrections optiques. | Réécrire |
| [imageeditor.cpp:3545](../../src/editor/imageeditor.cpp#L3545) | Bandeau d’état | Débruitage IA en cours… | Débruitage IA en cours… | Conserver |
| [imageeditor.cpp:3546](../../src/editor/imageeditor.cpp#L3546) | État ou détail transmis | Ouverture de %1... | Ouverture de %1… | Harmoniser |
| [imageeditor.cpp:3602](../../src/editor/imageeditor.cpp#L3602) | Motif remonté | Chargement annulé. | Ouverture annulée. | Harmoniser |
| [imageeditor.cpp:3648](../../src/editor/imageeditor.cpp#L3648) | État ou détail transmis | Modification RAW refusée : %1. Rendu précédent conservé.  | Le rendu précédent est toujours affiché. IPR n’a pas pu appliquer le réglage RAW (%1). | Réécrire |
| [imageeditor.cpp:3658](../../src/editor/imageeditor.cpp#L3658) | Motif remonté | Échec du développement de « %1 » : %2 | Échec du développement de « %1 » : %2 | Conserver |
| [imageeditor.cpp:3669](../../src/editor/imageeditor.cpp#L3669) | État ou détail transmis | Débruitage IA mis à jour : la photo utilise le modèle installé.  | Débruitage IA mis à jour : la photo utilise le modèle installé.  | Conserver |
| [imageeditor.cpp:3759](../../src/editor/imageeditor.cpp#L3759) | État ou détail transmis | Image prête : %1 — ouverte sous pression mémoire : RAM occupée par d'autres applications, Windows peut ralentir en utilisant le fichier d'échange. | Image prête : %1 — ouverte sous pression mémoire : RAM occupée par d'autres applications, Windows peut ralentir en utilisant le fichier d'échange. | Conserver |
| [imageeditor.cpp:3762](../../src/editor/imageeditor.cpp#L3762) | État ou détail transmis | Image prête : %1 — réglages enregistrés par une version plus récente d'IPR, ouverts en lecture seule. | Image prête : %1 — réglages enregistrés par une version plus récente d'IPR, ouverts en lecture seule. | Conserver |
| [imageeditor.cpp:3765](../../src/editor/imageeditor.cpp#L3765) | État ou détail transmis | Image prête : %1 — un masque d'objet est introuvable dans %2 : il est ignoré. | Image prête : %1 — un masque d'objet est introuvable dans %2 : il est ignoré. | Conserver |
| [imageeditor.cpp:3843](../../src/editor/imageeditor.cpp#L3843) | Motif remonté | Réglages enregistrés par une version plus récente d'IPR : ouverts en lecture seule, non sauvegardés. | Réglages enregistrés par une version plus récente d'IPR : ouverts en lecture seule, non sauvegardés. | Conserver |
| [imageeditor.cpp:3850](../../src/editor/imageeditor.cpp#L3850) | Motif remonté | Échec de sauvegarde des réglages .ipr : vérifiez les permissions du dossier. | Échec de sauvegarde des réglages .ipr : vérifiez les permissions du dossier. | Conserver |
| [imageeditor.h:705](../../src/editor/imageeditor.h#L705) | Bandeau d’état | Choisissez un dossier contenant des images. | Choisissez un dossier contenant des images. | Conserver |
| [NeuralDevelopment.cpp:40](../../src/editor/NeuralDevelopment.cpp#L40) | Motif remonté | Manifeste neuronal absent. | Manifeste neuronal absent. | Conserver |
| [SegmentationModel.cpp:53](../../src/editor/SegmentationModel.cpp#L53) | Motif remonté | segmentation model manifest is not valid JSON | segmentation model manifest is not valid JSON | Conserver |
| [SegmentationModel.cpp:72](../../src/editor/SegmentationModel.cpp#L72) | Motif remonté | segmentation model manifest does not describe the segmenter contract | segmentation model manifest does not describe the segmenter contract | Conserver |
| [SegmentationModel.cpp:84](../../src/editor/SegmentationModel.cpp#L84) | Motif remonté | segmentation model manifest lacks a valid identifier or SHA-256 | segmentation model manifest lacks a valid identifier or SHA-256 | Conserver |

## Fusion HDR

| Emplacement | Contexte | Texte actuel | Proposition | Action |
| --- | --- | --- | --- | --- |
| [HdrJob.cpp:94](../../src/hdr/HdrJob.cpp#L94) | Motif remonté | Annulé. | Annulé. | Conserver |
| [HdrJob.cpp:100](../../src/hdr/HdrJob.cpp#L100) | Motif remonté | Il faut au moins deux expositions pour une fusion HDR. | Il faut au moins deux expositions pour une fusion HDR. | Conserver |
| [HdrJob.cpp:104](../../src/hdr/HdrJob.cpp#L104) | Motif remonté | L'image de référence n'appartient pas à la série. | L'image de référence n'appartient pas à la série. | Conserver |
| [HdrJob.cpp:120](../../src/hdr/HdrJob.cpp#L120) | Motif remonté | L'image de référence n'a pas pu être décodée. | L'image de référence n'a pas pu être décodée. | Conserver |
| [HdrJob.cpp:130](../../src/hdr/HdrJob.cpp#L130) | Motif remonté | Espace disque insuffisant dans %1 : %2 Go nécessaires pour le tampon. | Espace disque insuffisant dans %1 : %2 Go nécessaires pour le tampon. | Conserver |
| [HdrJob.cpp:137](../../src/hdr/HdrJob.cpp#L137) | Motif remonté | Impossible de créer le dossier tampon dans %1. | Impossible de créer le dossier tampon dans %1. | Conserver |
| [HdrJob.cpp:172](../../src/hdr/HdrJob.cpp#L172) | Motif remonté | Écriture impossible dans le dossier tampon (disque plein ?). | IPR ne peut pas écrire dans le dossier temporaire. Vérifiez l’espace libre. | Réécrire |
| [HdrJob.cpp:194](../../src/hdr/HdrJob.cpp#L194) | État ou détail transmis | Image illisible. | Image illisible. | Conserver |
| [HdrJob.cpp:195](../../src/hdr/HdrJob.cpp#L195) | État ou détail transmis | Dimensions différentes de l'image de référence. | Dimensions différentes de l'image de référence. | Conserver |
| [HdrJob.cpp:243](../../src/hdr/HdrJob.cpp#L243) | Motif remonté | Écriture impossible dans le dossier tampon (disque plein ?). | IPR ne peut pas écrire dans le dossier temporaire. Vérifiez l’espace libre. | Réécrire |
| [HdrJob.cpp:279](../../src/hdr/HdrJob.cpp#L279) | État ou détail transmis | Exposition mesurée à %1 IL de la valeur prévue : la lumière a peut-être changé pendant la série. | Exposition mesurée à %1 IL de la valeur prévue : la lumière a peut-être changé pendant la série. | Conserver |
| [HdrJob.cpp:296](../../src/hdr/HdrJob.cpp#L296) | Motif remonté | Aucune autre exposition n'a pu être recalée et mesurée face à la référence. | Aucune autre exposition n'a pu être recalée et mesurée face à la référence. | Conserver |
| [HdrJob.cpp:301](../../src/hdr/HdrJob.cpp#L301) | Motif remonté | Les images recalées n'ont aucune zone commune. | Les images recalées n'ont aucune zone commune. | Conserver |
| [HdrJob.cpp:345](../../src/hdr/HdrJob.cpp#L345) | Motif remonté | Lecture impossible dans le dossier tampon. | Lecture impossible dans le dossier tampon. | Conserver |
| [HdrJob.cpp:354](../../src/hdr/HdrJob.cpp#L354) | Motif remonté | Fusion impossible. | Fusion impossible. | Conserver |

## Panorama

| Emplacement | Contexte | Texte actuel | Proposition | Action |
| --- | --- | --- | --- | --- |
| [PanoramaJob.cpp:100](../../src/panorama/PanoramaJob.cpp#L100) | Motif remonté | Annulé. | Annulé. | Conserver |
| [PanoramaJob.cpp:106](../../src/panorama/PanoramaJob.cpp#L106) | Motif remonté | Il faut au moins deux images pour un panorama. | Il faut au moins deux images pour un panorama. | Conserver |
| [PanoramaJob.cpp:124](../../src/panorama/PanoramaJob.cpp#L124) | Motif remonté | Impossible de créer le dossier tampon dans %1. | Impossible de créer le dossier tampon dans %1. | Conserver |
| [PanoramaJob.cpp:147](../../src/panorama/PanoramaJob.cpp#L147) | Motif remonté | Image illisible. | Image illisible. | Conserver |
| [PanoramaJob.cpp:164](../../src/panorama/PanoramaJob.cpp#L164) | Motif remonté | Espace disque insuffisant dans %1 : %2 Go nécessaires pour le tampon. | Espace disque insuffisant dans %1 : %2 Go nécessaires pour le tampon. | Conserver |
| [PanoramaJob.cpp:187](../../src/panorama/PanoramaJob.cpp#L187) | Motif remonté | Écriture impossible dans le dossier tampon (disque plein ?). | IPR ne peut pas écrire dans le dossier temporaire. Vérifiez l’espace libre. | Réécrire |
| [PanoramaJob.cpp:194](../../src/panorama/PanoramaJob.cpp#L194) | Motif remonté | Aucune image de la série n'a pu être décodée. | Aucune image de la série n'a pu être décodée. | Conserver |
| [PanoramaJob.cpp:221](../../src/panorama/PanoramaJob.cpp#L221) | Motif remonté | Ces photos ne se recouvrent pas assez pour former un panorama. | Ces photos ne se recouvrent pas assez pour former un panorama. | Conserver |
| [PanoramaJob.cpp:229](../../src/panorama/PanoramaJob.cpp#L229) | Motif remonté | Ces photos ne s'accordent pas sur une même géométrie : ont-elles été prises du même point ? | Ces photos ne s'accordent pas sur une même géométrie : ont-elles été prises du même point ? | Conserver |
| [PanoramaJob.cpp:261](../../src/panorama/PanoramaJob.cpp#L261) | Motif remonté | Ce champ dépasse ce qu'une projection plane peut tenir : choisissez une projection cylindrique ou sphérique. | Ce champ dépasse ce qu'une projection plane peut tenir : choisissez une projection cylindrique ou sphérique. | Conserver |
| [PanoramaJob.cpp:271](../../src/panorama/PanoramaJob.cpp#L271) | Motif remonté | Panorama trop grand : %1 × %2 pixels, %3 Mpx au plus. | Panorama trop grand : %1 × %2 pixels, %3 Mpx au plus. | Conserver |
| [PanoramaJob.cpp:306](../../src/panorama/PanoramaJob.cpp#L306) | Motif remonté | Une photo occupe une trop grande partie de cette projection : choisissez-en une autre. | Une photo occupe une trop grande partie de cette projection : choisissez-en une autre. | Conserver |
| [PanoramaJob.cpp:311](../../src/panorama/PanoramaJob.cpp#L311) | Motif remonté | Lecture impossible dans le dossier tampon. | Lecture impossible dans le dossier tampon. | Conserver |
| [PanoramaJob.cpp:328](../../src/panorama/PanoramaJob.cpp#L328) | Motif remonté | Écriture impossible dans le dossier tampon (disque plein ?). | IPR ne peut pas écrire dans le dossier temporaire. Vérifiez l’espace libre. | Réécrire |
| [PanoramaJob.cpp:345](../../src/panorama/PanoramaJob.cpp#L345) | Motif remonté | Calcul des raccords impossible. | Calcul des raccords impossible. | Conserver |
| [PanoramaJob.cpp:367](../../src/panorama/PanoramaJob.cpp#L367) | Motif remonté | Aucun rectangle plein dans ce panorama. | Aucun rectangle plein dans ce panorama. | Conserver |
| [PanoramaJob.cpp:407](../../src/panorama/PanoramaJob.cpp#L407) | Motif remonté | Lecture impossible dans le dossier tampon. | Lecture impossible dans le dossier tampon. | Conserver |
| [PanoramaJob.cpp:437](../../src/panorama/PanoramaJob.cpp#L437) | Motif remonté | Annulé. | Annulé. | Conserver |
| [PanoramaJob.cpp:443](../../src/panorama/PanoramaJob.cpp#L443) | Motif remonté | Trop peu d'image réelle pour remplir les bords : recadrez plutôt. | Trop peu d'image réelle pour remplir les bords : recadrez plutôt. | Conserver |

## Profils et optique

| Emplacement | Contexte | Texte actuel | Proposition | Action |
| --- | --- | --- | --- | --- |
| [CameraProfileEngine.cpp:398](../../src/profiles/CameraProfileEngine.cpp#L398) | Motif remonté | En-tête TIFF/DCP incomplet. | IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier. | Reformuler si affiché. Détail au journal |
| [CameraProfileEngine.cpp:405](../../src/profiles/CameraProfileEngine.cpp#L405) | Motif remonté | Ordre des octets TIFF invalide. | Ordre des octets TIFF invalide. | Conserver |
| [CameraProfileEngine.cpp:414](../../src/profiles/CameraProfileEngine.cpp#L414) | Motif remonté | Le fichier n'est pas un profil DCP TIFF. | IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier. | Reformuler si affiché. Détail au journal |
| [CameraProfileEngine.cpp:422](../../src/profiles/CameraProfileEngine.cpp#L422) | Motif remonté | Répertoire TIFF DCP invalide. | IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier. | Reformuler si affiché. Détail au journal |
| [CameraProfileEngine.cpp:435](../../src/profiles/CameraProfileEngine.cpp#L435) | Motif remonté | Entrée TIFF DCP tronquée. | IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier. | Reformuler si affiché. Détail au journal |
| [CameraProfileEngine.cpp:463](../../src/profiles/CameraProfileEngine.cpp#L463) | Motif remonté | Énumération DCP invalide ou non prise en charge. | IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier. | Reformuler si affiché. Détail au journal |
| [CameraProfileEngine.cpp:474](../../src/profiles/CameraProfileEngine.cpp#L474) | Motif remonté | Dimensions de table DCP absentes ou invalides. | IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier. | Reformuler si affiché. Détail au journal |
| [CameraProfileEngine.cpp:481](../../src/profiles/CameraProfileEngine.cpp#L481) | Motif remonté | Dimensions de table DCP absentes ou invalides. | IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier. | Reformuler si affiché. Détail au journal |
| [CameraProfileEngine.cpp:496](../../src/profiles/CameraProfileEngine.cpp#L496) | Motif remonté | Le DCP ne contient aucune matrice 3×3 exploitable. | IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier. | Reformuler si affiché. Détail au journal |
| [CameraProfileEngine.cpp:507](../../src/profiles/CameraProfileEngine.cpp#L507) | Motif remonté | Compensation d'exposition DCP hors limites. | IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier. | Reformuler si affiché. Détail au journal |
| [CameraProfileEngine.cpp:560](../../src/profiles/CameraProfileEngine.cpp#L560) | Motif remonté | Impossible de construire la matrice DCP. | IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier. | Reformuler si affiché. Détail au journal |
| [CameraProfileEngine.cpp:615](../../src/profiles/CameraProfileEngine.cpp#L615) | Motif remonté | Exposition de base caméra DCP invalide. | IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier. | Reformuler si affiché. Détail au journal |
| [CameraProfileEngine.cpp:620](../../src/profiles/CameraProfileEngine.cpp#L620) | Motif remonté | L'image caméra DCP doit être RGB flottante. | IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier. | Reformuler si affiché. Détail au journal |
| [CameraProfileEngine.cpp:749](../../src/profiles/CameraProfileEngine.cpp#L749) | Motif remonté | Balance DCP : matrices ou blanc capteur invalides. | IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier. | Reformuler si affiché. Détail au journal |
| [CameraProfileEngine.cpp:844](../../src/profiles/CameraProfileEngine.cpp#L844) | Motif remonté | Dimensions de table DCP invalides. | IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier. | Reformuler si affiché. Détail au journal |
| [CameraProfileEngine.cpp:854](../../src/profiles/CameraProfileEngine.cpp#L854) | Motif remonté | Données de table DCP tronquées. | IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier. | Reformuler si affiché. Détail au journal |
| [CameraProfileEngine.cpp:860](../../src/profiles/CameraProfileEngine.cpp#L860) | Motif remonté | Valeur de table DCP invalide. | IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier. | Reformuler si affiché. Détail au journal |
| [CameraProfileEngine.cpp:877](../../src/profiles/CameraProfileEngine.cpp#L877) | Motif remonté | Courbe tonale DCP invalide. | IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier. | Reformuler si affiché. Détail au journal |
| [CameraProfileEngine.cpp:885](../../src/profiles/CameraProfileEngine.cpp#L885) | Motif remonté | Courbe tonale DCP invalide. | IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier. | Reformuler si affiché. Détail au journal |
| [CameraProfileEngine.cpp:1264](../../src/profiles/CameraProfileEngine.cpp#L1264) | Motif remonté | Profil LCP illisible ou trop volumineux. | IPR ne peut pas utiliser ce profil d’objectif. Vérifiez qu’il correspond à l’objectif de la photo. | Reformuler si affiché. Détail au journal |
| [CameraProfileEngine.cpp:1549](../../src/profiles/CameraProfileEngine.cpp#L1549) | Motif remonté | XML LCP invalide : %1 | XML LCP invalide : %1 | Conserver |
| [CameraProfileEngine.cpp:1554](../../src/profiles/CameraProfileEngine.cpp#L1554) | Motif remonté | Le profil LCP ne contient pas de modèles optiques pris en charge. | IPR ne peut pas utiliser ce profil d’objectif. Vérifiez qu’il correspond à l’objectif de la photo. | Reformuler si affiché. Détail au journal |
| [CameraProfileEngine.cpp:1577](../../src/profiles/CameraProfileEngine.cpp#L1577) | Motif remonté | Paramètres LCP invalides ou hors limites. | IPR ne peut pas utiliser ce profil d’objectif. Vérifiez qu’il correspond à l’objectif de la photo. | Reformuler si affiché. Détail au journal |
| [CameraProfileEngine.cpp:2088](../../src/profiles/CameraProfileEngine.cpp#L2088) | Motif remonté | Source capteur DCP absente. | IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier. | Reformuler si affiché. Détail au journal |
| [CameraProfileEngine.cpp:2097](../../src/profiles/CameraProfileEngine.cpp#L2097) | Motif remonté | Exposition hors domaine. | Exposition hors domaine. | Conserver |
| [CameraProfileEngine.cpp:2106](../../src/profiles/CameraProfileEngine.cpp#L2106) | Motif remonté | Carte de valeurs locales incompatible avec le signal capteur. | Carte de valeurs locales incompatible avec le signal capteur. | Conserver |
| [CameraProfileEngine.cpp:2195](../../src/profiles/CameraProfileEngine.cpp#L2195) | Motif remonté | L'image corrigée par LCP doit être RGB flottante. | IPR ne peut pas utiliser ce profil d’objectif. Vérifiez qu’il correspond à l’objectif de la photo. | Reformuler si affiché. Détail au journal |
| [PreparedProfileCache.cpp:46](../../src/profiles/PreparedProfileCache.cpp#L46) | Motif remonté | Profil illisible ou trop volumineux. | Profil illisible ou trop volumineux. | Conserver |
| [PreparedProfileCache.cpp:51](../../src/profiles/PreparedProfileCache.cpp#L51) | Motif remonté | Lecture du profil incomplète. | Lecture du profil incomplète. | Conserver |

## Vignettes et aperçu

| Emplacement | Contexte | Texte actuel | Proposition | Action |
| --- | --- | --- | --- | --- |
| [ThumbnailProvider.cpp:49](../../src/providers/ThumbnailProvider.cpp#L49) | Motif remonté | Impossible de charger la vignette. | Impossible de charger la vignette. | Conserver |

## Interface QML

| Emplacement | Contexte | Texte actuel | Proposition | Action |
| --- | --- | --- | --- | --- |
| [AdvancedRawPreferencesPane.qml:13](../../src/qml/AdvancedRawPreferencesPane.qml#L13) | Texte ou état QML | Prototype RAW : Canon EOS R6 Mark III, balance des blancs du boîtier. Les autres réglages de bruit restent disponibles. | Le débruitage IA travaille sur un RAW compatible avec la balance des blancs du boîtier. | Réécrire |
| [AdvancedRawPreferencesPane.qml:33](../../src/qml/AdvancedRawPreferencesPane.qml#L33) | Texte ou état QML | Moteur : DirectML. L’autorisation ne traite aucune photo automatiquement. | Le débruitage utilise DirectML. Activez-le dans Réduction du bruit sur la photo à traiter. | Réécrire |
| [AdvancedRawPreferencesPane.qml:35](../../src/qml/AdvancedRawPreferencesPane.qml#L35) | Texte ou état QML | Moteur CPU : traitement lent, environ 50 s pour 24 Mpx sur la machine de référence. | Le débruitage utilise le processeur. Sur la machine de référence, une image de 24 Mpx prend environ 50 s. | Réécrire |
| [AdvancedRawPreferencesPane.qml:36](../../src/qml/AdvancedRawPreferencesPane.qml#L36) | Texte ou état QML | Le moteur sera identifié après le premier traitement. Sans GPU, le traitement peut être long. Le modèle doit être installé. | Installez le modèle pour débruiter une photo. Le panneau indique le moteur utilisé après le premier traitement. | Réécrire |
| [AdvancedRawPreferencesPane.qml:41](../../src/qml/AdvancedRawPreferencesPane.qml#L41) | Texte ou état QML | Intelligence artificielle — détection d’objets | Intelligence artificielle — détection d’objets | Conserver |
| [AdvancedRawPreferencesPane.qml:47](../../src/qml/AdvancedRawPreferencesPane.qml#L47) | Texte ou état QML | Autoriser la détection d’objets (IA) | Autoriser la détection d’objets (IA) | Conserver |
| [AdvancedRawPreferencesPane.qml:58](../../src/qml/AdvancedRawPreferencesPane.qml#L58) | Texte ou état QML | Service de détection indisponible dans cette fenêtre. | La détection d’objets est indisponible dans cette fenêtre. | Réécrire |
| [AdvancedRawPreferencesPane.qml:62](../../src/qml/AdvancedRawPreferencesPane.qml#L62) | Texte ou état QML | Moteur : DirectML. L’autorisation n’analyse aucune photo automatiquement. | La détection utilise DirectML. Elle démarre quand vous choisissez Objet (IA) ou Affiner. | Réécrire |
| [AdvancedRawPreferencesPane.qml:64](../../src/qml/AdvancedRawPreferencesPane.qml#L64) | Texte ou état QML | Moteur CPU : environ 1 s par analyse de photo, puis quelques centièmes de seconde par geste. | La détection utilise le processeur. Le premier calcul peut prendre plus de temps que les clics suivants. | Réécrire |
| [AdvancedRawPreferencesPane.qml:65](../../src/qml/AdvancedRawPreferencesPane.qml#L65) | Texte ou état QML | Le moteur sera identifié à la première analyse. Sans GPU, l’analyse est plus lente. | Le moteur sera identifié à la première analyse. Sans GPU, l’analyse est plus lente. | Conserver |
| [AdvancedRawPreferencesPane.qml:95](../../src/qml/AdvancedRawPreferencesPane.qml#L95) | Texte ou état QML | La calibration concerne uniquement l’image ouverte et son fichier .ipr.  | La calibration concerne uniquement l’image ouverte et son fichier .ipr.  | Conserver |
| [AppearancePreferencesPane.qml:21](../../src/qml/AppearancePreferencesPane.qml#L21) | Texte ou état QML | Le fond de la photo reste indépendant des couleurs de l’interface. | Le fond de la photo reste indépendant des couleurs de l’interface. | Conserver |
| [ApplicationActions.qml:44](../../src/qml/ApplicationActions.qml#L44) | Texte ou état QML | Ouvrir un dossier… | Ouvrir un dossier… | Conserver |
| [ApplicationActions.qml:60](../../src/qml/ApplicationActions.qml#L60) | Texte ou état QML | Exporter… | Exporter… | Conserver |
| [ApplicationActions.qml:68](../../src/qml/ApplicationActions.qml#L68) | Texte ou état QML | Exporter la sélection (%1)… | Exporter la sélection (%1)… | Conserver |
| [ApplicationActions.qml:76](../../src/qml/ApplicationActions.qml#L76) | Texte ou état QML | Dupliquer le fichier et ses réglages | Dupliquer le fichier et ses réglages | Conserver |
| [ApplicationActions.qml:121](../../src/qml/ApplicationActions.qml#L121) | Texte ou état QML | Appliquer les réglages de l'image ouverte à la sélection (%1) | Appliquer les réglages de l'image ouverte à la sélection (%1) | Conserver |
| [AssemblePanel.qml:26](../../src/qml/AssemblePanel.qml#L26) | Texte ou état QML | Se rouvre comme un RAW : le profil, la balance et les réglages restent libres. | Se rouvre comme un RAW : le profil, la balance et les réglages restent libres. | Conserver |
| [AssemblePanel.qml:28](../../src/qml/AssemblePanel.qml#L28) | Texte ou état QML | Lisible partout, avec le profil de la photo de référence appliqué. | Lisible partout, avec le profil de la photo de référence appliqué. | Conserver |
| [AssemblePanel.qml:33](../../src/qml/AssemblePanel.qml#L33) | Texte ou état QML | Réduit le bruit d'une série de la même scène, à la même exposition (lune, ciel nocturne, intérieur sombre). | Réduit le bruit d'une série de la même scène, à la même exposition (lune, ciel nocturne, intérieur sombre). | Conserver |
| [AssemblePanel.qml:35](../../src/qml/AssemblePanel.qml#L35) | Texte ou état QML | Assemble des photos prises du même endroit en une seule vue large : une rangée, horizontale ou verticale, ou plusieurs. Le bas de la vue reste de niveau. | Assemble des photos prises du même endroit en une seule vue large : une rangée, horizontale ou verticale, ou plusieurs. Le bas de la vue reste de niveau. | Conserver |
| [AssemblePanel.qml:37](../../src/qml/AssemblePanel.qml#L37) | Texte ou état QML | Fusionne une série de la même scène à des expositions différentes (bracketing) : les ombres viennent des vues claires, les hautes lumières des vues sombres. Le résultat garde les niveaux de l'exposition médiane, ses hautes lumières au-delà du blanc, à retoucher ensuite. | Fusionne une série de la même scène à des expositions différentes (bracketing) : les ombres viennent des vues claires, les hautes lumières des vues sombres. Le résultat garde les niveaux de l'exposition médiane, ses hautes lumières au-delà du blanc, à retoucher ensuite. | Conserver |
| [AssemblePanel.qml:48](../../src/qml/AssemblePanel.qml#L48) | Texte ou état QML | Là où quelque chose a bougé entre les vues (feuillage, passants), seule la référence compte : pas de dédoublement, mais le bruit de la référence à cet endroit. | Là où quelque chose a bougé entre les vues (feuillage, passants), seule la référence compte : pas de dédoublement, mais le bruit de la référence à cet endroit. | Conserver |
| [AssemblePanel.qml:49](../../src/qml/AssemblePanel.qml#L49) | Texte ou état QML | Garder toutes les vues | Garder toutes les vues | Conserver |
| [AssemblePanel.qml:50](../../src/qml/AssemblePanel.qml#L50) | Texte ou état QML | Pour une scène immobile prise au trépied : toutes les vues comptent partout, le moins de bruit possible. | Pour une scène immobile prise au trépied : toutes les vues comptent partout, le moins de bruit possible. | Conserver |
| [AssemblePanel.qml:54](../../src/qml/AssemblePanel.qml#L54) | Texte ou état QML | Garde le plus grand rectangle de pixels réels, sans inventer. Coupe plutôt par le haut. | Garde le plus grand rectangle de pixels réels, sans inventer. Coupe plutôt par le haut. | Conserver |
| [AssemblePanel.qml:56](../../src/qml/AssemblePanel.qml#L56) | Texte ou état QML | Garde toute la surface et complète les coins avec des pixels inventés à partir du reste de l'image. Convaincant sur le ciel, à vérifier sur la roche ou la végétation. | Garde toute la surface et complète les coins avec des pixels inventés à partir du reste de l'image. Convaincant sur le ciel, à vérifier sur la roche ou la végétation. | Conserver |
| [AssemblePanel.qml:58](../../src/qml/AssemblePanel.qml#L58) | Texte ou état QML | Garde toute la surface, avec ses coins vides, à recadrer ensuite. | Garde toute la surface, avec ses coins vides, à recadrer ensuite. | Conserver |
| [AssemblePanel.qml:129](../../src/qml/AssemblePanel.qml#L129) | Texte ou état QML | Crée une nouvelle image à partir des photos sélectionnées dans le ruban. Calcul long, en tâche de fond ; les photos d'origine ne changent pas. | Crée une nouvelle image à partir des photos sélectionnées dans le ruban. Calcul long, en tâche de fond ; les photos d'origine ne changent pas. | Conserver |
| [AssemblePanel.qml:150](../../src/qml/AssemblePanel.qml#L150) | Texte ou état QML | %1 photos sélectionnées | %1 photos sélectionnées | Conserver |
| [AssemblePanel.qml:151](../../src/qml/AssemblePanel.qml#L151) | Texte ou état QML | Sélectionnez au moins deux photos dans le ruban. | Sélectionnez au moins deux photos dans le ruban. | Conserver |
| [AssemblePanel.qml:278](../../src/qml/AssemblePanel.qml#L278) | Texte ou état QML | Exporter… | Exporter… | Conserver |
| [AssemblePanel.qml:306](../../src/qml/AssemblePanel.qml#L306) | Titre de dialogue | Exporter l'image assemblée | Exporter l'image assemblée | Conserver |
| [ExportReviewDialog.qml:23](../../src/qml/ExportReviewDialog.qml#L23) | Titre de dialogue | Vérifier l’export | Vérifier l’export | Conserver |
| [ExportReviewDialog.qml:59](../../src/qml/ExportReviewDialog.qml#L59) | Texte ou état QML | L’extension sera adaptée au format. Un numéro sera ajouté si le nom est pris ; aucun fichier existant ne sera remplacé. | L’extension sera adaptée au format. Un numéro sera ajouté si le nom est pris ; aucun fichier existant ne sera remplacé. | Conserver |
| [ExportReviewDialog.qml:67](../../src/qml/ExportReviewDialog.qml#L67) | Texte ou état QML | Ce DNG contient le rendu développé, pas la mosaïque RAW d’origine. | Ce DNG contient le rendu développé, pas la mosaïque RAW d’origine. | Conserver |
| [GeometryPanel.qml:175](../../src/qml/GeometryPanel.qml#L175) | Infobulle | Une rotation, d'après l'horizon ou les lignes de la photo. | Une rotation, d'après l'horizon ou les lignes de la photo. | Conserver |
| [GeometryPanel.qml:186](../../src/qml/GeometryPanel.qml#L186) | Infobulle | Et les verticales rendues parallèles, si la photo en a assez. | Et les verticales rendues parallèles, si la photo en a assez. | Conserver |
| [GeometryPanel.qml:295](../../src/qml/GeometryPanel.qml#L295) | Texte ou état QML | L'image ne couvre pas tout le cadre : ces zones restent vides, transparentes en PNG et TIFF, noires en JPEG et DNG. Recadrez ou contraignez pour les retirer. | L'image ne couvre pas tout le cadre : ces zones restent vides, transparentes en PNG et TIFF, noires en JPEG et DNG. Recadrez ou contraignez pour les retirer. | Conserver |
| [HistogramModule.qml:15](../../src/qml/HistogramModule.qml#L15) | Texte ou état QML | 0–10 % · Y &lt; 0,01 · &lt; −6,6 EV | 0–10 % · Y &lt; 0,01 · &lt; −6,6 EV | Conserver |
| [HistogramModule.qml:16](../../src/qml/HistogramModule.qml#L16) | Texte ou état QML | 10–33 % · Y ≈ 0,01–0,09 · −6,6 à −3,5 EV | 10–33 % · Y ≈ 0,01–0,09 · −6,6 à −3,5 EV | Conserver |
| [HistogramModule.qml:17](../../src/qml/HistogramModule.qml#L17) | Texte ou état QML | 33–66 % · Y ≈ 0,09–0,39 · −3,5 à −1,35 EV | 33–66 % · Y ≈ 0,09–0,39 · −3,5 à −1,35 EV | Conserver |
| [HistogramModule.qml:18](../../src/qml/HistogramModule.qml#L18) | Texte ou état QML | 66–90 % · Y ≈ 0,39–0,79 · −1,35 à −0,34 EV | 66–90 % · Y ≈ 0,39–0,79 · −1,35 à −0,34 EV | Conserver |
| [HistogramModule.qml:19](../../src/qml/HistogramModule.qml#L19) | Texte ou état QML | 90–100 % · Y &gt; 0,79 · &gt; −0,34 EV | 90–100 % · Y &gt; 0,79 · &gt; −0,34 EV | Conserver |
| [HistogramModule.qml:135](../../src/qml/HistogramModule.qml#L135) | Texte ou état QML |  Repères sRGB indicatifs, pas les masques des curseurs. | Zones indicatives de l’aperçu sRGB. Chaque curseur a sa propre plage d’action. | Réécrire |
| [HistogramModule.qml:150](../../src/qml/HistogramModule.qml#L150) | Infobulle | Un canal de l’aperçu sRGB atteint %1. Ce n’est pas une mesure d’écrêtage du capteur RAW. | Un canal de l’aperçu sRGB atteint %1. Ce repère décrit le rendu affiché. | Réécrire |
| [HistoryModule.qml:96](../../src/qml/HistoryModule.qml#L96) | Texte ou état QML | Clic : revenir à l'étape. Suppr ou clic droit : retirer sa retouche. | Clic : revenir à l'étape. Suppr ou clic droit : retirer sa retouche. | Conserver |
| [ImageInfoPanel.qml:76](../../src/qml/ImageInfoPanel.qml#L76) | Texte ou état QML | Ouvrez une image pour afficher ses informations. | Ouvrez une image pour afficher ses informations. | Conserver |
| [ImageViewport.qml:658](../../src/qml/ImageViewport.qml#L658) | Texte ou état QML | Rendu pleine résolution… | Rendu pleine résolution… | Conserver |
| [ImageViewport.qml:698](../../src/qml/ImageViewport.qml#L698) | Infobulle | Maintenir pour voir l’original — Espace dans la vue image | Maintenir pour voir l’original — Espace dans la vue image | Conserver |
| [ImageViewport.qml:709](../../src/qml/ImageViewport.qml#L709) | Texte ou état QML | 100 % des pixels de l'image — Ctrl 1 | 100 % des pixels de l'image — Ctrl 1 | Conserver |
| [ImageViewport.qml:711](../../src/qml/ImageViewport.qml#L711) | Texte ou état QML | Origine à gauche / actuel à droite — Ctrl Maj Y | Origine à gauche / actuel à droite — Ctrl Maj Y | Conserver |
| [InterfacePreferencesPane.qml:34](../../src/qml/InterfacePreferencesPane.qml#L34) | Texte ou état QML | Largeur du panneau Réglages (px) | Largeur du panneau Réglages (px) | Conserver |
| [Main.qml:266](../../src/qml/Main.qml#L266) | Texte ou état QML | Ouvrez un dossier ou une image | Ouvrez un dossier ou une image | Conserver |
| [Main.qml:303](../../src/qml/Main.qml#L303) | Texte ou état QML | Sélectionnez une image dans le ruban | Sélectionnez une image dans le ruban | Conserver |
| [Main.qml:342](../../src/qml/Main.qml#L342) | Texte ou état QML | Largeur du panneau Réglages | Largeur du panneau Réglages | Conserver |
| [Main.qml:501](../../src/qml/Main.qml#L501) | Texte ou état QML |  — pression mémoire |  — pression mémoire | Conserver |
| [Main.qml:528](../../src/qml/Main.qml#L528) | Titre de dialogue | Choisir le dossier d'images | Choisir le dossier d'images | Conserver |
| [Main.qml:571](../../src/qml/Main.qml#L571) | Texte ou état QML | Les retouches de l’image ouverte seront remises à leur référence. Le fichier source, la notation et les choix de profil/calibration sont conservés. Cette action n’a pas d’annulation dans l’interface actuelle. | Les retouches de l’image ouverte seront remises à leur référence. Le fichier source, la notation et les choix de profil/calibration sont conservés. Cette action n’a pas d’annulation dans l’interface actuelle. | Conserver |
| [MasksPanel.qml:322](../../src/qml/MasksPanel.qml#L322) | Texte ou état QML | Chaque masque porte ses propres réglages, ajoutés aux réglages globaux dans sa zone. | Chaque masque porte ses propres réglages, ajoutés aux réglages globaux dans sa zone. | Conserver |
| [MasksPanel.qml:360](../../src/qml/MasksPanel.qml#L360) | Texte ou état QML | Analyse de l'image par le modèle de détection… | Analyse de l'image par le modèle de détection… | Conserver |
| [MasksPanel.qml:363](../../src/qml/MasksPanel.qml#L363) | Texte ou état QML | Cliquez sur l'objet. Clic droit ou Alt+clic : exclure une zone. | Cliquez sur l'objet. Clic droit ou Alt+clic : exclure une zone. | Conserver |
| [MasksPanel.qml:364](../../src/qml/MasksPanel.qml#L364) | Texte ou état QML | Complétez par d'autres clics, puis validez quand la zone affichée convient. | Complétez par d'autres clics, puis validez quand la zone affichée convient. | Conserver |
| [MasksPanel.qml:549](../../src/qml/MasksPanel.qml#L549) | Texte ou état QML | Affinage du masque en cours… | Affinage du masque en cours… | Conserver |
| [MasksPanel.qml:551](../../src/qml/MasksPanel.qml#L551) | Texte ou état QML | Aperçu de l’affinage par le modèle de détection | Aperçu de l’affinage par le modèle de détection | Conserver |
| [MasksPanel.qml:643](../../src/qml/MasksPanel.qml#L643) | Texte ou état QML | Tracez un contour. Il se ferme quand vous relâchez. | Tracez un contour. Il se ferme quand vous relâchez. | Conserver |
| [MasksPanel.qml:644](../../src/qml/MasksPanel.qml#L644) | Texte ou état QML | Déplacez les deux poignées sur l'image : effet entier avant la première, aucun après la seconde. | Déplacez les deux poignées sur l'image : effet entier avant la première, aucun après la seconde. | Conserver |
| [MasksPanel.qml:645](../../src/qml/MasksPanel.qml#L645) | Texte ou état QML | Déplacez le centre et les bords sur l'image. | Déplacez le centre et les bords sur l'image. | Conserver |
| [MasksPanel.qml:646](../../src/qml/MasksPanel.qml#L646) | Texte ou état QML | Déplacez les extrémités pour orienter le cône et les poignées latérales pour l’élargir. Les largeurs sont relatives au grand côté de l’image. | Déplacez les extrémités pour orienter le cône et les poignées latérales pour l’élargir. Les largeurs sont relatives au grand côté de l’image. | Conserver |
| [MasksPanel.qml:647](../../src/qml/MasksPanel.qml#L647) | Texte ou état QML | Choisit les tons de l'image avant toute retouche. | Choisit les tons de l'image avant toute retouche. | Conserver |
| [MasksPanel.qml:648](../../src/qml/MasksPanel.qml#L648) | Texte ou état QML | Zone choisie par le modèle de détection. Ajoutez, soustrayez ou intersectez une autre forme pour la corriger. | Zone choisie par le modèle de détection. Ajoutez, soustrayez ou intersectez une autre forme pour la corriger. | Conserver |
| [OpticsModule.qml:30](../../src/qml/OpticsModule.qml#L30) | Infobulle | Corrige la distorsion et le vignettage lorsque le profil LCP contient ces données. | Corrige la distorsion et le vignettage lorsque le profil LCP contient ces données. | Conserver |
| [OpticsModule.qml:47](../../src/qml/OpticsModule.qml#L47) | Infobulle | Recalage chromatique latéral rouge/bleu selon le LCP. Ne traite pas les franges longitudinales. | Recalage chromatique latéral rouge/bleu selon le LCP. Ne traite pas les franges longitudinales. | Conserver |
| [PanelResizeHandle.qml:69](../../src/qml/PanelResizeHandle.qml#L69) | Infobulle |  — glisser ou flèches ; double-clic pour réinitialiser |  — glisser ou flèches ; double-clic pour réinitialiser | Conserver |
| [PhotoContextMenu.qml:79](../../src/qml/PhotoContextMenu.qml#L79) | Texte ou état QML | Ouvrir cette image pour agir sur ses retouches | Ouvrir cette image pour agir sur ses retouches | Conserver |
| [PointColorModule.qml:81](../../src/qml/PointColorModule.qml#L81) | Texte ou état QML | Cliquez dans la photo (Échap pour annuler) | Cliquez dans la photo (Échap pour annuler) | Conserver |
| [PointColorModule.qml:82](../../src/qml/PointColorModule.qml#L82) | Texte ou état QML | Sélectionner une couleur dans la photo | Sélectionner une couleur dans la photo | Conserver |
| [PointColorModule.qml:262](../../src/qml/PointColorModule.qml#L262) | Texte ou état QML | La visualisation montre en couleur ce que touche la couleur sélectionnée, le reste en gris (aperçu seulement). | La visualisation montre en couleur ce que touche la couleur sélectionnée, le reste en gris (aperçu seulement). | Conserver |
| [PreferencesDialog.qml:126](../../src/qml/PreferencesDialog.qml#L126) | Texte ou état QML | Préférences en lecture seule : format invalide, plus récent ou fichier inaccessible. | Préférences en lecture seule : format invalide, plus récent ou fichier inaccessible. | Conserver |
| [ProcessingStatus.qml:14](../../src/qml/ProcessingStatus.qml#L14) | Texte ou état QML | Aperçu boîtier — développement en cours… | Aperçu boîtier — développement en cours… | Conserver |
| [ProcessingStatus.qml:15](../../src/qml/ProcessingStatus.qml#L15) | Texte ou état QML | Aperçu géométrique rapide… | Aperçu géométrique rapide… | Conserver |
| [ProcessingStatus.qml:15](../../src/qml/ProcessingStatus.qml#L15) | Texte ou état QML | Traitement en cours… | Traitement en cours… | Conserver |
| [RawCalibrationModule.qml:18](../../src/qml/RawCalibrationModule.qml#L18) | Texte ou état QML | Calibration RAW — rendu du boîtier | Calibration RAW — rendu du boîtier | Conserver |
| [RawCalibrationModule.qml:28](../../src/qml/RawCalibrationModule.qml#L28) | Texte ou état QML | Choisir le manifeste… | Choisir le manifeste… | Conserver |
| [RawCalibrationModule.qml:36](../../src/qml/RawCalibrationModule.qml#L36) | Texte ou état QML | Aucun manifeste sélectionné | Aucun manifeste sélectionné | Conserver |
| [RawDevelopmentModule.qml:81](../../src/qml/RawDevelopmentModule.qml#L81) | Texte ou état QML | Profils DCP/LCP et réglages enregistrés par image dans le fichier .ipr. Camera Neutral et calibration actifs par défaut pour les boîtiers et modes compatibles. Configuration de calibration mise à jour automatiquement. Nouveaux ISO et hautes lumières à vérifier visuellement ; un boîtier ou mode inconnu ne reçoit pas une règle d'un autre appareil. | Profils DCP/LCP et réglages enregistrés par image dans le fichier .ipr. Camera Neutral et calibration actifs par défaut pour les boîtiers et modes compatibles. Configuration de calibration mise à jour automatiquement. Nouveaux ISO et hautes lumières à vérifier visuellement ; un boîtier ou mode inconnu ne reçoit pas une règle d'un autre appareil. | Conserver |
| [RawDevelopmentModule.qml:87](../../src/qml/RawDevelopmentModule.qml#L87) | Texte ou état QML | Un redécodage peut être nécessaire (balance des blancs, calibration ou tampon indisponible). | Un redécodage peut être nécessaire (balance des blancs, calibration ou tampon indisponible). | Conserver |
| [RetouchPanel.qml:36](../../src/qml/RetouchPanel.qml#L36) | Texte ou état QML | Peignez ce qui doit disparaître : la zone est inventée à partir de ce qui l'entoure. Convaincant sur un ciel ou une texture régulière, à vérifier ailleurs. | Peignez ce qui doit disparaître : la zone est inventée à partir de ce qui l'entoure. Convaincant sur un ciel ou une texture régulière, à vérifier ailleurs. | Conserver |
| [RetouchPanel.qml:38](../../src/qml/RetouchPanel.qml#L38) | Texte ou état QML | Peignez la zone : elle prend la texture d'un autre endroit, à la lumière de ses alentours. Idéal pour une poussière ou un petit défaut. | Peignez la zone : elle prend la texture d'un autre endroit, à la lumière de ses alentours. Idéal pour une poussière ou un petit défaut. | Conserver |
| [RetouchPanel.qml:40](../../src/qml/RetouchPanel.qml#L40) | Texte ou état QML | Peignez la zone à remplacer, puis cliquez sur l'endroit à copier. Le résultat s'applique automatiquement. | Peignez la zone à remplacer, puis cliquez sur l'endroit à copier. Le résultat s'applique automatiquement. | Conserver |
| [RetouchPanel.qml:199](../../src/qml/RetouchPanel.qml#L199) | Texte ou état QML | Retire ce qui ne doit pas être dans la photo. Ce qui remplace la zone est reconstruit, pas retrouvé. La photo d'origine ne change pas, et chaque retouche peut être modifiée ou retirée. | Retire ce qui ne doit pas être dans la photo. Ce qui remplace la zone est reconstruit, pas retrouvé. La photo d'origine ne change pas, et chaque retouche peut être modifiée ou retirée. | Conserver |
| [RetouchPanel.qml:259](../../src/qml/RetouchPanel.qml#L259) | Texte ou état QML | Analyse de l'image par le modèle de détection… | Analyse de l'image par le modèle de détection… | Conserver |
| [RetouchPanel.qml:262](../../src/qml/RetouchPanel.qml#L262) | Texte ou état QML | Cliquez sur l'objet à retirer. Clic droit ou Alt+clic : exclure une zone. | Cliquez sur l'objet à retirer. Clic droit ou Alt+clic : exclure une zone. | Conserver |
| [RetouchPanel.qml:263](../../src/qml/RetouchPanel.qml#L263) | Texte ou état QML | Complétez par d'autres clics, puis validez quand la zone affichée convient. | Complétez par d'autres clics, puis validez quand la zone affichée convient. | Conserver |
| [RetouchPanel.qml:342](../../src/qml/RetouchPanel.qml#L342) | Texte ou état QML | La zone est l'objet choisi, élargi de la marge. Peignez pour la compléter. | La zone est l'objet choisi, élargi de la marge. Peignez pour la compléter. | Conserver |
| [RetouchPanel.qml:348](../../src/qml/RetouchPanel.qml#L348) | Texte ou état QML | L'objet de cette retouche est introuvable dans le dossier .ipr-data de la photo : la retouche est ignorée. | L'objet de cette retouche est introuvable dans le dossier .ipr-data de la photo : la retouche est ignorée. | Conserver |
| [RetouchPanel.qml:368](../../src/qml/RetouchPanel.qml#L368) | Texte ou état QML | 1. Peignez sur la photo la zone à remplacer. | 1. Peignez sur la photo la zone à remplacer. | Conserver |
| [RetouchPanel.qml:370](../../src/qml/RetouchPanel.qml#L370) | Texte ou état QML | 2. Cliquez sur la photo à l'endroit à copier, ou faites glisser le repère Source. La correction est appliquée au relâchement. | 2. Cliquez sur la photo à l'endroit à copier, ou faites glisser le repère Source. La correction est appliquée au relâchement. | Conserver |
| [RetouchPanel.qml:371](../../src/qml/RetouchPanel.qml#L371) | Texte ou état QML | Résultat appliqué. Peignez pour compléter la cible, choisissez une autre source ou cliquez sur Terminer. | Résultat appliqué. Peignez pour compléter la cible, choisissez une autre source ou cliquez sur Terminer. | Conserver |
| [Setting.qml:656](../../src/qml/Setting.qml#L656) | Texte ou état QML | Boîtier non qualifié : le bruit est estimé sur la photo. Pour un débruitage IA le plus performant et fiable, une qualification du bruit du boîtier est recommandée. | IPR estime le bruit à partir de cette photo. Vérifiez le rendu dans les ombres et les détails fins. | Réécrire |
| [Setting.qml:916](../../src/qml/Setting.qml#L916) | Texte ou état QML | Choisir la destination… | Choisir la destination… | Conserver |
| [Setting.qml:945](../../src/qml/Setting.qml#L945) | Texte ou état QML | Exporter la sélection (%1)… | Exporter la sélection (%1)… | Conserver |
| [Setting.qml:1026](../../src/qml/Setting.qml#L1026) | Titre de dialogue | Exporter la sélection dans… | Exporter la sélection dans… | Conserver |
| [Setting.qml:1043](../../src/qml/Setting.qml#L1043) | Texte ou état QML | L’image a changé. Fermez ce récapitulatif et recommencez l’export. | L’image a changé. Fermez ce récapitulatif et recommencez l’export. | Conserver |
| [Setting.qml:1044](../../src/qml/Setting.qml#L1044) | Texte ou état QML | Attendez la fin du traitement avant d’exporter. | Attendez la fin du traitement avant d’exporter. | Conserver |
| [SettingsSection.qml:96](../../src/qml/SettingsSection.qml#L96) | Infobulle | Au moins un réglage numérique diffère de sa valeur de réinitialisation | Au moins un réglage numérique diffère de sa valeur de réinitialisation | Conserver |
| [ThumbnailRibbon.qml:127](../../src/qml/ThumbnailRibbon.qml#L127) | Texte ou état QML |  — sélectionnée pour traitement groupé |  — sélectionnée pour traitement groupé | Conserver |
| [ThumbnailRibbon.qml:198](../../src/qml/ThumbnailRibbon.qml#L198) | Texte ou état QML | Sélectionner %1 pour traitement groupé | Sélectionner %1 pour traitement groupé | Conserver |
| [ThumbnailRibbon.qml:278](../../src/qml/ThumbnailRibbon.qml#L278) | Texte ou état QML | Sélectionnez un dossier pour afficher ses images. | Sélectionnez un dossier pour afficher ses images. | Conserver |
| [ToneCurveModule.qml:181](../../src/qml/ToneCurveModule.qml#L181) | Infobulle | Fond monochrome : luminance de l’aperçu sRGB, sur une échelle proche de celle des courbes. | Fond monochrome : luminance de l’aperçu sRGB, sur une échelle proche de celle des courbes. | Conserver |
| [ToneCurveModule.qml:257](../../src/qml/ToneCurveModule.qml#L257) | Texte ou état QML | Double-cliquez pour ajouter une poignée, faites-la glisser pour modifier la courbe et utilisez le clic droit pour supprimer une poignée. Les extrémités se déplacent aussi : noir relevé ou blancs coupés. | Double-cliquez pour ajouter une poignée, faites-la glisser pour modifier la courbe et utilisez le clic droit pour supprimer une poignée. Les extrémités se déplacent aussi : noir relevé ou blancs coupés. | Conserver |

## Développement RAW

| Emplacement | Contexte | Texte actuel | Proposition | Action |
| --- | --- | --- | --- | --- |
| [CameraDng.cpp:133](../../src/raw/CameraDng.cpp#L133) | Motif remonté | Le signal à écrire est vide ou d'un type inattendu. | Le signal à écrire est vide ou d'un type inattendu. | Conserver |
| [CameraDng.cpp:136](../../src/raw/CameraDng.cpp#L136) | Motif remonté | La balance des blancs du signal est inconnue. | IPR ne peut pas lire ou écrire ce DNG. Les détails sont dans le journal. | Résumé à l’écran, détail au journal |
| [CameraDng.cpp:138](../../src/raw/CameraDng.cpp#L138) | Motif remonté | La matrice couleur du boîtier est inconnue. | La matrice couleur du boîtier est inconnue. | Conserver |
| [CameraDng.cpp:142](../../src/raw/CameraDng.cpp#L142) | Motif remonté | Impossible de créer le fichier DNG. | Impossible de créer le fichier DNG. | Conserver |
| [CameraDng.cpp:187](../../src/raw/CameraDng.cpp#L187) | Motif remonté | Impossible d'écrire les métadonnées DNG. | IPR n’a pas pu enregistrer le fichier. Vérifiez le format et la destination. Les détails sont dans le journal. | Reformuler si affiché. Détail au journal |
| [CameraDng.cpp:196](../../src/raw/CameraDng.cpp#L196) | Motif remonté | Impossible d'écrire les pixels DNG. | Impossible d'écrire les pixels DNG. | Conserver |
| [CameraDng.cpp:200](../../src/raw/CameraDng.cpp#L200) | Motif remonté | Impossible de terminer l'écriture du DNG. | IPR n’a pas pu enregistrer le fichier. Vérifiez le format et la destination. Les détails sont dans le journal. | Reformuler si affiché. Détail au journal |
| [CameraDng.cpp:217](../../src/raw/CameraDng.cpp#L217) | Motif remonté | Impossible d'ouvrir le fichier DNG. | Impossible d'ouvrir le fichier DNG. | Conserver |
| [CameraDng.cpp:221](../../src/raw/CameraDng.cpp#L221) | Motif remonté | Ce DNG n'est pas un signal caméra écrit par IPR. | Ce DNG n'est pas un signal caméra écrit par IPR. | Conserver |
| [CameraDng.cpp:233](../../src/raw/CameraDng.cpp#L233) | Motif remonté | Structure inattendue du fichier DNG. | IPR ne peut pas lire ou écrire ce DNG. Les détails sont dans le journal. | Résumé à l’écran, détail au journal |
| [CameraDng.cpp:240](../../src/raw/CameraDng.cpp#L240) | Motif remonté | Description invalide dans le fichier DNG. | IPR ne peut pas lire ou écrire ce DNG. Les détails sont dans le journal. | Résumé à l’écran, détail au journal |
| [CameraDng.cpp:266](../../src/raw/CameraDng.cpp#L266) | Motif remonté | Impossible de lire les pixels du DNG. | IPR ne peut pas lire ou écrire ce DNG. Les détails sont dans le journal. | Résumé à l’écran, détail au journal |
| [CameraSignal.cpp:43](../../src/raw/CameraSignal.cpp#L43) | Motif remonté | Profil DCP absent ou incompatible avec le boîtier. | Choisissez un profil couleur compatible avec ce boîtier. | Réécrire |
| [CfaNoiseStage.cpp:123](../../src/raw/CfaNoiseStage.cpp#L123) | Motif remonté | neural CFA stage not configured | neural CFA stage not configured | Conserver |
| [CfaNoiseStage.cpp:134](../../src/raw/CfaNoiseStage.cpp#L134) | Motif remonté | CFA pattern unusable for the noise estimate | CFA pattern unusable for the noise estimate | Conserver |
| [CfaNoiseStage.cpp:141](../../src/raw/CfaNoiseStage.cpp#L141) | Motif remonté | ;  | ;  | Conserver |
| [CfaNoiseStage.cpp:148](../../src/raw/CfaNoiseStage.cpp#L148) | Motif remonté | noise law or CFA pattern unusable for the neural stage | noise law or CFA pattern unusable for the neural stage | Conserver |
| [NeuralCfa.cpp:54](../../src/raw/NeuralCfa.cpp#L54) | Motif remonté | neural model manifest is not a JSON object | Le modèle de débruitage est illisible ou incompatible. Vérifiez son installation. | Résumé à l’écran, détail au journal |
| [NeuralCfa.cpp:65](../../src/raw/NeuralCfa.cpp#L65) | Motif remonté | neural model manifest lacks a model id, SHA-256 or input divisor | Le modèle de débruitage est illisible ou incompatible. Vérifiez son installation. | Résumé à l’écran, détail au journal |
| [NeuralCfa.cpp:70](../../src/raw/NeuralCfa.cpp#L70) | Motif remonté | neural model manifest lacks the 2x2 pattern of its noise laws | Le modèle de débruitage est illisible ou incompatible. Vérifiez son installation. | Résumé à l’écran, détail au journal |
| [NeuralCfa.cpp:78](../../src/raw/NeuralCfa.cpp#L78) | Motif remonté | neural model manifest has an unknown CFA colour | Le modèle de débruitage est illisible ou incompatible. Vérifiez son installation. | Résumé à l’écran, détail au journal |
| [NeuralCfa.cpp:85](../../src/raw/NeuralCfa.cpp#L85) | Motif remonté | neural model manifest pattern is not a Bayer cell | Le modèle de débruitage est illisible ou incompatible. Vérifiez son installation. | Résumé à l’écran, détail au journal |
| [NeuralCfa.cpp:129](../../src/raw/NeuralCfa.cpp#L129) | Motif remonté | Débruitage IA indisponible à ISO %1 pour ce boîtier. | Le débruitage IA est indisponible à ISO %1 sur ce boîtier. | Réécrire |
| [NeuralCfa.cpp:130](../../src/raw/NeuralCfa.cpp#L130) | État ou détail transmis | Débruitage IA indisponible pour ce boîtier. | Ce boîtier est incompatible avec le débruitage IA. Les réglages classiques restent accessibles. | Réécrire |
| [NeuralCfa.cpp:144](../../src/raw/NeuralCfa.cpp#L144) | Motif remonté | neural strength outside (0, 1] | Le modèle de débruitage est illisible ou incompatible. Vérifiez son installation. | Résumé à l’écran, détail au journal |
| [NoiseLaw.cpp:35](../../src/raw/NoiseLaw.cpp#L35) | Motif remonté | each ISO needs a positive value and four CFA positions | IPR n’a pas pu établir une loi de bruit pour cette photo. Utilisez les réglages classiques. | Résumé à l’écran, détail au journal |
| [NoiseLaw.cpp:41](../../src/raw/NoiseLaw.cpp#L41) | Motif remonté | ISO %1: read variance must be positive | ISO %1: read variance must be positive | Conserver |
| [NoiseLaw.cpp:46](../../src/raw/NoiseLaw.cpp#L46) | Motif remonté | ISO %1: shot slope must be positive or null | ISO %1: shot slope must be positive or null | Conserver |
| [NoiseLaw.cpp:81](../../src/raw/NoiseLaw.cpp#L81) | Motif remonté | noise law catalogue is not a JSON object | IPR n’a pas pu établir une loi de bruit pour cette photo. Utilisez les réglages classiques. | Résumé à l’écran, détail au journal |
| [NoiseLaw.cpp:86](../../src/raw/NoiseLaw.cpp#L86) | Motif remonté | unsupported noise law catalogue schema | IPR n’a pas pu établir une loi de bruit pour cette photo. Utilisez les réglages classiques. | Résumé à l’écran, détail au journal |
| [NoiseLaw.cpp:97](../../src/raw/NoiseLaw.cpp#L97) | Motif remonté | each camera needs a make and a model | IPR n’a pas pu établir une loi de bruit pour cette photo. Utilisez les réglages classiques. | Résumé à l’écran, détail au journal |
| [NoiseLaw.cpp:111](../../src/raw/NoiseLaw.cpp#L111) | Motif remonté | %1 %2: ISO list empty or duplicated | %1 %2: ISO list empty or duplicated | Conserver |
| [NoiseLaw.cpp:117](../../src/raw/NoiseLaw.cpp#L117) | Motif remonté | noise law catalogue lists no camera | IPR n’a pas pu établir une loi de bruit pour cette photo. Utilisez les réglages classiques. | Résumé à l’écran, détail au journal |
| [NoiseLaw.cpp:131](../../src/raw/NoiseLaw.cpp#L131) | Motif remonté | noise law catalogue larger than 1 MiB | IPR n’a pas pu établir une loi de bruit pour cette photo. Utilisez les réglages classiques. | Résumé à l’écran, détail au journal |
| [NoiseLaw.cpp:149](../../src/raw/NoiseLaw.cpp#L149) | Motif remonté | no measured noise law for %1 %2 | no measured noise law for %1 %2 | Conserver |
| [NoiseLaw.cpp:164](../../src/raw/NoiseLaw.cpp#L164) | Motif remonté | ISO %1 outside the measured noise laws of %2 %3 | ISO %1 outside the measured noise laws of %2 %3 | Conserver |
| [NoiseLaw.cpp:286](../../src/raw/NoiseLaw.cpp#L286) | Motif remonté | no mosaic to estimate the noise law from | IPR n’a pas pu établir une loi de bruit pour cette photo. Utilisez les réglages classiques. | Résumé à l’écran, détail au journal |
| [NoiseLaw.cpp:290](../../src/raw/NoiseLaw.cpp#L290) | Motif remonté | no optical black to read the read noise from | IPR n’a pas pu établir une loi de bruit pour cette photo. Utilisez les réglages classiques. | Résumé à l’écran, détail au journal |
| [NoiseLaw.cpp:293](../../src/raw/NoiseLaw.cpp#L293) | État ou détail transmis | estimated from this photo (no qualified law for this camera) | IPR n’a pas pu établir une loi de bruit pour cette photo. Utilisez les réglages classiques. | Résumé à l’écran, détail au journal |
| [RawDecoder.cpp:69](../../src/raw/RawDecoder.cpp#L69) | Motif remonté | Un décodeur RAW et au moins une extension sont requis. | Un décodeur RAW et au moins une extension sont requis. | Conserver |
| [RawDecoder.cpp:81](../../src/raw/RawDecoder.cpp#L81) | Motif remonté | La liste d'extensions RAW est invalide. | La liste d'extensions RAW est invalide. | Conserver |
| [RawDecoder.cpp:94](../../src/raw/RawDecoder.cpp#L94) | Motif remonté | Un décodeur existe déjà pour .%1. | Un décodeur existe déjà pour .%1. | Conserver |
| [RawDecoder.cpp:434](../../src/raw/RawDecoder.cpp#L434) | Motif remonté | Chargement annulé. | Ouverture annulée. | Harmoniser |
| [RawDecoder.cpp:445](../../src/raw/RawDecoder.cpp#L445) | Motif remonté | Aucun profil de couleur pour %1 : ce fichier a besoin de celui de son boîtier. | Aucun profil de couleur pour %1 : ce fichier a besoin de celui de son boîtier. | Conserver |
| [RawDecoder.cpp:459](../../src/raw/RawDecoder.cpp#L459) | État ou détail transmis | DCP %1 → Rec.2020 linéaire | DCP %1 → Rec.2020 linéaire | Conserver |
| [RawDecoder.cpp:614](../../src/raw/RawDecoder.cpp#L614) | Motif remonté | Chargement annulé. | Ouverture annulée. | Harmoniser |
| [RawDecoder.cpp:694](../../src/raw/RawDecoder.cpp#L694) | État ou détail transmis | Aucune règle compatible avec ce boîtier, profil et mode capteur. | Le développement de ce RAW est indisponible avec les réglages choisis. Les détails sont dans le journal. | Reformuler si affiché. Détail au journal |
| [RawDecoder.cpp:775](../../src/raw/RawDecoder.cpp#L775) | État ou détail transmis | LibRaw n'a pas fourni une image RGB 16 bits. | Le RAW n’a pas pu être converti en image exploitable. Les détails sont dans le journal. | Réécrire |
| [RawDecoder.cpp:930](../../src/raw/RawDecoder.cpp#L930) | État ou détail transmis | Aucune vignette embarquée n'est disponible. | Aucune vignette embarquée n'est disponible. | Conserver |
| [RawDecoder.cpp:965](../../src/raw/RawDecoder.cpp#L965) | Motif remonté | LibRaw a fourni une vignette non prise en charge. | LibRaw a fourni une vignette non prise en charge. | Conserver |
| [RawDecoder.cpp:995](../../src/raw/RawDecoder.cpp#L995) | Motif remonté | LibRaw n'a pas fourni d'image exploitable pour la vignette. | LibRaw n'a pas fourni d'image exploitable pour la vignette. | Conserver |
| [RawDecoder.cpp:1048](../../src/raw/RawDecoder.cpp#L1048) | Motif remonté | Un changement de profil calibré nécessite un nouveau décodage. | Le développement de ce RAW est indisponible avec les réglages choisis. Les détails sont dans le journal. | Reformuler si affiché. Détail au journal |
| [RawDecoder.cpp:1054](../../src/raw/RawDecoder.cpp#L1054) | Motif remonté | Profil DCP absent ou incompatible avec le boîtier. | Choisissez un profil couleur compatible avec ce boîtier. | Réécrire |
| [RawDecoder.cpp:1173](../../src/raw/RawDecoder.cpp#L1173) | Motif remonté | Aucun décodeur n'est enregistré pour .%1. | Cette installation d’IPR ne peut pas ouvrir les fichiers .%1. | Réécrire |
| [RawDecoder.cpp:1189](../../src/raw/RawDecoder.cpp#L1189) | Motif remonté | Le décodeur n'a pas fourni un master Rec.2020 linéaire RGBA fini. | IPR n’a pas pu développer ce RAW. Les détails du décodage sont dans le journal. | Réécrire |
| [RawDecoder.cpp:1218](../../src/raw/RawDecoder.cpp#L1218) | Motif remonté | Aucun lecteur de vignette enregistré pour .%1. | Aucun lecteur de vignette enregistré pour .%1. | Conserver |
| [RawDevelopment.cpp:25](../../src/raw/RawDevelopment.cpp#L25) | Motif remonté | Entrée RAW non prise en charge par le développement IPR. | Entrée RAW non prise en charge par le développement IPR. | Conserver |
| [RawDevelopment.cpp:58](../../src/raw/RawDevelopment.cpp#L58) | Motif remonté | Débruitage de la mosaïque impossible. | Débruitage de la mosaïque impossible. | Conserver |
| [RawDevelopment.cpp:62](../../src/raw/RawDevelopment.cpp#L62) | Motif remonté | Développement annulé. | Développement annulé. | Conserver |
| [RawDevelopment.cpp:111](../../src/raw/RawDevelopment.cpp#L111) | Motif remonté | Dématriçage annulé ou impossible. | Dématriçage annulé ou impossible. | Conserver |

## Empilement

| Emplacement | Contexte | Texte actuel | Proposition | Action |
| --- | --- | --- | --- | --- |
| [StackAlignment.cpp:472](../../src/stack/StackAlignment.cpp#L472) | Motif remonté | Dimensions différentes de l'image de référence. | Dimensions différentes de l'image de référence. | Conserver |
| [StackAlignment.cpp:488](../../src/stack/StackAlignment.cpp#L488) | Motif remonté | Annulé. | Annulé. | Conserver |
| [StackAlignment.cpp:540](../../src/stack/StackAlignment.cpp#L540) | Motif remonté | Pas assez de détails communs pour recaler cette image. | Pas assez de détails communs pour recaler cette image. | Conserver |
| [StackAlignment.cpp:544](../../src/stack/StackAlignment.cpp#L544) | Motif remonté | Le recalage trouvé n'est pas plausible pour une même scène. | Le recalage trouvé n'est pas plausible pour une même scène. | Conserver |
| [StackJob.cpp:126](../../src/stack/StackJob.cpp#L126) | Motif remonté | Annulé. | Annulé. | Conserver |
| [StackJob.cpp:132](../../src/stack/StackJob.cpp#L132) | Motif remonté | Il faut au moins deux images pour un empilement. | Il faut au moins deux images pour un empilement. | Conserver |
| [StackJob.cpp:136](../../src/stack/StackJob.cpp#L136) | Motif remonté | L'image de référence n'appartient pas à la série. | L'image de référence n'appartient pas à la série. | Conserver |
| [StackJob.cpp:152](../../src/stack/StackJob.cpp#L152) | État ou détail transmis | L'image de référence n'a pas pu être décodée. | L'image de référence n'a pas pu être décodée. | Conserver |
| [StackJob.cpp:162](../../src/stack/StackJob.cpp#L162) | Motif remonté | Espace disque insuffisant dans %1 : %2 Go nécessaires pour le tampon. | Espace disque insuffisant dans %1 : %2 Go nécessaires pour le tampon. | Conserver |
| [StackJob.cpp:169](../../src/stack/StackJob.cpp#L169) | Motif remonté | Impossible de créer le dossier tampon dans %1. | Impossible de créer le dossier tampon dans %1. | Conserver |
| [StackJob.cpp:199](../../src/stack/StackJob.cpp#L199) | Motif remonté | Écriture impossible dans le dossier tampon (disque plein ?). | IPR ne peut pas écrire dans le dossier temporaire. Vérifiez l’espace libre. | Réécrire |
| [StackJob.cpp:218](../../src/stack/StackJob.cpp#L218) | État ou détail transmis | Image illisible. | Image illisible. | Conserver |
| [StackJob.cpp:219](../../src/stack/StackJob.cpp#L219) | État ou détail transmis | Dimensions différentes de l'image de référence. | Dimensions différentes de l'image de référence. | Conserver |
| [StackJob.cpp:244](../../src/stack/StackJob.cpp#L244) | Motif remonté | Sujet trop grand pour la seconde passe. | Sujet trop grand pour la seconde passe. | Conserver |
| [StackJob.cpp:267](../../src/stack/StackJob.cpp#L267) | Motif remonté | Écriture impossible dans le dossier tampon (disque plein ?). | IPR ne peut pas écrire dans le dossier temporaire. Vérifiez l’espace libre. | Réécrire |
| [StackJob.cpp:282](../../src/stack/StackJob.cpp#L282) | Motif remonté | Aucune autre image n'a pu être recalée sur la référence. | Aucune autre image n'a pu être recalée sur la référence. | Conserver |
| [StackJob.cpp:287](../../src/stack/StackJob.cpp#L287) | Motif remonté | Les images recalées n'ont aucune zone commune. | Les images recalées n'ont aucune zone commune. | Conserver |
| [StackJob.cpp:315](../../src/stack/StackJob.cpp#L315) | Motif remonté | Lecture impossible dans le dossier tampon. | Lecture impossible dans le dossier tampon. | Conserver |
| [StackJob.cpp:324](../../src/stack/StackJob.cpp#L324) | Motif remonté | Fusion impossible. | Fusion impossible. | Conserver |
| [StackSession.cpp:63](../../src/stack/StackSession.cpp#L63) | État ou détail transmis | Mémoire insuffisante pour le moment : fermez d'autres applications, puis recommencez. | Mémoire insuffisante pour le moment : fermez d'autres applications, puis recommencez. | Conserver |
| [StackSession.cpp:122](../../src/stack/StackSession.cpp#L122) | Bandeau d’état | Sélectionnez au moins deux photos dans le ruban. | Sélectionnez au moins deux photos dans le ruban. | Conserver |
| [StackSession.cpp:133](../../src/stack/StackSession.cpp#L133) | Bandeau d’état | Empilement de %1 photos… | Empilement de %1 photos… | Conserver |
| [StackSession.cpp:147](../../src/stack/StackSession.cpp#L147) | Bandeau d’état | Sélectionnez au moins deux photos dans le ruban. | Sélectionnez au moins deux photos dans le ruban. | Conserver |
| [StackSession.cpp:159](../../src/stack/StackSession.cpp#L159) | Bandeau d’état | Assemblage de %1 photos en panorama… | Assemblage de %1 photos en panorama… | Conserver |
| [StackSession.cpp:173](../../src/stack/StackSession.cpp#L173) | Bandeau d’état | Sélectionnez au moins deux photos dans le ruban. | Sélectionnez au moins deux photos dans le ruban. | Conserver |
| [StackSession.cpp:184](../../src/stack/StackSession.cpp#L184) | Bandeau d’état | Fusion HDR de %1 expositions… | Fusion HDR de %1 expositions… | Conserver |
| [StackSession.cpp:208](../../src/stack/StackSession.cpp#L208) | Motif remonté | Mémoire insuffisante pour la fusion HDR. | Mémoire insuffisante pour la fusion HDR. | Conserver |
| [StackSession.cpp:232](../../src/stack/StackSession.cpp#L232) | État ou détail transmis | Aucun profil de couleur pour ce boîtier : la fusion HDR a besoin de son signal. | Aucun profil de couleur pour ce boîtier : la fusion HDR a besoin de son signal. | Conserver |
| [StackSession.cpp:269](../../src/stack/StackSession.cpp#L269) | État ou détail transmis | %1 : %2 | %1 : %2 | Conserver |
| [StackSession.cpp:293](../../src/stack/StackSession.cpp#L293) | Motif remonté | Mémoire insuffisante pour le panorama. | Mémoire insuffisante pour le panorama. | Conserver |
| [StackSession.cpp:304](../../src/stack/StackSession.cpp#L304) | État ou détail transmis | Mémoire insuffisante pour un panorama de cette taille. | Mémoire insuffisante pour un panorama de cette taille. | Conserver |
| [StackSession.cpp:325](../../src/stack/StackSession.cpp#L325) | Motif remonté | Aucun profil de couleur pour ce boîtier : le panorama a besoin de son signal. | Aucun profil de couleur pour ce boîtier : le panorama a besoin de son signal. | Conserver |
| [StackSession.cpp:373](../../src/stack/StackSession.cpp#L373) | Motif remonté | Mémoire insuffisante pour l'empilement. | Mémoire insuffisante pour l'empilement. | Conserver |
| [StackSession.cpp:393](../../src/stack/StackSession.cpp#L393) | État ou détail transmis | Aucun profil de couleur pour ce boîtier : l'empilement a besoin de son signal. | Aucun profil de couleur pour ce boîtier : l'empilement a besoin de son signal. | Conserver |
| [StackSession.cpp:429](../../src/stack/StackSession.cpp#L429) | Bandeau d’état | Assemblage annulé. | Assemblage annulé. | Conserver |
| [StackSession.cpp:430](../../src/stack/StackSession.cpp#L430) | État ou détail transmis | Échec de l'assemblage : %1 | Échec de l'assemblage : %1 | Conserver |
| [StackSession.cpp:444](../../src/stack/StackSession.cpp#L444) | Bandeau d’état | Panorama de %1 photos, %2 rangée(s), projection %3 : %4 × %5 pixels%6. Choisissez un format pour exporter. | Panorama de %1 photos, %2 rangée(s), projection %3 : %4 × %5 pixels%6. Choisissez un format pour exporter. | Conserver |
| [StackSession.cpp:450](../../src/stack/StackSession.cpp#L450) | Bandeau d’état | Attention : %1 % de cette image sont inventés, ce qui se verra probablement. Recadrez, ou retirez les photos les plus décalées. %2 | Attention : %1 % de cette image sont inventés, ce qui se verra probablement. Recadrez, ou retirez les photos les plus décalées. %2 | Conserver |
| [StackSession.cpp:456](../../src/stack/StackSession.cpp#L456) | État ou détail transmis | %1 expositions fusionnées sur %2 IL, %3 % de la surface conservée%4. Choisissez un format pour exporter. | %1 expositions fusionnées sur %2 IL, %3 % de la surface conservée%4. Choisissez un format pour exporter. | Conserver |
| [StackSession.cpp:460](../../src/stack/StackSession.cpp#L460) | État ou détail transmis | %1 % des pixels sont écrêtés sur toutes les vues : ils restent blancs, rien n'est inventé. | %1 % des pixels sont écrêtés sur toutes les vues : ils restent blancs, rien n'est inventé. | Conserver |
| [StackSession.cpp:467](../../src/stack/StackSession.cpp#L467) | Bandeau d’état | %1 photos empilées, %2 % de la surface conservée%3. Choisissez un format pour exporter. | %1 photos empilées, %2 % de la surface conservée%3. Choisissez un format pour exporter. | Conserver |
| [StackSession.cpp:471](../../src/stack/StackSession.cpp#L471) | État ou détail transmis | , turbulence corrigée sur le sujet avec les %1 vues les plus nettes | , turbulence corrigée sur le sujet avec les %1 vues les plus nettes | Conserver |
| [StackSession.cpp:479](../../src/stack/StackSession.cpp#L479) | Bandeau d’état | Annulation… | Annulation… | Conserver |
| [StackSession.cpp:502](../../src/stack/StackSession.cpp#L502) | Bandeau d’état | Destination ou format d'export invalide. | Destination ou format d'export invalide. | Conserver |
| [StackSession.cpp:506](../../src/stack/StackSession.cpp#L506) | Bandeau d’état | Export en cours… | Export en cours… | Conserver |
| [StackSession.cpp:547](../../src/stack/StackSession.cpp#L547) | État ou détail transmis | Échec du rendu : %1 | Échec du rendu : %1 | Conserver |
| [StackSession.cpp:569](../../src/stack/StackSession.cpp#L569) | Bandeau d’état | Export annulé. | Export annulé. | Conserver |
| [StackTurbulence.cpp:66](../../src/stack/StackTurbulence.cpp#L66) | Motif remonté | Zone du sujet invalide. | Zone du sujet invalide. | Conserver |
| [StackTurbulence.cpp:70](../../src/stack/StackTurbulence.cpp#L70) | Motif remonté | Trop peu de vues pour choisir les plus nettes. | Trop peu de vues pour choisir les plus nettes. | Conserver |
| [StackTurbulence.cpp:83](../../src/stack/StackTurbulence.cpp#L83) | Motif remonté | Annulé. | Annulé. | Conserver |
| [StackTurbulence.cpp:129](../../src/stack/StackTurbulence.cpp#L129) | Motif remonté | Trop peu de vues utilisables sur le sujet. | Trop peu de vues utilisables sur le sujet. | Conserver |
| [StackTurbulence.cpp:138](../../src/stack/StackTurbulence.cpp#L138) | Motif remonté | Fusion impossible. | Fusion impossible. | Conserver |
