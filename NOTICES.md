# COP2 distribution notices

COP2 is distributed under the GNU Affero General Public License version 3.
The license is in `LICENSE`. When distributing a build, make its matching
Corresponding Source, dependency revisions, modifications and build scripts
available to recipients. The development repository is
[LU-Rebuilt/cop2](https://github.com/LU-Rebuilt/cop2). A private link alone
does not provide source access to recipients outside the project.

## Included code

The paths below are relative to this file in a packaged installation.

- [lu-assets](https://github.com/LU-Rebuilt/lu-assets/tree/d679049653cf2acceb232dc822f63aaf36fbbbb2)
  provides the format readers and writers. The LDraw translator and LXF archive reader
  are built from the local lu-assets format extensions in COP2's `shared/upstream`.
  No external mapping file is distributed. See `lu_assets/LICENSE` and
  `lu_assets/THIRD_PARTY_NOTICES` for upstream notices covering the wider library.
- COP2's palette tables were adapted on 2026-12-19 from the DarkflameServer
  contributors' [UgcPalette.cpp](https://github.com/DarkflameUniverse/DarkflameServer/blob/4d2c9071b6d6cd004f50a2895bf89cec4a293ba0/dUgcServer/Bricks/UgcPalette.cpp)
  under AGPL-3.0. Their LU Toolbox-derived data uses COP2 color conversions
  and standard arrays here. See `LICENSE`.
- JSON for Modern C++ by Niels Lohmann and contributors uses the MIT license
  in `json/LICENSE.MIT`. toml++ by Mark Gillard and contributors uses the MIT
  license in `tomlplusplus/LICENSE`.
- zlib by Jean-loup Gailly and Mark Adler is used for compression. Its notice
  is in `lu_assets/THIRD_PARTY_NOTICES` and fetched builds include `zlib/LICENSE`.
- Builds using meshoptimizer 0.25 by Arseny Kapoulkine and contributors
  include its MIT license in `meshoptimizer/LICENSE.md`.
- CPU tracing builds include Intel Embree under Apache-2.0.
  See `embree/LICENSE.txt` and `embree/third-party-programs.txt`.
- Collision builds use pugixml by Arseny Kapoulkine and contributors under
  the MIT license in `pugixml/LICENSE.md`.
- Windows MSVC builds may include Microsoft Visual C++ runtime components
  under Microsoft's Visual Studio redistribution terms.

The camera and light settings for UGC rendering are based on Squareville's
[LU Toolbox UGC Render](https://github.com/Squareville/LU-Toolbox-UGC-Render/tree/dfadd2b5e0eb2d653fbef13316348cf28e4782bf/LU-Toolbox-UGC-Render)
scene. The Blender scene itself is not included.

## Running the package

From the extracted directory, run `bin/cop2 inspect share/cop2/paired.lxfml`
to check the synthetic example. On Windows use `.\bin\cop2.exe`. Run the
executable with `--help` for command options. Model conversion requires your
own client resources. No game client, database or brick library is included.
