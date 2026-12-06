# DC-v in brief

**Difference cover.** A difference cover D modulo v is a set such that every residue is a difference of two members of D. This code uses D3 = {1, 2}, D7 = {1, 2, 4} and D13 = {1, 2, 4, 10}. For any i and j, `l = dl[(i mod v)*v + (j mod v)] < v` is the least l with i+l and j+l both in the sample. Suffixes i and j therefore compare by their first l characters, then by the ranks of the sample suffixes i+l and j+l.

**Sample.** The sample positions are i with i mod v in D, up to `last[b]` for each block b. `last[b]` is the first position of that residue at or after n - v + 1. Its v-tuple is the only one in its block that contains the terminator 0. That makes the names of different blocks' ends unique, so the reduced string's suffixes never compare across block boundaries.

**Recursion.** When the names repeat, R (the names, block by block) is suffix-sorted recursively. Its alphabet is 1..names. The recursion depth is O(log n), and the sizes shrink by a factor of |D|/v (2/3, 3/7 or 4/13).

**Residue classes.** For residue r, d = dr[r] is the least l with r+l in D. Class r is sorted by (T[i..i+d), rank(i+d)):
- the sample-ordered list gives the rank order;
- then d stable passes over the characters;
- suffixes shorter than d (i + d > last) need no rank and go first.

**Merge.** The v sorted classes are merged with the comparator above.

The skeleton is in src/sa.c below the kernels; read it.
