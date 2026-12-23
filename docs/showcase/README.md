# Showcase recordings

The recordings in this folder show the Studio viewport. They are display images
and carry no geometric or manufacturing evidence.

| File | Source |
| --- | --- |
| `hand-palm.gif`, `hand-palm.mp4` | One baked motion of a robotic hand, recorded from two cameras. The drawing is not published. |
| `robot-motion.gif`, `robot-motion.mp4` | [Six-axis example](../../examples/six-axis-robot.ark), two motions. |
| `robot-hand.png`, `soundbar.png` | Studio captures in 086D. |
| `089e-as-scanned.png` | [Measured scan reference](../SCAN_REFERENCE_089E.md) in 089E. |

## Record a baked motion

Studio writes the frames of a baked motion as PNG files without its window
controls. It reads the drawing and never saves it.

```powershell
.\out\native-release\Release\ark-studio.exe --load <drawing.ark> --profile-joint-motion <profile.json> --shot <capture.png> --size 2560 1440
```

```json
{
  "axes": [],
  "playback": ["Motion name"],
  "record": true,
  "edges": true,
  "record_fps": 30,
  "record_seconds": 60,
  "views": [
    {"yaw": 2.66, "pitch": 0.26, "roll": -2.10},
    {"yaw": -0.48, "pitch": 0.26, "roll": -2.10}
  ]
}
```

- `edges` draws the part edges, as **Shaded + edges** does in Studio.
- `record_fps` is 1 to 60 and defaults to 60. `record_seconds` defaults to 5 and
  stops at the end of the motion, so a motion that ends where it starts loops.
- Each entry of `views` plays the same motion from its own camera. Angles are in
  radians. `target` (`[x,y,z]` in mm) and `distance` replace the automatic
  framing. `snapshot{view:"viewport"}` reports all of them for the camera of an
  open Studio window, as `yaw_rad`, `pitch_rad`, `roll_rad`, `target_mm` and
  `distance_mm`.
- Frames go to `<capture.png>.frames/<motion>/view-<n>/`, or to
  `<capture.png>.frames/<motion>/` without `views`.
