# CCXVis 0.1.0 MVP

For Rocky Linux 9 x86_64 with Qt 5 and ParaView OpenMPI. The desktop viewer and image capture require an OpenGL display. CalculiX is optional for viewing saved results. MP4 export uses FFmpeg with an H.264 encoder.

## Install the RPM

From the directory containing the release files, verify the checksums and install the local package.

```sh
sha256sum -c SHA256SUMS
sudo dnf install ./ccxvis-0.1.0-1.el9.x86_64.rpm
ccxvis --version
ccxvis /usr/share/ccxvis/examples/01-plate/plate.frd
```

The RPM is unsigned. Use a trusted copy. DNF needs access to the repositories supplying `paraview-openmpi`, `qt5-qtbase-gui` and `fontconfig`. The build uses ParaView OpenMPI 5.11.1 on Rocky Linux 9.6. The package uses the system libraries. No development headers are needed to run it.

Choose **CCXVis** in the desktop application menu or run `ccxvis`. To uninstall, run `sudo dnf remove ccxvis`.

## Run the binary archive without root

Use this option when the same runtime libraries are already installed. Extract the archive into a new directory.

```sh
tar -xzf ccxvis-0.1.0-el9-x86_64.tar.gz
cd ccxvis-0.1.0-el9-x86_64
./bin/ccxvis --version
./bin/ccxvis share/ccxvis/examples/01-plate/plate.frd
```

The extracted directory contains the entire application. Keep your own results elsewhere so you can remove the directory to uninstall.

## First check

In the plate example, open **Result → Integration Point Averaging**, select **Stresses · EALL** and choose **SXX**. Expect 20 of 24 elements. Select **Merge ELSETs → CORE** to reach 24 of 24. The other three validation problems and expected values are in `share/ccxvis/examples/README.md` under the installation prefix.

See `ccxvis --help`, `ccxvis --batch --help` and `share/doc/ccxvis/batch.md` for command-line usage. The matching source archive contains the full user guide, build instructions and tests. The license is GPL-2.0-only.
