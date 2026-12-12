# IQ4 Next

[Menu notification queue tests](docs/MENU_QUEUE.md#english) cover duplicate refreshes, busy retries and late callbacks after a menu closes.

[Menu session tests](docs/MENU_SESSION.md) cover input changes during callbacks, owner replacement and key handling after network confirmation.

[Menu input regression](docs/MENU_INPUT.md) covers late releases, Back, long presses and refresh retries in a host fixture.

[Refresh after release](docs/MENU_TURN.md) tests one notification per pending change, callback reentry and idle retries.

The current milestone focuses on the first toggle and the Back key. Existing burst experiments are archived and outside this milestone.

**Phase One IQ4 150MP · XF + LS · X‑Shutter**

[中文](README.md) · [Changelog](CHANGELOG.md) · [Validation](docs/VALIDATION.md) · [Licenses](licenses/README.md)

Offline research targeting the 6.04 branch. Evaluate focus brackets, compare RAW phase statistics and test bilingual menu transitions on a computer. **No installable firmware is included. Camera validation is pending.**

## Quick start

Use Python 3.10+ and NumPy in a local environment. Choose a fresh output directory for each demo.

```sh
python3 -m pip install -r requirements.txt
python3 -B src/iq4-next-af/af.py demo --output build/iq4-next-af/demo01
```

The demo creates 18 bracket frames and 10 candidate records, including two timeouts. Compare focus confirmation, lens position and image sharpness in `demo01/analysis/`. Synthetic hit rates say nothing about a physical lens.

## Components

- [XF review](src/iq4-next-af/iq4af/) measures sharpness, directional bias, repeatability, first lock and shutter latency.
- [Eye selection](src/iq4-next-af/eye_pick.c) prefers larger usable pixel counts, then independent confidence when counts tie or are missing. Ambiguous evidence leads to abstention. [Optional RGB review](src/iq4-live/) reuses one detector pass.
- [Bilingual settings](src/iq4-next-af/menu_next/) separate input, saving and refresh for USB-C networking, preview stabilization, shutter sound, photo stabilization and high-ISO noise reduction.
- [Signal analysis](src/iq4-next-af/OFFLINE_DATA.md) covers four-phase metering, temperature and noise simulation, constrained exposure hints, optical timing and XF trials.
- [Image processing](src/iq4-unified/noise/) and [burst tests](src/iq4-next-af/burst/) include FFT processing, preview remapping and 2–4 frame registration.
- [NTB16 tests](src/ffs-ncm/) exercise a memory codec. USB enumeration, tethering and iPad interoperability require hardware tests.

## Host build

Use a 64-bit POSIX host, C11, pthreads and CMake 3.16+. The tested host was Apple Silicon running macOS.

```sh
cmake -S . -B build/host -DCMAKE_BUILD_TYPE=Release -DIQ4_NEXT_MENU_TESTS=ON
cmake --build build/host --parallel
(cd build/host && ctest --output-on-failure)
python3 -B tools/test.py
```

AArch64 builds can use `-DIQ4_USE_ASM=ON`. The [external inputs](third_party/README.md) are opt-in. `IQ4_W76_DIR` selects a local [William76S 7.6.7](https://github.com/William76S/phaseone-iq4-firmware-extension/tree/251673702e9264f6c6a11e218a3211b018487acd) source tree for host policy and control checks. `IQ4_YUNET_MODEL` enables the [optional eye review](src/iq4-live/README.md).

The upstream reference targets 6.03.21. Native 6.04 bindings, feature parity, App33 crash regression, installation and recovery remain open. Vendor images, device dumps, original photographs, private calibration records and model weights are excluded.
