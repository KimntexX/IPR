# Composer un carrousel Instagram ou TikTok

*[Français](carrousel.md) | [English](carrousel_en.md)*

Un carrousel est une suite de pages publiées ensemble. IPR les compose sur une
bande continue : une photo peut tenir sur une page ou en couvrir plusieurs, un
panorama par exemple, et l'export découpe la bande exactement aux limites des
pages. Les photos sont rendues avec leurs réglages IPR ; le carrousel garde des
liens vers elles, sans les copier.

## Créer et ouvrir

- Sélectionnez des photos dans le ruban (`Ctrl+clic`), faites un clic droit
  sur l’une d’elles, puis choisissez **Créer un carrousel avec la sélection…**.
  **Fichier → Nouveau carrousel…** ouvre un carrousel vide, comme le bouton
  **Nouveau** de sa fenêtre. Le carrousel s'ouvre dans une fenêtre à part :
  la fenêtre principale reste utilisable.
- IPR place une photo par page. Un panorama nettement plus large que la page
  s'étend sur plusieurs pages, à peu près selon son format. Une fenêtre
  indique le chargement : combien de photos sont déjà rendues avec leurs
  réglages. **Continuer sans attendre** la ferme ; le rendu se poursuit.
- Le **ruban** en bas de la fenêtre montre les photos du dossier ouvert dans
  la fenêtre principale ; une coche marque celles déjà dans le carrousel.
  Un double-clic ajoute une photo à la fin ; glissée sur une page, elle s'y
  place. Lâchée après la dernière page, elle en crée une nouvelle. Le ✕ qui
  apparaît au survol retire une photo du ruban, sans toucher au fichier ;
  **Réafficher** les remet toutes.
- **Fichier → Ouvrir un carrousel…** reprend un fichier `.iprcarousel`
  enregistré. Si les photos ont été déplacées avec le fichier du carrousel,
  IPR les retrouve à côté de lui.

## Format des pages

| Format | Taille d'une page |
| --- | --- |
| Plein écran 9:16 (TikTok) | 1080 × 1920 px |
| Portrait 4:5 (Instagram) | 1080 × 1350 px |
| Portrait 3:4 (application Instagram) | 1080 × 1440 px |
| Carré 1:1 | 1080 × 1080 px |
| Paysage 1,91:1 (Instagram) | 1080 × 566 px |

Instagram recadre toutes les pages au format de la première et publie au plus
20 pages : au-delà, un bandeau prévient. IPR accepte jusqu'à 35 pages.
**Repères** montre le recadrage de la grille du profil Instagram (3:4) sur la
première page et, en plein écran, la zone couverte par les boutons de TikTok.

## Mettre en page

- **Glisser** un cadre le déplace ; il s'aimante aux bords et aux centres des
  pages, à la marge et aux autres cadres. Maintenez `Alt` pour le placer
  librement. Une page que ce déplacement laisse vide est supprimée, et les
  pages suivantes se rapprochent ; une page ajoutée vide exprès reste.
- Les pages sont affichées séparées par un mince intervalle, comme sur les
  plateformes. Cet intervalle n'existe qu'à l'écran : l'export découpe la
  bande exactement à la limite des pages.
- Les **poignées** des coins redimensionnent le cadre ; `Maj` garde ses
  proportions.
- La **molette** sur un cadre zoome dans la photo ; `Ctrl`+glisser déplace la
  photo dans son cadre. Un **double-clic** fait remplir la page au cadre, ou
  l'ajuste de nouveau à la photo.
- Le **clic droit** sur un cadre propose : pivoter d'un quart de tour, remplir
  ou ajuster à la page, mettre au premier plan ou à l'arrière-plan, utiliser la
  photo comme fond, retirer du carrousel (aussi `Suppr`).
- Au-dessus de chaque page, ◀ ▶ la déplacent avec ses photos, + insère une page
  vide après elle et ✕ la supprime avec les photos qui y commencent.
- **Fond…** règle la couleur du fond, ou une image de fond, avec son flou et
  son assombrissement. L'image couvre autant de pages que son format le
  demande (une pour un portrait, deux ou trois pour un paysage), puis se
  répète : sur 7 pages, une image de 3 pages apparaît deux fois et un tiers.
- `Ctrl+molette` zoome la vue ; `Ctrl+Z` et `Ctrl+Maj+Z` annulent et rétablissent.

Une photo retouchée dans la fenêtre principale est rendue de nouveau dans le
carrousel quand vous y revenez.

## Enregistrer, exporter, envoyer

- **Enregistrer** (`Ctrl+S`) écrit le fichier `.iprcarousel` : format, pages,
  cadres, fond et liens vers les photos. Fermer la fenêtre termine le
  carrousel : s'il a des changements non enregistrés, IPR demande quoi faire,
  et le carrousel suivant part de zéro.
- **Exporter…** écrit un JPEG sRGB par page, à la taille du format, numérotés
  `nom_01.jpg`, `nom_02.jpg`… dans le dossier choisi. Un fichier existant n'est
  jamais remplacé : IPR ajoute `-2`, `-3`… au nom. Si une photo est
  introuvable, l'export s'arrête sans rien écrire et la nomme.
- **Envoyer vers drive-photo…** exporte les pages, puis ouvre la fenêtre
  d'envoi décrite dans [Envoyer des photos vers drive-photo](envoi-drive-photo.md).

IPR ne publie pas directement sur Instagram ou TikTok : publiez les fichiers
exportés depuis l'application de la plateforme, dans l'ordre de leurs numéros.
