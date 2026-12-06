"""File-drop backend: coding agents, not API calls, write the Proposals.

For each Proposal the Controller wants, this client creates a request directory

    <run>/agent-queue/<request-id>/
        PENDING           marker: waiting for an agent
        prompt.md         the full prompt (system + user) plus agent instructions
        parent.<ext>      the Parent's complete source
        meta.json         parent id, model id, time created

and waits. An agent (any process: a coding agent, a human, a script) claims the request by
creating CLAIMED, works in its own scratch directory, and finishes by writing

        child.<ext>       the complete new source (only Evolve block bodies may differ)
        rationale.md      one paragraph: the idea, and its claimed operation bounds
        DONE              marker, written last

or GIVEUP (with a reason inside) if it has nothing to propose. The client turns child.<ext> into
BLOCK rewrites of the changed blocks, so the usual Proposal checks (§10) still apply.

`evolver queue <run-dir>` lists the requests; see also ADR 0006.
"""

from __future__ import annotations

import asyncio
import itertools
import json
import os
import time
from pathlib import Path

from .blocks import BlockError, parse_blocks
from .llm import LLMError, LLMRequest, LLMResponse

AGENT_INSTRUCTIONS = """\

# How to answer (you are a coding agent, not a chat model)
This section replaces the "Output format" above: you answer with files, not with edits in text.
You may read files, edit, compile and run commands. Work in a scratch directory of your own;
the Parent's full source is `{parent}` in this request directory, and the Problem directory
(build scripts, Evaluator stages, harness, background) is `{problem_dir}`.

1. Copy `{parent}` to your scratch directory and make ONE coherent improvement, changing only
   the bodies of Evolve blocks (never the EVOLVE-BLOCK marker lines or code outside blocks).
2. Check your change before answering, using the Problem's quick tools if it has them
   (see `{problem_dir}/AGENTS.md`).
3. Write the complete new source to `{child}` in this request directory, then `rationale.md`
   (one paragraph: the idea and why it should improve Fitness), then create an empty file `DONE`.
   If you cannot find an improvement, write the reason to `GIVEUP` instead.
"""

_counter = itertools.count()


class AgentDropClient:
    def __init__(self, problem_dir: str | os.PathLike, timeout_s: float = 3600, poll_s: float = 2.0,
                 queue_dir: str | os.PathLike | None = None, ext: str | None = None):
        self.problem_dir = Path(problem_dir).resolve()
        self.timeout_s = timeout_s
        self.poll_s = poll_s
        self.queue_dir = Path(queue_dir) if queue_dir else None
        self.ext = ext

    def attach(self, queue_dir: str | os.PathLike) -> None:
        """Called once the Run directory is known. Requests left by an earlier process are
        abandoned (the Controller re-samples after a resume), so they are marked STALE."""
        self.queue_dir = Path(queue_dir)
        self.queue_dir.mkdir(parents=True, exist_ok=True)
        for d in self.queue_dir.iterdir():
            if d.is_dir() and not (d / "DONE").exists() and not (d / "GIVEUP").exists() \
                    and not (d / "STALE").exists():
                (d / "STALE").write_text("abandoned: the evolver process that made it has exited\n")
                (d / "PENDING").unlink(missing_ok=True)

    def _ext(self) -> str:
        if self.ext:
            return self.ext
        for f in self.problem_dir.glob("problem.toml"):
            import tomllib
            src = tomllib.loads(f.read_text())["problem"]["source"]
            return Path(src).suffix.lstrip(".") or "txt"
        return "txt"

    async def complete(self, request: LLMRequest) -> LLMResponse:
        if self.queue_dir is None:
            raise LLMError("agent_drop backend has no queue directory (attach() not called)", "auth")
        if not request.parent_source:
            raise LLMError("agent_drop backend needs the Parent's source in the request", "other")
        t0 = time.monotonic()
        ext = self._ext()
        rid = f"{time.strftime('%Y%m%dT%H%M%S')}-{os.getpid()}-{next(_counter):05d}"
        d = self.queue_dir / rid
        d.mkdir(parents=True)
        parent_name, child_name = f"parent.{ext}", f"child.{ext}"
        (d / parent_name).write_text(request.parent_source)
        instr = AGENT_INSTRUCTIONS.format(parent=parent_name, child=child_name, problem_dir=self.problem_dir)
        (d / "prompt.md").write_text((request.system + "\n\n" if request.system else "")
                                     + request.user + "\n" + instr)
        (d / "meta.json").write_text(json.dumps({"parent_id": request.parent_id, "model": request.model_id,
                                                 "created": time.time()}))
        (d / "PENDING").write_text("")
        try:
            while True:
                if (d / "DONE").exists():
                    break
                if (d / "GIVEUP").exists():
                    raise LLMError(f"agent gave up: {(d / 'GIVEUP').read_text()[:500]}", "other")
                if time.monotonic() - t0 > self.timeout_s:
                    (d / "STALE").write_text("timed out\n")
                    raise LLMError(f"no agent answered request {rid} within {self.timeout_s:.0f} s", "other")
                await asyncio.sleep(self.poll_s)
        finally:
            (d / "PENDING").unlink(missing_ok=True)
        child_path = d / child_name
        if not child_path.exists():
            raise LLMError(f"request {rid}: DONE without {child_name}", "other")
        rationale = (d / "rationale.md").read_text() if (d / "rationale.md").exists() else ""
        text = to_block_rewrites(request.parent_source, child_path.read_text(), rationale)
        (d / "proposal.txt").write_text(text)
        return LLMResponse(text, 0, 0, 0, 0.0, time.monotonic() - t0)


def to_block_rewrites(parent: str, child: str, rationale: str) -> str:
    """Express `child` as BLOCK rewrites of `parent`'s changed Evolve blocks. Changes outside the
    blocks are not expressible, so the Proposal is rejected by the usual checks instead."""
    try:
        pb = {b.name: b.body for b in parse_blocks(parent)}
        cb = parse_blocks(child)
    except BlockError as e:
        return f"{rationale}\n\n(the agent's child has invalid Evolve blocks: {e})"
    parts = [rationale.strip(), ""]
    for b in cb:
        if b.name in pb and pb[b.name] != b.body:
            parts.append(f"<<<<<<< BLOCK {b.name}\n{b.body}{'' if b.body.endswith(chr(10)) else chr(10)}>>>>>>> BLOCK")
    # outside-block changes: compare the fixed text; if it differs, make the Proposal invalid
    def fixed(src: str) -> str:
        lines = src.splitlines(keepends=True)
        keep, skip = [], False
        for ln in lines:
            if "EVOLVE-BLOCK-START" in ln:
                keep.append(ln); skip = True; continue
            if "EVOLVE-BLOCK-END" in ln:
                skip = False
            if not skip:
                keep.append(ln)
        return "".join(keep)
    if fixed(parent) != fixed(child):
        return f"{rationale}\n\n(the agent changed code outside the Evolve blocks; no edits applied)"
    if len(parts) == 2:
        return f"{rationale}\n\n(the agent's child is identical to the Parent in every Evolve block)"
    return "\n".join(parts)


def list_requests(queue_dir: Path) -> list[dict]:
    out = []
    if not queue_dir.is_dir():
        return out
    for d in sorted(queue_dir.iterdir()):
        if not d.is_dir():
            continue
        state = next((s for s in ("DONE", "GIVEUP", "STALE", "CLAIMED", "PENDING") if (d / s).exists()), "?")
        out.append({"id": d.name, "state": state, "path": str(d)})
    return out
