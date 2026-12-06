"""Build the development corpus used during evolution (deterministic).

Real text comes from a pinned CPython checkout (English = reStructuredText docs, sources = C code);
the rest is generated. The official benchmark (Pizza&Chili, Silesia) is fetched separately by
corpus/fetch_official.sh on the benchmark machine.

    python3 corpus/make_dev.py            # writes corpus/data/dev/<family>.<1M|16M>
"""
import os
import random
import subprocess
from pathlib import Path

HERE = Path(__file__).resolve().parent
SRC = HERE / "src"
OUT = HERE / "data" / "dev"
CPYTHON = ("https://github.com/python/cpython", "c76d734c1dbcce724cb570a541688406c28ad347")
SIZES = {"1M": 1 << 20, "16M": 16 << 20}


def cpython() -> Path:
    d = SRC / "cpython"
    if not d.exists():
        SRC.mkdir(parents=True, exist_ok=True)
        subprocess.run(["git", "clone", "-q", "--filter=blob:none", CPYTHON[0], str(d)], check=True)
    head = subprocess.run(["git", "-C", str(d), "rev-parse", "HEAD"], capture_output=True, text=True).stdout.strip()
    if head != CPYTHON[1]:
        subprocess.run(["git", "-C", str(d), "fetch", "-q", "--depth", "1", "origin", CPYTHON[1]], check=True)
        subprocess.run(["git", "-C", str(d), "-c", "advice.detachedHead=false", "checkout", "-q", CPYTHON[1]], check=True)
    return d


def concat(root: Path, suffixes, limit: int) -> bytes:
    files = sorted(p for p in root.rglob("*") if p.suffix in suffixes and p.is_file())
    out = bytearray()
    for p in files:
        out += p.read_bytes()
        if len(out) >= limit:
            break
    return bytes(out)


def markov(alphabet: bytes, order: int, n: int, seed: int) -> bytes:
    rng = random.Random(seed)
    table = {}
    out = bytearray(rng.choice(alphabet) for _ in range(order))
    for _ in range(n - order):
        ctx = bytes(out[-order:])
        w = table.get(ctx)
        if w is None:
            w = table[ctx] = [rng.random() ** 3 for _ in alphabet]
        out.append(rng.choices(alphabet, w)[0])
    return bytes(out)


def repetitive(base: bytes, n: int, seed: int, rate: float = 0.001) -> bytes:
    """Many near-copies of one base document (like versioned collections)."""
    rng = random.Random(seed)
    out = bytearray()
    doc = bytearray(base)
    while len(out) < n:
        for _ in range(max(1, int(len(doc) * rate))):
            k = rng.randrange(len(doc))
            op = rng.random()
            if op < 0.6:
                doc[k] = rng.randrange(32, 127)
            elif op < 0.8:
                del doc[k]
            else:
                doc.insert(k, rng.randrange(32, 127))
        out += doc
    return bytes(out[:n])


def fibonacci(n: int) -> bytes:
    a, b = b"a", b"ab"
    while len(b) < n:
        a, b = b, b + a
    return b[:n]


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    big = max(SIZES.values())
    py = cpython()
    rng = random.Random(2026)
    english = concat(py, {".rst", ".txt"}, big)
    families = {
        "english": english,
        "sources": concat(py, {".c", ".h"}, big),
        "dna": markov(b"ACGT", 6, big, 1),
        "proteins": markov(b"ACDEFGHIKLMNPQRSTVWY", 2, big, 2),
        "repetitive": repetitive(english[:200_000], big, 3),
        "rand4": bytes(rng.choice(b"ACGT") for _ in range(big)),
        "rand256": rng.randbytes(big),
        "fibonacci": fibonacci(big),
        "unary": b"a" * big,
    }
    for name, data in families.items():
        assert len(data) >= big, (name, len(data))
        for tag, size in SIZES.items():
            (OUT / f"{name}.{tag}").write_bytes(data[:size])
    print(f"wrote {len(families) * len(SIZES)} files to {OUT}")


if __name__ == "__main__":
    main()
