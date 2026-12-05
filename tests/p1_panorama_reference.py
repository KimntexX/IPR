"""Rebuild only the historical panorama audit with the same RGB16 output hook."""

import argparse
from pathlib import Path
import re
import shlex
import subprocess


def build(reference_tree, reference_build):
    source = reference_tree / 'tests/panorama_audit.cpp'
    current = Path(__file__).with_name('panorama_audit.cpp')
    scratch = reference_build / 'p1-panorama-output'
    scratch.mkdir(exist_ok=True)
    patched_source = scratch / source.name

    original = source.read_text(encoding='utf-8')
    instrumented = current.read_text(encoding='utf-8')
    last_line = '            std::cerr << error.toStdString()'
    first = original.index('        const QImage shown')
    last = original.index(last_line, first)
    instrumented_start = instrumented.index('        const bool samples')
    instrumented_end = instrumented.index(last_line, instrumented_start)
    patched_source.write_text(
        f'#include "{current.with_name("p1_panorama_samples.h").as_posix()}"\n'
        + original[:first] + instrumented[instrumented_start:instrumented_end] + original[last:],
        encoding='utf-8')

    commands = subprocess.check_output(['ninja', '-t', 'commands', 'iprPanoramaAudit'],
                                       text=True, cwd=reference_build).splitlines()
    compile_command, = (line for line in commands if ' -c ' in line and str(source) in line)
    link_command = commands[-1]
    words = shlex.split(compile_command)
    original_object = words[words.index('-o') + 1]
    new_object = shlex.quote(str(scratch / 'panorama-audit.o'))
    compile_command = compile_command.replace(str(source), shlex.quote(str(patched_source)))
    compile_command = compile_command.replace(original_object, new_object)
    link_command = link_command.replace(original_object, new_object)
    target = reference_build / 'iprPanoramaAuditP1'
    link_command, count = re.subn(r'(?<= -o )iprPanoramaAudit(?= )', shlex.quote(str(target)), link_command)
    if count != 1:
        raise ValueError(f'Could not identify the output in: {link_command}')
    subprocess.run(compile_command, cwd=reference_build, shell=True, check=True)
    subprocess.run(link_command, cwd=reference_build, shell=True, check=True)
    return target


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('reference_tree', type=lambda name: Path(name).resolve())
    parser.add_argument('reference_build', type=lambda name: Path(name).resolve())
    arguments = parser.parse_args()
    print(build(arguments.reference_tree, arguments.reference_build))
