*[Français](README.md) | [English](README_en.md)*

# Architecture

Cette zone contient les documents de référence qui décrivent les composants, contrats de données et flux de rendu, sans résultats de campagne ni journal de séance.

## Références actuelles

- [Manuel technique LaTeX](../technical/latex/README.md) : diagrammes utilisateur, classes et séquences, pipeline et glossaire.
- [Moteur de rendu et image de travail](../imageeditor-render-working-image.md) : contrat `WorkingImage`, ordre des opérations et invariants colorimétriques.
- [Moteur de profils appareil](../camera-profile-engine.md) : DCP/LCP, sélection locale et limites.
- [Graphe du chemin RAW → DCP → rendu](chemin-ouverture-raw.md) : code actuel, refus de calibration et architecture cible sans liste de photos.
- [Formats extensibles et stockage des caractérisations](../decisions/ADR-0012-formats-extensibles-et-caracterisations.md) : point d'entrée des futurs adaptateurs, DCP/JSON/SQLite, premier lot et transition restante.
- [Roadmap ouverture RAW](roadmap-ouverture-raw.md) : HL, contextes multi-boîtiers, caches et corpus R5/6D Mark II prévu.
- [Roadmap décodeurs RAW](roadmap-decodeurs-raw.md) : indépendance de LibRaw, formats CR3/CR2/DNG/Sony/Nikon, corpus minimal par boîtier, tests automatisés et agents IA (ADR-0018).
- [Couche image sans OpenCV](roadmap-couche-image-sans-opencv.md) : migration, oracles de référence et revalidation photographique.
- [Roadmap Lumières](roadmap-lumieres.md) : état des six réglages, plan B intégré, campagnes Rec.2020 et réserve HL du 21 octobre.
- [Socle d'édition bêta (B0)](socle-edition-b0.md) : inventaire, décisions, mise en place de l'exécuteur de tâches, de la recette CBOR, de l'historique et des cartes de valeurs locales, bilan B0.4.
- [Fonctions de Lightroom](roadmap-fonctions-lightroom.md) : chaque fonction du panneau Modifier, son état dans IPR, sa planification et l'ordre proposé.
- [Plan d'action bêta](roadmap-beta.md) : géométrie, calques/filtres, suppression d'objets et réseaux locaux bruit/netteté/formes/objets ; cible non implémentée.
- [Feuille de route stable v1.Y.X](roadmap-stable.md) — qualification des boîtiers, profils IPR, installateur, site et publication.
- [Travail, affichage ICC et export](gestion-couleurs-affichage.md) : séparation cible, distincte du code actuel.
- [Intégration Rec.2020 linéaire](integration-rec2020.md) : master porté, audit initial, contrats et qualification restant à compléter.
- [Recette RAW et changement de profil](../decisions/ADR-0006-restauration-raw-et-retouche-profil.md) : choix RAW introduits en v5 et conservés en v6 avec l'optique, tampon pré-DCP et réinitialisations distinctes.
- [Guide détaillé du moteur CPU](../scholar/moteur-graphique-ipr.tex) : explication des constantes, asynchronisme et sidecars.
- [Références architecture et profils](references/) : licences des dépendances, création de DCP et note d'utilisation des profils Adobe.
- [Étude d’autonomie des profils caméra](references/etude-autonomie-profils-camera.md) : données DCP, droits, corpus externes et raccordement proposé à la passerelle MCP d’analyse.
- [CI et build multiplateforme](ci-et-build-multiplateforme.md) : matrice Windows/macOS/Linux, prérequis, packaging et feuille de route GitHub.
- [Réseau Git vertical local](graphe-git-local.md) : `scripts/git_network.py`, page HTML/SVG des branches, fusions et tags, en lecture seule.
- [Réduction de bruit et netteté](denoising-sharpening.md) : algorithmes, ordre de pipeline, limites IA/GPU et validation attendue.
- [Préparation B4 neuronale](restauration-neuronale.md) : modèles locaux, contrats RGB/RAW, inventaire matériel et banc proposé ; aucune inférence qualifiée.
- [Préparation B5 : détection](detection-objets.md) : clic sur un objet, lignes, modèles à évaluer, contrats et validation ; aucun code.
- [Préparation B9 : fusion HDR](fusion-hdr.md) : fusion radiométrique, DNG flottant, paliers et prises à faire ; aucun code.
- [`ImageEditor` en orchestrateur](plan-imageeditor-orchestrateur.md) : état mesuré, cible et paliers de la refonte ; aucun code.
- [Aperçu adaptatif](apercu-adaptatif.md) : zone visible en pleine résolution au zoom ; audit des étapes du rendu, conception et étapes (12 novembre 2026).
- [Empilement et panorama](empilement-et-panorama.md) : plan multi-images, ancre utilisateur, alignement ciel/sol, recadrage automatique et dossier tampon disque ; non implémenté.
- [Arborescence des sources](../../src/README.md) : domaines C++/QML et bibliothèque interne `iprEngine`.
- [Préférences de l’interface](ui-preferences.md) : INI utilisateur, géométrie, sections, couleurs et schéma extensible.
- [Envoi avec le protocole IPR v1](protocole-ipr-v1.md) : requêtes, jeton, coffre du système et envoi d’un JPEG vers drive-photo.
- [Drives, dossiers synchronisés et partages réseau](drives-et-sources.md) : fichiers restés en ligne, protocoles et authentifications déclarés, ajout d’un service.
- [Build Windows autonome](build-windows-standalone.md) : configuration portable, dépendances et restrictions sur les profils tiers.
- [Mesures et courbes](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/metrics/README.md) : provenance des CSV et limites de comparaison.

[Import commun des formats](import-images.md) : adaptateurs RAW/raster,
contrat Rec.2020, métadonnées, capacités et validation du cache/des profils.

[Cache des profils préparés](../decisions/ADR-0014-cache-profils-prepares.md) :
LRU partagé DCP/LCP, 64 Mio/16 entrées, concurrence et invalidation par contenu.

## Règle de mise à jour

[Suivi des raccordements IHM](suivi-raccordements-ihm.md) : chantier isolé
`patch_ui`, demandes d’interfaces moteur et validation des connexions.

[Contrôle mémoire et navigation](controle-memoire-images.md) : propriété du LRU,
réservations et préchargement annulable, avec limites du seuil global de RAM.

Une modification des responsabilités de `ImageEditor`, `ColorPipeline`, `RawDecoder`, `CameraProfileEngine`, du cache ou du sidecar doit mettre à jour le manuel LaTeX et, si le choix est durable, créer ou modifier un ADR.
