"""Every text the user reads goes through the translation (P5, issue #37).

The interface is written in French and translated into English (i18n/ipr_en.ts). This test refuses
a French text of the QML interface or of the engine that the translation cannot reach, and checks
the translation files. A line may opt out with `// i18n: autonym` (a language named in its own
language) or `// i18n: ignore` (a key, a path or a log, never shown as a sentence).
"""
import re
import unittest
import xml.etree.ElementTree as ElementTree
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCES = ROOT / 'src'
I18N = ROOT / 'i18n'

ENGLISH_COMPLETE = True
PLACEHOLDER = re.compile(r'%(?:L?(?:[1-9]\d?|n))')

LITERAL = re.compile(r'"((?:[^"\\\n]|\\.)*)"')
ACCENTED = re.compile(r'[àâçéèêëîïôûùüÿœÀÂÇÉÈÊËÎÏÔÛÙÜŒ]')
FRENCH_WORDS = re.compile(
    r"\b(le|la|les|du|de|des|une|un|est|pas|aucun|aucune|impossible|introuvable|fichier|dossier|"
    r"image|images|photo|photos|réglage|réglages)\b", re.IGNORECASE)
LOG = re.compile(r'\bq(Info|Warning|Debug|Critical)\(|std::cerr|std::cout|fprintf|console\.')
OPT_OUT = re.compile(r'//\s*i18n:\s*(autonym|ignore)')
TRANSLATING_CALLS = ('qsTr', 'qsTranslate', 'QT_TR_NOOP', 'QT_TRANSLATE_NOOP', 'tr',
                     'QCoreApplication::translate')


def french(text):
    """A sentence in French, as opposed to a key, a path, a format or a symbol."""
    if text.startswith(('image://', 'qrc:', ':/', 'file:')) or '/' in text and ' ' not in text:
        return False
    if ACCENTED.search(text):
        return True
    return bool(FRENCH_WORDS.search(text)) and ' ' in text.strip()


def strip_calls(text, names):
    """The text with the arguments of the translating calls blanked, keeping the line count."""
    result = []
    index = 0
    pattern = re.compile(r'(?<![\w.])(' + '|'.join(re.escape(name) for name in names) + r')\s*\(')
    while True:
        match = pattern.search(text, index)
        if not match:
            result.append(text[index:])
            return ''.join(result)
        result.append(text[index:match.end()])
        depth, position, quoted = 1, match.end(), False
        while position < len(text) and depth:
            character = text[position]
            if quoted:
                if character == '\\':
                    position += 1
                elif character == '"':
                    quoted = False
            elif character == '"':
                quoted = True
            elif character == '(':
                depth += 1
            elif character == ')':
                depth -= 1
            position += 1
        result.append(re.sub(r'[^\n]', ' ', text[match.end():position - 1]) + ')')
        index = position


def untranslated(path, names, literal_prefix=''):
    """(line, text) of the French literals of a file outside the translating calls."""
    source = path.read_text(encoding='utf-8')
    lines = source.split('\n')
    stripped = strip_calls(source, names).split('\n')
    found = []
    for number, line in enumerate(stripped, 1):
        original = lines[number - 1]
        if OPT_OUT.search(original) or LOG.search(original) or original.lstrip().startswith(('//', '*', '/*')):
            continue
        code = line.split('//')[0] if '"' not in line.split('//')[0][-1:] else line
        for match in LITERAL.finditer(code):
            if literal_prefix and not code[:match.start()].rstrip().endswith(literal_prefix):
                continue
            if french(match.group(1)):
                found.append((number, match.group(1)))
    return found


