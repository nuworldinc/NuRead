# Third-Party Notices — NuRead v1.0.0

NuRead is a product of NuWorld Inc. It is built with the third-party
components below. Their licenses ride with the product; nothing here
changes who owns NuRead.

## minimp3 — built-in MP3 decoding

- **Component:** minimp3 (`minimp3.h`, `minimp3_ex.h`), vendored under
  `Source/ThirdParty/minimp3/`
- **Author:** lieff
- **Project:** https://github.com/lieff/minimp3
- **License:** CC0 1.0 Universal (public domain dedication). The full
  dedication text rides at the top of each vendored header file,
  exactly as upstream ships it:

  > To the extent possible under law, the author(s) have dedicated
  > all copyright and related and neighboring rights to this software
  > to the public domain worldwide. This software is distributed
  > without any warranty. See
  > <http://creativecommons.org/publicdomain/zero/1.0/>.

  NuRead decodes MP3 files itself, on every platform, through this
  decoder — it does not depend on an operating-system MP3 reader.

## JUCE

- **Component:** JUCE 8 framework (audio, GUI, plugin wrappers)
- **Project:** https://juce.com
- **License:** JUCE is used under its commercial license terms /
  the JUCE license held by NuWorld Inc; the JUCE modules themselves
  carry their own license headers in the framework tree. Portions of
  JUCE-derived example code, where used, are under the MIT license.
