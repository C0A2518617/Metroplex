# Graph growth transformations

The graph window's header now selects original values, month-over-month growth,
annualized monthly growth, or year-over-year growth. These are viewer-only
transformations of saved monthly history: simulation values and saves are unchanged.

- Monthly: `(current / previous_month - 1) * 100`.
- Annualized monthly: `((current / previous_month)^12 - 1) * 100`.
  This assumes the latest monthly rate repeats for a year; it is not a forecast.
- Year-over-year: `(current / same_month_last_year - 1) * 100`.

Dates select the comparison month, including year boundaries. Calculations use
the full retained history before applying the visible date range. Shorter series
are right-aligned with that history; unrecorded values remain missing.
Missing comparison months, nonpositive denominators, negative current values and
nonfinite results display as an em dash and break the line. A fall from a positive
value to zero is a valid -100%. Signed balances should normally use original values.

Growth uses an automatically scaled signed percentage axis (not 0–100%). A change
between two growth rates is shown in percentage points. If the original indicator
is already a percentage, growth still means relative change, not percentage points.
Summary cards and hover tooltips retain the original quantities.

For comparing differently sized population groups, start with monthly growth and
select several groups in the sidebar. A constant underlying growth rate correctly
remains a horizontal line; this viewer does not invent volatility for screenshots.

Regression: `node scripts/verify_chart_transform_ui.js`, also registered as
`metroplex_chart_transform_ui` under the required `web-ui-release` preset.
