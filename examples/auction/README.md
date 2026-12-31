# A turn-based game with private state

Two players bid 1 to 9 points for a single item. Higher wins. A tie is a draw.
The first bid stays hidden until the other player commits.

## Play a round

From the repository root, build and test the example, then start a local server.

```sh
make auction
build/multiplayer/auction server 7778
```

In a second terminal, bid 7.

```sh
build/multiplayer/auction bid 7778 7
```

The bidder sees `mine: 7` and `other: 0`. In a third terminal, bid 3 within
30 seconds.

```sh
build/multiplayer/auction bid 7778 3
```

Both clients now see the two bids and `winner: 1`. A draw has `settled: true`
and `winner: 0`. Both clients exit. The seats become available again after
ten seconds. Use Ctrl-C to stop the server.

## Change the rules

[The server](main.blood) calls the same `net.serve` as [Arena](../arena/main.blood).
The game supplies its own state, command and three functions in [game.blood](game.blood).

| Function | Decision |
| --- | --- |
| `decode` | Is this command legal for this player? Reject an invalid price or a second bid before consuming the sequence number. |
| `step` | What changes this tick? Apply both bids together. Keep a disconnected player's bid until the seat expires. |
| `visible` | What may this player learn? Build a fresh hand for that seat. Send the other amount only after both bids arrive. |

The network clock runs at 10 Hz. The auction advances when players act.
A reconnect within the grace period preserves the pending bid. After expiry,
a replacement gets an empty seat. When a settled player expires the table resets.

To try a different game, change the higher-bid rule in `visible` to award
the item to the lower bidder. Update the expected winner in
[the tests](game_tests.blood) and rerun `make auction`. The transport and both
clients can stay unchanged. For a rule that changes balances or awards items,
record the result once in `step` and read it in `visible`. A view can be
requested many times.

See the [hosting guide](../../docs/hosting.md) for private remote playtests.
