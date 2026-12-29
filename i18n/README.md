# Traductions de l'interface

L'interface est écrite en français ; l'anglais est une traduction
([issue #37](https://github.com/KimntexX/IPR/issues/37), P5 de la stable).

| Fichier | Contenu |
| --- | --- |
| `ipr_en.ts` | Traductions anglaises des textes de l'interface et des messages du moteur. |
| `ipr_fr.ts` | Les seules formes du pluriel français (`%n image(s)` → « 1 image », « 2 images »). |

La compilation transforme ces fichiers en `.qm`, intégrés à l'exécutable sous `:/i18n`.
Le test de démarrage (`appIPR --smoke-test`) vérifie leur présence.

## Langue affichée

La préférence `interface/language` du fichier `ipr-ui.ini` vaut `system`, `fr` ou `en`.
Elle se règle dans **Préférences → Interface et développement RAW… → Interface → Langue**.
Avec `system`, IPR prend la première langue de l'ordinateur qu'il connaît, sinon l'anglais.
Le changement s'applique tout de suite aux textes de l'interface. Les messages déjà affichés
et les nombres déjà écrits gardent leur langue jusqu'à leur prochaine mise à jour.

## Écrire un texte

- QML : `qsTr("…")`. Une langue nommée dans sa propre langue porte `// i18n: autonym`.
- C++ : `tr("…")` dans une classe `QObject`, sinon `QCoreApplication::translate("Contexte", "…")`
  avec le nom du fichier pour contexte. Une clé, un chemin ou un nom technique jamais montré comme
  une phrase porte `// i18n: ignore`.
- Une erreur technique (exception, LibRaw, ONNX Runtime) n'est jamais montrée telle quelle :
  l'utilisateur lit une phrase traduite, le détail part dans le journal.
- Les nombres suivent la langue : `Number(x).toLocaleString(Qt.locale(), "f", n)` en QML.

[test_translatable_texts.py](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/tests/test_translatable_texts.py) refuse un texte français hors
de ces appels et un pluriel français incomplet. Il vérifie aussi que chaque texte
anglais est traduit, avec ses variables et ses deux formes s'il s'agit d'un pluriel.

## Mettre à jour les fichiers

Après l'ajout ou la modification d'un texte :

```
cmake --build <build> --target update_translations
```

Puis traduire les entrées nouvelles de `ipr_en.ts` avec Qt Linguist (`linguist i18n/ipr_en.ts`),
et compléter les pluriels nouveaux de `ipr_fr.ts`.
