# For agents proposing changes

- Read `background/RULES.md` first. The `interface` stage enforces it mechanically.
- Self-check a candidate before answering: `bash <problem>/tools/quick.sh /path/to/your/sa.c`. It takes about a minute. It runs the interface rules, sanitized correctness on random texts and the 1M dev files, and prints ops/char and claim ratios per file.
- The official score also includes the 16M files, where recursion is deeper. Keep the claimed bounds valid for every input, not only for the dev files.
- Change only Evolve block bodies. Keep the skeleton and the signatures.