class TranslatableTexts(unittest.TestCase):
    def test_qml_texts_are_translatable(self):
        problems = []
        for path in sorted((SOURCES / 'qml').glob('*.qml')):
            for number, text in untranslated(path, ('qsTr', 'qsTranslate', 'QT_TR_NOOP', 'QT_TRANSLATE_NOOP')):
                problems.append(f'{path.relative_to(ROOT)}:{number}: "{text}"')
        self.assertEqual(problems, [], 'texts outside qsTr()')

    def test_engine_messages_are_translatable(self):
        problems = []
        for path in sorted(SOURCES.rglob('*.cpp')):
            relative = path.relative_to(SOURCES).as_posix()
            if relative.startswith(('tools/', 'probes/')):
                continue
            for number, text in untranslated(path, TRANSLATING_CALLS, 'QStringLiteral('):
                problems.append(f'src/{relative}:{number}: "{text}"')
        self.assertEqual(problems, [], 'French messages in QStringLiteral, out of reach of the translation')

    def test_translation_files(self):
        for name, language in (('ipr_en.ts', 'en'), ('ipr_fr.ts', 'fr')):
            tree = ElementTree.parse(I18N / name)
            self.assertEqual(tree.getroot().get('sourcelanguage'), 'fr', name)
            self.assertEqual(tree.getroot().get('language'), language, name)
        french_plurals = ElementTree.parse(I18N / 'ipr_fr.ts').getroot().iter('message')
        for message in french_plurals:
            translation = message.find('translation')
            self.assertNotEqual(translation.get('type'), 'unfinished', message.findtext('source'))
            forms = [form.text for form in translation.iter('numerusform')]
            self.assertTrue(len(forms) == 2 and all(forms), message.findtext('source'))

    def test_english_is_complete(self):
        if not ENGLISH_COMPLETE:
            self.skipTest('the English translation is under way')
        catalog = ElementTree.parse(I18N / 'ipr_en.ts').getroot()
        for context in catalog.findall('context'):
            for message in context.findall('message'):
                source = message.findtext('source')
                with self.subTest(context=context.findtext('name'), source=source):
                    translation = message.find('translation')
                    self.assertIsNotNone(translation)
                    self.assertNotEqual(translation.get('type'), 'unfinished')
                    if message.get('numerus') == 'yes':
                        forms = [form.text for form in translation.findall('numerusform')]
                        self.assertEqual(len(forms), 2)
                    else:
                        forms = [translation.text]
                    expected = Counter(PLACEHOLDER.findall(source))
                    for form in forms:
                        self.assertTrue(form and form.strip(), 'missing English text')
                        self.assertEqual(Counter(PLACEHOLDER.findall(form)), expected)


class Detection(unittest.TestCase):
    """The scanner itself, on small sources."""

    def scan(self, text, names, prefix=''):
        path = ROOT / 'build-i18n-scan.tmp'
        try:
            path.write_text(text, encoding='utf-8')
            return [found for _, found in untranslated(path, names, prefix)]
        finally:
            path.unlink(missing_ok=True)

    def test_qml(self):
        names = ('qsTr',)
        self.assertEqual(self.scan('text: "Réglages"\n', names), ['Réglages'])
        self.assertEqual(self.scan('text: qsTr("Réglages")\n', names), [])
        self.assertEqual(self.scan('text: qsTr("Une loi "\n + "qualifiée")\n', names), [])
        self.assertEqual(self.scan('label: "Français" // i18n: autonym\n', names), [])
        self.assertEqual(self.scan('setValue("layout/showHistogram", true)\n', names), [])
        self.assertEqual(self.scan('text: "↺"\n', names), [])

    def test_cpp(self):
        names = TRANSLATING_CALLS
        prefix = 'QStringLiteral('
        self.assertEqual(self.scan('return QStringLiteral("Image illisible.");\n', names, prefix), ['Image illisible.'])
        self.assertEqual(self.scan('return QCoreApplication::translate("X", "Image illisible.");\n', names, prefix), [])
        self.assertEqual(self.scan('qWarning() << QStringLiteral("Écriture impossible");\n', names, prefix), [])
        self.assertEqual(self.scan('key = QStringLiteral("image://editor/%1");\n', names, prefix), [])


if __name__ == '__main__':
    unittest.main()
