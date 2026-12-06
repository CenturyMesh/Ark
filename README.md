# ARK — Agent-Ready Kernel

ARK is open-source parametric CAD. Build a part in Windows Studio, place it in an assembly and drag a joint to see how it moves. An assistant can edit the same drawing through the same revision-checked commands. The native C++ kernel uses Open CASCADE for exact geometry.

[![Six-axis robot moving in the ARK Studio viewport](docs/showcase/robot-motion.gif)](docs/showcase/robot-motion.mp4)

**See the robot move in Studio.** The five-second recording follows the articulated arm through two motions. Open the original to watch at 60 fps, or try moving a joint yourself in the public example. [Original recording](docs/showcase/robot-motion.mp4) · [Six-axis example](examples/six-axis-robot.ark) · [Motion measurements](docs/iterations/088A.md)

## Download ARK

**Stable release 089E · 0.9.90**

| Platform | Download | Start here |
| --- | --- | --- |
| Windows 10/11 x64 | [Studio installer](https://github.com/CenturyMesh/Ark/releases/download/v0.9.90/ARK-089E-windows-x64-setup.exe) | Run Setup and open ARK Studio. The viewport requires OpenGL 3.3. |
| Windows x64 portable | [Portable ZIP](https://github.com/CenturyMesh/Ark/releases/download/v0.9.90/ark-windows-x64-0.9.90.zip) | Extract the whole archive into a writable folder and run `ARK.cmd`. |
| Linux x64 | [Headless archive](https://github.com/CenturyMesh/Ark/releases/download/v0.9.90/ark-linux-x64-headless-0.9.90.tar.gz) | Extract the archive. Use `bin/ark-cli` for CAD commands or `bin/ark-mcp` for a local MCP client. The package includes the native geometry worker and was tested on Ubuntu 24.04. |

Windows Studio can check for updates from **Tools → ARK updates**. Save your drawing and restart Studio to activate a downloaded version. [Release notes and checksums](https://github.com/CenturyMesh/Ark/releases/tag/v0.9.90) · [Windows update and rollback guide](docs/UPDATES.md)

## Inside the assemblies

[![Robotic hand and forearm in ARK Studio, with transparent covers revealing the internal mechanisms](docs/showcase/robot-hand.png)](docs/showcase/robot-hand.png)

**Robotic hand.** Transparent covers expose the forearm pulleys and the mechanisms that connect the palm to the jointed fingers.

[![Detailed soundbar assembly in ARK Studio, with the speakers, circuit board and wiring visible through the top cover](docs/showcase/soundbar.png)](docs/showcase/soundbar.png)

**Soundbar.** The transparent top cover shows the speakers, circuit board, cable routing and mounting points inside the curved enclosure. Both assemblies were captured in the 086D Studio viewport.

## New in 089E

Open a measured scan in Studio and choose **Open as scanned** to see its measured shape and vertex colours. Choose **Polish model with ARK** to prepare a reconstruction brief for the Assistant. The original scan stays available as a reference while you author geometry alongside it. [Scan inputs and comparison tools](docs/SCAN_REFERENCE_089E.md) · [089E tests and limits](docs/iterations/089E.md)

| Measured reference in Studio | From folded assembly to flat panels |
| --- | --- |
| [![Red and blue measured vertex colours on the synthetic dome in ARK 089E](docs/showcase/089e-as-scanned.png)](docs/showcase/089e-as-scanned.png) | [![KITE 17 folded-sheet coupe assembled in Studio](docs/kite-17-formed.png)](docs/kite-17-formed.png) |
| The synthetic dome shows how the viewport preserves the colours supplied with a scan. | The KITE 17 example has nine sheet definitions. Switch between the assembled car and its developed panels. [Flat layout](docs/kite-17-flat.png) · [Open the showcase](docs/KITE_SHOWCASE.md) |

## Get started

- **Move an assembly.** Download the [public robot drawing](https://raw.githubusercontent.com/CenturyMesh/Ark/main/examples/six-axis-robot.ark), open it in Studio and press `F` to frame it. Select a moving link and use **Move component** to choose a joint. [Assembly controls](docs/ASSEMBLY_MANIPULATION.md)
- **Make your first part.** Sketch a 60 × 40 mm rectangle, extrude it 3 mm, then change its width. Save and reopen the `.ark` drawing to see the dimension and feature history persist. [First-part walkthrough](docs/FIRST_TRY.md)
- **Create a drawing sheet.** Place a projected view of an exact solid, add a dimension and refresh the sheet after editing the part. [Technical drawings](docs/DRAWINGS.md)
- **Work with an agent.** Connect an Assistant in Studio or point an MCP client at `ark-mcp`. A standalone server owns its document. To work on the drawing on screen, copy the running Studio's live connection configuration. **Focused** is the default team mode and **Parallel** is optional. [Connection guide](docs/CONNECTING.md) · [Live Studio setup](docs/CODEX_CONNECT.md)

## What you can model

| Workflow | Examples and guides |
| --- | --- |
| Sketches and solids | Drive dimensions with parameters, extrude a profile up to a face, and edit lofts, sweeps and supported Booleans in feature history. [Studio handbook](docs/HANDBOOK.md) |
| Mechanisms | Share part definitions across occurrences, connect supported mates and preview joint motion. [Six-axis robot](examples/six-axis-robot.ark) · [Suspension](examples/kite-17-suspension.ark) |
| Sheet metal and frames | Define bends, view formed and flat geometry, place tube members and inspect a cutlist. [Sheet flange tree](examples/sheet-flange-tree.ark) · [KITE 17](examples/kite-17-showcase.ark) |
| Exchange and documentation | Exchange exact parts through STEP and IGES, export meshes, derive drawings and inspect a bill of materials. [Documentation index](docs/README.md) |

Exact solids and authored inputs determine CAD geometry. Mesh scans carry measured reference data. Each tool documents the inputs and results it supports. [Validation records](docs/VALIDATION.md) · [Roadmap](docs/ROADMAP.md)

## Build from source

### Windows Studio and exact CAD

From the repository root, build and test with Visual Studio C++ Build Tools, a Windows SDK and CMake. The build script prepares the pinned Open CASCADE SDK.

```powershell
.\scripts\build.ps1 -Test
.\start-studio.ps1 -Document .\examples\six-axis-robot.ark
```

### Linux native headless runtime

```sh
bash scripts/build.sh --test --jobs 4
```

The build guide lists system dependencies, the portable-core configuration and how to run native tests. [Build instructions](docs/NATIVE_BUILD.md) · [Distribution](DISTRIBUTION.md) · [CI results](https://github.com/CenturyMesh/Ark/actions/workflows/build.yml)

## Contribute and support ARK

ARK is created by MeshSphere, led by Bruno Santos. Contributions, reproducible bug reports and feedback on a first CAD session help guide development. [Contributing](CONTRIBUTING.md) · [Report a first experience](https://github.com/CenturyMesh/Ark/issues/new?template=first_experience.yml) · [Security policy](SECURITY.md) · [GitHub Sponsors](https://github.com/sponsors/CenturyMesh)

ARK's code and documentation use Apache-2.0. Bundled dependencies carry their own terms. [License](LICENSE) · [Notice](NOTICE) · [Third-party notices](docs/THIRD_PARTY_NOTICES.md)
