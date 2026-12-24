# 1. Where the next signal lands

Each chain has seven IDs. One starts ready. Selecting it makes the next
one ready. After seven selections we're back at the start.

```text
        ┌─────────────────────────┐
        ▼                         │
        A → B → C → D → E → F → G ┘
```

There are 16,384 independent chains. The gap between a selection and its
publication leaves that chain briefly in flight. After all threads finish,
we drain the set and check that every chain has exactly its expected ID.

## Why the old stride stayed local

The original benchmark took IDs 16,384 allocations apart. It used the
densest selector to allocate from one large tree. On this layout,
successive steps changed the bit within a leaf. They never changed the
leaf. We called it *adversarial* before checking where the bits landed.

We kept that allocation order and rewired the successors. Let `P` be the
list of physical IDs in allocation order, `K = 16384`, `c` the chain number
and `s` the step from 0 to 6.

```text
same-leaf     column = c
cross-tree    column = (c + s) % K

both          row    = (column + s) % 7
              ID     = P[column + row * K]
```

At step zero both formulas give the old starting ID. For any step the
columns are a permutation. For each column the seven steps visit all
seven rows. That accounts for every allocated ID exactly once.

The third layout, `shuffled`, swaps IDs within each later step using
seed 97131. A swap must keep both adjacent edges across tree boundaries.
This checks whether the regular stride alone explains the slowdown.

| Layout | Changes of ID | Changes of 64-ID leaf | Changes of 512-ID tree |
|---|---:|---:|---:|
| Same leaf | 114,688 | 0 | 0 |
| Cross tree | 114,688 | 114,688 | 114,688 |
| Shuffled | 114,688 | 114,688 | 114,688 |

[Setup](../benchmark/cycles.cpp) checks every edge, including the return
to step zero. ST selects from a set of 64-ID or 512-ID trees. The larger
placement tree only supplies the ID permutation. WC uses its own allocator.

[Next — Why eight selectors slow down](02-contention.md)
