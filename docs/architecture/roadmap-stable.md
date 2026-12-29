# Feuille de route stable — IPR v1.Y.X

*[Français](roadmap-stable.md) | [English](roadmap-stable_en.md)*

**État au 20 décembre 2026.** La bêta est close. Le plan part de la bêta
finale `v0.9.154-beta` : préversion sur `dev` (`1a78c8e`), puis release
`release-v0.9.154-beta` sur `main` (`b6ec60c`), promue du commit de `dev`
`2ad7986` dont la CI complète est verte. Les paquets Windows standalone (ZIP
et installateur) embarquent ONNX Runtime et les modèles de débruitage et de
détection. Les lots B6 (choix d'un objet au clic) et B9 (fusion HDR) sont
livrés et validés en partie ([#43](https://github.com/KimntexX/IPR/issues/43),
[#42](https://github.com/KimntexX/IPR/issues/42)). Depuis, les priorités P2 à
P8 sont dans `dev`, dont le dernier tag est `v0.9.211-beta` ; `main` n'a pas
été promue de nouveau. P1 attend des photos (section 3).

**v1 figée le 27 décembre 2026** au tag `v1.0.221` (`a81603c`), en attente
des dernières vérifications de l'utilisateur avant sa publication. **Priorité 1
après le déploiement de la v1.0.x : le dérush rapide**
([#91](https://github.com/KimntexX/IPR/issues/91), section 9).

La première stable avance **par petits lots**, dans l'ordre des priorités de
la section 3. Elle ne porte que sur les boîtiers Canon que l'utilisateur
possède et avec lesquels le logiciel fonctionne aujourd'hui : **EOS 60D
(CR2) et EOS R6 Mark III (CR3)**. Les manques sont figés sur ces deux
boîtiers, puis triés entre bloquant et confort (section 4).
[Release main](https://github.com/KimntexX/IPR/releases/tag/release-v0.9.154-beta) ·
[Préversion v0.9.154-beta](https://github.com/KimntexX/IPR/releases/tag/v0.9.154-beta)

![Feuille de route : bloquants de la v1, améliorations et nouvelles fonctions des versions v1.Y par domaine, puis une version majeure par marque](diagrams/roadmap-stable.svg)

*Graphique généré par `scripts/roadmap_graphic.py` à partir des sections 4, 9
et 11, et des issues ouvertes. L'ordre des marques est une proposition.*

[Feuille de route bêta](roadmap-beta.md) ·
[Matrice de validation](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/matrice-validation.md) ·
[Dépôt et versions publiées](https://github.com/KimntexX/IPR/releases)

## 1. État des lieux hors lots bêta

| Sujet | Disponible aujourd'hui | Travail restant pour la stable |
| --- | --- | --- |
| Téléchargement public et mises à jour | Releases GitHub, archives et empreintes produites par la chaîne de publication | Site FR/EN sur le Raspberry Pi à `ipr.drive-photo.fr`, liens et empreintes vérifiés, contrôle de mise à jour désactivable et formulaire de contribution volontaire. [#35](https://github.com/KimntexX/IPR/issues/35) · [#36](https://github.com/KimntexX/IPR/issues/36) |
| Installation Windows | Installateur Inno Setup par utilisateur dans la CI, avec procédure de vérification du cycle de vie. ZIP autonome disponible. Installation et premier lancement réussis sur une machine virtuelle Windows vierge le 10 décembre 2026. | Signature Authenticode d'un éditeur vérifié, mise à niveau depuis une version précédente, désinstallation, compte standard et chemin avec accents, vérification des modèles livrés. Étudier en parallèle un paquet Microsoft Store si l'installation sans avertissement SmartScreen dès le premier téléchargement est requise. [#33](https://github.com/KimntexX/IPR/issues/33) |
| Compatibilité Linux et macOS | Linux (décision du 10 décembre 2026, dans `dev`) : Flatpak et AppImage, les paquets natifs .deb, .rpm et Arch sont retirés. L'AppImage démarre dans les conteneurs Fedora 43, Debian 13, Ubuntu 24.04 et Arch ; le Flatpak se construit sur le runtime KDE 6.10, s'installe et démarre en CI. macOS (dans `dev`) : paquet autonome arm64 construit et démarré en CI, publié avec chaque release (Intel retiré le 14 décembre 2026) ; le site les présente comme expérimentaux. | Linux : essai sur un vrai bureau de chaque famille, puis Flathub (le Flatpak est publié avec chaque release depuis le 11 décembre 2026, chapitre d'installation du livre utilisateur écrit). macOS : essai sur un Mac, signature et notarisation Apple pour sortir de l'expérimental. [Paquets](../../packaging/README.md) · [#88](https://github.com/KimntexX/IPR/issues/88) · [#20](https://github.com/KimntexX/IPR/issues/20) |
| Bruit des boîtiers | Catalogue livré pour le R6 Mark III, estimateur à partir d'une photo compatible et indication « estimée » pour le parcours neuronal. Le script `build_noise_laws.py` convertit un banc de mesures déjà calculé. | Assistant local de prise de vues et qualification, loi réutilisable par boîtier et mode RAW, seuils de refus, deuxième boîtier CR2 qualifié, consommateur déclaré pour chaque débruiteur. [#32](https://github.com/KimntexX/IPR/issues/32) · [#34](https://github.com/KimntexX/IPR/issues/34) · [#35](https://github.com/KimntexX/IPR/issues/35) |
| Profils couleur et optiques | Calibration RAW et moteur DCP/LCP. Profils couleur Adobe lus localement dans la bêta. | Profils IPR mesurés sur mire pour les boîtiers retenus, parcours utilisateur de création, validation sur scènes réservées et décision de distribution des corrections optiques. [#26](https://github.com/KimntexX/IPR/issues/26) · [#38](https://github.com/KimntexX/IPR/issues/38) · [#39](https://github.com/KimntexX/IPR/issues/39) |
| Documentation, interface et support | Manuels, documentation technique et matrice de validation. | Interface FR/EN, sélecteur de langue, messages d'erreur et mémos d'aide traduits, manuels synchronisés avec le build livré et procédure de diagnostic partageable à la demande. [#17](https://github.com/KimntexX/IPR/issues/17) · [#37](https://github.com/KimntexX/IPR/issues/37) |
| Interopérabilité et robustesse du rendu | Export DNG ouvert dans Lightroom. Preuves de non-régression et matrices existantes. | Mesurer ouverture et rendu dans Photoshop et DxO si annoncés, éprouver migration des recettes et actifs, traitement annulé et disque plein. Publier la portée constatée. [#9](https://github.com/KimntexX/IPR/issues/9) · [#21](https://github.com/KimntexX/IPR/issues/21) · [#40](https://github.com/KimntexX/IPR/issues/40) |

## 2. Périmètre proposé pour la première stable

- **Un installateur par famille de systèmes si possible** (souhait de
  l'utilisateur du 10 décembre 2026). Windows x64 en priorité, avec
  installateur et ZIP portable. Linux : Flatpak pour les familles Red Hat,
  Debian/Ubuntu et Arch/Manjaro, AppImage en complément (glibc 2.39 ou plus
  récente), [#88](https://github.com/KimntexX/IPR/issues/88). macOS Apple Silicon : archive proposée comme
  expérimentale sur le site tant qu'aucun essai sur un Mac ni signature
  Apple ne l'a validée, [#20](https://github.com/KimntexX/IPR/issues/20).
  macOS Intel n'est pas une cible de la stable et a quitté la CI et les
  releases (décision du 14 décembre 2026, Homebrew ne le prend plus en
  charge) : ouvert aux contributions de ceux qui en ont besoin.
- **Valider tous les panneaux livrés sur le 60D et le R6 Mark III**, avec
  accord de l'utilisateur avant le premier tag stable. Ce sont les seuls
  boîtiers du périmètre de la v1.
- Le **R7** sort du critère de la stable : l'utilisateur ne le possède plus
  depuis le 24 octobre 2026. Ses fichiers existants (ISO ≥ 12800) forment un
  corpus figé, qui reste utilisable pour les études. Le **2000D**, le
  **6D Mark II** et le **R5** rejoindront le périmètre dans une stable
  suivante, à réception de leurs corpus et sur décision de l'utilisateur.
- Figer par boîtier les modes réels à couvrir (RAW complet, C-RAW ou autres
  variantes disponibles), les plages ISO, les objectifs témoins et les
  panneaux utilisables. La validation d'un RAW par le décodeur, l'existence
  d'un profil couleur et la qualification du bruit donnent trois preuves
  distinctes.
- Livrer l'assistant de qualification locale du bruit. Les styles de base
  IPR des deux boîtiers sont livrés (section 4, #39). Conserver le
  classique comme parcours de référence lorsque
  l'accélération ou le modèle neuronal compatible manque. Mesurer le rendu
  sur la machine de référence, puis vérifier le parcours de base sur une
  configuration moins équipée.

Au jalon de cadrage, inscrire dans la matrice le périmètre confirmé et les
preuves requises par cellule. Chaque restriction visible (format, mode RAW,
plateforme, accélération, export tiers) doit être cohérente dans l'IHM, le
manuel et la page de téléchargement.

## 3. Priorités de la première stable

Ordre fixé par l'utilisateur le 29 novembre 2026. Chaque lot suit le cycle
habituel : conception et tests, code, mesures, revue, puis contrôle de
l'utilisateur avant fusion dans `dev`. Un lot terminé ferme ses issues, ou
les met à jour pour ne garder que le confort (section 4).

| Ordre | Lot | Contenu | Terminé quand |
| --- | --- | --- | --- |
| P1 | **Valider la sortie d'OpenCV** | Revalidation photographique de l'étape O6 ([#29](https://github.com/KimntexX/IPR/issues/29)) : tons, détail, optique, géométrie, empilement et panorama, sur des scènes du 60D et du R6 Mark III, avec de nouvelles preuves JSON (les flous et rééchantillonnages ne sont plus identiques au bit près). Référence des déformations linéaire et cubique, aperçu de géométrie contre export, masques après une géométrie, alignement grossier de l'empilement ([#31](https://github.com/KimntexX/IPR/issues/31)). Première passe ASan et UBSan. Fin de la documentation de l'étape O5. | Preuves versionnées, contrôle visuel de l'utilisateur, #29 et #31 closes ou réduites au confort (vitesse de Lanczos, SIMD). |
| P2 | **Qualification des boîtiers** | Parcours de la section 6 dans l'application, outil utilisable hors de l'arbre de développement, estimateur porté en C++ dans la carte de bruit commune consommée par le débruitage classique et l'IA, affichage « qualifié / estimé » dans le panneau Bruit, guide de prise de vues ([#34](https://github.com/KimntexX/IPR/issues/34)). Loi du 60D, qualifiée le 13 novembre sur 136 RAW de 100 à 6400 ISO, à inscrire au catalogue `config/noise-laws.json` sur décision de l'utilisateur. Intégrer à cette occasion le travail de `patch_noise` et `patch_noise_algorithm` (section 5). | Qualification reproductible du R6 Mark III et du 60D dans IPR, profil local enregistré, importé et désactivable, consommateurs vérifiés. |
| P3 | **`ImageEditor` en cadenceur** | `imageeditor.cpp` compte 4 168 lignes, contre environ 2 800 en octobre. Déplacer les traitements par pixel et les utilitaires dupliqués dans des modules `.h`/`.cpp` derrière des interfaces courtes ; `ImageEditor` ne fait plus que séquencer. Reprendre les redondances C-15 à C-23 de l'audit du 1er novembre. Placé après P1, qui fixe les rendus de référence, et avant P4 à P8, qui touchent les propriétés de l'éditeur. | Tests posés avant le déplacement, rendus et exports identiques au pixel sur les scènes 60D et R6 Mark III, pas de régression de temps à 8 threads. |
| P4 | **Panneau des préférences** | Réorganiser `PreferencesDialog` (volets Apparence, Interface, RAW avancé) pour accueillir la langue (P5), les infobulles (P8), les fonctions d'IA et, plus tard, la vérification des mises à jour ([#36](https://github.com/KimntexX/IPR/issues/36)). Les défauts actuels sont relevés avec l'utilisateur au démarrage du lot. | Parcours validé par l'utilisateur, tests QML à jour. |
| P5 | **Interface en anglais** | Chaîne Qt Linguist, textes QML et C++ traduisibles, langue du système par défaut avec choix dans les préférences, formats de nombres, test qui refuse un texte non traduisible ([#37](https://github.com/KimntexX/IPR/issues/37)). Les manuels et le site suivent. | Application complète en français et en anglais, contrôlée par l'utilisateur. |
| P6 | **Retirer la case « Signal RAW signé »** | La case expérimentale de [Setting.qml](../../src/qml/Setting.qml) disparaît au profit d'un choix automatique, décidé le 31 octobre : boîtier dont le développement IPR est validé (60D, R6 Mark III) → développement signé ; autre boîtier → non signé. Le champ `developmentMode` des recettes reste lu ; décider si une recette existante en mode non signé sur un boîtier connu est convertie à l'ouverture, sans rompre l'historique des retouches. | Choix automatique testé par boîtier, migration des recettes testée, rendu contrôlé par l'utilisateur. |
| P7 | **Revue des messages** | Textes de l'histogramme et libellé « Exposition ± EV » ([#17](https://github.com/KimntexX/IPR/issues/17)), erreurs techniques jamais affichées brutes (détail dans le journal, avec #37), messages de l'IA qui disent la cause réelle (modèle absent, boîtier non qualifié, ressources), messages de refus. La liste des messages à revoir est établie avec l'utilisateur. | Messages relus par l'utilisateur, tests QML qui les lisent à jour. |
| P8 | **Infobulles d'aide** | Chaque bouton et curseur reçoit un texte court qui explique son effet. L'infobulle apparaît après 2 s de souris immobile sur la commande et disparaît au mouvement ou à la sortie. Activée par défaut, désactivable par une case des préférences (volet Interface). Un composant QML commun remplace les infobulles éparses ; les textes sont traduisibles (P5). | Couverture de toutes les commandes, tests du délai et de la désactivation, contrôle de l'utilisateur. |

**État au 5 décembre 2026.**

- **Fusionnés dans `dev`, après le contrôle de l'utilisateur :** P2, P3 ([#77](https://github.com/KimntexX/IPR/issues/77)), et P4 à P8.
- **P3 :** arrêté pour la v1 à 2 235 lignes, sans changer le contrat QML. Sortir les 36 réglages vient après la v1.
- **P1 :** les mesures de Codex sont faites, et la revue de l'utilisateur aussi : 81 cas sur 86 conviennent, aucun
  n'est jugé faux, et aucune correction de rendu n'est demandée à l'issue de cette revue. Les blancs, les noirs et la
  courbe de `6V1A0032`, et les deux piles du 60D, restent sans verdict. Restent un cas d'aberration chromatique réellement corrigée,
  un panorama vertical du R6 Mark III et une rafale du 60D, qui attendent des photos.

**Au 7 décembre 2026.**

- **Livrés dans `dev` :** ergonomie de la v1 (`v0.9.185-beta`), filtre du ruban (`v0.9.187-beta`),
  poignée de rotation du masque radial (`v0.9.188-beta`).
- **Préparation de la release (`patch_release`) :** audit des licences livrées, notices de Qt
  ajoutées aux paquets, matrice de validation et résumé de validation de la release à jour.
- **P1 :** les blancs, les noirs et la courbe de `6V1A0032` diffèrent de la référence de 40 niveaux
  sur 65 535 au plus, et de 0 au 95e centile : l'écart est invisible. L'utilisateur les juge conformes
  le 7 décembre ([réponses v002](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p1-o6-revue-utilisateur-v002-20261207T122639Z.json)). Les deux piles du 60D seront jugées avec la
  nouvelle rafale.

**Au 10 décembre 2026.**

- **Livrés dans `dev` :** préparation de la release (`v0.9.190-beta`) ; envoi des photos finies
  vers drive-photo (#81, validé en partie : un seul service, le protocole IPR v1) ; appui long sur
  le nom d'un réglage ou d'une valeur de masque pour voir la photo sans lui (`v0.9.197-beta`) ;
  commandes des drives regroupées dans **Édition → Drives** (import, envoi, gestion), plusieurs
  drives connectés, **Ouvrir depuis un drive…** grisé (`v0.9.200-beta`).
- **Accueil des autres stockages (`patch_storage_sources`, fusionné dans `dev` `80e1c4f`) :** le code
  reconnaît un fichier resté en ligne dans un dossier synchronisé et ne le télécharge pas pour
  une vignette ou un préchargement ; un drive déclare son protocole et son authentification ;
  les identifiants de dossier sont opaques. L'intégration des services eux-mêmes vient après la
  v1 (#80 à #87, section 4). [Drives et sources](drives-et-sources.md)
- **Installateurs par famille de systèmes :** Windows, installation et premier lancement réussis
  sur une machine virtuelle vierge (#33). Linux, Flatpak et AppImage dans `dev` le 10 décembre 2026,
  jetons des drives dans le trousseau via libsecret (#88). macOS, paquet autonome arm64
  construit et démarré en CI, publié comme expérimental (#20) ; Intel retiré le 14 décembre 2026.

**Au 20 décembre 2026.**

- **Livré dans `dev` :** gestionnaire de signatures (`v0.9.211-beta`). macOS Intel a quitté la CI
  et les releases. Flathub est écarté pour l'instant : le Flatpak se télécharge depuis la release.
- **Détourage (#41) :** l'utilisateur retient **SAM 2.1** pour la v1. « Affiner » reçoit désormais ses
  clics (`patch_detection_engine`) : la correction nette passe de 22,97 % à 42,29 % sur les
  14 références manuelles. Le réseau propre à IPR devient une amélioration de la stable (section 9).
- **Préparation de la v1 (`patch_release`) :** paquets de production, notes de version et liste de
  contrôle. Le tag, la promotion vers `main` et la publication attendent les bloquants de la
  section 4 et l'accord de l'utilisateur. [Préparation de la v1](../release/v1-preparation.md)

Ces lots ne remplacent pas les autres jalons (section 8) : la distribution,
la couleur et la recette photographique avancent en parallèle quand ils ne
dépendent pas d'un lot prioritaire.

## 4. Tri des issues ouvertes pour le 60D et le R6 Mark III

*Colonne « Bloquant » mise à jour le 5 décembre 2026 ; lignes #79 à #88 ajoutées et lignes
#20 et #33 mises à jour le 10 décembre 2026.*

**Bloquant** : un résultat faux, une perte de données, un plantage, une
fonction livrée sans validation sur l'un des deux boîtiers, ou une exigence
de la règle de la stable. **Confort** : qualité, ergonomie, latence, parité
fine avec Lightroom, logiciel tiers non annoncé ; le confort peut suivre la
v1 dans une `v1.Y` ultérieure. **Après la v1** : nouvelle fonction ou autre
boîtier. Une case marquée **à décider** attend le choix de l'utilisateur.

| Issue | Bloquant pour la v1 | Confort | Après la v1 |
| --- | --- | --- | --- |
| [#9](https://github.com/KimntexX/IPR/issues/9) DNG tiers | — | Photoshop, DxO, `dng_validate` ; annoncer « lu par Lightroom » seulement | — |
| [#10](https://github.com/KimntexX/IPR/issues/10) Température | — | Bleus vers 2000 K | — |
| [#11](https://github.com/KimntexX/IPR/issues/11) Exposition | — | Au-delà de ±2 EV | — |
| [#12](https://github.com/KimntexX/IPR/issues/12) Contraste | — | Pivot adapté à chaque image | — |
| [#13](https://github.com/KimntexX/IPR/issues/13) Netteté | — | Réglage Détail, effet du masquage sur la texture | U-Net de netteté (section 8) |
| [#14](https://github.com/KimntexX/IPR/issues/14) Bruit | — (contrôle visuel fait ; IPR garde sa propre réponse, décision du 5 décembre) | Comparer la luminance à un export Lightroom | Réentraîner le modèle ou un modèle v2 plus grand, au choix dans l'interface |
| [#17](https://github.com/KimntexX/IPR/issues/17) Histogramme | — (textes livrés avec P7 et P8) | — | — |
| [#20](https://github.com/KimntexX/IPR/issues/20) macOS | — (archive expérimentale sur le site, décision du 10 décembre) | Paquets verts en CI, essai sur un Mac | Signature et notarisation Apple |
| [#21](https://github.com/KimntexX/IPR/issues/21) Socle B0 | — (anciennes recettes, `.ipr-data` et parité de l'aperçu traités le 3 décembre) | Budget VRAM | Recette multi-sources |
| [#22](https://github.com/KimntexX/IPR/issues/22) Géométrie | — (grille confirmée le 3 décembre) | Aperçu final après une rotation (0,35 à 1,2 s) ; vignettage après recadrage | — |
| [#23](https://github.com/KimntexX/IPR/issues/23) Empilement | Série du 60D | Passe de turbulence, bords de profondeur, sujet mobile, dossier temporaire, référence choisie | Recette multi-sources, netteté par zone, empilement de mise au point |
| [#24](https://github.com/KimntexX/IPR/issues/24) Masques | — | Latence de 16 masques, poignée d'angle du radial, débruitage local avant profil | Design du panneau (sans cible définie), plage de couleurs, masques par modèle |
| [#25](https://github.com/KimntexX/IPR/issues/25) Panorama | Vrai panorama vertical ; série plein format du R6 Mark III | Remplissage du sol et de la végétation, parallaxe locale | Remplissage génératif (#27), déformation des bords, recette, panorama HDR |
| [#26](https://github.com/KimntexX/IPR/issues/26) Objectifs | Contrôle du Sigma 70-200 sur une photo détaillée jusque dans les coins | — | Profils d'objectif propres à IPR (avec #39) |
| [#27](https://github.com/KimntexX/IPR/issues/27) U-Net génératif | — | — | Tout le sujet |
| [#28](https://github.com/KimntexX/IPR/issues/28) Retouche | Revue des reconstructions sur une ligne, un contour fin et une grande zone | Grandes zones peu documentées | Reconstruction générative |
| [#29](https://github.com/KimntexX/IPR/issues/29) Sortie d'OpenCV | Revalidation photographique, contrôle de l'utilisateur, documentation (P1) ; ASan/UBSan passés le 4 décembre | SIMD | — |
| [#30](https://github.com/KimntexX/IPR/issues/30) Redressement | — (essais acceptés le 3 décembre) | Stabilité sur les façades, intérieurs, taux de refus ; licences MobileSAM et EfficientSAM sans objet tant que leurs poids ne sont pas livrés | — |
| [#31](https://github.com/KimntexX/IPR/issues/31) Déformations | Référence linéaire et cubique, aperçu contre export, masques après géométrie, alignement grossier (P1) | Vitesse de Lanczos | — |
| [#32](https://github.com/KimntexX/IPR/issues/32) Débruitage IA | — (réseau préféré sur 5 scènes inédites sur 7, aucune rejetée, 5 décembre) | Coût sans GPU (avertissement affiché) | CUDA, Core ML, ONNX Runtime pour Linux et macOS |
| [#33](https://github.com/KimntexX/IPR/issues/33) Installateur | Essai sur Windows vierge : mise à niveau, désinstallation, compte standard et chemin avec accents (installation et lancement réussis le 10 décembre) | Signature Authenticode, canal Microsoft Store | Autres plateformes |
| [#34](https://github.com/KimntexX/IPR/issues/34) Qualification du bruit | Séance indépendante selon le protocole | — | — |
| [#35](https://github.com/KimntexX/IPR/issues/35) Envoi d'une qualification | — | Formulaire, contrôle et conversion en PR | — |
| [#36](https://github.com/KimntexX/IPR/issues/36) Site et mises à jour | — | Site, page de téléchargement, vérification des mises à jour | — |
| [#37](https://github.com/KimntexX/IPR/issues/37) Langues | Contrôle de toute l'application en anglais | — | — |
| [#38](https://github.com/KimntexX/IPR/issues/38) Noir des DCP | — | Scènes très sombres (IMG_7217) | Autres boîtiers sans la balise |
| [#39](https://github.com/KimntexX/IPR/issues/39) Profils IPR | Aucun : les styles IPR Neutral, Standard et Vivid du 60D et du R6 Mark III sont dans l'application, acceptés par l'utilisateur le 4 décembre | Profils IPR du 60D et du R6 Mark III, module de création | Autres boîtiers |
| [#40](https://github.com/KimntexX/IPR/issues/40) Exposition HDR | — | Exposition à l'ouverture d'un DNG fusionné | — |
| [#41](https://github.com/KimntexX/IPR/issues/41) Détourage | — (SAM 2.1 avec les clics, décision du 20 décembre) | Réseau propre à IPR à la place de SAM 2.1 (section 9), qualité des contours (omissions, débordements, détails fins) | Cible de 85 % sur références humaines, vue des ombres relevées ; sélections ciel et sujet (D5) confiées à Codex, en parallèle des priorités |
| [#42](https://github.com/KimntexX/IPR/issues/42) Fusion HDR | — (la v1 sort avec la fusion actuelle, décision du 3 décembre) | Séries à fort contraste, à main levée et avec sujet mobile, puis audit ; tolérance des fantômes | DNG dans Photoshop et DxO, lecture des DNG HDR de Lightroom (JPEG XL), panorama HDR |
| [#43](https://github.com/KimntexX/IPR/issues/43) Objet au clic | — | Grandes reconstructions, correcteur sur contours fins, détails fins des grandes photos (seconde analyse locale) | — |
| [#77](https://github.com/KimntexX/IPR/issues/77) Cadenceur (P3) | — (arrêté pour la v1 le 5 décembre) | — | Sortir les 36 réglages, ce qui change le contrat QML |
| [#88](https://github.com/KimntexX/IPR/issues/88) Paquets Linux | Essai sur un vrai bureau des trois familles (ouvrir, retoucher, exporter un CR2 et un CR3) | Flathub, écarté pour l'instant (manifeste et PR à écrire à la main par l'utilisateur, règle de Flathub sur l'IA) | IA sous Linux (#32) |
| [#78](https://github.com/KimntexX/IPR/issues/78) Multiplicateurs | — (aucun chez l'utilisateur) | Détecter le couple, prendre son profil ou aucun, le mesurer avec l'assistant | — |
| [#79](https://github.com/KimntexX/IPR/issues/79) Notes XMP | — | — | Lire notes et libellés des XMP (le filtre du ruban lit ceux d'IPR) |
| [#80](https://github.com/KimntexX/IPR/issues/80) Dossiers synchronisés et réseau | — | Préparé : vignette d'attente et pas de préchargement pour un fichier resté en ligne | Indicateur « en ligne » dans le ruban, ouverture lente ou échouée, compagnons `.ipr` synchronisés, partages SMB et chemins UNC, essais sur OneDrive réel |
| [#81](https://github.com/KimntexX/IPR/issues/81) Destinations d'envoi | — (drive-photo livré) | — | Autres services, sur le même modèle (#82 à #87) |
| [#82](https://github.com/KimntexX/IPR/issues/82) WebDAV | — | — | Envoi et ouverture : Nextcloud, NAS |
| [#83](https://github.com/KimntexX/IPR/issues/83) Google Drive | — | — | Envoi, avec OAuth 2 |
| [#84](https://github.com/KimntexX/IPR/issues/84) Lightroom (cloud) | — | — | Envoi, selon l'accès à l'API d'Adobe |
| [#85](https://github.com/KimntexX/IPR/issues/85) Panneau Sources | — | — | Parcourir et ouvrir les photos d'un compte connecté (**Ouvrir depuis un drive…**) |
| [#86](https://github.com/KimntexX/IPR/issues/86) OneDrive | — | — | Envoi, parcours et ouverture, avec OAuth 2 |
| [#87](https://github.com/KimntexX/IPR/issues/87) Dropbox | — | — | Envoi, parcours et ouverture, avec OAuth 2 |

Les cases déjà livrées de #28, #32, #33, #37, #38 et #41 sont cochées depuis
le 7 décembre 2026 ; #33 et #37 portent chacune leur dernier bloquant (essai sur
un Windows vierge, contrôle de l'anglais).

## 5. Autres points à suivre

- **Branches non fusionnées dans `dev`.** Décider pour chacune de
  l'intégration, de l'archivage ou de l'abandon, sans supprimer de branche :

  | Branche | Contenu | Proposition |
  | --- | --- | --- |
  | `patch_noise`, `patch_noise_algorithm` | Carte de bruit commune, estimateur sur un RAW, bruit de lecture du 60D (36 commits) | **Intégrées** dans `dev` avec P2. |
  | `patch_noise_neural` (`8009a31`) | Qualification 60D, comparaison loi mesurée/estimée, affinage 60D | Intégration sélective en P2 des preuves 60D et des recettes reproductibles utiles. L'estimateur et le chemin neuronal existent dans `dev`. L'essai d'affinage et ses mesures restent sur la branche de recherche. |
  | `patch_neural_restoration` (`551b319`) | Entraînement, export et qualification du U-Net bêta | Conserver comme branche de recherche. Reprendre les jeux de références, le chargeur de poids et les méthodes d'évaluation pour le pilote netteté selon les besoins. |
  | `patch_raw_bench` (`8ec381f`) | Comparaisons RAW, bruit et chrominance autour du DCP, essais après séparation de LibRaw | Conserver comme archive d'études. Porter vers `dev` les bancs individuels quand une nouvelle qualification exige de les rejouer et conserver le lien avec leurs preuves historiques. |
  | `patch_cfa_path_bench` (`473a1a1`, locale) | Comparateur classique de l'étude neuronale, un commit qui dépend encore de `cv::Mat` | Conserver locale. Porter ce comparateur sur `ipr::Image` seulement si une qualification compare de nouveau les deux chemins à partir du même signal CFA. |
  | `patch_profile_search_cancel` (`2e6e016`, locale) | Recherche des profils annulable | Déjà dans `dev` sous un autre commit (`a1f7042`) : **archivée** le 7 décembre 2026, décision de l'utilisateur. |
  | `patch_lens_fill` (`1e83909`, locale) | Agrandissement après une correction en coussinet | Remplacé dans `dev` par l'AutoScale des profils (`e02365f`, #26) : **archivée** le 7 décembre 2026, décision de l'utilisateur. |
  | `patch_stack_bayer_drizzle` (`580bee8`, locale) | Essai de drizzle Bayer | Abandonné le 4 décembre 2026, aucun gain de définition (#76) : **archivée** le 7 décembre 2026, décision de l'utilisateur. |
  | `patch_cloud_sources` (`1a85bbb`, locale) | Prototype de navigation dans les photos d'un serveur IPR v1 (drive-photo) pour les ouvrir et les retoucher | Fondé sur une première consigne erronée : drive-photo partage des photos finies et n'est pas un stockage de photos à retoucher. IPR y envoie seulement (`patch_export_destinations`, #81) ; drive-photo n'est pas une source du panneau Sources (#85) : **archivée** le 7 décembre 2026, décision de l'utilisateur. |
  | `patch_embedded_lens_profile` (`03e940f`, locale) | Évaluation de la distorsion enregistrée par le boîtier et de Lensfun, preuves JSON | À intégrer avec #45, ses preuves restant la mémoire de l'étude. |
  | `patch_lens_assistant` (locale) | Assistant de mesure d'objectif | Attend les prises du Sigma 70-200 et l'essai de l'utilisateur (#26). |
  | `patch_detection` (`3189e20`, locale) | Corpus de détourage, entraînements du réseau propre, bancs contre SAM 2.1, sélections ciel et sujet (D5) | Branche de recherche (#41). À conserver : elle porte les essais à reprendre après la v1 (section 9). |
  | `patch_detection_engine` (locale) | Clics de l'utilisateur transmis à SAM 2.1 dans « Affiner » (#41) | À fusionner dans `dev` après le contrôle de l'utilisateur. |
  | `patch_storage_sources` | Accueil des dossiers synchronisés et des autres drives (#80, #81) | **Fusionnée** dans `dev` (`80e1c4f`) le 10 décembre 2026. |
  | `patch_linux_packages` | Flatpak, AppImage, retrait des paquets natifs, libsecret (#88) | **Fusionnée** dans `dev` (`eb531f2`) le 10 décembre 2026. |
  | `patch_macos_package` | Paquets macOS autonomes arm64 et Intel (#20) | **Fusionnée** dans `dev` (`560fd42`) le 10 décembre 2026. |
  | `patch_lanczos_speed` | Noyau de Lanczos plus rapide, sortie identique au bit près (#31) | **Fusionnée** dans `dev` (`7a44c42`) le 10 décembre 2026. |

- **Empreintes `.sha256` des paquets Windows.** Corrigé le 5 décembre 2026 : `write_checksum` dans
  [ci.py](../../scripts/ci.py) les écrit avec une fin de ligne LF sur toutes les plateformes. Cela vaut pour les
  paquets, l'installateur et la provenance de la release, et `sha256sum -c` les vérifie tels quels.
- **Version anglaise de ce document.** La traduction est tenue sur
  `patch_documentation`, comme les autres traductions. [Feuille de route en anglais](roadmap-stable_en.md)
- **Résumé de validation de la release.** Il citait le R7 parmi les boîtiers
  couverts ; corrigé sur `dev`, il sera publié sur `main` à la prochaine
  promotion.

## 6. Assistant de qualification du bruit

### Parcours de l'utilisateur

1. Lancer **Qualifier le bruit d'un boîtier** dans l'application. L'assistant
   présente le protocole et demande un dossier de RAW. Il détecte marque,
   modèle, mode RAW et ISO, puis affiche les séries trouvées et manquantes.
2. À chaque ISO à qualifier, fournir **8 noirs bouchon fermé** et des paires
   d'aplats uniformes à **7 à 8 niveaux d'exposition** utilisables. Décrire
   la lumière continue stable, le cadrage fixe et les réglages de boîtier
   à désactiver. Reporter les seuils et exceptions dans le protocole,
   avec liste des prises à refaire en cas de dérive.
3. Lancer le calcul local en tâche annulable. Afficher les mesures retenues,
   la couverture ISO, les clichés refusés et les raisons. Prévoir une
   validation sur des noirs et aplats réservés et, pour le rendu neuronal,
   des scènes réelles avec détails fins et ombres.
4. Enregistrer un **profil de bruit local** après réussite des contrôles.
   Afficher sa provenance et ses limites. Permettre son import, son export
   et sa désactivation. Le moteur reconstitue la carte de bruit $\sigma$ de chaque
   photo en fonction de son signal.

### Moteur et preuves

- Exploiter la mosaïque après soustraction du noir, avant dématriçage. Pour
  chaque position CFA Bayer et ISO, ajuster la loi de variance
  $\sigma^2(s)=a\max(s,0)+b$. Utiliser l'écart des paires éclairées pour
  estimer la variance temporelle en contrôlant le décalage d'exposition.
  Les noirs fournissent une mesure indépendante de la variance de lecture.
  Vérifier aussi la structure des résidus et les écarts entre modes RAW.
- Contrôler homogénéité, dérive, saturation, répétitions, nombre de niveaux
  admissibles, validité de l'ajustement et incertitude. Vérifier les unités
  à la frontière entre DN capteur et signal normalisé. Interpoler seulement
  dans une plage qualifiée et compatible. Documenter la limite du modèle
  pour le bruit fixe ou corrélé.
- Identifier la source de loi utilisée par photo avec les statuts **catalogue
  IPR**, **profil local**, **estimation sur la photo** ou **indisponible**.
  Définir et tester la priorité entre loi officielle et locale, avec
  résolution par boîtier, mode et ISO. En cas d'échec d'une qualification,
  préserver le profil précédent. Si le RAW est incompatible, afficher la
  raison et conserver le traitement de base disponible pour ce format.
- Tester d'abord la reproductibilité du R6 Mark III, puis le transfert au
  60D. Comparer l'estimateur sur photo, la loi locale et la loi de référence
  sur des captures réservées. Mesurer le rendu, les résidus et la latence
  dans IPR. Raccorder chaque consommateur du classique et du neuronal après
  avoir vérifié qu'il interprète correctement la loi.
- Prévoir un rapport JSON versionné pour les mesures de qualification.
  L'utilisateur peut prévisualiser puis exporter un JSON de contribution
  distinct et le déposer sur `ipr.drive-photo.fr`. Le paquet contient
  marque, modèle, firmware, mode RAW, ISO, paramètres mesurés et résultats
  des contrôles. Les RAW, chemins personnels, numéros de série et coordonnées
  GPS restent sur le poste. Le générateur local fonctionne hors ligne.
  Le catalogue IPR évolue après revue par un mainteneur.

[Protocole bruit](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/protocols/protocole-bruit.md) ·
[Qualification](https://github.com/KimntexX/IPR/issues/34) ·
[Contribution au catalogue](https://github.com/KimntexX/IPR/issues/35)

## 7. Distribution, installation et mise à jour

### Site sur Raspberry Pi et contributions

Le Raspberry Pi héberge le site FR/EN à l'adresse publique
`https://ipr.drive-photo.fr`. Le site présente les prérequis par OS, les
boîtiers qualifiés et les canaux stable et bêta. Les téléchargements
volumineux restent servis par GitHub Releases. Le site affiche la taille, la
version et le SHA-256 de l'artefact exact. Le manifeste de mise à jour vient
de la release qualifiée. Le bouton **Vérifier les mises à jour** et le
contrôle périodique activable consultent ce manifeste en HTTPS. L'utilisateur
choisit quand télécharger et installer. Si le Pi est indisponible,
l'application continue de fonctionner.

Avant la mise en ligne, vérifier la gestion DNS de `drive-photo.fr`,
l'accessibilité depuis Internet et le renouvellement automatique de TLS.
Choisir l'accès public direct ou un relais HTTPS selon l'adressage fourni
par l'opérateur. Isoler le service web du stockage photo existant avec un
compte dédié et un répertoire de données séparé. Le compte public doit
pouvoir accéder uniquement à ses propres fichiers. Vérifier l'accès depuis
un réseau extérieur, le redémarrage et la restauration du service.
[Validation TLS avec Let's Encrypt](https://letsencrypt.org/docs/challenge-types/)

Le formulaire accepte uniquement le format JSON de contribution IPR,
versionné et de taille bornée. Le service valide le schéma et les valeurs
avant de placer le dépôt dans une file privée, puis renvoie un accusé de
réception. Prévoir une limite de fréquence, la détection des doublons et
une durée de conservation annoncée. Le mainteneur examine les résultats,
les conditions de mesure et la cohérence des paramètres avant toute
intégration au catalogue. Tester l'acceptation d'un dépôt valide, les refus
et la reprise après indisponibilité, avec le formulaire désactivable
indépendamment de la page de téléchargement.

### Confiance et installation Windows

Garder Inno Setup et le ZIP portable. Exiger une signature **Authenticode
horodatée**, émise par une autorité reconnue par Windows pour l'identité
d'éditeur retenue. Signer les exécutables IPR livrés dans le ZIP et dans
l'installateur, ainsi que l'installateur et le désinstalleur. Protéger la clé
de signature, conserver la même identité entre les releases et générer les
empreintes après signature. La CI de livraison vérifie la chaîne de
confiance, le nom d'éditeur et l'horodatage. Un candidat qui échoue à ces
contrôles ne peut être publié.

Comparer Azure Artifact Signing et un certificat de signature de code
selon le titulaire retenu. Microsoft propose Public Trust aux organisations
éligibles de l'Union européenne et réserve actuellement l'inscription
individuelle aux États-Unis et au Canada. Démarrer la vérification
d'identité au cadrage pour tenir compte du délai d'émission.
[Éligibilité Azure Artifact Signing](https://learn.microsoft.com/en-us/azure/artifact-signing/quickstart)

Windows peut afficher un avertissement SmartScreen sur un fichier signé
tant que le binaire ou l'éditeur a peu de réputation. Un certificat EV ne
supprime pas cette étape. Si l'absence d'avertissement dès le premier
téléchargement est un critère de lancement, instruire dès S1 un canal
Microsoft Store, en complément de l'installateur du site, avec contrôle
de la certification et des contraintes de packaging.
[SmartScreen et distribution Microsoft Store](https://learn.microsoft.com/en-us/windows/apps/package-and-deploy/smartscreen-reputation)

Sur un Windows vierge, télécharger l'artefact via le site et contrôler
l'éditeur affiché, le comportement SmartScreen avec les protections
actives, puis l'installation, le lancement, la mise à niveau et la
désinstallation. Utiliser un compte standard, un chemin avec accents et
une version précédente. Préserver préférences, profils, sources, recettes
et actifs `.ipr-data`. Les associations de fichiers restent facultatives.
Éprouver l'ouverture et l'export hors ligne avec les bibliothèques,
configurations et modèles effectivement fournis.

### Publication

Conserver les deux barrières de la promotion actuelle
(CI complète sur le SHA `dev` et CI production verte sur le SHA `main`
exact). Tracer le code, les assets, les notices et les résultats de la
recette du candidat. Auditer la licence IPR déjà déclarée
(`AGPL-3.0-or-later`), les notices des dépendances et la provenance des
poids et profils effectivement distribués. Ouvrir une procédure de support
avec version, OS et journal que l'utilisateur peut relire avant partage.
Les fichiers `.sha256` sont écrits avec des fins de ligne LF sur toutes les
plateformes (corrigé le 5 décembre 2026), et `sha256sum -c` les vérifie tels quels.

[Build Windows](build-windows-standalone.md) ·
[CI et paquets](ci-et-build-multiplateforme.md) ·
[Installeur](https://github.com/KimntexX/IPR/issues/33) ·
[Site et mises à jour](https://github.com/KimntexX/IPR/issues/36)

## 8. Jalons et dépendances

### Entraînement du U-Net de netteté

La netteté classique a fait ses preuves et reste la solution retenue pour
la bêta. L'entraînement d'un U-Net dédié à la netteté rejoint le jalon S4
de la stable. Le premier objectif est de corriger un flou léger, avec un gain
visible à 100 % sur les contours et les textures fines.

1. Préparer des paires flou/net et réserver des scènes et séances entières
   pour l'évaluation. Utiliser un flou contrôlé pour les premières mesures,
   puis vérifier le résultat sur de vraies prises.
2. Sur le chemin RAW Bayer, comparer à budget égal un U-Net initialisé avec
   les poids du débruitage et la même architecture initialisée de zéro.
   Garder les poids du débruitage livrés comme référence distincte. Si
   l'objectif retenu couvre aussi JPEG et TIFF, évaluer un U-Net RGB dédié
   après dématriçage pour le RAW et sur le RGB décodé pour les autres formats.
3. Comparer chaque candidat à la netteté classique sur les scènes réservées.
   Contrôler les halos, les contours doubles, le grain, les couleurs et les
   textures inventées. Mesurer l'interaction avec le débruitage, la latence et
   la mémoire sur la machine de référence. Prolonger l'entraînement selon
   les résultats du pilote.
4. Soumettre une planche comparative à l'utilisateur. Raccorder et qualifier
   le modèle comme option seulement si le gain visuel est confirmé et que
   les ressources le permettent. La netteté classique reste disponible.

**Priorité faible** (décision du 27 décembre 2026). L'analyse détaillée, les
données à préparer et les étapes, en commençant par une déconvolution
classique mesurée sans entraînement, sont suivies dans
[#92](https://github.com/KimntexX/IPR/issues/92).

[Suivi de la netteté classique](https://github.com/KimntexX/IPR/issues/13) ·
[U-Net de netteté](https://github.com/KimntexX/IPR/issues/92)

### Calendrier

Les durées sont des **estimations de travail par lot**, à compter de son
démarrage. Plusieurs lots se chevauchent. Les délais de prise de vue, de
signature et d'accès aux machines de recette restent à fixer. L'ordre de
travail suit les priorités P1 à P8 de la section 3 : P1 et P3 relèvent de
S4, P2 de S2, et P4 à P8 forment le jalon SI.

| Jalon | Durée indicative | Dépendances et résultat vérifiable |
| --- | --- | --- |
| **S0 · Cadrer la v1** | 1 semaine | Boîtiers confirmés le 29 novembre : 60D et R6 Mark III. Confirmer leurs variantes RAW, les plateformes, les corpus et la machine de référence. Trancher les cases « à décider » de la section 4. Vérifier les conditions réseau du Pi et l'identité de signature Windows. Figer la matrice des essais et les critères par panneau. |
| **S1 · Qualifier la distribution** | 2 à 4 semaines | En parallèle de S2/S3. Mettre le site FR/EN en recette HTTPS sur le Pi, relier son manifeste à une release de recette et valider l'installateur signé en téléchargement réel. Instruire le canal Store si requis. |
| **S2 · Qualifier le bruit** | 3 à 6 semaines | Après cadrage des captures et du contrat CFA. Livrer le calcul local sur dossier RAW, la preuve indépendante R6 Mark III/60D et le branchement des profils dans IPR. Qualifier le format de contribution et tester sur le Pi le dépôt et la revue de bout en bout. |
| **S3 · Qualifier la couleur** | 4 à 8 semaines | Après acquisition des mires et scènes réservées. Calculer, publier et qualifier les profils IPR du périmètre confirmé, créer l'assistant de calibration couleur et décider du parcours optique. [Autonomie des profils](references/etude-autonomie-profils-camera.md) |
| **S4 · Stabiliser les usages** | 2 à 4 semaines pour la recette | Commencer par P1 (sortie d'OpenCV), puis P3 (cadenceur). Rejouer la recette après S2/S3. Qualifier migration, historique et exports, essais sur machine propre et recette photographique par panneau. Évaluer le détourage sur gestes réels relus et figés. Examiner la cible de 85 % séparément par type de geste et contrôler les débordements et détails fins. Lancer en parallèle le pilote U-Net de netteté une fois les paires prêtes. La durée de l'entraînement long sera estimée à partir du pilote. |
| **SI · Interface de la v1** | 3 à 5 semaines | Après P3. Préférences (P4), anglais (P5), retrait de la case du développement signé (P6), revue des messages (P7) et infobulles (P8), chacun contrôlé par l'utilisateur. |
| **S5 · Livrer la première stable** | 1 à 2 semaines | Après S1 à S4, SI et clôture des défauts bloquants de la section 4 dans la matrice. Vérifier signature, téléchargement, installation, profils, modèles, export, pages FR/EN et dépôt volontaire sur les artefacts exacts. Obtenir l'accord utilisateur, promouvoir puis publier. |

Le chemin critique passe par les captures et mires, les profils bruit et
couleur, puis la validation photographique sur les boîtiers retenus avant
le candidat final. Avec les corpus disponibles et les lots en parallèle,
l'enveloppe indicative est de **8 à 15 semaines**. L'installateur et le site
peuvent avancer pendant l'acquisition des corpus. Le rattachement d'un
numéro `v1.Y.X` intervient à la livraison
validée. Après la première stable, `Y` suit les livraisons fonctionnelles
et `X` les correctifs.

## 9. Évolutions proposées après la première stable

- **Priorité 1 : dérush rapide** (décision du 27 décembre 2026,
  [#91](https://github.com/KimntexX/IPR/issues/91)). Premier chantier dès que
  la v1.0.x est déployée. Le rythme du tri suit aujourd'hui le développement
  RAW : flèches et notes inactives pendant les ~4,5 s d'un premier
  développement, préchargement d'une seule photo de chaque côté, netteté
  invérifiable sur l'aperçu du boîtier.
  - Garder la main pendant un développement : chaque déplacement affiche
    l'aperçu intégré et annule le développement en cours, qui ne reprend
    qu'après une courte pause sur la photo.
  - Décoder d'avance les aperçus des photos suivantes, dans le sens du
    défilement, et y précharger les développements.
  - Vérifier la netteté au zoom 100 % sur le JPEG pleine taille intégré,
    adoucir le passage de l'aperçu au rendu IPR, mesurer l'aperçu du 60D.
  - Mesures avant et après sur les deux boîtiers, tests de la navigation
    pendant un développement et de la libération des ressources.
- **Notre propre modèle de détourage, à la place de SAM 2.1** (décision du
  20 décembre 2026, [#41](https://github.com/KimntexX/IPR/issues/41)). C'est une
  amélioration de la stable, livrée dans une `v1.Y`. Elle garde le contrat de
  « Affiner » et les recettes : seul le modèle change.
  - **Condition d'intégration :** au moins égaler SAM 2.1 avec les clics
    (42,29 % de correction nette) sur les références manuelles et sur un
    second lot indépendant, sans élargir les omissions d'un geste déjà juste,
    en 4 s au plus sur processeur. Planches acceptées par l'utilisateur.
  - **Point de départ :** essai 4 du réseau, 18,55 % ; avec retrait ancré aux
    clics, 20,41 %.
  - **Pistes conservées :** têtes séparées pour l'ajout et le retrait, avec une
    perte par pixel et une pénalité quand un contour exact est modifié ;
    carte de distance aux clics négatifs ; apprentissage sur les pixels de
    bord incertains, à la résolution native ; corpus relu plus large.
- Poursuivre les décodeurs Canon propres par priorité CR3/R6 Mark III puis
  CR2/60D, puis R5 et 6D Mark II. Qualifier les modes complets et compressés
  pris en charge et la parité à `unpack()`. Garder LibRaw disponible pour
  les autres marques. Réexaminer cette priorité au jalon S0 si un défaut
  de décodage empêche la validation d'un boîtier retenu.
  [Roadmap décodeurs RAW](roadmap-decodeurs-raw.md)
- Étendre progressivement la segmentation à la détection automatique
  du ciel et du sujet (D5, reprise par Codex dès maintenant), puis aux autres familles et au guidage textuel
  suivant le chantier B5. Planifier les
  raffinements lourds et l'extension de corpus par familles après les
  mesures sur le lot indépendant.
- Étendre la couverture au-delà de la première matrice d'OS et de boîtiers.
  Qualifier les accélérateurs additionnels, les corrections optiques IPR,
  la gestion avancée des profils écran et les variantes d'exports HDR
  selon leurs propres preuves.
  [Affichage ICC](gestion-couleurs-affichage.md) ·
  [Fusion HDR](fusion-hdr.md)

- Débruitage IA des fichiers déjà rendus (JPEG, TIFF, DNG linéaire) : un
  modèle RVB dédié, de même architecture à carte de bruit, avec des poids
  séparés initialisés depuis le modèle RAW, et un estimateur de bruit RVB
  pour le bruit corrélé.
- Lecture des DNG HDR de Lightroom, en DNG 1.7 compressé JPEG XL : décider
  l'ajout de libjxl.
- Autres stockages, dans l'ordre proposé le 10 décembre 2026 : dossiers
  synchronisés et partages réseau (#80), WebDAV (#82), puis OneDrive, Dropbox
  et Google Drive (#86, #87, #83) avec OAuth 2, enfin Lightroom (#84) ; le
  panneau Sources (#85) ouvre les photos d'un compte connecté. Le code de la v1
  les accueille sans les intégrer. [Drives et sources](drives-et-sources.md)

Pour le HDR, les séries à fort contraste, à main levée et avec sujet mobile
entrent dans la v1 (section 4) ; l'interopérabilité DNG externe la suit.
Les sujets classés « après la v1 » seront repris quand il ne restera plus
qu'eux, décision de l'utilisateur du 29 novembre 2026. Le design du panneau
Masques en fait partie, faute de cible définie. [Suivi HDR](https://github.com/KimntexX/IPR/issues/40) ·
[Panneau Masques](https://github.com/KimntexX/IPR/issues/24)

La planification de ces évolutions reste subordonnée au périmètre confirmé
au jalon S0 et à la validation des fonctions livrées.

## 10. Partage du travail — 29 novembre 2026

*Historique : l'état à jour est dans les sections 3 et 4.*

Partage entre Claude et Codex pour les priorités de la section 3 et les
bloquants de la section 4. D5 reste de côté pour le moment ; les profils IPR
(#39) attendent la décision de l'utilisateur sur la mire. Chaque lot part de
`dev` à jour, sur la branche indiquée. Codex mesure et qualifie, Claude code
le moteur et l'interface ; chacun relit le travail de l'autre avant le
contrôle de l'utilisateur.

### Phase 1 — tout de suite, en parallèle

| Qui | Travail | Branche |
| --- | --- | --- |
| Codex | **P1, mesures** : revalidation photographique de la sortie d'OpenCV (O6 de #29) sur des scènes du 60D et du R6 Mark III, contre `v0.7.122-beta`, dernier tag avec OpenCV : tons, détail, optique, géométrie, empilement, panorama. Preuves JSON, planches pour l'utilisateur, liste des écarts à corriger. Proposition de référence pour les déformations linéaire et cubique et mesures de #31. Documentation restante de l'étape O5. | `patch_image_core` |
| Claude | **P1, moteur** : passe ASan (et UBSan sur Linux), correction des écarts relevés par Codex. Petits bloquants : empreintes `.sha256` en `\n`, rendu du 60D et du R6 Mark III sans Lightroom installé (#39), plantage de `uiPreferencesQmlTests` (#25), cases déjà livrées des issues #28, #32, #38 et #41. | `patch_image_core`, `patch_ci_cd` |
| Claude | **Site `ipr.drive-photo.fr`** (#36, puis #35) : page FR/EN, téléchargements liés aux releases GitHub, `updates/latest.json`. | à créer |
| Codex | **Branches non fusionnées** : proposer le sort de `patch_noise_neural`, `patch_neural_restoration`, `patch_raw_bench` et `patch_cfa_path_bench` (section 5). | — |

### Phase 2 — qualification et cadenceur

| Qui | Travail | Branche |
| --- | --- | --- |
| Codex | **P2, qualification** : protocole et seuils de refus, reproductibilité du R6 Mark III et du 60D, schéma JSON versionné du rapport et du paquet de contribution (#35), guide de prise de vues, cas de parité Python → C++ de l'estimateur. | `patch_noise` |
| Claude | **P2, application** : estimateur et carte de bruit commune en C++ (intégration de `patch_noise` et `patch_noise_algorithm`), assistant dans l'application, profil local (enregistrement, import, export, désactivation), affichage « qualifié / estimé ». | `patch_noise` |
| Claude | **P3, cadenceur** : déplacement des traitements de `imageeditor.cpp` dans des modules. | `patch_editor_sequencer` |
| Codex | **P3, preuves** : banc de rendus et d'exports identiques au pixel, avant et après, avec `iprRenderServer` sur le corpus 60D et R6 Mark III ; relecture croisée. | `patch_editor_sequencer` |

### Phase 3 — interface de la v1

| Qui | Travail | Branche |
| --- | --- | --- |
| Claude | **P4** préférences, à partir de la liste de l'utilisateur ; **P5** chaîne Qt Linguist, textes traduisibles et test ; **P6** choix automatique du développement signé et migration des recettes ; **P8** composant d'infobulle et sa préférence ; application des textes de P7. | `patch_ui`, `patch_raw_opening` |
| Codex | **P5** traduction anglaise des `.ts`, des manuels et de cette feuille de route ; **P6** mesures de non-régression du développement signé sur le corpus ; **P7** inventaire des messages visibles (QML et C++) avec propositions ; **P8** texte de chaque bouton et curseur. | `patch_documentation`, `patch_ui` |

### Bloquants qui demandent des prises de vues ou un avis de l'utilisateur

| Sujet | Utilisateur | Codex | Claude |
| --- | --- | --- | --- |
| HDR (#42) | Après la v1 (décision du 3 décembre) : séries à fort contraste, à main levée et avec sujet mobile | Audit `iprHdrAudit`, tolérance des fantômes | Corrections du moteur |
| Empilement (#23) | Série du 60D | Audit | Fait : disque plein pendant l'écriture |
| Panorama (#25) | Vrai panorama vertical, série plein format du R6 Mark III | Audits | Corrections |
| Objectifs (#26) | Prises du Sigma 70-200 pour l'assistant, photo détaillée jusque dans les coins | Mesure de l'écart | Assistant d'objectif (`patch_lens_assistant`) |
| Bruit (#14) | Fait : IPR garde sa propre réponse (5 décembre) | Planches IPR contre Lightroom, deux parcours | — |
| Qualification du bruit (#34) | Séance indépendante selon le protocole | Relecture du rapport | — |
| Débruitage IA (#32) | Fait : réseau préféré sur 5 scènes inédites sur 7 (5 décembre) | Planches sur des scènes inédites du 60D et du R6 Mark III | — |
| Retouche (#28) | Revue d'une ligne, d'un contour fin et d'une grande zone | Fait : cas de la grille sur les deux boîtiers | Fait : écart entre aperçu et export |
| Socle (#21) | — | Fait (3 décembre) | Fait (3 décembre) |
| Géométrie (#22, #30) | Fait : grille et propositions acceptées (3 décembre) | — | — |
| Langues (#37) | Contrôle de toute l'application en anglais | — | Corrections |
| Installateur (#33) | Machine virtuelle VMware vierge : installation et lancement faits le 10 décembre ; mise à niveau, désinstallation, compte standard et chemin avec accents | — | Procédure et essai |
| Paquets Linux (#88) | Un vrai bureau par famille (Fedora, Ubuntu ou Debian, Manjaro), machine ou VM | — | Paquets, essais en CI |
| macOS (#20) | Essai sur un Mac emprunté, quand il y en a un | — | Paquets, page de téléchargement |

## 11. Une version majeure par marque — 20 décembre 2026

Décision de l'utilisateur : le numéro de version majeure monte à chaque marque
d'appareils ajoutée. La v1 est celle de Canon. Les autres boîtiers Canon (2000D,
6D Mark II, R5) restent dans les versions `v1.Y`, comme les améliorations et les
nouvelles fonctions.

Les RAW d'autres marques s'ouvrent déjà grâce à LibRaw, sans validation. Une
marque compte quand ses boîtiers passent les mêmes preuves que ceux de Canon :

| Étape | Preuve attendue |
| --- | --- |
| Décodage | RAW complets et compressés, parité avec la référence, niveaux et dématriçage |
| Bruit | Loi mesurée par boîtier et par ISO avec l'assistant, carte de bruit vérifiée |
| Couleur | Styles ou profils IPR, rendu sans profil Adobe |
| Optique | Profils d'objectif et corrections du boîtier |
| Validation | Tous les panneaux sur au moins un boîtier, contrôlés par un photographe |

**Ordre proposé, à confirmer par l'utilisateur.** Il n'a pas été fixé, et il
dépend surtout des boîtiers et des RAW disponibles.

| Version | Marque | Pourquoi à ce rang | Travail particulier |
| --- | --- | --- | --- |
| v1 | Canon | Boîtiers de l'utilisateur | — |
| v2 | Sony | Matrice Bayer, chaîne actuelle réutilisable | ARW compressés avec et sans perte |
| v3 | Nikon | Matrice Bayer | NEF en compression HE, à étudier |
| v4 | Fujifilm | Plus de travail : matrice X-Trans | Dématriçage, bruit et débruitage IA propres à cette matrice |
| v5 et suivantes | Panasonic, OM System, Pentax… | Selon les contributions | À cadrer marque par marque |

La validation actuelle ne porte que sur des boîtiers Canon. L'envoi d'une
qualification depuis IPR (#35) et des RAW prêtés par des contributeurs sont le
préalable de la v2.
