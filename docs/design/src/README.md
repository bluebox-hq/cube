# Design sources

The screens in `../screens-v2.png` were generated from `gen.py` (+ `logo.py` for the mark); `screens/` holds the generated boards as they live in the Claude Design project. To regenerate: `python3 gen.py screens/`. The boards are plain HTML with inline CSS; the `x-dc` wrapper and `data-props` are Claude Design's component format and can be ignored elsewhere.
