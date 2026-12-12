import math


def validate_rotation(rotation):
    if len(rotation) != 3 or any(len(row) != 3 for row in rotation):
        raise ValueError('expected 3x3 camera-from-IMU rotation')
    if any(not math.isfinite(value) for row in rotation for value in row):
        raise ValueError('nonfinite alignment')
    for i, row in enumerate(rotation):
        for j, other in enumerate(rotation):
            dot = sum(a * b for a, b in zip(row, other))
            if abs(dot - (i == j)) > 1e-8:
                raise ValueError('alignment is not orthonormal')
    a, b, c = rotation
    determinant = (a[0] * (b[1] * c[2] - b[2] * c[1]) +
                   a[1] * (b[2] * c[0] - b[0] * c[2]) +
                   a[2] * (b[0] * c[1] - b[1] * c[0]))
    if abs(determinant - 1) > 1e-8:
        raise ValueError('alignment must preserve handedness')
