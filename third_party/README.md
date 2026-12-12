# Optional inputs

The core tests work offline. External inputs are opt-in and stay outside the source tree.

| Dependency | Use | Source |
|---|---|---|
| William76S 7.6.7 source snapshot | Compare capture policy, routing and controls | [Pinned upstream commit](https://github.com/William76S/phaseone-iq4-firmware-extension/tree/251673702e9264f6c6a11e218a3211b018487acd) |
| YuNet 2023mar ONNX | Optional ARM64 live-view eye review | [Model digest and instructions](../src/iq4-live/README.md) |
| NumPy | Numeric analysis and simulations | [Python requirements](../requirements.txt) |
| Matplotlib | Optional plotting with plot_sweeps.py | Only needed for charts |

The upstream reference targets a different application baseline. Its version and test results do not establish compatibility with IQ4 6.04. Do not install a package based on the results of these tests.
