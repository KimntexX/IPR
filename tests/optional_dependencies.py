"""Skip a test module whose research bench needs packages absent here.

The detection benches need PyTorch (and psutil for their memory guard); the
CI installs neither PyTorch nor its models. A module calls ``require`` before
importing the bench, so unittest reports it as skipped instead of failing to
import it.
"""
from importlib.util import find_spec
import unittest


def missing(*modules):
    """Names among ``modules`` that cannot be imported."""
    return [name for name in modules if find_spec(name) is None]


def require(*modules):
    """Raise ``unittest.SkipTest`` when one of ``modules`` is missing."""
    absent = missing(*modules)
    if absent:
        raise unittest.SkipTest('missing optional package(s): ' + ', '.join(absent))
