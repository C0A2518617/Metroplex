# ID8 revision 3 — operational pixel review

The renderer reads the actual 12-field production vertex export and original indices,
including the packed retail role/schedule, texture indices and UVs. It is Blender
Cycles CPU with a coordinate adapter, approximate materials and bounded lamps
placed at vertices belonging to the authored fixtures. It is not a Windows/DX12
screenshot or a GPU performance result. The original two photographic texture
files are present locally; no new generated image is used as implementation proof.

## First review and correction

The integration owner directly viewed all four 1000×1000 entry drafts: day-open
12:00, night-open19:30, closing20:15 and closed01:00. These preliminary frames use
4samples and are visibly noisy. The two front display assemblies disappeared
together during Closing, including their goods, price cards and supporting legs.
The inner displays remained; the shutter stayed fully raised. Closed showed a
continuous shutter down to the floor, an empty front court and an unlit sign.

The night-open sign was an almost uniform clipped white rectangle. The actual
production sign material had emission .65 despite being a painted board with
external washers. The board was changed to emission0, while the physically
attached wash lenses, role7 circuit and local washer illumination were retained.
The review script did not retouch pixels, change its global exposure or reduce
lamp power to hide the defect. The subsequent night probe showed a readable
printed board with separate pools of light instead of a uniform emitter.
`pre-fix-night-open-sign-cpu.jpg` and its provenance retain the earlier draft;
they are not final acceptance captures.

## CPU light footprint correction

The first 32sample rear review exposed a bright horizontal light on the outside
of the rear wall. The production shelf lens is inside at z[-1.96,-1.86], clear
of the wall front at -1.99. The supplemental CPU light was a diameter .68 disk
and extended through the wall. Its approximation was corrected to a rectangle
with the actual fixture width and shallow depth; round ceiling lamps stay round.
The integration owner directly viewed the corrected rear probe and confirmed
that the exterior bright bar disappeared. This changes the CPU review adapter,
not the production geometry or native lighting. The final capture is repeated
under the new adapter hash; earlier evidence hashes are not rewritten.

## State and lighting interpretation

Open uses the front sales lamps, both ceiling circuits, shelf work lamp and sign
washers. Closing turns off the sales, right ceiling and sign circuits; only the
left ceiling and rear work circuit remain at half strength. Closed uses the rear
security lamp. The CPU area-light approximation is anchored to matching emissive
production vertices and records each position and power. Native analytic pools,
tone mapping, bloom and native shadows have not been executed here.

The source-shared schedule helper is tested at exact boundaries and their
adjacent floating-point values, across midnight and invalid input. An independent
CPU adapter comparison is supplementary; the actual C++ production harness and
final rendered evidence are recorded separately. No test tolerance was loosened
for the schedule or Compact support failures found during development.

## Final review

The integration owner directly viewed the final1000px Compact closing/closed
frames and closed rear. The Compact view keeps the canopy silhouette and
stripes, removes the complete front display assemblies in Closing, and shows
the closed shutter without interior glow. The rear closed frame shows only
the supported security light above the service door. The integration owner also directly viewed the final four-state overview,
all16 current contact frames and4 revision2 comparison frames. Open, Closing
and Closed remain distinct across Near/Compact/Far; night Open lights the
front stock and sign more clearly than revision2. No further defect was found
in this CPU review. The strict final archive
requires 16 current frames and4 revision2 comparisons, with unchanged source,
mesh and texture hashes and matching cameras for each view. The two Compact
frames load the actual Compact export (not a Near mesh camera alias).

## Follow-up sign-wash review

The parent reviewed the final overview and found the upper corners of the night
sign too bright for the scale of the shop. Only sign irradiance is reduced to
25% using a coefficient in the production shared header. Both the native sign
pool and CPU adapter use it; the CPU sign lights change from7W to1.75W each.
The integration owner directly viewed the4sample night entry probe and accepted
the more legible green lettering and cream board with restrained light pools.
No exposure adjustment or pixel post-processing is used. Geometry, schedules,
other light circuits and commerce remain unchanged. The integration owner also directly viewed the final32sample night entry: the
upper corner pools are smaller and the green letters and cream ground remain
visible. All20 final captures are repeated under the same frozen source identity
before replacing the Library version.

All20 final frames and the updated overview passed the final review. The
production HLSL, shared header and CPU adapter hashes match between formal
tests, every capture and the final working source; see
`sign-wash-capture-test-identity.json`. The overview replaces the same Library
file as version1.
