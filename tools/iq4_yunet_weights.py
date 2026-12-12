"""Convert the pinned, user-supplied YuNet model into local build data."""
import hashlib
from pathlib import Path
import sys
import io

MODEL = "8f2383e4dd3cfbb4553ea8718107fc0423210dc964f9f4280604804ed2552fa4"
WEIGHTS = "62ffbbae78e53b23e22de3b814a0d526e59f7c4925c8ba4237bee01bb8465d94"


def unpack(net):
    text = io.StringIO()
    count = params = 0
    for name in net.getLayerNames():
        if "!Conv_" not in name:
            continue
        index = int(name.rsplit("_", 1)[1])
        weight, bias = net.getLayer(net.getLayerId(name)).blobs
        if index == 0 or weight.shape[2] == 3:
            weight = weight.transpose(2, 3, 1, 0)
        elif index < 54:
            weight = weight.transpose(1, 0, 2, 3)
        for prefix, values in (("w", weight), ("b", bias)):
            text.write(f"_Alignas(16) static const float {prefix}{index}[] = {{\n")
            raw = values.flatten()
            params += raw.size
            for start in range(0, raw.size, 8):
                text.write(",".join(float(value).hex()+"f" for value in raw[start:start+8])+",\n")
            text.write("};\n")
        count += 1
    data = text.getvalue().encode("ascii")
    if (count, params) != (53, 53104) or hashlib.sha256(data).hexdigest() != WEIGHTS:
        raise ValueError("YuNet layout mismatch. Use OpenCV 4.12.0 and NumPy 2.2.6.")
    return data


def main():
    if len(sys.argv) != 3:
        raise SystemExit("usage: iq4_yunet_weights.py INPUT.onnx BUILD/weights.inc")
    source, out = map(Path, sys.argv[1:])
    model = source.read_bytes()
    if hashlib.sha256(model).hexdigest() != MODEL:
        raise SystemExit("Unexpected YuNet model SHA-256")
    if source.resolve() == out.resolve() or out.name != "weights.inc":
        raise SystemExit("Expected a separate weights.inc output")
    import cv2
    import numpy as np
    net = cv2.dnn.readNetFromONNX(np.frombuffer(model, dtype=np.uint8))
    data = unpack(net)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(data)
    print("YuNet verified: 53 convolutions, 53104 parameters")


if __name__ == "__main__":
    main()
