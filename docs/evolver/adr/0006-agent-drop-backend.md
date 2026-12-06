# 0006: Coding agents write Proposals through a file queue

## Status
Accepted.

## Context
Proposals were written by one API call per Proposal (ADR 0001). For this project we want coding agents to write them instead. An agent can read the Problem, compile its change and run quick checks before it answers. Agents run outside the evolver process, and they do not bill per token.

## Decision
`llm.backend = "agent_drop"` replaces the API client with `AgentDropClient` (`evolver/agent_drop.py`).

For each Proposal it writes a request directory under `<run>/agent-queue/`. The directory holds the prompt, the Parent's full source and a `PENDING` marker. The client then waits. An agent claims the request, writes the complete child source, a rationale and `DONE`, or `GIVEUP`. The client turns the child into BLOCK rewrites of the changed Evolve blocks, so every check of spec §10 still applies. A change outside the blocks makes the Proposal invalid.

`evolver queue <run> --pending` lists the requests waiting for an agent. Requests left over from a process that exited are marked `STALE` when a resumed process attaches, because the Controller samples new ones.

## Consequences
- The evolver is agnostic about who answers: a coding agent, several in parallel (`llm.max_concurrent_calls`), a script or a person.
- The cost is recorded as 0. The budget is then set by `max_evaluations` and wall-clock limits.
- Agent transcripts are not captured by the evolver. The request directory keeps the prompt, the child and the rationale.
