# Cube.Simulator

The cube in a browser. It renders a device twin exactly as the firmware will and emits the same device-to-cloud events, so every cloud feature is finished here before any firmware is touched.

```
python3 -m http.server          # from the repository root
open http://localhost:8000/src/Cube.Simulator/
```

Pick a twin from `contracts/examples/`, or paste one into the editor. Arrow keys move between screens and contexts, Enter taps the selected row, holding the mouse on a green PR for 1.5 s merges it (the events panel shows what the cloud would receive). The Device buttons simulate lift, put-down, cube on its side and loss of connectivity.

No build step, no dependencies. `smoke.mjs` loads every example in headless Chromium and fails on any console error; CI runs it.
