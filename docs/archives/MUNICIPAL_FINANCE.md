# Municipal Finance

Metroplex now models one extensible municipal government as an aggregate
fiscal system. The government has a stable `government_id`, separate tax
rates and tax bases, revenue, operating expenditure, capital expenditure,
cash, reserves, debt, interest, debt service, fiscal balance, and fiscal
stress. No individual taxpayer or company account is created.

Tax bases are chunk-level aggregates derived from occupied residential stock,
residential value/rent, commercial and industrial occupied space, property
rents, employment, household income, and consumption activity. Residential,
commercial, and industrial tax rates are independent and bounded. Collection
efficiency and a high-rate base-decay factor separate statutory tax from
collected revenue, so a higher rate is not guaranteed to increase long-run
revenue.

Operating costs cover civic facilities by service, roads by segment and
capacity, utilities by chunk and population, and a small other category.
Civic funding is independent of coverage: funding changes effective service
capacity by a bounded square-root modifier while geographic reachability and
coverage remain supplied by the civic/road solver. Education and healthcare
therefore retain the existing delayed Human Capital and Health feedback.

Road, rail, civic, and utility construction records capital expenditure.
Construction is an immediate cash purchase and is kept out of the recurring
monthly budget. The current-month cash ledger retains construction, bond issue,
early redemption, and reserve-transfer transactions; the prior month retains
its opening and closing cash plus actual recurring revenue, operating expense,
and debt service. At month end cash receives the recurring fiscal balance,
reserves cover negative cash before borrowing. Automatic borrowing is bounded by a per-period limit,
debt-to-annual-revenue ceiling, and debt-service constraints. Interest uses a
base municipal rate plus a bounded debt risk premium. Unfunded expenditure is
preserved as a diagnostic when borrowing capacity is insufficient.

Tax burden is smoothed and fed back indirectly: residential burden enters the
housing price/rent response; commercial, industrial, and Office burden enter property
rent and realized-employment viability. This preserves delayed, bounded
Economy -> Property -> Goods/Migration feedback rather than directly modifying
population or goods flow.

Accounting runs at `accounting_period_ticks`; annualized values use
`annual_period_ticks`. Save format version 15 stores policies, smoothing,
accrual state, cash/reserve/debt, tax bases, budget categories, fiscal phase,
cash-flow ledgers, and diagnostics. The finance section is mandatory and malformed fiscal data
is rejected transactionally with the rest of the save.

The simulation-facing command surface is intentionally small: `set_tax_rate`
controls residential/commercial/industrial/Office plus optional income and sales
rates, `set_civic_funding` controls service funding, and `borrow`, `repay`,
and `record_capital_expenditure` make explicit fiscal actions. All commands
reject non-finite or out-of-policy values and update the authoritative hash.

Known limitations: there is one municipality, no progressive taxation, and
capital spending is currently recorded by placement callers rather than a
full project queue. These are
deliberate aggregate-phase boundaries.
