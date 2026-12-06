# Run log

Every Run directory holds its own records: every Program, prompt, agent request, child, rationale and Stage result, plus `run.sqlite` and `events.jsonl`. This file records what the records cannot show, which is human or orchestrator interventions.

## dcv-suffix-array-20261206T012612Z (pilot, 1 island)

- **Evaluations 1–3** were a smoke test of the agent loop. Requests 00000 and 00001 used the standard agent prompt. Request 00002 (child p00003) got one extra sentence from the orchestrator: it was told that the v=3 merge had already been improved and to pick a different kernel. From 00003 on, every request uses the fixed `scripts/agent_prompt.md`, filled in by `scripts/agent_requests.py`.
- **After evaluation 3**, `config.lock.toml` was repaired by hand: line `intervals = 3` was removed from feature `v`. A bug in the evolver had written both `intervals` and `boundaries`, so the locked config could not be loaded again. It is fixed in `evolver/config.py` and covered by a regression test. The Feature's meaning did not change: 3 bins from the boundaries.
