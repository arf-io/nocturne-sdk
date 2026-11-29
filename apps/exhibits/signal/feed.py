"""Signal Desk: the feed. A feed only ever sends scene commands, so it reads
the same in every language: build some JSON, hand it to the scene."""
from kit import nk_noise

import nocturne.numeric as numeric

COLORS = ["#647795", "#af88bb", "#69a9a5", "#b89477", "#7f73ad", "#647795"]


class State:
    last_feed = 0


def open(scene: object) -> State:
    return State()


def feed(scene: object, now_us: int, state: State) -> None:
    if state.last_feed and now_us - state.last_feed < 90000:
        return
    state.last_feed = now_us
    t = now_us / 1e6

    # A rolling window of throughput: 72 samples of layered noise.
    samples = []
    for i in range(72):
        x = t * 0.9 + i * 0.11
        y = 6.0 + 3.2 * nk_noise(x, 0.0, 0.0) + 1.6 * nk_noise(x * 3.1, 4.0, 0.0) + 0.5 * numeric.sin(x * 2.0)
        samples.append('{"x":%d,"y":%.3f}' % (i, y))
    wave = ",".join(samples)

    bars = ",".join('{"y":%.2f,"color":"%s"}' % (2.0 + 7.0 * nk_noise(t * 0.35 + i * 1.7, i * 3.3, 0.0), COLORS[i])
                    for i in range(6))

    latency = 96.0 + 60.0 * nk_noise(t * 0.5, 9.0, 0.0)
    load = int(35.0 + 55.0 * nk_noise(t * 0.2, 2.0, 0.0))
    scene.command(
        '[{"op":"plot","id":"wave","data":[%s]},'
        '{"op":"plot","id":"bars","data":[%s]},'
        '{"op":"digits","id":"lat","value":%d},'
        '{"op":"progress","id":"load","value":%d},'
        '{"op":"label","id":"hint","text":"capacity %d%%   \\u00b7   p50 %.1f ms"}]'
        % (wave, bars, int(latency * 10.0), load, load, latency))
