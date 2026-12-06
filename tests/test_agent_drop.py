"""agent_drop backend: an 'agent' thread answers queued requests with full child sources."""

import asyncio
import threading
import time
from pathlib import Path

from evolver.agent_drop import AgentDropClient, list_requests, to_block_rewrites
from evolver.config import load_config
from evolver.controller import Controller
from evolver.proposal import apply_proposal

PARENT = "# head\n# EVOLVE-BLOCK-START main\nvalue = \"x\"\n# EVOLVE-BLOCK-END\nprint(value)\n"


def test_to_block_rewrites_roundtrip():
    child = PARENT.replace('"x"', '"xx"')
    text = to_block_rewrites(PARENT, child, "more x")
    assert apply_proposal(PARENT, text).source == child


def test_outside_change_is_rejected():
    child = PARENT.replace("print(value)", "print(value, 1)")
    text = to_block_rewrites(PARENT, child, "sneaky")
    try:
        apply_proposal(PARENT, text)
    except Exception:
        return
    raise AssertionError("change outside Evolve blocks was accepted")


def _agent(queue: Path, stop: threading.Event):
    k = 2
    while not stop.is_set():
        for r in list_requests(queue):
            if r["state"] != "PENDING":
                continue
            d = Path(r["path"])
            (d / "CLAIMED").write_text("")
            parent = (d / "parent.py").read_text()
            assert "How to answer" in (d / "prompt.md").read_text()
            (d / "child.py").write_text(parent.replace('value = "', 'value = "' + "x" * k, 1))
            k += 1
            (d / "rationale.md").write_text("add x")
            (d / "DONE").write_text("")
        time.sleep(0.02)


def test_run_with_agent_drop(toy):
    p = toy(max_evals=4)
    cfg = load_config(p)
    client = AgentDropClient(p, timeout_s=30, poll_s=0.02)
    ctl = Controller.create(cfg, p.parent / "runs", client, None)
    client.attach(ctl.run_dir / "agent-queue")
    stop = threading.Event()
    t = threading.Thread(target=_agent, args=(ctl.run_dir / "agent-queue", stop), daemon=True)
    t.start()
    try:
        status = asyncio.run(ctl.run(install_signals=False))
    finally:
        stop.set()
        t.join()
    ctl.store.close()
    assert status == "completed"
    assert ctl.db.best.scores["xcount"].value > 1
    states = {r["state"] for r in list_requests(ctl.run_dir / "agent-queue")}
    assert "DONE" in states


def test_attach_marks_leftovers_stale(tmp_path):
    q = tmp_path / "agent-queue" / "old"
    q.mkdir(parents=True)
    (q / "PENDING").write_text("")
    AgentDropClient(tmp_path).attach(tmp_path / "agent-queue")
    assert [r["state"] for r in list_requests(tmp_path / "agent-queue")] == ["STALE"]


def test_locked_config_with_boundaries_reloads(toy):
    """Regression: a Feature with `boundaries` got a default `intervals` written into the locked
    config, which then failed to load ('give intervals or boundaries, not both')."""
    from evolver.config import resolve, build_config
    p = toy(max_evals=1)
    cfg = load_config(p)
    raw = dict(cfg.raw)
    raw["features"] = [{"name": "f", "source": "score:xcount", "boundaries": [2.0, 4.0]}]
    first = build_config(p, resolve(raw))
    build_config(p, resolve(dict(first.raw)))   # reloading the result must not raise
