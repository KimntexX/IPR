# Protocole — IHM, restauration et export

Version 2 — 6 décembre 2026. Recette des parcours d’IHM, de persistance et
d’export sur `v0.9.186-beta`. Le parcours de prise en main est suivi dans
le [plan IHM](../../architecture/suivi-raccordements-ihm.md#prise-en-main--6-décembre-2026).

## Préparation

Deux images A/B, portrait/paysage, copies de travail avec sidecars autorisés ;
fichiers de destination jetables sans toucher aux originaux. Sauvegarder l'INI
avant modification de test. Relever build/OS/DPI, chemins et formats. Données
JSON horodatées et verdicts selon le [socle commun](protocole-commun.md), même
pour une recette sans métrique pixel. Les tests n'autorisent pas la publication
des profils Adobe ou des images du corpus.

## Scénarios

1. Chaque section : champ↔slider, reset, bornes, clavier, sections déroulantes,
   largeur sans scroll horizontal ; mélangeur cercles et grading capture souris.
2. A réglée → B différente → A, fermeture → relance : valeurs et pixels de
   l'export A reproductibles avec mêmes ressources ; image, profil, WB,
   normalisation, optique et annotations restaurés, sans fuite des réglages de B.
3. DCP changé sur A : garder les retouches, ne pas déclencher la navigation
   comme une réouverture ; changements rapides, fermeture pendant rendu,
   résultat final correspondant au dernier état, cache invalidé si ressource change.
4. INI : taille normale/maximisée, sections, couleur de fond, panneaux,
   multi-écrans et écran déconnecté, DPI 100/150/200 %, sauvegarde/reprise.
   Les clés futures inactives ne doivent pas modifier les pixels.
5. Zoom/clic/boutons/Ctrl+/Ctrl−/Ctrl-molette, déplacement et comparaison
   origine/actuel : même géométrie, séparation mobile, aucun export de l'écran
   partagé à la place du rendu courant. À 100 %, attendre les tuiles en
   pleine définition et contrôler aussi la vue de l’original.
6. Export JPEG/PNG/TIFF : type du dialogue = choix, extension cohérente,
   destination différente, nom existant → −2/−3/−4 sans écrasement ; annulation,
   accès refusé/verrou, message utile et absence de temporaire parasite.
   Lire l'ICC, dimensions, profondeur attendue et ouvrir dans un lecteur tiers.
7. DNG : diagnostic séparé par logiciel et par type de DNG. Le DNG linéaire
   rendu a été relu dans Lightroom. Photoshop et DxO restent à vérifier.
   Inscrire le logiciel, sa version et le résultat dans la [matrice](../matrice-validation.md).
8. Multisélection/application de réglages : seules les cibles changent,
   annotations conservées, sidecars individuels et erreurs partielles tracées.
   En export par lot, vérifier un résultat par photo sélectionnée avec sa
   propre recette. Contrôler les collisions de noms et l’annulation entre
   deux fichiers.
9. Avec des préférences neuves, vérifier les deux commandes d’ouverture,
   la fiche à la première photo, sa mémorisation après fermeture et sa
   réouverture depuis Aide. Vérifier Lumière, le libellé de l’onglet actif,
   l’accès au récapitulatif d’export depuis la vue et les consignes du Tampon.

## Preuves / automatisation

Tests ciblés selon le code concerné : `settingsQmlTests`, `colorMixerQmlTests`,
`uiPreferencesTests`, `uiPreferencesQmlTests`, `imageViewportQmlTests`,
`imageExportTests`, `editorRawDevelopmentTests`, `testImageGeneratorTests`.
Les lancer via le script build Windows (DLL et plugins Qt préparés), pas en
double-cliquant des exécutables de tests sans leur environnement.
Chronométrer ouverture, changement de profil, restauration et export sur même
machine/corpus ; séparer froid/chaud, dimensions, cache, n répétitions et dispersion.
Les temps ne sont pas des scores de fidélité des pixels.

Consigner les résultats dans les rapports de familles correspondants, sans
dupliquer les campagnes photographiques. Captures/messages complètent les JSON ;
aucune suppression d'image de référence commune sur simple succès d'un test IHM.
