# Engine

Minimal concurrent job engine, Python 3.13, stdlib only.

## Run

```
python -m engine.tests.unit.test_engine
```

or from this directory:

```
python tests\unit\test_engine.py
```

## API

- `Engine(workers=N)` — create a fixed worker pool.
- `submit(fn, name="")` → `Job`; `job.wait(timeout)` returns the result or raises.
- `cancel(job)` — best-effort cancel while pending.
- `stats()` — per-state counts.
- `wait_all(timeout)` — drain.
- `shutdown(drain=True, timeout=10)` — stop workers.

## Files

- `job_engine.py` — the whole engine.
- `tests/unit/test_engine.py` — unit tests.
