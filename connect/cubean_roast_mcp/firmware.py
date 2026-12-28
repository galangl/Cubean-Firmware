"""Shared recognition of the VIEWE Full releases used by this companion."""
import re

_FULL = re.compile(r'([0-9]+)\.([0-9]+)\.([0-9]+)(?:-([a-z0-9-]+))?-viewe-full')


# Only known board builds. Feature checks remain separate.
_TAGS = {
    (0, 11, 22): {'stune9-hd'},
    (0, 11, 21): {'stune9-obs'},
    (0, 11, 2): {'fc1', 'fc2', 'fc3', 'fc4'},
    (0, 11, 9): {'fc6', 'fc6-web1'},
    (0, 11, 10): {'stune1', 'stune2', 'stune3', 'stune4'},
    (0, 11, 11): {'fc7'},
    (0, 11, 12): {'fc8'},
    (0, 11, 13): {'stune4-fc9'},
    (0, 11, 14): {'pre1'},
    (0, 11, 15): {'fc10'},
    (0, 11, 16): {'stune5'},
    (0, 11, 18): {'stune7'},
    (0, 11, 20): {'stune9'},
    (0, 11, 19): {'stune8'},
    (0, 11, 17): {'stune6'},
}


def full_version(value):
    """Return numeric release parts, retaining the board/layout requirement.

    FC1–FC4 were shipped as 0.11.2-fcN-viewe-full. Accept those known
    builds as well as ordinary releases; arbitrary prerelease labels are
    not evidence of compatibility. Callers still check feature schemas.
    """
    if not isinstance(value, str) or len(value) > 64:
        return None
    match = _FULL.fullmatch(value)
    if not match:
        return None
    release = tuple(map(int, match.group(1, 2, 3)))
    if match[4] and match[4] not in _TAGS.get(release, ()):
        return None
    return release


def supports_full(value, minimum=(0, 8, 0)):
    release = full_version(value)
    return release is not None and release >= minimum


def reported_version(value):
    """Bound and escape device-supplied text for connection diagnostics."""
    if not isinstance(value, str) or not value:
        return 'a missing or invalid firmware version'
    return repr(value[:64]) + ('…' if len(value) > 64 else '')
