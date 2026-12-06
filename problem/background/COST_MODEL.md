# Cost model and Fitness

- **Operation**: one load or one store of one array element of at most 32 bits, through `LD` / `ST`. Arithmetic, comparisons and branches on values in local variables are free in this model. They are still measured by the secondary Score `ir_per_char` (instructions executed, from Cachegrind), which is a Feature, so do not trade huge amounts of arithmetic for small savings in memory operations.
- **ops_per_char**: total operations (the frozen skeleton included) divided by n, as a geometric mean over 18 dev files. There are 9 families (english, C sources, dna, proteins, repetitive, iid over 4 and over 256 symbols, Fibonacci word, unary), each at 1 MiB and 16 MiB.
- **Fitness** = ops_per_char × (1 + 0.01 × (kernels without a claim + kernels with a loose claim)). Lower is better.
- **Where the operations go in the seed (v = 3, random bytes)**: about 116 ops/char in total. sort_sample takes 39, name_sample 9, sort_class 13 and merge 48. Repetitive texts recurse about 12 levels deep and need about 213 ops/char.

Ideas that usually pay off in this model:
- fewer radix passes, for example by sorting pairs or triples of small characters in one pass;
- avoiding the copy back after an odd number of passes;
- fusing naming with the last radix pass;
- a better merge, for example a loser tree, or exploiting the fact that, in DC3, residue 0 needs to be compared only once against the merged sample;
- cheaper rank lookups (`ridx` costs 2 loads);
- choosing v per recursion level;
- reusing buffers, which saves the stores spent initialising count arrays.
