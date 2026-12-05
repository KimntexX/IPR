# Écarts fonctionnels entre IPR, Lightroom et DxO PhotoLab

2 décembre 2026 · Référence IPR `dev` à `3b8daff` · Photographie fixe.

L'inventaire s'appuie sur le [manuel](../user/latex), la
[feuille de route stable](roadmap-stable.md), les
[panneaux QML](../../src/qml) et les
[issues du projet](https://github.com/KimntexX/IPR/issues). Les références
concurrentes proviennent de l'aide et des pages produit des éditeurs.
« Lightroom » désigne l'écosystème cloud avec son application de bureau,
qui peut aussi ouvrir des fichiers locaux. Les fonctions PhotoLab
dépendantes d'une édition ou d'une option doivent être vérifiées sur cette
configuration. Les observations portent sur les capacités documentées.

Les **30 issues** publiées portent l'étiquette `enhancement`. Elles
proposent des évolutions futures, avec un périmètre initial et une estimation
relative. Les priorités de la v1 restent celles de la section 3 de la feuille
de route. Aucun jalon de release n'a été attribué à ces issues.
[Tableau des fonctions Adobe](https://helpx.adobe.com/lightroom-classic/desktop/kb/lightroom-feature-comparison.html) · [Fonctions PhotoLab](https://www.dxo.com/dxo-photolab/features/)

## Comparaison par usage

| Usage | IPR aujourd'hui | Lightroom et Lightroom Classic | DxO PhotoLab |
| --- | --- | --- | --- |
| Tons et couleur | Lumière, courbes, balance, mélangeur, couleur du point, color grading et histogramme | Réglages manuels, propositions automatiques et profils créatifs. Classic documente aussi le vectorscope. [Tons](https://helpx.adobe.com/lightroom-classic/desktop/process-and-develop-photos/image-tone-color.html) · [Vectorscope](https://helpx.adobe.com/lightroom-classic/desktop/process-and-develop-photos/analyze-color-tones-using-vectorscope.html) | Smart Lighting, tonalité sélective et ColorWheel. [Développement PhotoLab](https://userguides.dxo.com/en/photolab/edit-pictures-with-the-customize-tab) |
| Détail et débruitage | Netteté classique, détail à pleine résolution et débruitage IA sur le chemin CFA compatible | Enhance distingue débruitage, détails RAW et super-résolution selon les fichiers. [Lightroom Enhance](https://helpx.adobe.com/lightroom/desktop/edit-photos/enhance-details.html) · [Classic Enhance](https://helpx.adobe.com/lightroom-classic/desktop/process-and-develop-photos/enhance-details.html) | DeepPRIME et netteté optique. [Détail RAW PhotoLab](https://www.dxo.com/dxo-photolab/features/) |
| Optique et géométrie | LCP et aberrations, recadrage, perspective manuelle, propositions de redressement | Corrections de profil et de franges. Classic documente le redressement à partir de guides tracés. [Correctifs Adobe](https://helpx.adobe.com/lightroom-classic/desktop/kb/lightroom-feature-comparison.html) · [Guided Upright](https://helpx.adobe.com/lightroom-classic/desktop/process-and-develop-photos/guided-upright-perspective-correction.html) | Modules optiques et réglages géométriques. [Optique et géométrie](https://userguides.dxo.com/en/photolab/edit-pictures-with-the-customize-tab) |
| Masques | Pinceau, dégradés, contours, plage, affinage gestuel et objet au clic | Masques automatiques de sujet, ciel, personnes et éléments du paysage. [Masques Lightroom](https://helpx.adobe.com/lightroom/desktop/edit-photos/masking.html) · [Fonctions Classic](https://helpx.adobe.com/lightroom-classic/desktop/kb/lightroom-feature-comparison.html) | Masques IA, contrôles locaux et masque de profondeur. [Réglages locaux PhotoLab](https://userguides.dxo.com/en/photolab/local-adjustments) |
| Retouche | Suppression, correcteur, tampon et choix d'une zone par clic | Retouche classique, suppression générative et outils par type de distraction. [Lightroom](https://helpx.adobe.com/lightroom/desktop/using/generative-remove-faq.html) · [Classic](https://helpx.adobe.com/lightroom-classic/desktop/process-and-develop-photos/remove-tool.html) | Retouche et réparation locale. [Retouche PhotoLab](https://userguides.dxo.com/en/photolab/edit-pictures-with-the-customize-tab) |
| Organisation | Ruban du dossier, sélection multiple, métadonnées de prise de vue, étoiles, drapeau et libellés | Albums et albums dynamiques dans Lightroom. Catalogue, collections et filtres de bibliothèque dans Classic. [Organisation Lightroom](https://helpx.adobe.com/lightroom/desktop/organize-photos/organize-photos.html) · [Catalogues Classic](https://helpx.adobe.com/lightroom-classic/desktop/manage-catalogs-and-files/create-catalogs.html) | Navigation PhotoLibrary, classement et projets. [PhotoLibrary](https://userguides.dxo.com/en/photolab/interface) |
| Recherche, visages et lieux | Informations de la photo ouverte et classement local | Filtres par métadonnées, reconnaissance de personnes et, dans Classic, carte avec géolocalisation. [Recherche Lightroom](https://helpx.adobe.com/lightroom/desktop/organize-photos/organize-photos.html) · [Visages Classic](https://helpx.adobe.com/lightroom-classic/desktop/organize-photos-in-lightroom-classic/face-recognition.html) · [Carte Classic](https://helpx.adobe.com/lightroom-classic/desktop/maps/maps-module.html) | Bibliothèque, projets et métadonnées décrits dans l'aide. [Photothèque PhotoLab](https://userguides.dxo.com/en/photolab/interface) |
| Comparaison et variantes | Avant/après d'une photo, historique et instantanés. Duplication physique prévue ([IHM-CONN-008](suivi-raccordements-ihm.md)). | Comparaison multi-photos, tri et versions dans Lightroom. Copies virtuelles et comparaison dans Classic. [Fonctions Adobe](https://helpx.adobe.com/lightroom-classic/desktop/kb/lightroom-feature-comparison.html) · [Copies virtuelles](https://helpx.adobe.com/lightroom-classic/desktop/manage-catalogs-and-files/photos.html) | Comparaison, maîtres et copies virtuelles. [Interface PhotoLab](https://userguides.dxo.com/en/photolab/interface) |
| Préréglages | Copier/coller dans la session et appliquer les réglages à une sélection | Création et application de préréglages enregistrés. [Lightroom](https://helpx.adobe.com/lightroom/desktop/edit-photos/presets.html) · [Classic](https://helpx.adobe.com/lightroom-classic/desktop/process-and-develop-photos/apply-presets.html) | Ensembles de corrections enregistrables. [Préréglages PhotoLab](https://userguides.dxo.com/en/photolab/edit-pictures-with-the-customize-tab) |
| Export | JPEG, PNG, TIFF et DNG linéaire rendu, à la définition native, seul ou en lot | Plus de choix de formats, espaces de sortie, tailles et options. [Export Lightroom](https://helpx.adobe.com/lightroom-cc/using/save-share-photos.html) · [Export Classic](https://helpx.adobe.com/lightroom-classic/desktop/export-photos/exporting-photos-basic-workflow.html) | Recettes de sortie, redimensionnement et DNG linéaire. [Export PhotoLab](https://userguides.dxo.com/en/photolab/exporting-images) |
| Gestion des couleurs | Travail Rec.2020 linéaire et exports en primaires sRGB. Gestion avancée des profils écran prévue. | Espaces de sortie configurables et épreuvage dans Classic. [Espaces de sortie](https://helpx.adobe.com/lightroom-classic/desktop/kb/lightroom-feature-comparison.html) · [Gestion des couleurs Classic](https://helpx.adobe.com/lightroom-classic/desktop/workspace/color-management.html) | Épreuvage ICC dans PhotoLab. [Épreuvage PhotoLab](https://www.dxo.com/dxo-photolab/features/) |
| Assemblage et HDR | Empilement pour réduire le bruit, panorama horizontal ou vertical, fusion HDR et DNG. | Fusion de bracketing, panorama et panorama HDR. Parcours distinct de retouche et d'affichage HDR. [Fusion Lightroom](https://helpx.adobe.com/lightroom/desktop/edit-photos/hdr-panorama.html) · [Panoramas Classic](https://helpx.adobe.com/lightroom-classic/desktop/process-and-develop-photos/panorama.html) · [Sortie HDR Classic](https://helpx.adobe.com/lightroom-classic/desktop/process-and-develop-photos/hdr-output.html) | L'aide décrit le développement et les sorties photo, dont le DNG linéaire. [Sorties PhotoLab](https://userguides.dxo.com/en/photolab/exporting-images) |
| Impression, diaporama et web | Export de fichiers sur disque | Partage d'albums sous Lightroom. Modules Impression, Diaporama et Web sous Classic. [Partage Lightroom](https://helpx.adobe.com/lightroom-cc/using/save-share-photos.html) · [Impression Classic](https://helpx.adobe.com/lightroom-classic/desktop/help/printing-photos-basic-workflow.html) · [Diaporama Classic](https://helpx.adobe.com/lightroom-classic/desktop/slideshows/creating-slide-shows-basic-workflow.html) · [Galeries Classic](https://helpx.adobe.com/lightroom-classic/desktop/web-galleries/creating-web-galleries-basic-workflow.html) | Impression et export depuis l'application. [Impression PhotoLab](https://userguides.dxo.com/en/photolab/printing-your-images) |
| Capture et mobilité | Ouverture de fichiers existants, recettes et originaux locaux | Capture connectée selon le matériel. Synchronisation de Lightroom et des collections sélectionnées de Classic. [Capture Lightroom](https://helpx.adobe.com/lightroom/desktop/add-import-and-capture-photos/capture-photos-in-lightroom-with-tethered-capture.html) · [Synchronisation Classic](https://helpx.adobe.com/lightroom-classic/desktop/technical-support/workflow-issues/sync-issues/sync-faq.html) | PhotoLibrary et conservation locale des réglages dans le périmètre documenté. [Interface PhotoLab](https://userguides.dxo.com/en/photolab/interface) · [Préférences PhotoLab](https://userguides.dxo.com/en/photolab/preferences) |

## Écarts déjà suivis

- **Tons, couleur et détail** · L'exposition, le pivot de contraste, les limites
  de balance des blancs, la lecture de l'histogramme et le détail de netteté
  sont déjà suivis. Le pilote de netteté U-Net est décrit dans la feuille de
  route. [#11](https://github.com/KimntexX/IPR/issues/11) · [#12](https://github.com/KimntexX/IPR/issues/12) · [#10](https://github.com/KimntexX/IPR/issues/10) · [#17](https://github.com/KimntexX/IPR/issues/17) · [#13](https://github.com/KimntexX/IPR/issues/13)
- **Profils et optique** · L'autonomie des profils boîtier, le noir DCP et
  l'optique embarquée conservent leurs tickets. Les profils créatifs et le
  dosage manuel des corrections ont des tickets dédiés. [#39](https://github.com/KimntexX/IPR/issues/39) · [#38](https://github.com/KimntexX/IPR/issues/38) · [#26](https://github.com/KimntexX/IPR/issues/26) · [#45](https://github.com/KimntexX/IPR/issues/45)
- **Géométrie** · La validation du panneau, du redressement automatique et
  des déformations garde son suivi. [#22](https://github.com/KimntexX/IPR/issues/22) · [#30](https://github.com/KimntexX/IPR/issues/30) · [#31](https://github.com/KimntexX/IPR/issues/31)
- **Masques et retouche** · B2, B5 et B6 suivent les masques, la qualité des
  contours, le choix au clic et la reconstruction existante. Le ciel et le
  sujet sont le lot D5 de la [feuille de route](roadmap-stable.md). Les
  masques automatiques de personnes et d'éléments de scène constituent une
  extension de ce lot. [#24](https://github.com/KimntexX/IPR/issues/24) · [#28](https://github.com/KimntexX/IPR/issues/28) · [#41](https://github.com/KimntexX/IPR/issues/41) · [#43](https://github.com/KimntexX/IPR/issues/43)
- **Bruit** · Les parcours classique et CFA, leur qualification et le
  catalogue conservent leur suivi. L'extension neuronale aux rendus RGB
  reprend une évolution déjà décrite dans la feuille de route. [#14](https://github.com/KimntexX/IPR/issues/14) · [#32](https://github.com/KimntexX/IPR/issues/32) · [#34](https://github.com/KimntexX/IPR/issues/34) · [#35](https://github.com/KimntexX/IPR/issues/35)
- **Assemblage et formats** · Empilement, panorama, compatibilité du DNG,
  exposition du DNG HDR, rejet de fantômes et panorama HDR sont déjà
  suivis. Le remplissage génératif des bords a son ticket. L'aperçu et
  la livraison HDR ont un périmètre propre. [#23](https://github.com/KimntexX/IPR/issues/23) · [#25](https://github.com/KimntexX/IPR/issues/25) · [#27](https://github.com/KimntexX/IPR/issues/27) · [#9](https://github.com/KimntexX/IPR/issues/9) · [#40](https://github.com/KimntexX/IPR/issues/40) · [#42](https://github.com/KimntexX/IPR/issues/42)
- **Publication d'IPR** · Le site de distribution et le dépôt de profils de
  bruit ont leur suivi. Le ticket de galeries concerne les photos que
  l'utilisateur souhaite partager. [#35](https://github.com/KimntexX/IPR/issues/35) · [#36](https://github.com/KimntexX/IPR/issues/36)

## Issues d'évolution ouvertes

**M** correspond à un lot de taille moyenne dans une famille existante.
**L** indique un module ou plusieurs raccordements à qualifier ensemble.
**XL** indique un chantier transversal avec architecture, stockage ou
cycle de vie à définir. Ces tailles donnent un ordre de grandeur pour la
discussion de périmètre.

### Développement

| Issue | Capacité à étudier | Taille | Travaux connexes |
| --- | --- | --- | --- |
| [#46](https://github.com/KimntexX/IPR/issues/46) | Suggestion automatique des tons | M | [#11](https://github.com/KimntexX/IPR/issues/11) · [#12](https://github.com/KimntexX/IPR/issues/12) |
| [#47](https://github.com/KimntexX/IPR/issues/47) | Vectorscope et lecture des teintes | M | [#17](https://github.com/KimntexX/IPR/issues/17) |
| [#48](https://github.com/KimntexX/IPR/issues/48) | Dosage optique manuel et suppression des franges | M | [#26](https://github.com/KimntexX/IPR/issues/26) · [#45](https://github.com/KimntexX/IPR/issues/45) |
| [#49](https://github.com/KimntexX/IPR/issues/49) | Perspective guidée par lignes tracées | M | [#22](https://github.com/KimntexX/IPR/issues/22) · [#30](https://github.com/KimntexX/IPR/issues/30) · [#31](https://github.com/KimntexX/IPR/issues/31) |
| [#50](https://github.com/KimntexX/IPR/issues/50) | Préréglages de développement réutilisables | M | — |
| [#51](https://github.com/KimntexX/IPR/issues/51) | Profils de rendu créatifs indépendants | L | [#39](https://github.com/KimntexX/IPR/issues/39) |

### Masques et IA

| Issue | Capacité à étudier | Taille | Travaux connexes |
| --- | --- | --- | --- |
| [#52](https://github.com/KimntexX/IPR/issues/52) | Masques automatiques de personnes et d’éléments de scène | L | [#24](https://github.com/KimntexX/IPR/issues/24) · [#41](https://github.com/KimntexX/IPR/issues/41) · [#43](https://github.com/KimntexX/IPR/issues/43) |
| [#53](https://github.com/KimntexX/IPR/issues/53) | Masques de profondeur et flou d’objectif | L | — |
| [#54](https://github.com/KimntexX/IPR/issues/54) | Débruitage neuronal des photos déjà développées | L | [#14](https://github.com/KimntexX/IPR/issues/14) · [#32](https://github.com/KimntexX/IPR/issues/32) · [#34](https://github.com/KimntexX/IPR/issues/34) |
| [#55](https://github.com/KimntexX/IPR/issues/55) | Super-résolution des photos | L | [#13](https://github.com/KimntexX/IPR/issues/13) · [#32](https://github.com/KimntexX/IPR/issues/32) |

### Retouche

| Issue | Capacité à étudier | Taille | Travaux connexes |
| --- | --- | --- | --- |
| [#56](https://github.com/KimntexX/IPR/issues/56) | Outils dédiés aux poussières et distractions récurrentes | L | [#28](https://github.com/KimntexX/IPR/issues/28) · [#43](https://github.com/KimntexX/IPR/issues/43) |
| [#57](https://github.com/KimntexX/IPR/issues/57) | Reconstruction générative de grandes zones | L | [#27](https://github.com/KimntexX/IPR/issues/27) · [#28](https://github.com/KimntexX/IPR/issues/28) · [#43](https://github.com/KimntexX/IPR/issues/43) |

### Catalogue et tri

| Issue | Capacité à étudier | Taille | Travaux connexes |
| --- | --- | --- | --- |
| [#58](https://github.com/KimntexX/IPR/issues/58) | Bibliothèque locale multi-dossiers | XL | — |
| [#59](https://github.com/KimntexX/IPR/issues/59) | Import depuis carte ou dossier et contrôle des copies | L | [#16](https://github.com/KimntexX/IPR/issues/16) |
| [#60](https://github.com/KimntexX/IPR/issues/60) | Mots-clés, légendes, droits et échange XMP | L | [#9](https://github.com/KimntexX/IPR/issues/9) |
| [#61](https://github.com/KimntexX/IPR/issues/61) | Collections, filtres et recherches enregistrées | L | — |
| [#62](https://github.com/KimntexX/IPR/issues/62) | Regroupement par visages dans la bibliothèque | L | [#41](https://github.com/KimntexX/IPR/issues/41) |
| [#63](https://github.com/KimntexX/IPR/issues/63) | Carte et métadonnées GPS | L | — |
| [#64](https://github.com/KimntexX/IPR/issues/64) | Comparaison de plusieurs photos et tri de rafales | L | [#23](https://github.com/KimntexX/IPR/issues/23) |
| [#65](https://github.com/KimntexX/IPR/issues/65) | Copies virtuelles et variantes indépendantes | L | — |

### Sorties et formats

| Issue | Capacité à étudier | Taille | Travaux connexes |
| --- | --- | --- | --- |
| [#66](https://github.com/KimntexX/IPR/issues/66) | Recettes d’export, taille, filigrane et métadonnées | L | [#9](https://github.com/KimntexX/IPR/issues/9) |
| [#67](https://github.com/KimntexX/IPR/issues/67) | ICC de sortie et épreuvage écran | L | [#39](https://github.com/KimntexX/IPR/issues/39) |
| [#68](https://github.com/KimntexX/IPR/issues/68) | Formats photo supplémentaires et codecs de sortie | L | [#9](https://github.com/KimntexX/IPR/issues/9) · [#42](https://github.com/KimntexX/IPR/issues/42) |
| [#69](https://github.com/KimntexX/IPR/issues/69) | Aperçu de retouche HDR et exports HDR | L | [#9](https://github.com/KimntexX/IPR/issues/9) · [#25](https://github.com/KimntexX/IPR/issues/25) · [#40](https://github.com/KimntexX/IPR/issues/40) · [#42](https://github.com/KimntexX/IPR/issues/42) |
| [#70](https://github.com/KimntexX/IPR/issues/70) | Éditeur externe et DNG linéaire optique seul | L | [#9](https://github.com/KimntexX/IPR/issues/9) · [#45](https://github.com/KimntexX/IPR/issues/45) |
| [#71](https://github.com/KimntexX/IPR/issues/71) | Impression locale et planches-contact | L | — |
| [#72](https://github.com/KimntexX/IPR/issues/72) | Diaporama photo et présentation | M | — |
| [#73](https://github.com/KimntexX/IPR/issues/73) | Galeries web et partage pour relecture | XL | [#36](https://github.com/KimntexX/IPR/issues/36) |

### Capture et mobilité

| Issue | Capacité à étudier | Taille | Travaux connexes |
| --- | --- | --- | --- |
| [#74](https://github.com/KimntexX/IPR/issues/74) | Prise de vue connectée | L | [#16](https://github.com/KimntexX/IPR/issues/16) |
| [#75](https://github.com/KimntexX/IPR/issues/75) | Synchronisation et compagnon mobile | XL | [#36](https://github.com/KimntexX/IPR/issues/36) |
