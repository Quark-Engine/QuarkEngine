# Third-Party Notices

Quark Map Editor is licensed under the MIT License (see [LICENSE](LICENSE)). It includes, links against or redistributes the third-party components listed below. Each component remains under its own license; the full license texts are in the [licenses](licenses) folder and are copied next to the editor executable.

## Libraries

| Component | License | License text |
| --- | --- | --- |
| QuarkCore | MIT | [quark-libs/QuarkCore/LICENSE](quark-libs/QuarkCore/LICENSE) |
| Dear ImGui 1.92.7 | MIT | [DearImGui-LICENSE.txt](licenses/DearImGui-LICENSE.txt) |
| ImGuizmo | MIT | [ImGuizmo-LICENSE.txt](licenses/ImGuizmo-LICENSE.txt) |
| nlohmann/json | MIT | [nlohmann-json-LICENSE.txt](licenses/nlohmann-json-LICENSE.txt) |
| SDL 3.4.8 | zlib | [SDL3-LICENSE.txt](licenses/SDL3-LICENSE.txt) |
| FreeType 2.14.3 | FreeType License (FTL) | [FreeType-FTL.txt](licenses/FreeType-FTL.txt) |
| OpenAL Soft 1.25.2 (dynamic library, unmodified) | LGPL-2.0-or-later | [OpenAL-Soft-COPYING.txt](licenses/OpenAL-Soft-COPYING.txt) |
| Vulkan Loader and headers | Apache-2.0 | [Vulkan-Loader-LICENSE.txt](licenses/Vulkan-Loader-LICENSE.txt) |
| SPIRV-Tools | Apache-2.0 | [SPIRV-Tools-LICENSE.txt](licenses/SPIRV-Tools-LICENSE.txt) |
| glad | MIT; generated code Apache-2.0 | [glad-LICENSE.txt](licenses/glad-LICENSE.txt) |
| stb_image, stb_image_write | MIT or Public Domain | [stb-LICENSE.txt](licenses/stb-LICENSE.txt) |
| Open Asset Import Library (assimp) | BSD-3-Clause | [assimp-LICENSE.txt](licenses/assimp-LICENSE.txt) |
| zlib (bundled with assimp) | zlib | [zlib-LICENSE.txt](licenses/zlib-LICENSE.txt) |
| curl / libcurl 8.22 | curl License | [curl-COPYING.txt](licenses/curl-COPYING.txt) |
| OpenSSL 3.5.6 | Apache-2.0 | [OpenSSL-LICENSE.txt](licenses/OpenSSL-LICENSE.txt) |
| Pixelify Sans 1.000 (font embedded in QuarkCore `src/Renderer/DefaultFont.h`) | SIL Open Font License 1.1 | [PixelifySans-OFL.txt](licenses/PixelifySans-OFL.txt) |
| DejaVu Sans Condensed 2.37 (font embedded in QuarkCore `src/Renderer/DebugFont.h`) | Bitstream Vera Fonts License; DejaVu changes public domain | [DejaVu-LICENSE.txt](licenses/DejaVu-LICENSE.txt) |
| GCC runtime (libstdc++, libgcc; MinGW builds only) | GPL-3.0 with GCC Runtime Library Exception 3.1 | [GPL-3.0.txt](licenses/GPL-3.0.txt), [GCC-Runtime-Library-Exception-3.1.txt](licenses/GCC-Runtime-Library-Exception-3.1.txt) |
| winpthreads (MinGW builds only) | MIT and BSD-3-Clause | [winpthreads-COPYING.txt](licenses/winpthreads-COPYING.txt) |

## Fonts

| Font | File | License | License text | Copyright |
| --- | --- | --- | --- | --- |
| Open Sans 1.10 | `assets/font/OpenSans-Regular.ttf` | Apache-2.0 | [Apache-2.0.txt](licenses/Apache-2.0.txt) | Digitized data copyright (c) 2010-2011, Google Corporation. |
| Rubik 2.300 | `assets/font/Rubik-Regular.ttf` | SIL Open Font License 1.1 | [Rubik-OFL.txt](licenses/Rubik-OFL.txt) | Copyright 2015 The Rubik Project Authors (https://github.com/googlefonts/rubik) |
| IPAPGothic 003.03 | `assets/font/ipagp.ttf` (unmodified) | IPA Font License 1.0 | [IPA-Font-License-1.0.txt](licenses/IPA-Font-License-1.0.txt) | Copyright (c) Information-technology Promotion Agency, Japan (IPA), 2003-2011. |
| Noto Sans SC, TC, KR (static Regular instances of the variable fonts) | `assets/font/NotoSansSC-Regular.ttf`, `assets/font/NotoSansTC-Regular.ttf`, `assets/font/NotoSansKR-Regular.ttf` | SIL Open Font License 1.1 | [NotoSansCJK-OFL.txt](licenses/NotoSansCJK-OFL.txt) | Copyright 2014-2021 Adobe (http://www.adobe.com/), with Reserved Font Name 'Source' |
| Font Awesome 6 Free (Solid) | `quark-libs/imgui/include/extras/FA6FreeSolidFontData.h` | SIL Open Font License 1.1 (font), MIT (code) | [FontAwesome-LICENSE.txt](licenses/FontAwesome-LICENSE.txt) | Copyright (c) Fonticons, Inc. |

## Required acknowledgements

- Portions of this software are copyright (c) The FreeType Project (https://freetype.org). All rights reserved.
- This product includes software developed by the OpenSSL Project for use in the OpenSSL Toolkit (https://www.openssl.org).
- Direct3D, DirectX and Windows are trademarks of Microsoft Corporation. Vulkan is a registered trademark of The Khronos Group Inc. OpenGL is a registered trademark of Hewlett Packard Enterprise, used under license by Khronos.

## LGPL components

OpenAL Soft is used only as a separate, dynamically loaded library (`OpenAL32.dll`). It is not modified and can be replaced by the user with a compatible build. Its source code is available from https://github.com/kcat/openal-soft; on request we will also provide the exact source code of the version we distribute.
