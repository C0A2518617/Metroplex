# Independent CPU pixel review

Reviewer: integration_audit agent, 2026-10-10 task session. This reviewer did not author the building models or renderer. The inspected final captures are batch A for 22/23, batch B for 57 and batch C for 24; superseded captures are excluded from acceptance.

All four final contact sheets were opened as images, with individual 1000×1000 front, oblique, rear, night-front, night-oblique, night-rear, Compact and Far images also inspected directly. Side elevations and roof/street views were reviewed individually or in the final contact sheets. Palette differences were reviewed in the sheets.

|Asset|Observed result in final CPU pixels|
|---|---|
|22 Startup Studio|Flat roof, metal lower side walls, large windows and recessed entrance remain recognizable in all LODs. Previously reported black side-wall roof strip and open Compact corner are absent.|
|23 Civic Accountants|Closed pitched roof and gables, repeated windows, restrained two-tone facade and central recessed entry remain coherent from front, side and rear, including Compact/Far.|
|24 Design House|Stepped roof, clerestory, cedar entrance and large workroom windows remain distinct. Final batch C right elevation confirms both previously reported black sill-end tabs are absent; Compact/Far preserve the roof and entrance.|
|57 Neighbourhood Clinic|Low roof, supported broad canopy, frosted windows, waiting bench and rear equipment remain coherent. Compact preserves the corner closure; Far intentionally omits small furnishings and roof equipment.|

No additional blocking geometry defect was found in these inspected final images. Forecourts and visible entrances are not obstructed by the shared bicycle/pot props. This is visual corroboration of the separate mesh-based circulation/support checks, not an independent collision simulation or structural certification.

The review led to actionable fixes for the roof-deck overlap, Compact corner closure and clerestory sill overlap; the corrected locations were checked again in actual pixels. Night images retain their building silhouettes without newly exposed wall/roof holes. The 24/57 night previews are subdued, so these captures do not establish native interior-light visibility.

Acceptance is limited to the exported CPU geometry and these static views. As documented in [CPU_REVIEW.md](CPU_REVIEW.md), the CPU frontage/UV convention mirrors sign lettering: sign orientation and legibility are not accepted here. Native Windows/DX12 transparency, lighting, shadowing, LOD transitions and GPU performance remain unverified. Hidden upper-floor circulation on 22/23 is not modeled; 24/57 approach checks end at closed door fronts. This review makes no claim about unrelated vertex corruption, aggregate baseline failures or master.
