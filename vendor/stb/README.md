# stb

From <https://github.com/nothings/stb>, commit
`6b5799bae8a1fe3792691ef4b72ae26434c3e799`, unchanged. MIT or public
domain, at your choice (`LICENSE`, copied from the end of `stb_dxt.h`;
`stb_image_write.h` ends with the same text).

- `stb_dxt.h` v1.13: Engine's DXT1 texture compressor
  (`src/Engine/Src/UnDXT.cpp`) uses it in place of the S3TC object the
  original Engine.dll linked (PLAN.md M15).
- `stb_image_write.h` v1.19: `UViewport::DumpScreen`
  (`src/Engine/Src/UnCamera.cpp`) writes PNG screenshots with it
  (PLAN.md M86).
