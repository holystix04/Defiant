# miniaudio

`miniaudio.h` v0.11.26 from <https://github.com/mackron/miniaudio>, tag
`0.11.26` (commit `877ea4a7c2601c7b0f2a44e83dfac42e6470fea6`), unchanged.
Public domain (Unlicense) or MIT No Attribution, at your choice
(`LICENSE`, the repository's).

The Miles shim (`src/Miles/Src/MilesShim.cpp`) plays the game's audio
through it, in place of RAD's `mss32.dll`: decoding (wave, IMA ADPCM and
MP3), mixing, positioning and output (PLAN.md M15, M40).
`src/Miles/Src/AudioLib.h` sets the options it is built with.
