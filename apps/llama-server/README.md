# LLaMA-server stats

Generation speed, load and models of a [llama.cpp](https://github.com/ggml-org/llama.cpp)
server, `llama-server`, in router mode or with a single model. Requires Perinkpheral OS
0.2.2 or later.

## Screens

Hold UP/DOWN to switch among three screens.

1. **Now.** A busy loaded model, or else an idle one: its name, its generation speed in tokens per
   second (TPS), 0 when it is not working, the requests running and queued. A model that generated since the
   last refresh counts as busy, even between two requests. Below, the speed over the last 45
   refresh intervals, with the scale top on the right and the interval's ends under it.
   Idle time and gaps in the readings break the line. OK refreshes.
2. **Models.** Every model of the router, loaded ones first: busy, idle, loading,
   sleeping, downloading, then the rest by name. A row shows the name, the
   quantization and the memory the model takes on the first device, and on the right
   the speed of a busy model or the state of one that is not unloaded. UP and DOWN
   select a model; OK opens its details:
   - owner, quantization and memory;
   - speed (0 when not working), running requests and the share of prompt tokens served from the cache;
   - tokens generated, prompt tokens and the share of draft tokens accepted.

   UP and DOWN go to the previous and next model there; BACK returns to the list. An
   unloaded model shows its state alone.
3. **Totals.** Tokens generated, prompt tokens, the prompt cache share and the draft
   acceptance, summed over the loaded models since each was loaded. OK refreshes.

## Requests

A refresh asks `GET /models`, then `GET /metrics?model=<id>&autoload=false` for each
loaded model, at most eight. Neither request loads, wakes or unloads a model:
`/models` lists the router's models without starting them, and `autoload=false` makes
the router refuse metrics of a model that is not in memory. The application never asks
`/slots`, `/props` or a completion.

The speed is the tokens generated per second of generation between two readings,
from `llamacpp:tokens_predicted_total` and `llamacpp:tokens_predicted_seconds_total`.
The server counts a request when it ends: while a long request runs, the last measured
speed stays, and before any measurement the server's `llamacpp:predicted_tokens_seconds`
stands in.

A `/metrics` request does not reset a model's idle timer: a model started with
`--sleep-idle-seconds` still goes to sleep while it is polled.

Each `/metrics` request resets the averaging window of llama.cpp's gauges
(`predicted_tokens_seconds`, `prompt_tokens_seconds`). Another Prometheus scraper of the
same server then averages over a shorter window.

## Settings

- **Server**: the server's address, such as `http://192.168.1.10:8080`.
- **API key**: sent as `Authorization: Bearer` when set, for a server started with
  `--api-key`.
- **Refresh**: 1 min (default), 5 min or 15 min.

The server needs `--metrics`. Without it, a loaded model shows `-` in place of its speed.

## Storage

The list, the last readings and the chart are kept in one file, written when they
change. A refused write shows Storage error in the header.
