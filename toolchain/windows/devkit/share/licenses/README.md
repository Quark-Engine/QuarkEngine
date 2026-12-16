# Windows devkit licenses

The files in `toolchain/windows/devkit` (and the `devkit.zip` archive built from them by `scripts/package-runtime-devkit.ps1`) are unmodified binaries taken from the w64devkit 2.11.0 release (https://github.com/skeeto/w64devkit/releases/tag/v2.11.0). They are redistributed under their own licenses, not under the Quark Engine MIT License.

| Component | Version | Files | License | License text |
| --- | --- | --- | --- | --- |
| GCC | 16.2.0 | `bin/gcc.exe`, `bin/g++.exe`, `bin/cpp.exe`, `libexec/gcc/**`, `lib/gcc/**` | GPL-3.0-or-later; runtime libraries under the GCC Runtime Library Exception 3.1 | `GPL-3.0.txt`, `GCC-Runtime-Library-Exception-3.1.txt` |
| GNU Binutils | 2.47 | `bin/as.exe`, `bin/ld.exe`, `bin/dlltool.exe`, `bin/windres.exe` | GPL-3.0-or-later | `GPL-3.0.txt` |
| GNU Binutils (`devkit.zip` only, copied from `quark-libs/QuarkCore/external/mingw64/bin`) | 2.47 | `bin/ar.exe`, `bin/ranlib.exe` | GPL-3.0-or-later | `GPL-3.0.txt` |
| GMP, MPFR, MPC (linked into GCC) | as shipped with w64devkit 2.11.0 | inside `libexec/gcc/**` | LGPL-3.0-or-later | `LGPL-3.0.txt`, `GPL-3.0.txt` |
| MinGW-w64 headers and CRT | 14.0.0 | `include/**`, `lib/*.a`, `lib/*.o` | ZPL-2.1, public domain and others (see file) | `mingw-w64-COPYING.txt`, `mingw-w64-runtime-COPYING.txt` |
| CMake | 4.4.4 | `bin/cmake.exe`, `share/cmake-4.4/**` | BSD-3-Clause | `CMake-Copyright.txt` |
| Ninja | 1.13.2 | `bin/ninja.exe` | Apache-2.0 | `Ninja-COPYING.txt` |
| w64devkit build scripts | 2.11.0 | - | Unlicense (public domain) | `w64devkit-UNLICENSE.txt` |

## Corresponding source code

The complete corresponding source code for every binary above is published by w64devkit as `source.tar` attached to the release:

- https://github.com/skeeto/w64devkit/releases/tag/v2.11.0 (asset `source.tar`)

The upstream sources of the same versions are also available from:

- GCC 16.2.0: https://ftp.gnu.org/gnu/gcc/gcc-16.2.0/
- GNU Binutils 2.47: https://ftp.gnu.org/gnu/binutils/
- GMP: https://ftp.gnu.org/gnu/gmp/, MPFR: https://ftp.gnu.org/gnu/mpfr/, MPC: https://ftp.gnu.org/gnu/mpc/
- MinGW-w64 14.0.0: https://sourceforge.net/projects/mingw-w64/files/mingw-w64/mingw-w64-release/
- CMake 4.4.4: https://github.com/Kitware/CMake/releases/tag/v4.4.4
- Ninja 1.13.2: https://github.com/ninja-build/ninja/releases/tag/v1.13.2

For at least three years after we last distribute these binaries, we will also provide the exact corresponding source code on request, through the issue tracker at https://github.com/Quark-Engine/QuarkEngine/issues.
