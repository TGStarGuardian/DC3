"""Print the agent prompt for every PENDING, unclaimed request of a Run (one JSON per line).
    python3 scripts/agent_requests.py runs/<run-id>
The prompt text is scripts/agent_prompt.md with the request's paths filled in; it is the same for
every request, so the only steering the agents get is the evolver's own prompt."""
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
tmpl = (ROOT / "scripts" / "agent_prompt.md").read_text()
q = Path(sys.argv[1]).resolve() / "agent-queue"
for d in sorted(q.iterdir()) if q.is_dir() else []:
    if (d / "PENDING").exists() and not any((d / m).exists() for m in ("CLAIMED", "DONE", "GIVEUP", "STALE")):
        rid = d.name.rsplit("-", 1)[-1]
        print(json.dumps({"id": d.name, "prompt": tmpl.replace("{REQ}", str(d)).replace("{ROOT}", str(ROOT))
                          .replace("{SCRATCH}", f"/tmp/agent-{d.parent.parent.name[-8:]}-{rid}")}))
