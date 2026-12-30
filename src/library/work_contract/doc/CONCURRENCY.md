# Work Contract concurrency model

The group owns the callables. The group and its handles share a
[reference-counted state](../work_contract_shared_state.h) with two signal sets.
`available_` supplies free slots to creators. `signalSet_` supplies work and
release requests to executors. Each slot has one atomic 64-bit word.

```text
| generation (48 bits) | reserved (13 bits) | R | E | S |
```

`S` requests service, `E` marks execution and `R` requests terminal release.
An idle contract and a free slot both have zero flags. Only a free slot
can be selected from `available_`. Creation rotates the starting tree, skips
full trees, and uses the [densest selector](../../signal_tree/doc/README.md#selection-order)
within the first tree with a free slot. Execution uses the default selector.

## State transitions

[`schedule()`](../work_contract_shared_state.h) first tries one strong compare-and-exchange
(CAS) on the slot word, including the handle’s generation. On success, a caller
that found the slot idle publishes the signal. A generation mismatch ends the call.

If another thread changes the flags before that CAS, the caller performs an
acquire-release `fetch_add(0)`. This publishes the caller’s preceding writes
even when a pending request already covers the call. The value returned by
the zero-add determines the remaining work.

- **Executing (`E`).** Try once to set `S`. If the worker has finished, the
  failed CAS supplies the new state, which may now be idle.
- **Idle.** Try once to set `S` and publish on success. For the same generation
  to leave idle since the zero-add, another request must already have scheduled
  work or requested release.
- **Scheduled, releasing, or a different generation.** Return. Every CAS that
  changes flags compares the full generation and flags together.

This bounds the slot update to three strong CAS attempts and one zero-add.
Signal Tree publication is a separate step. `release()` retries a conflicting
flag update while the generation matches and `R` is clear. Only the call
that sets `R` returns true.

| Event | Before | After | Who publishes the next signal? |
|---|---|---|---|
| Schedule idle | 0 | S | Caller |
| Repeat schedule | S | S | Original publisher |
| Schedule during work | E or ES | ES | Executing worker at exit |
| Release idle | 0 | RS | Caller |
| Release pending work | S | RS | Original publisher |
| Release during work | E or ES | RES | Executing worker at exit |
| Select work | S | E | — |
| Finish work | E | 0 | — |
| Finish with request | ES or RES | S or RS | Executing worker |
| Select release | RS | RE | — |
| Erase | RE or RES | 0, next generation | Finalizing worker returns the slot to `available_` |

In [`process_contract`](../work_contract_group.h), incrementing the word carries
`S` into `E` while preserving `R` and the generation. A worker that observes
`R` finalizes the contract. Later requests cannot clear `R` or revive work.

## Why invocations cannot overlap

A requester publishes only when it finds both `S` and `E` clear.
One worker clears that signal. Between selection and the increment,
`S` remains set, so another request cannot publish a duplicate.

During work, requests set `S` and leave publication to the worker.
The worker owns the set `E` bit and clears it with `fetch_sub(execute_flag)`. The atomic modification order
determines who handles a request racing that operation.

- **Request first.** The worker sees `S` in the previous value and signals
  after the callback returns.
- **Worker first.** An idle slot can be signaled by the requester. If
  another request has already set `S`, that request owns publication.

Scope guards clear `E` on work exit and erase the slot on finalization,
including exception paths. A release handler can throw without leaving a
slot permanently occupied.

## When a publisher pauses

Setting `S` and publishing the ID to Signal Tree are separate steps. If a
producer sets `S` on an idle contract and pauses before publication, a
second producer can call `schedule()` and return. Its request coalesces
with the first. Workers can select that contract only once the first
producer publishes the ID.

The same dependency applies when a worker clears `E` with a request
pending. That worker must publish the follow-up. Both polling and blocking
workers depend on publication, even on [dedicated cores](../../../../README.md#polling-and-blocking).

## Visibility and reuse

[Signal Tree publication](../../signal_tree/doc/README.md#publication-ordering)
orders writes before `set()` with reads after selection of that ID.
This transfers the non-atomic callable from creator to worker. Scheduling
and release use acquire-release CAS, with acquire loads and failure ordering.
When scheduling requests coalesce after the zero-add, subsequent slot RMWs
carry its release through to the worker’s acquiring increment. Its acquire-release
clear of `E` orders completion with the next request or republication.

Erasure destroys the callables, stores the next generation with release
ordering, then publishes the free slot. The next creator selects that slot
and reads its generation with acquire ordering. A stale handle cannot
schedule or release a later occupant unless the 48-bit generation wraps after
`2^48` increments of that slot.

## Caller obligations

| Operation | Rule |
|---|---|
| Create and execute | Multiple threads may use a live group. Synchronize data shared across contracts. |
| Schedule | Multiple producers may share a stable handle. A stale generation is ignored. Never schedule through an empty or moved-from handle. |
| Release, move or destroy a handle | Exclude concurrent use of that handle object. Separate requests from a running callback are supported. |
| Inspect a handle | `is_valid()` reports a momentary generation match. It cannot keep a slot alive. |
| Self-schedule, self-release or read the current ID | Call from the work function. Nested execution restores the previous thread-local context. |
| Stop | Quiesce producers, callbacks and pending work. Only idle blocking waits may overlap stop. Start no new group operations afterward. |
| Destroy the group | Join all threads that access it first. Outstanding handles retain shared state and become invalid. |

[Usage and shutdown](INTRODUCTION.md) · [Tests](TESTING.md)
