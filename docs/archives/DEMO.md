# Demo

Demo is the same `GameSession` simulation with `GameMode::Demo`, a configurable elapsed-tick limit, and the states `Active → Ending → Ended`. The ending pauses simulation, retains the save, and exposes a continuation action. Demo saves use the normal session container and can be loaded by a Full build; continuation changes only the product mode metadata and clears the Demo limit.

The Demo build is selected with `METROPLEX_DEMO_BUILD=ON` or `--demo`. It keeps the same world/save format and does not use a separate Demo-only world schema.
