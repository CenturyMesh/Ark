# Studio idle redraw and input

**A.04/B.01 — Parcial.** The interactive Studio loop waits on the Windows
message queue after the camera settles. Input, paint, focus, resize and worker
messages request a frame immediately. A visible idle viewport has a 250 ms
refresh deadline for time-based labels and polled state. Active camera easing,
previews, playback, animated materials, agent activity and progressive path
tracing continue to request frames.

A minimized window keeps draining worker completions and advancing sheet and
simulation playback. An idle hidden window checks for work at least every
250 ms. Running display-independent playback shortens that interval to 40 ms.
Unavailable windows skip viewport and progress-overlay presentation. An
already-playing media asset holds its clock while minimized and resumes from
that time on restore.

## Local comparison

The control was built from 086D (`ae69008877d0e7a3d441417ddbc410b1cd55d304`).
All programs used the Release LLVM-MinGW/OpenGL build on the same Windows 11
26100 machine, an Intel Core i7-10700KF (8 cores, 16 logical processors)
and a GeForce RTX 4070 Ti (driver 32.0.16.1088). The native Studio client was
1280 × 800 physical pixels on a 3840 × 2160 desktop at 150% scaling.

The fixtures contain 16, 128 and 512 independently parameterized synthetic
boxes, each with a translated occurrence. Each launch loaded the same fixture
bytes into fresh Studio state. After 16 s of settling, the probe sampled four
seconds each of visible and minimized idle time. It verified the window state
at both ends of each interval. CPU is process CPU milliseconds per wall
second across threads. GPU is WDDM process 3D-engine running milliseconds per
wall second, summed across matching counters. Process CPU time is quantized.

After restoring, the probe alternated two occurrence rows and opposite middle
button drags. It measured 21 selections and 21 orbits after two unmeasured
warmups per gesture. The clock starts when posting the first mouse message
and stops when at least 5% of the sampled row or navigation cube pixels change.
It includes Win32 queuing, rendering and native PrintWindow readback. The
monitor's physical input and scanout latency are outside this measurement.
The benchmark injected messages only into its own Studio window.

The first matched series ran control, development candidate, development
candidate, control for each size. The executable SHA-256 prefixes were
`d3ac90e54ed8` and `4b61a0b60daa`. The table shows medians across valid
launches for idle counters and nearest-rank p95 over their pooled interaction
samples. Each cell reads **086D → development candidate**.

| Boxes | Visible CPU ms/s | Visible GPU ms/s | Minimized CPU ms/s | Minimized GPU ms/s | Selection p95 ms | Orbit p95 ms |
|---:|---:|---:|---:|---:|---:|---:|
| 16 | 1091.5 → 25.2 | 61.8 → 6.7 | 183.4 → 0.0 | 203.8 → 0.0 | 78.4 → 58.8 | 85.1 → 57.2 |
| 128 | 127.8 → 44.5 | 22.7 → 9.4 | 141.8 → 1.9 | 255.0 → 0.0 | 75.2 → 66.5 | 104.9 → 65.9 |
| 512 | 389.8 → 54.0 | 135.3 → 21.2 | 241.5 → 0.0 | 165.7 → 0.0 | 108.1 → 61.9 | 97.3 → 67.1 |

One 128-box control window changed state during visible sampling. Its entire
run was excluded from the table, leaving one control and two candidate launches
at that size. The earlier two-second warmup calibration recorded 46 failed
gesture attempts including warmups on one 16-box control and 11 on one 128-box
candidate when Windows reported a 0 × 0 client. The matched protocol checks
the physical client size twice before sampling and records rejection explicitly.
All launches, failed samples, measured interval durations, individual gesture
times and executable and fixture hashes are in the [measurement data](verification/studio-idle/measurements.json).

The final binary (`b625ca992712`) additionally restores the surface dialog's
keyboard focus and discards the last minimized interval when resuming the media
clock. A fresh pair at each size measured all 252 gestures. The control ran
first at 16 and 512 boxes and the candidate ran first at 128. Each cell below
reads **086D → final candidate**.

