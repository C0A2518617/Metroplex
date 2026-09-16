# Notifications and Advisor

`NotificationCenter` stores owned problem records rather than transient text views. Each record has a stable problem key, category, severity, problem, cause, recommended action, first/last tick, occurrence count, lifecycle state, and an optional chunk, entity selection, data view, or management-screen destination.

Active records deduplicate by problem key and destination. Repeated observations update the existing record; higher severity escalates it. Disappearing conditions resolve automatically. A resolved condition cannot immediately reappear during its cooldown, and bounded history prevents long-run growth. Visible records are sorted critical-first and then newest-first; acknowledgement removes an item from the active stack without deleting history.

Automatic diagnoses cover five utility shortages, road congestion, rail service/station overload, unemployment, housing vacancy, unmet freight, fiscal stress, and negative cash. Recommendations link to the matching overlay or Finance/Rail Services screen. The model is deliberately generic enough for future advisors to add evidence or multi-step recommendations without changing the notification lifecycle.

