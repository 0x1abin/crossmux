# Plus routine font-cache retention

Plus retains rebuildable SD font caches during routine chapter builds and cold image extraction only when internal free/largest blocks reach 64/32 KiB and PSRAM free/largest blocks reach 2/1 MiB. Other targets reclaim as before. Explicit memory-pressure and exit cleanup remain active. This reuses existing caches without allocating another arena; heap checks are admission heuristics, not reservations.

Run `python3 test/reader_build_failure/check_font_retention.py clang++`. On Plus, inspect routine keep/reclaim heap logs, exercise chapter changes and cold images, then repeat under pressure and confirm cache reclamation and exit recovery. Device timing and heap low-watermarks remain required before claiming a latency gain.
