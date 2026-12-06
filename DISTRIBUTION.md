# Windows distribution

Milestones A.05/F.03/F.05: Parcial. ARK source is Apache-2.0; dependency notices remain required. Published preview packages and their exact verification belong to [Releases](https://github.com/CenturyMesh/Ark/releases). Native/UI, installer, clean-machine and manufacturing acceptance are separate scopes.

Download the complete Windows ZIP, extract it and run ARK.cmd. Install-ARK.cmd, when included, prepares the per-user launcher and desktop shortcut. A setup EXE is optional and should be used only when the release supplies it with installer-test evidence. Windows 10/11 x64 and an OpenGL 3.3 driver are required; packages retain runtime dependencies and notices. Modeling needs no AI account. Each agent connector keeps its own authentication requirements.

The application uses a versioned launcher under `%LOCALAPPDATA%\ARK\app`. User documents and settings stay outside immutable application versions. The launcher checks the stable GitHub release, stages the reviewed Windows archive and activates it on the next launch. It retains the previous runtime for rollback. [Windows update guide](docs/UPDATES.md) · [082D to 089E verification record](https://github.com/CenturyMesh/Ark/issues/63)

Build and verify a current package:

```powershell
./scripts/build.ps1 -Test -Jobs 2
./scripts/package-release.ps1
```

release.json determines source identity; packaged binaries retain their generated runtime metadata. Existing archives/releases are not overwritten. No user drawings or private settings are included. A distributable package and a public setup need a committed source tree: package-release.ps1 and build-installer.ps1 refuse uncommitted or untracked, non-ignored files (and build-installer.ps1 a package whose release evidence records dirty=true), and the release workflow stops before packaging if the build or tests changed the tree. -AllowDirtyTree (also on publish-test-build.ps1, never with -Publish) builds a local test artifact anyway; its evidence then records dirty=true and it must not be distributed.

To create an optional installer, install the .NET 10 SDK and use the archive matching the current source:

```powershell
./scripts/build-installer.ps1 -PackagePath out/releases/ark-windows-x64-VERSION.zip
./scripts/test-distribution.ps1 -PackagePath out/releases/ark-windows-x64-VERSION.zip -InstallerPath out/releases/ARK-CODE-windows-x64-setup.exe
```

Replace VERSION and CODE with the generated identity, not a reused code. The isolated smoke verifies package geometry, STEP, that the public setup has no self-test page renderer, installation receipts and uninstall; it runs the setup with --test-isolated, so the installed ARK's registration and shortcuts are untouched. To sign, pass -SignScript to build-installer.ps1; the signing order (uninstaller stub first, the whole setup after the package is appended) is in docs/WINDOWS_INSTALLER.md. See docs/WINDOWS_INSTALLER.md. tests/distribution_tests.ps1 covers packaging fixtures; fixture success alone does not qualify a real installer.

Actions -> Prepare Windows and Linux release packages -> Run workflow builds and tests both platforms. The installer input additionally builds/tests the Windows setup. Publication is explicit, defaults to false and runs only after both platform jobs succeed. It attaches checksums and pinned OCCT source, and refuses an existing version tag. Hosted native results do not establish interactive Studio acceptance on another computer.

For an explicit personal build from existing executables:

```powershell
./scripts/publish-test-build.ps1 -Publish
```

This path packages existing executables without rebuilding or running tests. Omit -Publish to prepare locally; add -Installer only when the .NET 10 SDK is available. GitHub CLI must already be authenticated. The compiled identity is preserved and an existing personal release is never replaced. Its tag identifies the packaging checkout, not independently attested binary source provenance. Notes label the untested personal scope; this path does not replace verified preview/release qualification or publish an OTA feed.