| Boxes | Visible CPU ms/s | Visible GPU ms/s | Minimized CPU ms/s | Minimized GPU ms/s | Selection p95 ms | Orbit p95 ms |
|---:|---:|---:|---:|---:|---:|---:|
| 16 | 1086.2 → 7.8 | 54.1 → 3.7 | 201.4 → 0.0 | 150.8 → 0.0 | 50.7 → 78.8 | 50.8 → 85.3 |
| 128 | 147.4 → 61.9 | 31.2 → 20.4 | 92.8 → 0.0 | 99.2 → 0.0 | 67.5 → 35.2 | 52.7 → 33.9 |
| 512 | 360.3 → 27.2 | 144.3 → 7.4 | 150.9 → 0.0 | 181.3 → 0.0 | 68.0 → 34.9 | 50.6 → 66.2 |

Idle CPU and 3D-engine time fell in all three final comparisons. The small
assembly had a higher selection and orbit p95 in the final pair, and the large
assembly had a higher orbit p95. The development series gave different
results. These measurements leave the effect on interaction p95 unresolved.

The two sizes with a higher p95 were attempted again in reverse order.
The Windows lock screen was active and neither 16-box run returned a pixel
change in 23 attempts per gesture, including the two warmups. The 512-box
runs were stopped after 37 and 7 unsuccessful gesture attempts. All four
reverse runs were excluded from the visible comparison, so the final
three-size series has one valid pair per size. In the two 16-box processes
the wireframe key still reached and returned from the native window handler
after 350–599 ms quiet intervals. The separate 21-sample synchronous key p95
was 1.25 ms for 086D and 1.40 ms for the final candidate. This measures
message dispatch on that desktop and gives no presentation timing.

The probe now rejects a locked or inaccessible input desktop, a window of the
wrong size and blank occurrence or navigation-cube crops. The desktop check
was exercised under the Windows lock screen and rejected before launching
Studio. Each new launch also isolates the runtime update marker and memory
directory from the caller. A separate child process verified all three
environment values, including the test state location, with explicit overrides
already present in the parent.

## Native controls and captures

The idle-loop test exercises a posted key with a five-second idle deadline,
synchronous keyboard input, body selection, a mouse orbit, minimization,
hidden playback, media pause, the busy overlay and restore. The window
keeps its selection and document revision. The following 740 × 550 native
crops show the same selected occurrence, model highlight and navigation cube
after the same orbit. The 086D and final candidate PNGs have identical SHA-256
`8eb8865b85c29b9b6a756eb93034874cc4b6f5e94e6e23a248165340d749e8fb`.
[086D capture](verification/studio-idle/selection-orbit-086d.png) ·
[Final candidate capture](verification/studio-idle/selection-orbit-idle.png).

The surface-editor test exposed a focus failure on the existing control at
1280 × 800. After accepting exact pole fields opened with Tab, Escape reached
body selection and the editor stayed open. Three of three control runs and
two of three development candidate runs reproduced the fault at that size.
A 1440 × 900 control passed. A modal opened by the viewport now restores
keyboard focus to its caller after either Accept or Cancel. A native text
field that owns focus keeps its previous Tab behavior. The final check also
verifies that cancelling the fields creates no new preview and Escape leaves
the authored document and revision intact. All four fresh final repetitions
passed 104 checks each, three at 1280 × 800 and one at 1440 × 900.

The final Release build passed 13 live-enabled CTests in 164.44 s. They covered
idle redraw, navigation, surface editing, background exact reads and authoring,
feature-editor picking, stamps, media, selection, interaction, baked motions,
exploded views and the Studio live bridge. Native captures were inspected for
the selection, orbit, navigation hover, surface fields, media and background
authoring controls.

## Reproduction

Generate synthetic fixtures with the native `studio-interaction-performance-ui`
CTest or the command below. Its timestamped output directory contains the
three `fixture-*.ark` files. Use the same files for each executable. The
PowerShell probe accepts a fresh output filename on each invocation, with
`-Capture` to save a PNG next to the report and `-MeasureKeyDispatch` to
record the separate synchronous key metric.

```powershell
& $studio --self-test-interaction-performance-ui --shot "$scratch/fixture.png" --size 1280 800
& ./benchmarks/studio_idle.ps1 -Studio $studio -Fixture $fixture -Output "$scratch/run.json" -Capture
ctest --test-dir out/build -R '^studio-.*(idle-redraw|navigation-036a|async-[a-z]+-ui$|baked-motions-ui$|stamps-ui$|surface-edit-ui$|exploded-views-ui$|interaction-ui$|live$|picking-ui$|media)' --output-on-failure -j 1
```
