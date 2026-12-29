# AMD FSR 4.1.2 Lite, made over for the base PS5

`lite_sets.bin` holds the SPIR-V programs and the weights of AMD FSR 4.1.2 Lite (INT8), compiled into the title by
`recomp/fsr4_sets.py` and run by `gpu/vk/vk_fsr4_lite.cpp`.

Copyright (C) Advanced Micro Devices, Inc. They come from AMD's FSR SDK 2.4.0,
`Kits/FidelityFX/signedbin/amd_fidelityfx_upscaler_dx12.dll` (SHA256
`aad4fccccb29084a655f9a4f9f613bd22c8c03fb4a0f8840148cc6543b4ccace`), one of the files AMD's SDK licence lists under its MIT terms:
`AMD-SDK-LICENSE.md` has AMD's whole notice, its file list and those terms.

How they got here:

- [beamng-fsr4-linux](https://github.com/Mob1K7105/beamng-fsr4-linux) (Mob1K7105; `assets/lite`) took them out of that DLL and
  translated them from DXIL to SPIR-V with [dxil-spirv](https://github.com/HansKristian-Work/dxil-spirv) (MIT, `dxil-spirv-LICENSE.MIT`),
  with the capture tools of [bbport](https://github.com/deadinside28/bloodborne_pc) (deadinside28) and
  [FSR-4.1.1-linux](https://github.com/johnpanos/FSR-4.1.1-linux) (johnpanos);
- `make_sets.py` here made them over for a GPU without a dot product instruction, and says how. The network, its weights and the numbers
  it works out are AMD's; the picture is the same, bit for bit.

These are modified files: not an AMD release, not signed by AMD, and not endorsed by AMD. "AMD", "FSR" and "FidelityFX" are AMD's
trademarks, used here to say what the files are.

The code that runs them, `gpu/vk/vk_fsr4_lite.h` and `.cpp`, is after bbport's `fsr411.cpp` as beamng-fsr4-linux carries it
(GPL-2.0-or-later).
