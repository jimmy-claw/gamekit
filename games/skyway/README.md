# Skyway

An 8-bit stunt racer on [gamekit](../../README.md). The track is a raised road in the sky,
made from the game seed, so every race is a new one: hard bends (some without rails), crests
that throw you in the air, ramps over gaps, rollers, drops and narrow bridges.

- **Relay gates**: 8 a lap. Each one stamps your run, and a stamp counts once your machine has
  proven it (proof of work). Collect 24 stamps to finish: 3 laps, if you never lose one.
- **Crashes**: fall off an edge without rails, land short of a gap or land too hard, and the
  crane puts you back at the last gate (2.5 s). You lose the stamps not yet proven, and the car
  takes damage. The race goes on until you have all the stamps.
- **Damage**: crashes, hard landings and scraping the rails crack the car (it gets a little
  slower). At 100 % it's a wreck and the race is over. Lift off before the big jumps: a slower
  take-off is a softer landing, but too slow and you won't clear the gap.
- **Boosters and obstacles** (rules 4: about 14 a lap, mostly obstacles; the HUD names the next one ahead): good practice helps, bad practice hurts, and each tells
  you why when you hit it. Boosters: *run your own node* (nitro), *end-to-end encryption*
  (shield: no damage, obstacles can't bite), *keys backed up offline* (repair). Obstacles: *a
  reused password* (oil: you slide), *one central server* (a roadblock), *a tracking pixel*
  (slower for a while), *a phishing link* (steering swapped for a while). They're placed from
  the seed, come back every lap, and you can jump over them.
- **Signs**: yellow chevrons on the outside of hard bends; red warning triangles before a ramp;
  yellow and black edges where there are no rails.

A race takes about two minutes (a win needs at least 90 s; the race ends at 10 min).

| Path | What |
|---|---|
| `core/` | `skyway_core` Basecamp module: the rules (`src/skyway.*`) and its module surface (`src/skyway_host.*`, on `gk::Host`) and the Basecamp module that forwards to it (`src/skyway_core_impl.*`); `gk/` is the vendored SDK |
| `core/test/run.sh` | bot races on the test kit: replay/tamper checks, a claim through the gifter's check, the module surface |
| `ui/` | `skyway` Basecamp view (QML, on the vendored `GameShell.qml`): a 320x200 pseudo-3D picture scaled up without smoothing |
| `core/test/bot.*` | the look-ahead driver (tests; `BOT=1 sdk/harness/render.sh games/skyway ...` screenshots) |
| `verifier/` | the rules as a WASM verifier (`build.sh`) and recorded races (`vectors.json`) |

↑/W gas, ↓/S/Space brake, ←→/AD steer, P pause, Esc give up.
