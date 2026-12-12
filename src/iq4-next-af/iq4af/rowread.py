"""Compact read-only sensor ROI loading through positional row reads.

The file is packed, headerless mono8/mono16le/cfa16le.  No demosaic, color
interpretation, rescaling or phase selection is performed here.  The returned
array uses the same full-sensor ROI coordinates and uint16 type as read_roi.
"""

import os
import stat

import numpy as np

from .sharpness import validate


def _identity(info):
    return (info.st_dev, info.st_ino, info.st_size, info.st_mtime_ns, info.st_ctime_ns)


def read_roi_pread(path, profile, *, stats=None):
    """Return a compact, writable uint16 ROI, reading only requested row bytes.

    Open and close happen in this call.  Partial pread results are completed
    using the next byte offset, interruptions are retried, and unexpected EOF
    or an observed size/metadata change fails closed.  ``stats``, if supplied,
    is updated only on success.  Its byte count is data returned by pread,
    not a measurement of storage-device I/O or operating-system readahead.
    """
    validate(profile)
    if stats is not None and not isinstance(stats, dict):
        raise TypeError("stats must be a dict or None")
    if not hasattr(os, "pread"):
        raise OSError("this host has no os.pread support")
    sensor_width, sensor_height = profile["size"]
    x, y, width, height = profile["roi"]
    itemsize = 1 if profile["format"] == "mono8" else 2
    expected_bytes = sensor_width * sensor_height * itemsize
    row_bytes = width * itemsize
    compact = bytearray(row_bytes * height)
    view = memoryview(compact)
    calls = short_reads = interruptions = returned_bytes = 0
    flags = os.O_RDONLY | getattr(os, "O_CLOEXEC", 0) | getattr(os, "O_NONBLOCK", 0)
    fd = os.open(os.fspath(path), flags)
    try:
        before = os.fstat(fd)
        if not stat.S_ISREG(before.st_mode) or before.st_size != expected_bytes:
            raise ValueError("wrong byte count or non-regular input (packed rows only, no header or padding)")
        for row in range(height):
            file_offset = ((y + row) * sensor_width + x) * itemsize
            copied = 0
            while copied < row_bytes:
                try:
                    calls += 1
                    block = os.pread(fd, row_bytes - copied, file_offset + copied)
                except InterruptedError:
                    interruptions += 1
                    continue
                length = len(block)
                if length == 0:
                    raise ValueError("unexpected EOF during ROI row read")
                if length > row_bytes - copied:
                    raise ValueError("pread returned more bytes than requested")
                if length < row_bytes - copied:
                    short_reads += 1
                offset = row * row_bytes + copied
                view[offset:offset + length] = block
                copied += length
                returned_bytes += length
        after = os.fstat(fd)
        if _identity(before) != _identity(after):
            raise ValueError("input file metadata changed during ROI read")
        dtype = np.dtype("u1" if itemsize == 1 else "<u2")
        result = np.frombuffer(compact, dtype=dtype).reshape(height, width).astype(np.uint16, copy=False)
    finally:
        os.close(fd)
    if stats is not None:
        stats.update({"backend": "os.pread_per_row", "row_count": height,
                      "requested_payload_bytes": row_bytes * height,
                      "returned_bytes": returned_bytes, "pread_calls": calls,
                      "short_read_retries": short_reads, "interrupted_calls": interruptions,
                      "expected_file_bytes": expected_bytes, "open_close_in_call": True,
                      "storage_device_bytes_measured": False})
    return result
