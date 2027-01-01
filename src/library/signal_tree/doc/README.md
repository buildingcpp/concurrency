# Signal Tree

Signal Tree tracks readiness by ID. A producer sets a bit. A consumer
selects and clears one bit and receives its ID. The caller defines what
the ID represents and when it may be signaled again.

```cpp
#include <library/signal_tree.h>
#include <cassert>

int main()
{
    using namespace bcpp::concurrency;
    signal_set signals{1024};
    signal_id hint{0};
    signal_id inbox{17};

    auto first = signals.set(inbox);
    auto second = signals.set(inbox);
    auto selected = signals.select(hint);
    auto next = signals.select(hint);

    assert(first && !second);
    assert(selected == inbox && !next.valid());
}
```

`signal_set::set(id)` returns true when it changes a clear bit to one.
Duplicates and invalid or out-of-range IDs return false. Only one selector
can clear a given publication. Once the bit is clear, a producer can set
it again even while the previous consumer is still working.

## What a ready ID means

| Library using Signal Tree | A set bit means | What the library adds |
|---|---|---|
| [Work Contract](../../work_contract/doc/CONCURRENCY.md) | A contract needs service. | Serializes invocations of that contract and gives release precedence over pending work. |
| [Buffer Pool](https://github.com/buildingcpp/buffer_pool/blob/main/DESIGN.md#availability-tracking) | A buffer is available. | Maps the ID to a buffer and defines how callers acquire and return it. |

In Buffer Pool's [process handoff example](https://github.com/buildingcpp/buffer_pool/blob/main/src/executable/examples/05_process_handoff.cpp),
the parent calls `pop()`, writes to the buffer and passes its index to the
child. The child resolves the index in its own mapping, reads the data and
calls `push(index)`. **The buffer changes owners while its bit stays clear.**

Trace [how the pool uses Signal Tree](https://github.com/buildingcpp/buffer_pool/blob/main/src/library/buffer_pool/buffer_pool.cpp).
Selection clears the bit and returning the buffer sets it again. Signal Tree
provides [publication ordering](#publication-ordering) between a return and
the next successful acquisition. The application synchronizes the direct
handoff and ensures that only the owner returns the buffer. It can add
ownership checks when their cost is justified.

## Publication and reservation

**The root counts available selections. The leaf identifies the signal.**
Each physical tree has its own root. In a [multi-level tree](../signal_tree.h)
the two operations travel in opposite directions.

- `set(id)` changes a leaf bit from zero to one, then increments a counter
  at each level on the way up. **Only the root increment adds a selection
  to the tree.** A duplicate encounters the bit already set and adds nothing,
  even while the first call is still on its way to the root.
- `select(hint)` decrements a root counter to reserve one selection in
  that subtree. The reservation immediately removes one available selection.
  The selector chooses the ID when it clears a bit at the leaf.

`tree.empty()` returns true when the root has no unreserved work. A
partial `set` alone cannot make an empty tree nonempty.

A selector that can already reach the leaf may take a partially published
bit. Consider IDs 0 and 1 in the same leaf and a starting hint of 0.

| Operation | Available selections | Bits set in the leaf |
|---|---:|---|
| `set(1)` completes | 1 | 1 |
| A reserves the last selection and pauses | 0 | 1 |
| `set(0)` writes the leaf bit and pauses | 0 | 0, 1 |
| B selects and returns invalid | 0 | 0, 1 |
| A follows its reserved path and takes 0 | 0 | 1 |
| `set(0)` reaches the root | 1 | 1 |
| The next selector takes 1 | 0 | — |

The root increment accounts for the remaining selection even though A
already took 0. The following balance holds across the steps above.

```text
number of set leaf bits = sum of root counters
                        + publications between leaf and root
                        + reservations between root and leaf
```

At depth zero the leaf is the root. A successful update changes the bit
and availability together. At any depth, repeated `signal_set::select` calls
drain a stable population exactly once per ID. Under concurrency, an
invalid poll means the scan claimed nothing. It provides no snapshot of
all trees or individual leaf bits.

### Publication ordering

The producer's leaf `fetch_or` uses release ordering. The consumer's
successful `fetch_and` uses acquire-release ordering on that same word.
Intervening modifications are atomic read-modify-write operations, preserving
the release sequence. Writes sequenced before raising a bit are visible to
the consumer that clears it. The application still controls concurrent
payload access and lifetime.

## Selection order

Pass a `signal_id` by reference to `signal_set::select`. Reusing the updated
hint continues the traversal on the next call. A miss invalidates the hint.
Invalid and out-of-range hints start at zero.

When each selection publishes its successor in another physical tree, workers
following their hints can converge on the same roots. With eight workers and
512 IDs per tree, starting each worker in a preferred range raised throughput
from 24.1 to 307.2 million select/set pairs per second in the
[cross-tree benchmark](../../../../research/scheduling_locality/results/README.md#selection-policy).
If you use preferred ranges, measure how long ready work waits when the
[worker for a range pauses](../../../../research/scheduling_locality/results/service-delay.md).

- `signal_set<0>` scans in circular numeric order for a stable population.
  It revisits the starting leaf if the scan began partway through it.
- At greater depths [the default selector](../fairness_selector.h) prefers
  nonempty halves along the hinted path. With 0 and 128 ready, hint 64
  favors the half containing 0–127, so 0 wins. Once a selector reserves
  a child, it finishes there even if it has to wrap.
- [`densest_child_selector`](../densest_child_selector.h) recursively chooses
  the half with the larger total, breaking ties to the left. With child
  counts `[2,2,0,0,3,0,0,0]` it chooses child 0. Include
  `<library/signal_tree/densest_child_selector.h>` to use this policy.

The [selector tests](../../../test/signal_tree/signal_tree_test.cpp) cover both
examples. Neither policy guarantees equal service for activities that
move between IDs.

### Custom selectors

`select<Policy>(hint)` calls the policy at each branch. Return an index
in `[0, Traits::lanes_per_node)` whose count in the supplied word is
nonzero. At level one, each lane is 8 bits wide. Returning index 8
causes the tree to evaluate `1ull << 64`, which is undefined behavior
when `unsigned long long` is 64 bits wide. Choosing an empty lane can
borrow from a neighboring counter during subtraction.

The [selector concept](../selector_concept.h) checks the operations used at
the requested depth, including their `noexcept` guarantees. When the
[root check](../validation/selector.h) can run at compile time, it tries
every nonempty combination of children with one signal per occupied
child and a hint at the start of each child. The policy must also handle
larger counts, other hints and any state it carries down the tree.

## Capacity and storage

`signal_set signals{n}` uses the default Signal Tree depth (currently 1). It rounds up to whole trees,
with a minimum of one. Valid IDs run from zero through `signals.max()`.
Each node holds a 64-bit atomic aligned to 64 bytes.

All signal sets are noncopyable. Nonblocking sets and process-shared
blocking sets support moves. After a move, only destroy the source or
move-assign a new value to it. Its span can still refer to the same trees
as the destination, so `source.select(hint)` can consume the destination's
work. Accessing those trees after their lifetime ends is undefined behavior.

| Depth | IDs per tree | Bytes per ID at full capacity |
|---:|---:|---:|
| 0 | 64 | 1.000 |
| 1 | 512 | 1.125 |
| 2 | 2,048 | 1.156 |
| 3 | 8,192 | 1.164 |
| 4 | 32,768 | 1.166 |
| 5 | 131,072 | 1.167 |
| 6 | 262,144 | 1.167 |
| 7 | 524,288 | 1.167 |
| 8 | 1,048,576 | 1.167 |

These figures count tree nodes only. Shallow trees shorten the path to a
leaf. Deeper trees let an empty-root check skip more IDs.

Direct use of `signal_tree tree;` deduces `signal_tree<default_signal_tree_traits>`.
Supply in-range IDs to `tree.set()`. A standalone leaf with
`signal_tree_traits<0, signal_tree_wrap_policy::no_wrap>` can miss when
all ready IDs precede the hint. Multi-level trees require `wrap` because a
selector that reserves a child must finish its selection there.

| Direct tree call | Result | `transition_` |
|---|---|---|
| `tree.set(id)` | `setSuccessful_` is true for a newly raised bit | `set_transition::transitioned_from_empty` when the root goes from zero to one available signal |
| `tree.select(hint)` | `signal_` is the selected ID or invalid on a miss | `select_transition::transitioned_to_empty` when the selector reserves the last available signal |

All other cases, including duplicates and misses, report `none`. The
transition describes what the call did at the root. Another thread can
change the root before the call returns.

## Waiting and shared storage

For [low-latency polling](../../../../README.md#polling-and-blocking), run
`select(hint)` in a loop on a dedicated core. The default nonblocking set
skips wakeup accounting entirely. If a producer sets the first bit in an
empty multi-level tree and pauses before [updating the root](#publication-and-reservation),
a poll can still find the tree empty. Polling also works with trees in shared memory.

The third `signal_set` template argument is `bcpp::interprocess_mode`, defined
in `<include/interprocess_mode.h>`. With `interprocess_mode::process_private`
(the default), a blocking set keeps its wait state in the local process.
The `shared_signal_set` alias selects `interprocess_mode::process_shared`.
The caller maps the same backing storage for the trees and, when blocking,
the wait state. Each process can map that storage at a different virtual address.

For general-purpose applications, blocking mode lets idle workers sleep
without dedicating a core to each worker.

`signal_set<1, bcpp::synchronization_mode::blocking>` adds
`select(hint, timeout)`. It tries immediately. A positive timeout allows
waiting and retries until the deadline or `stop()`. A nonpositive timeout
makes one attempt.

`stop()` permanently disables waiting and wakes waiters. Ready signals
remain selectable. A racing select can return a signal or observe stop
and return invalid. Stop and join waiters before destroying the set.

### Wakeup accounting

Blocking sets increment the outstanding signal count **before** calling
`tree.set()` for a valid ID. A duplicate undoes that increment. Every
successful selection decrements the count, whether the caller used a
timeout or polled. A successful setter has no work left after publication.

Process-private sets keep one 64-byte aligned counter per physical tree.
Publishers and selectors update only the counter for the tree they use.
An idle selector holds the condition variable's mutex and registers on
each tree in turn. It sleeps only if all registrations succeed. A publisher
on a tree already checked must acquire the same mutex to wake the selector
before publishing. Process-shared blocking sets use one counter for the whole
set, so publishers and selectors on different trees still update the same
cache line.

The low 61 bits of [the state word](../signal_counter.h) hold the count.
The top bit records that one or more selectors may be waiting. A selector
can set that bit only while the count is zero. If a publisher increments
the count first, the selector yields and scans again. If the selector
registers first, the publisher wakes waiters before updating the tree.

The bit stays set through the wake. If A pauses after incrementing the
count but before notifying, B also sees the bit and can wake the waiters.
The count stays positive while the publishers clear the bit, preventing
new waiters from registering on that counter. A timeout or a partial scan
can leave wait bits set and cause extra notifications later.

The System futex (`<include/futex.h>`) compares the upper
32 bits of the same atomic word. Linux uses a shared futex. macOS targets
14.4 or later use the process-shared address wait and wake operations.
Two additional flags indicate a wake in progress and permanent
stop. A publisher sets the wake flag before calling the kernel and clears
both wake and wait flags afterwards. A process delayed between registration
and the system call can only sleep again if a selector has registered on
an idle set. The wait no longer depends on a sequence number.

A positive count can include a setter that has yet to reach the root, a
duplicate awaiting cancellation, or a selection in progress. During this
window every idle selector can keep yielding and retrying. A suspended
participant can extend that CPU use until it resumes, the deadline expires
or the caller stops waiting. A thread suspended while holding the private
wait mutex can delay other participants. There is no wake latency bound.

### External storage

The tree tracks readiness. The application owns the storage, the meaning
of each ID and any record of which thread or process owns a resource.
Supply a nonempty span of live trees and keep it alive through the last
operation. For blocking sets, all participants must use the same wakeup state.

- **Process-private.** Trees may already hold signals. Finish all pending
  operations and give the [constructor](../signal_set.h) exclusive access to
  the span. A blocking set allocates its counters at construction, even
  for one tree, and initializes each count from the corresponding root.
  This constructor can throw on allocation failure.
  After attachment, publish and select through that same blocking set.
- **Process-shared blocking (Linux and macOS 14.4+).** Place the trees and a `shared_state_type` in shared
  memory. Empty trees and a freshly constructed state are ready to use.
  Each process attaches with `set_type signals{trees, state}`. Attachment
  preserves the count, waiting flags and stop state.

### Initializing shared blocking state

For preloaded trees or a clean restart, one owner can initialize the
blocking state before allowing any process to attach.

```cpp
using set_type = bcpp::concurrency::shared_signal_set<1, bcpp::synchronization_mode::blocking>;
set_type::initialize_shared_state(trees, state);
```

**Exclusive access is required.** No setter, selector or waiter may still
be active or able to resume an earlier operation. The application must
ensure that the trees are internally consistent and synchronize startup
of the participating processes. See the
[fork example](../../../test/signal_tree/process_shared_signal_set_test.cpp).

Initialization reads one root per tree. At depth zero it counts set bits.
At greater depths it sums the root's child counters. It replaces the
blocking count and clears the wait, wake and stop flags. All tree nodes
remain unchanged.

If a process exits midway through a tree update, a root can disagree with
its leaves. The application must resolve any outstanding ownership and
provide consistent trees before initialization. Signal Tree has no record
of the failed process or of work it may have completed. When upgrading,
use compatible tree storage and construct a new blocking state for the
new protocol.

[Tests and benchmarks](TESTING.md) · [Open design questions](FUTURE_WORK.md)

[C++Now 2026 talk](https://youtu.be/ZRd_XN3LGxo) ·
[Slides](slides/Signal%20Trees_%20A%20Deep%20Dive%20into%20a%20High-Performance%20Alternative%20to%20Queue-Based%20Task%20Scheduling.pdf)
