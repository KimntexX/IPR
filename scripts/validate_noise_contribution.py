"""Check the public noise contribution before accepting or storing it."""

import argparse
import json
from pathlib import Path

from jsonschema import Draft202012Validator


MAX_BYTES = 96 * 1024
SCHEMA = Path(__file__).resolve().parents[1] / 'packaging/noise-contribution-v1.schema.json'


def unique_object(pairs):
    obj = {}
    for key, value in pairs:
        if key in obj:
            raise ValueError(f'Duplicate JSON member: {key}')
        obj[key] = value
    return obj


def reject_nonfinite(token):
    raise ValueError(f'Non-finite JSON number: {token}')


def validate_bytes(data):
    if not 0 < len(data) <= MAX_BYTES:
        raise ValueError(f'Contribution must fit in {MAX_BYTES} UTF-8 bytes')
    try:
        payload = json.loads(data.decode('utf-8'), object_pairs_hook=unique_object,
                             parse_constant=reject_nonfinite)
    except RecursionError as error:
        raise ValueError('Contribution is nested too deeply') from error

    schema = json.loads(SCHEMA.read_text(encoding='utf-8'))
    validator = Draft202012Validator(schema)
    problem = next(validator.iter_errors(payload), None)
    if problem is not None:
        location = '.'.join(map(str, problem.absolute_path)) or 'root'
        raise ValueError(f'Contribution violates {problem.validator} at {location}')

    raw = payload['raw']
    if raw['mode'] == 'c-raw' and raw['format'] != 'CR3':
        raise ValueError('C-RAW requires CR3 in contribution schema v1')
    iso_values = [entry['iso'] for entry in payload['isos']]
    if iso_values != sorted(set(iso_values)):
        raise ValueError('ISO entries must be unique and strictly increasing')
    for entry in payload['isos']:
        white = entry['white_dn']
        if white >= 1 << raw['bits']:
            raise ValueError('White level exceeds the declared sample depth')
        for plane in entry['positions']:
            if not (0 <= plane['signal_min_dn'] < plane['signal_max_dn'] <= white - plane['black_dn']):
                raise ValueError('A CFA plane has a signal range outside its headroom')
    return payload


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('contribution', type=Path)
    args = parser.parse_args()
    try:
        with args.contribution.open('rb') as stream:
            validate_bytes(stream.read(MAX_BYTES + 1))
    except (OSError, ValueError) as error:
        parser.exit(1, f'{error}\n')
    print('Valid noise contribution v1')


if __name__ == '__main__':
    main()
