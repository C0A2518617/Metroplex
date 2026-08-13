# Tutorial and Onboarding

Standard mode starts with a contextual 12-step tutorial: camera, road, zoning, electricity, water, sewage, simulation, inspection, data views, finance, civic and rail. `record_action()` advances only the matching action and automatically walks over already-completed steps; `skip_tutorial()` marks the tutorial complete for experienced players. Sandbox does not force onboarding.

Each step is represented by `TutorialStepId`, has a stable instruction string and is persisted in `TutorialState` with completion flags and ticks. The application can call `record_action()` from tool commands and use `tutorial_instruction()` for contextual help. Advisor notifications remain independent, so warnings and tutorial guidance can coexist without blocking normal play.
