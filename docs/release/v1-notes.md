*[Français](v1-notes.md) | [English](v1-notes_en.md)*

# IPR v1 — notes de version

*Projet du 20 décembre 2026, à relire avant la publication.*

Première version stable d'IPR, le logiciel libre de développement RAW et de
retouche photo. Vos originaux ne sont jamais modifiés et aucune photo n'est
envoyée sans votre demande.

**Boîtiers validés :** Canon EOS R6 Mark III (CR3) et Canon EOS 60D (CR2). Les
autres boîtiers s'ouvrent grâce à LibRaw, sans validation dédiée.

## Nouveau depuis la bêta v0.9.154

- **Interface en français et en anglais**, selon la langue de l'ordinateur ou
  votre choix.
- **Détourage guidé au clic.** Tracez une zone, cliquez sur **Affiner**, puis
  ajoutez une partie oubliée d'un clic ou retirez un débordement d'un clic droit.
  Les clics sont numérotés et listés dans le panneau, chacun retirable, comme
  pour **Objet (IA)**.
- **Pinceau au pixel près** : la taille se règle en pixels de la photo, jusqu'à 1 px.
- **Menus des masques à la suite** sous la liste, repliables ; un nouveau masque replie le
  précédent.
- **Clic molette maintenu** pour déplacer l'image agrandie, même pendant un
  tracé de masque.
- **Styles de couleur IPR** Neutral, Standard et Vivid pour le 60D et le
  R6 Mark III : plus besoin d'un logiciel Adobe pour un bon rendu.
- **Signatures** en texte ou en image, sur une photo, une sélection ou chaque
  export.
- **Corrections d'objectif** d'Adobe si elles sont installées, sinon de Lensfun.
- **Qualification du bruit** de votre boîtier dans l'application.
- **Édition → Drives** envoie vos photos finies vers un serveur drive-photo.
- **Ruban filtrable** par étoiles, couleurs et marque.
- **Aide** sur chaque commande, raccourcis clavier modifiables et messages
  plus clairs.
- **Appui long** sur le nom d'un réglage pour voir la photo sans lui.
- **Linux :** Flatpak et AppImage.

## Corrigé

- Les réglages n'étaient plus retrouvés après un changement d'heure.
- En changeant vite de photo, IPR pouvait afficher l'image d'une autre photo.
- Deux masques pouvaient porter le même nom après une suppression ou une copie.
- Le nom de la photo était en partie masqué dans le panneau Informations.
- Certains messages de détourage restaient en français dans l'interface anglaise.

## Téléchargement

| Système | Paquet | IA |
| --- | --- | --- |
| Windows 10 et 11 | Installateur, ou archive portable | Oui |
| Linux | Flatpak, AppImage, archive Ubuntu 24.04 | Non |
| macOS 15, Apple Silicon | Archive expérimentale | Non |

Comparez l'empreinte SHA-256 du fichier avec celle de la page de
téléchargement.

## Limites connues

- Les paquets Windows ne sont pas signés : Windows peut afficher un
  avertissement au premier lancement.
- L'archive macOS n'a jamais été essayée sur un Mac.
- Le contour proposé par l'IA peut déborder : contrôlez-le à 100 % avant de
  l'appliquer.
- Le DNG est vérifié dans Lightroom, pas dans Photoshop ni DxO.

Vos réglages de la bêta sont repris automatiquement.

[Résumé de validation](validation-summary.md) ·
[Signaler un problème](https://ipr.drive-photo.fr/fr/signaler/)
