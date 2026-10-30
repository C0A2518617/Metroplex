# Household adaptation budget eligibility

The household equipment allocator now applies the same eligibility condition when
counting eligible solutions and when spending their shared budget. A solution is
eligible only when it has no pending installation and its shortage is greater than
`available_capacity * 1.10 + 1.0`.

Previously the spending loop required only a deficit greater than one. An early
solar-storage entry below the existing hysteresis threshold could consume funds
that had been budgeted for a later eligible water filter. The local fix preserves
the existing threshold, budget split, maintenance costs, material and labor limits,
and installation delays; it adds no new coefficients or equipment rules.

The existing live caller is `AggregateEconomy::update_residual_services`, which
advances household resilience and uses installed capacity for residual services.
No caller, saved state, save schema, asset, or renderer changes are required.

The standalone CPU test covers competing needs below and at the threshold, funding
when both needs qualify, finite cash/materials/labor, installation lead time,
same-tick idempotence, and deterministic continuation of a copied state. CTest name:
`metroplex_household_eligibility_tests`. The target compiles only the test and
`engine/economy/household_resilience.cpp`; it does not link the engine or start a game.

This corrects one allocator inconsistency. It does not complete autonomous private
services, weather-dependent self-generation, or the broader Phase 7 requirements.
