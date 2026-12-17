<p align="center">
  <img src="docs/assets/hero.svg" width="100%" alt="IQ4 Next · Independent imaging research for the Phase One IQ4 150MP">
</p>

<p align="center">
  <a href="README.md">中文</a> · <strong>English</strong>　|　
  <a href="#quick-start">Quick start</a> · <a href="docs/VALIDATION.md">Experiments</a> · <a href="CHANGELOG.md">Changelog</a> · <a href="licenses/README.md">Licenses</a>
</p>

# IQ4 Next

**When the focus beep sounds, is the eye sharp?** IQ4 Next lets you compare the XF focus signal, lens position and image detail frame by frame. You can run your first focus experiment on a laptop.

The project studies the **Phase One IQ4 150MP, XF and LS lenses**, with 6.04 as its baseline and X‑Shutter as a second target. This repository contains offline tools, synthetic data and experiment notes. It does not include installable firmware.

## Quick start

With Git and Python 3.10+ installed, run these commands in a macOS or Linux terminal. The demo needs no camera, photographs or model weights.

```sh
git clone https://github.com/ZHANGTIANYAO1/phaseone-iq4-next.git
cd phaseone-iq4-next
python3 -m venv .venv
. .venv/bin/activate
python -m pip install -r requirements.txt
python -B src/iq4-next-af/af.py demo --output build/demo01
python tools/plot_focus.py build/demo01/analysis/scores.csv build/demo01/focus.svg
```

Open `build/demo01/focus.svg`. Each point represents a frame. A higher score means more detail in the measured area. Use a fresh directory such as `build/demo02` for the next run.

![Simulated sweeps peak at lens position 5 from near to far and at position 6 from far to near.](docs/assets/focus.svg)

**Reading the chart**　The solid green line starts at the near end. The dashed orange line starts at the far end. Their peaks at positions **5** and **6** differ by design. Each direction needs its own reference.

The demo also evaluates 10 synthetic AF trials. Four hit, two miss and four remain inconclusive. Inspect `build/demo01/analysis/report.json` for individual decisions. Measuring a real lens requires a separate trial.

## From viewfinder to photograph

<table>
<tr>
<td width="32%" align="center"><img src="docs/assets/toolbar.svg" width="240" alt="RC92 toolbar design in Chinese and English with ARM EYE, PHOTO IS and PICK EYE"></td>
<td>
<strong>XF optical viewfinder and AFr recomposition</strong>
<p>The intended workflow starts with eye selection on the back. The photographer places that eye under the center AF point. The XF handles single AF and the focus beep. Hold the half-press, recompose and take the picture. The final check looks for the same eye in the capture.</p>
<p>The RC92 design at left offers two ways to start. ARM EYE waits for the half-press. PICK EYE selects the eye before XF autofocus. Photo stabilization has a separate switch.</p>
<strong>Hardware observations</strong>　The back displayed the RC85 menu extensions. Two untethered captures left both eye sharpness and AFr preview alignment unresolved.
</td>
</tr>
</table>

## Explore the code

| Question | Start here |
|---|---|
| How do focus confirmation, eye sharpness and shutter delay relate? | [XF sweeps](src/iq4-next-af/iq4af/) · [Timing, hit rate and repeatability](src/iq4-next-af/xf_trials/) · [Optional eye detection](src/iq4-live/README.md) |
| How do gain and noise change with ISO? | [Four-phase photon transfer](src/iq4-next-af/calibration/photon_transfer.py) · [Black level, temperature and gain](src/iq4-next-af/calibration/) · [ETTR](src/iq4-next-af/ettr/) |
| Can we exclude recomposition from motion estimates? | [Exposure and gyro clocks](src/exposure-timing/) · [Optical sync](src/iq4-next-af/optical_sync/) · [Live view stabilization](src/iq4-liveview-eis/) |
| Do bilingual menu settings survive closing and reopening? | [Menu sessions](docs/MENU_SESSION.md) · [Input handling](docs/MENU_INPUT.md) · [Refresh queue](docs/MENU_QUEUE.md) |
| What slows the first free-space query on a large card? | [FAT32 range](src/storage/) · [Trace reader](src/telemetry/) · [USB-C NCM codec](src/ffs-ncm/) |

## Querying a 2 TB volume

![Simulated ARM capacity lookup. Stock 6037.6 ms, RC91 4619.5 ms and RC92 3328.0 ms.](docs/assets/storage.svg)

All three runs returned the same free space. RC92 grouped reads into fewer requests with little change in total sectors read. Each variant ran once in QEMU. Time to first shot and battery use on the camera remain open questions. [Read counts](docs/storage-qemu.csv) · [Method and limits](docs/VALIDATION.md)

## Build and test

Use the virtual environment above with CMake 3.16+ and a C11 compiler on a 64-bit POSIX host.

```sh
python -B tools/test.py
cmake -S . -B build/host -DCMAKE_BUILD_TYPE=Release -DIQ4_NEXT_MENU_TESTS=ON
cmake --build build/host --parallel
(cd build/host && ctest --output-on-failure)
```

The macOS ARM64 run passed **237 Python tests and 33 CTest checks**. For optional AArch64 assembly, add `-DIQ4_USE_ASM=ON` when configuring CMake. [More experiments](src/iq4-next-af/OFFLINE_DATA.md) · [Optional dependencies](third_party/README.md)

## Contributing and licenses

Open an [issue](https://github.com/ZHANGTIANYAO1/phaseone-iq4-next/issues) with your platform, revision, reproduction steps, expected outcome and actual result. Use synthetic fixtures and leave out portraits, device identifiers, original captures and vendor firmware.

IQ4 Next is independent of Phase One. Thanks to [William76S](https://github.com/William76S/phaseone-iq4-firmware-extension) for the extension used as a feature reference. See the [license notes](licenses/README.md) for individual components.
