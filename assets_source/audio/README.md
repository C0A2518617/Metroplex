# Runtime audio

These files are normalized runtime derivatives prepared by
`scripts/prepare_audio_assets.ps1`.

- `ambient/*.wav`: 48 kHz stereo Microsoft ADPCM, normalized to a restrained
  ambience target. Long clips remain compressed in the shipped package.
- `sfx/*.wav`: deterministic 48 kHz mono PCM16 sounds created by
  `scripts/generate_project_sfx.py`. They do not derive from imported audio.
  `generated.manifest` records each release file's SHA-256 digest.
- `rail/*.wav`: owner-supplied railway cues converted to 48 kHz mono PCM16 by
  `scripts/prepare_rail_audio_assets.py`, plus separately credited VOICEVOX
  speech. See `rail/README.md` for source details.

The application currently crossfades `quiet_residential`, `city_road`, and
`metropolis` from population density, then layers `industrial`,
`coast_calm_1`, and `station_gates` from the presentation mix. The remaining
loops are staged for future time-of-day and weather selection.
