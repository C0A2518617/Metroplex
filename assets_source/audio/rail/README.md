# Railway cue provenance and preparation

Prepared on 2026-09-24 from the originals in `作業場/sounds` with
`python3 scripts/prepare_rail_audio_assets.py`. The script writes 48 kHz mono
PCM16 WAV derivatives and `prepared.manifest` with hashes of both source and
runtime files. Do not edit the generated derivatives by hand.

The project owner identified the sources as follows:

| Files | Source stated by project owner |
| --- | --- |
| `01_*.wav` through `09_*.wav`, `approach_chime_3s.wav` | GPT-created original melodies |
| `clickety-clack01.wav` | Owner's own train recording |
| `door_lock.wav`, `door_moving.wav` | Household door recordings supplied by owner |
| `notice_train.wav` | Sound Effect Lab (効果音ラボ) |

Sound Effect Lab's usage terms are recorded in
`assets_source/audio_sources/PROVENANCE.md`. The synthesized VOICEVOX speech
assets in this directory have separate credit and source records. These sound
files are game runtime assets, not a redistributable standalone sound library.

## Playback design

The joint sample is a one-shot triggered after each 25 m travelled by a moving
train. This models conventional rail sections rather than pitch-looping the
recording; the Railway Technical Research Institute describes standard rail
length as 25 m in its [2024 rail-joint study](https://www.rtri.or.jp/publish/rtrirep/2024/bugud90000000rvz-att/sh202409-all-protect.pdf).
The motor mix retains separate traction, gear/rolling and aerodynamic layers.
RTRI identifies rolling, traction-motor and gear noise as distinct contributors
in [its conventional-line noise analysis](https://www.rtri.or.jp/eng/publish/rtrirep/2005/abst/rep05_papers5.html).
The per-layer gain changes are game listening adjustments, not calibrated field
measurements.
