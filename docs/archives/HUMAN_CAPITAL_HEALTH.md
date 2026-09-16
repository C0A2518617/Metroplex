# Human Capital and Health Outcomes

This phase adds two chunk-level outcome stocks driven by public-service
delivery. It is an aggregate prototype: there are no agents, births, deaths,
mortality, disability, migration, or explicit education histories.

## State and separation

Each chunk stores:

- `education_service_ratio` and `healthcare_service_ratio`: current civic
  delivery, already separated from road coverage and facility capacity;
- `human_capital_target` and `human_capital`: a bounded education outcome;
- `health_target` and `health`: a bounded healthcare outcome;
- sector-specific Human Capital modifiers and one Health modifier;
- update count, service fingerprint, outcome/modifier generations, last update
  tick, and state age for deterministic continuation.

Service is allowed to change immediately when a facility is added, disabled,
undersized, or made unreachable. The stock does not jump to the service value.
This is the intended distinction between “the school can serve this chunk” and
“the working population has accumulated human capital.”

## Targets and smoothing

The default targets are:

```text
youth_exposure = 0.80 + 0.20 * clamp(child_fraction / 0.20, 0, 1)
human_capital_target = clamp(0.25 + 0.40 * education_service_ratio
                              * youth_exposure, 0.20, 0.95)
health_target = clamp(0.30 + 0.48 * healthcare_service_ratio, 0.20, 0.98)
```

`child_fraction` is read from the aggregate age bands. The exposure factor
keeps education relevant to the whole population while giving child-heavy
chunks a somewhat stronger response. The current defaults are deliberately
experimental and are not a demographic forecast.

On an outcome update, the system applies an interval-aware exponential step:

```text
alpha = 1 - (1 - rate) ^ elapsed_ticks
stock = clamp(stock + alpha * (target - stock), floor, ceiling)
```

Human Capital uses accumulation `0.006` and degradation `0.002`. Health uses
recovery `0.004` and degradation `0.003`. The default outcome period is eight
ticks. Skipped ticks advance the observable state age but do not repeatedly
apply the smoothing step. All stocks and targets remain bounded.

## Economy handoff

The stock is converted into bounded modifiers around neutral values (`0.65`
Human Capital and `0.78` Health):

```text
modifier = clamp(1 + sensitivity * normalized_distance_from_neutral,
                 modifier_min, modifier_max)
```

Human Capital sensitivities are Food `0.04`, Manufacturing `0.07`, and
Services `0.10`; Health sensitivity is `0.08`. The economy consumes the
previously published vector at its next tick, multiplying it with the existing
infrastructure modifier. No outcome path directly changes population or
employment. Disabling economy feedback publishes neutral modifiers while the
stocks continue to evolve and remain visible.

The staged order is:

```text
Population -> Economy -> Utilities -> Civic service
           -> outcome targets/stocks -> next Economy tick
```

This avoids a same-tick recursive economy/service loop and makes the lag part
of the simulation contract.

## LOD, persistence, and diagnostics

The state is one fixed aggregate record per chunk and survives Hot, Warm, and
Cold residency changes without detailed population records. Persistence stores
configuration, stocks, targets, modifiers, service fingerprint, generations,
last update tick, state age, summary, and dirty state in the `Outcomes` save
section. Economy also stores the published outcome vector and its generation.
NaN, infinity, invalid bounds, wrong cardinality, and invalid modifier ranges
are rejected before restoration.

The application exposes F9 for Human Capital and F10 for Health heatmaps.
F5-F8 remain the Civic service views, so service and outcome can be inspected
side by side. The `outcomes` benchmark reports service means, stock min/mean/max,
modifiers, update/aggregation/economy-feedback timings, memory, deterministic
state hash, and optional Education/Healthcare shocks.

This prototype intentionally does not model mortality or population feedback.
Those systems should be added only after the service-versus-stock contract and
the save/load continuation test remain stable.
