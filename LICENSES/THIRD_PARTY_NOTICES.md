# Third-party software, references and asset provenance

This file distinguishes code that is actually incorporated from projects consulted as technical references. A reference is not automatically a code dependency.

## Incorporated / ported components

| Component | Use in this project | Origin and license |
|---|---|---|
| ATRAC9 encoder | C++ port in `audio-engine/at9/` and mirrored Android build sources in `app/src/main/cpp/at9/` | Port of `ps5-at9-converter` v0.1.0, BlackBearReloaded, GPL-3.0-or-later. Full text: `audio-engine/LICENSE-GPL-3.0.txt`. Source: https://github.com/blackbearreloaded/ps5-at9-converter |
| ATRAC9 tables | `at9_tables.*` | Derived from LibAtrac9, Alex Barney, MIT. See `LICENSES/LibAtrac9-MIT.txt` and source headers. https://github.com/Thealexbarney/LibAtrac9 |
| HE-VAG coefficient/model reference | Independent VAGp encoder implementation; published coefficient table/model was consulted | vgmstream `src/coding/psv_decoder.c`, permissive license notice reproduced in `THIRD_PARTY_NOTICES_VAGP.md`; reference revision `5bc6ae578876b1e75bec581c8eb264b2cc8a9c66`. https://github.com/vgmstream/vgmstream |
| VAGp predictor/quantization reference | Independent C++ implementation; Python source is not included | `xob0t/huntdown-vita`, MIT, reference revision `81dfae6f7627086b1517a7894471be07e4828c68`. See `LICENSES/huntdown-vita-MIT.txt`. https://github.com/xob0t/huntdown-vita |

## Technical references (not copied source, according to project history)

- **LibOrbisPkg** — reference for PS4 PKG, PFS, SFO, metadata, digest, encryption and debug-theme entry layouts. The project history describes the C++ implementation as an independent implementation of the required binary structures; no LibOrbisPkg C# source files are intentionally included. Repositories: https://github.com/maxton/LibOrbisPkg and https://github.com/OpenOrbis/LibOrbisPkg . A pinned source comparison is documented in the historical stage notes under `docs/history/`.
- **pkg-extractor-android** — reference for Android shared-storage UX and directory structure. The audit says its Kotlin/C++ source was not copied; Theme Studio reimplemented the storage behavior. https://github.com/not-so-vishal/pkg-extractor-android . Its upstream project is reported as GPL-2.0-or-later; this is not asserted as the license of Theme Studio.
- **PS4 Theme Creator v1.3** — source of recovered interface/icon image assets in `app/src/main/assets/original_creator/`, according to the included `LEEME.txt`. These assets were supplied/recovered for this project. Their original copyright holder and redistribution license have not been established from the files in this archive. Do not assume these assets are freely relicensable; obtain permission or replace them before public redistribution if required.
- **AndroidIDE / Android SDK / NDK / CMake / Gradle** — build tools, not source code incorporated into the app. AndroidIDE: https://github.com/AndroidIDEOfficial/AndroidIDE . Android NDK: https://developer.android.com/ndk .
- **COTG NDK installer/add-on** — optional toolchain distribution/reference used by some Android IDE workflows, not an application dependency: https://github.com/appdevforall/addons/tree/main/cotg-ndk and https://github.com/appdevforall/addons/tree/main/plugins/NDK-Installer .

## Project-wide license status

No blanket license is assigned here to all original Theme Studio source. The repository contains independently developed project code alongside at least one GPL-3.0-or-later port and MIT-derived tables. The copyright/licensing authority for all original contributions and recovered legacy UI assets has not been proven by this archive alone. Do not add a root-level GPL/MIT license claiming every file is covered without authorization from all relevant rightsholders. Preserve file-level notices and the licenses listed above.
