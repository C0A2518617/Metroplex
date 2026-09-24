# VOICEVOX runtime and Metroplex railway announcements

The railway announcements use **VOICEVOX:冥鳴ひまり**, normal style ID **14**.
Metroplex includes the official CPU runtime so it can synthesize Japanese text
in the game through `engine/audio/voicevox_synthesizer.*`. The three fixed
phrases used by the train sequence are pre-generated in `assets_source/audio/rail`
to keep playback immediate and reliable. Their source text and generation
command are in `scripts/generate_voicevox_rail_announcements.py`.

## Official inputs and versions

| Component | Version / source | Licence record |
| --- | --- | --- |
| VOICEVOX Core C API (Windows x64) | [0.17.0](https://github.com/VOICEVOX/voicevox_core/releases/tag/0.17.0) | `c_api/LICENSE` (MIT) |
| VOICEVOX ONNX Runtime (Windows x64 CPU) | [voicevox_onnxruntime-1.17.3](https://github.com/VOICEVOX/onnxruntime-builder/releases/tag/voicevox_onnxruntime-1.17.3) | `onnxruntime/TERMS.txt` and `third-party-notices.html` |
| 冥鳴ひまり model `1.vvm` | [0.16.4](https://github.com/VOICEVOX/voicevox_vvm/releases/tag/0.16.4) | `models/TERMS.txt` |
| Open JTalk UTF-8 dictionary | [v1.11.1](https://github.com/r9y9/open_jtalk/releases/tag/v1.11.1) | `dict/open_jtalk_dic_utf_8-1.11/COPYING` |

The official `download-windows-x64.exe` from Core 0.17.0 downloaded the ONNX
runtime, `1.vvm` and dictionary with these pinned arguments:

```powershell
./download-windows-x64.exe --only onnxruntime models dict --onnxruntime-version 1.17.3 --models-version 0.16.4 --models-pattern 1.vvm --devices cpu -o <output-directory>
```

The Core C API ZIP was obtained from the same release. The generated voice
files can be regenerated with:

```powershell
python3 scripts/generate_voicevox_rail_announcements.py
```

The voice model and VOICEVOX ONNX Runtime terms permit inclusion in an
application and redistribution. Generated audio must observe the character
voice terms. The game credits and release notices display the required
**VOICEVOX:冥鳴ひまり** credit. The distributed terms also require downstream
users to follow the voice-library conditions when using generated audio.
Refer to the included terms and the [character's current terms](https://www.meimeihimari.com/terms-of-use)
before a public release.

## Checksums (SHA-256)

| File | SHA-256 |
| --- | --- |
| `c_api/lib/voicevox_core.dll` | `7D20E235BDD4AC96B683A46177BE4FE7F5E255DD692AC9CA94BB35F2881A8069` |
| `onnxruntime/lib/voicevox_onnxruntime.dll` | `FB8359E8A4DB0902BB3BD54730F49503402CF515D5356430230B9E4758CEC05D` |
| `models/vvms/1.vvm` | `8DF20815BE9A84A4B4723B9E778D2EF6A4DF277E4872FE9EFE29676A60E02774` |
| `dict/open_jtalk_dic_utf_8-1.11/sys.dic` | `CA57D9029691A70A5DFB99AFC2844180256161D7130DA65B1A867510E129B9A6` |
| `audio/rail/voice_approach.wav` | `55A433FC784E1C51D92029B0D961D6B8F49155F0996ED0FECE7C1AAB1B690776` |
| `audio/rail/voice_boarding.wav` | `5BEBBDDD1F5A838257976A21E94692D9D15BEE2337C1CB1E7F34562DBBD7C3BB` |
| `audio/rail/voice_door_closing.wav` | `A33E69BA1A9A4EC5CE11D5C64EF09F715251C18D17FE21A4FA3A9C0B17EB37FD` |

The three WAVs are 48 kHz, mono, 16-bit PCM. The exact phrases are generated
from Japanese UTF-8 text with Core 0.17.0 and style ID 14.
