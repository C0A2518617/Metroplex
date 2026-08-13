# Difficulty, Failure and Recovery

Easy, Normal and Hard are parameter presets (`DifficultyConfig`) controlling starting cash, construction and maintenance multipliers, tax tolerance, demand sensitivity, borrowing, interest, event severity, recovery assistance, milestone scaling and failure grace. The mode is independent: Sandbox removes pressure and unlocks everything; Standard applies the selected preset.

Failure is a ladder: `Healthy -> Warning -> FiscalDistress -> FailureCandidate -> Failed`. Insolvency, impossible debt or zero population increments a grace counter; recovery metrics decrement it rather than causing instant game-over. Critical candidates can request an automatic pause. Players recover by restoring cash flow (spending cuts and taxes), repairing utility/road/rail reliability, improving civic coverage and congestion, and rebuilding freight and housing demand.

All numeric modifiers are finite and bounded at the event/session boundary. This prevents a single event from creating an unbounded demand or cost spiral while preserving visible consequences in advisor notifications and finance views.
