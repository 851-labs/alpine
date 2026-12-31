"""Tiny POSIX artifact store. Object names are lowercase SHA-256 digests.

Use a private local filesystem with atomic hard links. Published objects
are read-only by convention. A returned path is verified at lookup time only.
"""

import hashlib
import os
import re
import stat
from contextlib import contextmanager
from pathlib import Path


@contextmanager
def _directory(path, create=False):
    """Pin every directory component without traversing caller-supplied links."""
    flags = os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW
    fd = os.open(path.anchor or ".", flags)
    try:
        for part in path.parts[bool(path.anchor):]:
            if part == "..":
                raise ValueError("parent traversal in artifact path")
            if create:
                try:
                    os.mkdir(part, 0o700, dir_fd=fd)
                except FileExistsError:
                    pass
            child = os.open(part, flags, dir_fd=fd)
            os.close(fd)
            fd = child
        yield fd
    finally:
        os.close(fd)


def _digest_name(digest):
    if not re.fullmatch("[0-9a-f]{64}", digest):
        raise ValueError("expected a lowercase SHA-256 digest")


def _transfer(parent, name, target=None, *, verify=False):
    flags = os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK
    with os.fdopen(os.open(name, flags, dir_fd=parent), "rb") as src:
        info = os.fstat(src.fileno())
        if not stat.S_ISREG(info.st_mode):
            raise ValueError("expected a regular file")
        if verify and info.st_mode & 0o222:
            raise ValueError("writable store object")
        h = hashlib.sha256()
        for chunk in iter(lambda: src.read(65536), b""):
            h.update(chunk)
            if target is not None:
                target.write(chunk)
        digest = h.hexdigest()
        if verify and digest != name:
            raise ValueError("store object digest mismatch")
        return digest


@contextmanager
def _staging(parent):
    # A random, exclusively created sibling keeps publication on one device.
    name = ".stage-" + os.urandom(16).hex()
    flags = os.O_CREAT | os.O_EXCL | os.O_WRONLY | os.O_NOFOLLOW
    fd = os.open(name, flags, 0o600, dir_fd=parent)
    with os.fdopen(fd, "wb") as stream:
        try:
            yield stream, name
        finally:
            # Release only this call's temporary name, never the destination.
            current = os.stat(name, dir_fd=parent, follow_symlinks=False)
            if os.path.samestat(current, os.fstat(fd)):
                os.unlink(name, dir_fd=parent)


def _publish(parent, name, stream, stage, mode):
    stream.flush()
    os.fchmod(stream.fileno(), mode)
    if not os.path.samestat(os.stat(stage, dir_fd=parent, follow_symlinks=False),
                            os.fstat(stream.fileno())):
        raise ValueError("staging file changed")
    os.link(stage, name, src_dir_fd=parent, dst_dir_fd=parent, follow_symlinks=False)


def put(store: Path, source: Path, *, executable=False) -> str:
    """Publish a read-only snapshot. Concurrent publishers share the winner."""
    with _directory(source.parent) as src, _directory(store, create=True) as dst:
        with _staging(dst) as (tmp, stage):
            digest = _transfer(src, source.name, tmp)
            try:
                _publish(dst, digest, tmp, stage, 0o500 if executable else 0o444)
            except FileExistsError:
                _transfer(dst, digest, verify=True)
            return digest


def read_path(store: Path, digest: str) -> Path:
    """Check object type, permissions and contents before returning its path."""
    _digest_name(digest)
    with _directory(store) as parent:
        _transfer(parent, digest, verify=True)
    return store / digest


def edit(store: Path, digest: str, dest: Path) -> Path:
    """Create a private writable copy in an existing directory, exclusively."""
    _digest_name(digest)
    with _directory(store) as src, _directory(dest.parent) as dst:
        with _staging(dst) as (tmp, stage):
            _transfer(src, digest, tmp, verify=True)
            _publish(dst, dest.name, tmp, stage, 0o600)
    return dest
