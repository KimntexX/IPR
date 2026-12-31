*[Français](build-windows-standalone.md) | [English](build-windows-standalone_en.md)*

# IPR — distributions Windows x64

Référence relue le 1er novembre 2026 : `dev` `2facc24`, release
`v0.1.92-alpha`. La construction, le lancement et le cycle d'installation
Windows sont vérifiés par la [CI production](https://github.com/KimntexX/IPR/actions/runs/41347235082).
Cela ne remplace pas la recette manuelle sur une machine utilisateur sans SDK.

## ZIP portable et installateur

Les deux distributions utilisent le même contenu standalone vérifié :

- ZIP : extraire toute l’archive et lancer `bin/appIPR.exe`. Les préférences
  restent dans `bin/config/ipr-ui.ini` ; le dossier doit être accessible en écriture.
- Qt Installer Framework (IFW, 31 décembre 2026, [#89](https://github.com/KimntexX/IPR/issues/89)) :
  `IPR-<version>-windows-x64-setup.exe`, installateur hors ligne par utilisateur
  dans `%LOCALAPPDATA%/Programs/IPR`, sans élévation. Raccourcis Démarrer (IPR et
  « Composants et mises à jour »), bureau facultatif, désinstallation Windows.
  L'outil de maintenance `maintenancetool.exe`, installé avec IPR, ajoute ou retire
  des composants et applique les mises à jour depuis le dépôt de composants.

Les composants forment un arbre ; cocher un groupe coche tous ses éléments :

| Groupe | Éléments | Par défaut |
| --- | --- | --- |
| IPR | programme, notices (obligatoire) | oui |
| Raccourci sur le bureau | — | non |
| Fonctions d'IA | débruitage, détection d'objets | oui |
| Profils et corrections | par marque : profils IPR des boîtiers (DCP), corrections d'objectifs Lensfun par famille (compact, hybride, reflex, télémétrique) ; « Autres » pour les fichiers Lensfun sans marque ; « Profils Adobe » | profils IPR oui, Lensfun et Adobe non |

Les fichiers Lensfun installés sont ceux de la base épinglée
(`config/lensfun-database.json`), téléchargés et contrôlés (taille et SHA-256)
à la construction ; un fichier différent est refusé. Ils vont dans
`bin/lensfun/<commit>/`, avec la notice CC BY-SA 3.0. Les profils Adobe ne sont
pas redistribuables : le composant ne contient aucun fichier et demande à IPR de
proposer, au premier lancement, l'installation d'Adobe DNG Converter.

Un composant versionné (modèle d'IA, profil IPR) a une version propre dans
`packaging/windows/components.json`, avec l'empreinte de son contenu. Si le
contenu change sans nouvelle version, la construction échoue : l'outil de
maintenance ne proposerait sinon pas la mise à jour.

Une installation Inno Setup antérieure (jusqu'à 1.4.x) doit être désinstallée
d'abord : l'installateur la détecte et s'arrête. Préférences, profils personnels
et photos ne sont pas touchés par cette désinstallation.

Cible : Windows 10/11 x64. Windows ARM et 32 bits ne sont pas certifiés.
Qt/QML et les DLL tierces proviennent du packaging existant.
Le mode `system` reste distinct et n’est pas enveloppé dans cet installateur.

## Recherche des mises à jour

IPR lit `https://ipr.drive-photo.fr/updates/latest.json` (canal stable) au plus
une fois par 24 heures, seulement si l'utilisateur l'a accepté : la question est
posée une fois au premier lancement, puis la case est dans Préférences >
Interface ([#36](https://github.com/KimntexX/IPR/issues/36)). La requête n'envoie
ni identifiant ni cookie, seulement l'agent « IPR ». Aide > Rechercher les mises
à jour lance la vérification à la demande. Si une version plus récente existe,
IPR propose l'outil de maintenance lorsqu'il a été installé par IFW, sinon la page
de téléchargement.

## Préférences et profils

L’installateur omet `bin/config/ipr-ui.ini`. Le comportement existant de
`UiPreferences` utilise alors `QStandardPaths::AppConfigLocation/ipr-ui.ini`,
initialisé avec les valeurs embarquées. Le manifeste installé possède son
propre inventaire et l’empreinte du manifeste portable source.

La calibration publique reste dans `bin/config/raw-normalization.json` ;
c’est une ressource distribuée, distincte des préférences utilisateur.
Les profils personnels sont recherchés dans
`QStandardPaths::AppDataLocation/profiles` : `index.json`, `dcp/`, `lcp/`.
Ils ne sont pas gérés par le désinstalleur. Redémarrer après ajout.
Les composants installés sont lus dans `components.xml`, écrit par IFW à la racine
de l'installation : un modèle d'IA ou une correction absente renvoie vers Aide >
Composants et mises à jour.
Les profils embarqués sont dans `bin/profiles/`, avec un index public vide.

La calibration est demandée par défaut à la première ouverture ; les choix
enregistrés dans le `.ipr` sont ensuite restaurés. Son application effective
dépend du modèle, du profil et du mode capteur caractérisés : une case cochée
ne prouve pas qu'un boîtier inconnu est calibré. Le format courant écrit est 9 ;
les versions 1 à 9 restent lues et converties, suivant la décision utilisateur
du 1er novembre 2026.

Le chargement DCP/LCP est multiplateforme : racine portable, ressources du
bundle macOS et `share/IPR/profiles/` sur Unix. La découverte Adobe n’est pas
complètement uniforme : automatique sous Windows, cas WSL sous Linux, pas de
racine Adobe macOS implicite. `IPR_ADOBE_CAMERARAW_DIR` fonctionne sur les trois OS.

Aucun DCP/LCP privé n’est inclus. L’inventaire SHA-256 est vérifié avant
compilation ; les fichiers modifiés ou supplémentaires sont refusés.
Cela ne remplace pas l’audit juridique. Il n’existe pas d’option courante
d’empaquetage privé des profils Adobe.

## Construction locale

Préparer un build Release standalone au même libellé de version que le paquet.
Depuis la racine, adapter les chemins et la version de cet exemple :

```powershell
$env:IPR_IFW = 'C:/Qt/Tools/QtInstallerFramework/4.7/bin'
./scripts/package-windows.ps1 -BuildDirectory build-ci -OutputDirectory dist `
  -Mode standalone -Version 0.1.20-alpha -QtRoot 'C:/Qt/6.8.3/msvc2022_64' `
  -RuntimeDirectory 'build-ci/vcpkg_installed/x64-windows/bin' -Installer
```

La version est illustrative, pas un jalon livré. Qt Installer Framework 4.7
fournit `binarycreator` et `repogen` ; la CI l'installe avec les outils Qt.
`lrelease` de Qt compile la traduction française de l'assistant. Sans
`-Installer`, seul le ZIP est demandé. La base Lensfun épinglée est téléchargée
à chaque construction.
Le script ne recompile pas le C++, refuse les sorties existantes et n’installe
pas IPR sur le poste développeur. Les sorties restent dans `dist/`, hors Git.

Pour compiler seulement le setup depuis un staging déjà mesuré :

```powershell
python scripts/windows_installer.py --stage 'dist/.staging/IPR-<libelle>-windows-x64-standalone' `
  --version '<libelle>' --output-dir dist --qt-root 'C:/Qt/6.8.3/msvc2022_64' `
  --lensfun 'DOSSIER_LENSFUN' --repository 'DOSSIER_DEPOT'
```

Le libellé doit correspondre au manifeste. Ce script ne transforme pas
un dossier de build ou un paquet system en standalone. `--lensfun` réutilise des
fichiers déjà téléchargés (ils sont contrôlés de la même façon) ; `--repository`
copie aussi le dépôt de composants (`repogen`) dans un dossier, et
`--repository-url` fait lire à un installateur d'essai ce dépôt plutôt que celui
de `components.json`.

Chaque construction livrée écrit à côté du setup
`IPR-<version>-windows-x64-repository.zip`, avec son SHA-256 ; la release le
publie avec les autres paquets. Le site ipr.drive-photo.fr le télécharge quand
la version stable change, le contrôle par l'empreinte de GitHub et le sert sous
`/repository/windows-x64/`, l'adresse de `components.json` lue par l'outil de
maintenance. Un téléchargement manqué laisse le dépôt précédent en service.

## CI et limites de validation

Les branches de patch vérifient le paquet sans publier de binaire téléchargeable.
Sur `dev`, le workflow de livraison fournit les artefacts du commit exact validé.
Sur `main`, la CI production vérifie le staging et le setup sans publier
d'archive ; le workflow de release explicite construit depuis le SHA `dev`
testé référencé par la promotion, vérifie les deux barrières CI et publie
uniquement les octets contrôlés après autorisation. L'environnement GitHub
`release` doit être configuré avec les protections d'approbation prévues.

La politique de cette release autorise Windows système/standalone et Ubuntu
standalone. Aucun paquet macOS n'est publié ; les deux architectures macOS
système restent compilées en CI ([#20](https://github.com/KimntexX/IPR/issues/20)).

Le runner Windows GitHub hébergé et jetable teste l'installation silencieuse
des composants par défaut (et l'absence des autres), le démarrage QML hors
environnement développeur, le retrait d'un composant et l'ajout d'un autre par
l'outil de maintenance depuis le dépôt produit, puis la désinstallation complète.
Un fichier non possédé doit survivre. Une installation IPR préexistante bloque
ce test ; il n’est jamais exécuté sur le poste développeur.

Restent à vérifier sur une machine utilisateur sans SDK : compte standard,
chemins avec espaces/accents, préférences/profils personnels, mise à niveau
entre deux versions différentes et ouverture RAW réelle. Photos et sidecars
ne doivent pas être altérés. Pas de signature de distribution configurée ;
un avertissement Windows reste possible, sans justifier de désactiver la sécurité.

## Références

- [Qt Installer Framework : manuel](https://doc.qt.io/qtinstallerframework/).
- [Qt Installer Framework : ligne de commande](https://doc.qt.io/qtinstallerframework/ifw-cli.html).
- [Qt Installer Framework : licence](https://doc.qt.io/qtinstallerframework/ifw-license.html).
- [Qt : emplacements applicatifs](https://doc.qt.io/qt-6/qstandardpaths.html).
