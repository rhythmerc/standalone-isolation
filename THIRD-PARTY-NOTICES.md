# Third-party notices

- **CathodeLib** (https://github.com/OpenCAGE/CathodeLib), MIT, Copyright (c) 2020 Matt Filer: the reference for the
  game's file layouts (`docs/formats`). `tools/devroom` builds against it, fetched on your machine; it is not in this repository.
- **pcrecomp** (https://github.com/sp00nznet/pcrecomp), MIT, Copyright (c) 2026 sp00nz: the lifter `tools/recomp` runs
  from its own checkout; none of its code is here.
- **bcdec** (https://github.com/iOrange/bcdec) by Sergii Kudlai, MIT or public domain (`third_party/bcdec/LICENSE`):
  block-compressed textures decoded.
- **Dear ImGui** (https://github.com/ocornut/imgui) by Omar Cornut, MIT (fetched at build time): the headset's debug
  panel.
- **AMD FidelityFX Super Resolution 1.0** (https://github.com/GPUOpen-Effects/FidelityFX-FSR), MIT, Copyright (c) 2021
  Advanced Micro Devices, Inc.: the engine's `src/render/shaders/temporal_sharpen.frag` follows its RCAS.
- **open-ac** (https://github.com/rhythmerc/open-ac), MIT, Copyright (c) 2026 the open-ac contributors: `src/steam`'s
  connection, sign-in, depots and downloads.
- **Mbed TLS** (https://www.trustedfirmware.org/projects/mbed-tls/), Apache 2.0 (fetched at build time): Steam's TLS, AES
  and SHA-1.
- **LZMA SDK** (https://www.7-zip.org/sdk.html) by Igor Pavlov, public domain (`third_party/lzma`): Steam's chunks.
- **QR Code generator** (https://www.nayuki.io/page/qr-code-generator-library) by Project Nayuki, MIT
  (`third_party/qrcodegen`): the sign-in code.
- **libogg, libvorbis** (https://xiph.org), BSD 3-clause; **FreeType** (https://freetype.org), FreeType License; **libjpeg-turbo**
  (https://libjpeg-turbo.org), IJG and BSD 3-clause; **PCRE** (https://www.pcre.org), BSD 3-clause; **libvpx**
  (https://www.webmproject.org), BSD 3-clause and a patent grant: fetched and built by
  `tools/recomp/libraries.sh` for the lifted game on the headset, which was linked with them. None of their code is here.
- **"Metal Lever 1"** by timgormly (https://freesound.org/people/timgormly/sounds/151271/), CC0 1.0: what levers sound like.
- **"GOLD TAPE" sound effects** of the USC Cinema and Sunset Editorial collections (https://archive.org/details/GOLD_TAPE_27_Creaks,
  `GOLD_TAPE_31_Doors`), CC0 1.0: what doors sound like, and a hand that takes a lever. Which piece is from where: `src/viewer/sounds/README.md`.
