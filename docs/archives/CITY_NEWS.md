# City Feed journal

## 2026-09-15: City desk expansion

37 new report/column templates were added: an opening desk report, ten rotating
monthly topics, a rail year-on-year report, and 25 conditional satirical columns.
Both English and Japanese copy is native-authored. Topics cover rail crowding,
housing land prices/vacancy, power, water quality, sewage, waste, environmental
exposure, jobs, healthcare/education and municipal finance.

- Existing rail, utility, finance, economic, milestone, event and development
  articles now use publication-time numeric cards, explanatory notes and relevant
  view buttons. Finance has budget/statistics links; waste links to statistics.
- Reports distinguish land price per m² from house prices/rent; mean rail service
  load from unmet demand; % changes from percentage-point differences; network
  model units from measured MW/m³. Rail unmet demand now also handles zero served
  passengers correctly instead of returning zero when everyone is unserved.
- The desk keeps the first observation in each visited accounting month, up to
  13 records. Year-on-year uses the matching month 12 periods earlier, not a
  full-year average. Missing/skipped months and zero baselines do not generate
  invented comparisons. Loading or restarting begins a new observation history.
- One rotating topic, at most one rail annual comparison and at most one
  condition-matching column are added per new month. A column cannot repeat
  within six accounting months. This is additional to existing alerts and the
  finance journal; emergency alerts are not throttled by newspaper scheduling.
- Street columns are labeled satire. Their characters, quotations, crow incidents,
  queues and supposed migrations are fictional. Attached numeric cards are real
  city-model observations, not measurements of those fictional events or proof
  of a causal relationship. The pollution/crow headline explicitly rejects the
  unsupported claim that dirty air protects trains.
- Environmental air/noise figures are population-weighted district exposure;
  drinking-water quality is weighted by delivered water. No delivered water
  means no water-quality figure, not an invented 100%. Groundwater/real air
  chemistry/crow behavior are not new simulations introduced by this feature.
- News retains its publication observations; only the existing policy-drag story
  coalesces while developing. The 256-item session archive remains bounded. Number
  formatters are reused rather than recreated for every cell on every UI refresh.

Tests: `metroplex_city_news_desk_tests` covers cadence, exact 12-period comparisons,
zero/missing baselines, frozen facts, satire cooldown, reset and bounded deterministic
history. `metroplex_news_feed_ui` exercises actual production article enrichers in
both locales. The Shinkyo WebView startup regression checks the rendered annual
comparison, satire disclosure, diagnostic links and stationary mouse interaction.

Diagnostic captures: `--ui-screenshot-view=city-news` opens the native desk opening
article; `--ui-screenshot-view=city-column` opens its first eligible column, with
`--play-city=100000 --ui-screenshot=<path>`. They do not change normal saves.

Validation on 2026-09-15: mandatory `build.bat build` / `web-ui-release` succeeded,
all 75 CTest tests passed (325 seconds), and both native 100K-city article captures
were visually checked. A headless 256-article formatting sample averaged 4.28ms
with reused number formatters; this excludes DOM/layout and is not a frame-rate
guarantee for the running 80M city.

## Earlier journal and archive behavior

City Feed now publishes an opening city overview, monthly accounts, policy
changes, completed policy transitions, and borrowing reports. Reports use live
population, employment, cash, debt and policy values; opening population is not
presented as newly gained residents. Monthly balances use the previous period's
recurring revenue less operating expenditure and debt service.

English and Japanese reports have a friendly, lightly sarcastic city-desk voice.
Critical service warnings remain direct. Policy targets and effective settings
are distinguished; healthcare/support outcomes are identified as model estimates,
not proof of a particular policy's causal effect.

Successful financial actions are checked even while paused. Slider changes within
20 simulation ticks update one developing policy story. Advancing the simulation
is required for monthly accounts and policy transitions to progress.

Open **City Feed**, then **Article archive · this session** (Japanese:
**記事一覧 · このプレイの記録**) to browse the latest 256 articles. Expiring from
recent notifications does not delete an article from this archive. Filters apply
before pagination; each page reveals 24 more articles. Normal news also counts
toward the unread badge. Article numbers identify reports without assigning them
the current clock time on every refresh.

The archive is session-local: starting/loading another city or restarting clears
it. It is not currently stored in save files.

Regression coverage: native journal tests (including paused changes, coalescing,
expiry and bounded history), the production JavaScript selector, and the Shinkyo
WebView startup test opening an actual native report in English and Japanese.

The integration test also exposed an existing challenge-panel localization helper
referenced outside its scope. That exception aborted the shared snapshot handler
before it reached City Feed. The helper is now scoped correctly, with a headless
challenge-refresh regression in addition to the real WebView test. The release
build and all three focused CTest targets passed on 2026-09-12.

## Stationary interaction and quantified reporting

Feed and advisor cards now reconcile by ID instead of replacing every button on
each 100 ms snapshot. Retained handlers read the current article; pagination
buttons are retained too. The Shinkyo integration test now uses WebView's browser
input protocol to move once, press, hold across at least three real snapshots
while simulation is paused, and release without moving. It asserts a real click,
the original connected button, and an open article (not just `element.click()`).

Labor, housing vacancy, road load and healthcare/education stories include native
observations. News retains publication-time facts; advisor updates use current
facts. Labor shortage means job capacity minus labor force, not vacant-job count.
Housing uses model unit-equivalents; road V/C describes the busiest segment;
service fulfillment is an unweighted district average. Missing facts are never
invented. Evidence and choices replace the circular cause/headline diagram.

Numeric diagnoses now render a semantic definition-list grid before a short
Advisor comment. Labor, housing, road load and services expose relevant data-view
buttons; these use the existing native control bridge and dismiss the blocking
article/feed layers. Feed severity has a colored left rule and a warning glyph,
in addition to its text label. Road diagnostics can show passenger/freight
road-equivalents and segment capacity under collapsed "Detailed calculations";
these are aggregate model units, not measured vehicles per hour. Internal road
IDs are not displayed. The primary "Go to problem road" action resolves the
live road geometry, moves the camera to its centerline midpoint, selects and
highlights that road, and enables the traffic overlay. Removed roads produce a
notification instead of navigating to an invented location. The default cards
show condition and passenger/freight shares of road-equivalent load.

The Shinkyo WebView regression checks six numeric cells in both languages,
horizontal overflow and the traffic button's bridge message, in addition to
the stationary mouse-down/up test while simulation is paused. It also opens an
actual road report and sends its focus action through the real native bridge;
the native test verifies road selection, traffic overlay and retained pause state.
