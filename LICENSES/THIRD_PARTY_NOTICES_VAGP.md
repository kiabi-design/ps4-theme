# Third-party notices — VAGp / HEVAG

The navigation encoder in this patch is an independent C++ implementation. Its HEVAG predictor coefficient matrix and technical decoder model were checked against the following permissively licensed references:

1. **vgmstream** — `src/coding/psv_decoder.c`, Sony HE-VAG decoder used for PS Vita/PS4. Repository: https://github.com/vgmstream/vgmstream . Reference revision examined: `5bc6ae578876b1e75bec581c8eb264b2cc8a9c66`. The four-tap coefficient matrix in `hevag_coefficients.h` follows the published vgmstream HEVAG coefficient table. License notice from `COPYING`:

   ```text
   Copyright (c) 2008-2025 Adam Gashlin, Fastelbja, Ronny Elfert, bnnm,
                           Christopher Snowhill, NicknineTheEagle, bxaimc,
                           Thealexbarney, CyberBotX, Edness P, et al

   Portions Copyright (c) 2004-2008, Marko Kreen
   Portions Copyright 2001-2007  jagarl / Kazunori Ueno <jagarl@creator.club.ne.jp>
   Portions Copyright (c) 1998, Justin Frankel/Nullsoft Inc.
   Portions Copyright (C) 2006 Nullsoft, Inc.
   Portions Copyright (c) 2005-2007 Paul Hsieh
   Portions Copyright (C) 2000-2004 Leshade Entis, Entis-soft.
   Portions Public Domain originating with Sun Microsystems

   Permission to use, copy, modify, and distribute this software for any
   purpose with or without fee is hereby granted, provided that the above
   copyright notice and this permission notice appear in all copies.

   THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
   WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
   MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
   ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
   WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
   ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
   OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
   ```

2. **xob0t / huntdown-vita** — `tools/builder/hevag.py`, used as a technical reference for predictor ranking and quantization strategy. Repository: https://github.com/xob0t/huntdown-vita . Reference revision examined: `81dfae6f7627086b1517a7894471be07e4828c68`. The C++ implementation in this patch is independently written; the Python file itself is not distributed. The upstream repository declares MIT License, Copyright (c) 2026 xob0t:

   ```text
   MIT License

   Copyright (c) 2026 xob0t

   Permission is hereby granted, free of charge, to any person obtaining a copy
   of this software and associated documentation files (the "Software"), to deal
   in the Software without restriction, including without limitation the rights
   to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
   copies of the Software, and to permit persons to whom the Software is
   furnished to do so, subject to the following conditions:

   The above copyright notice and this permission notice shall be included in all
   copies or substantial portions of the Software.

   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
   IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
   FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
   AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
   LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
   OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
   SOFTWARE.
   ```

The project retains its own license and notices for all other source files. No proprietary Sony encoder binaries or game audio data are included in this patch.
