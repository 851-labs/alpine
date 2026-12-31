# Host an Alpine game

Start with **Arena**, the multiplayer example. One headless server runs the
game. Clients send commands and receive the state the server gives them.
You can run every process on one machine. For a turn-based game using
the same engine, see [Auction](../examples/auction/README.md).

Arena uses newline-delimited JSON over plain TCP. Keep the server on loopback
for trusted playtests. Anyone with access to that port can try to join.
Use a private tunnel for remote tests. Leave the game port closed to the
internet.

## Try it locally

On Linux with Blood 0.0.25, GNU Make 4.3+ and Bash installed, run from the
repository root. The [build notes](embedding.md) cover temporary directory
permissions.

```sh
make multiplayer
```

This starts a server and two clients on a free local port. Both drones should
reach station 3 even though one client disconnects. Look for `converged` and
`reconnected` in the JSON result. The processes exit on their own.

To build just the executable, use `make multiplayer-build`. To host your own
test, run the next command in one terminal.

```sh
build/multiplayer/arena server --bind 127.0.0.1 --port 7777
```

Wait for the server's `ready` line. Run this command twice, once per player.

```sh
build/multiplayer/arena client --host 127.0.0.1 --port 7777
```

Each client moves three steps to the right, prints its view and exits.
Try `--moves RLR` as the last argument to change the moves. Arena reserves a
disconnected player's seat for 200 ticks, about ten seconds. If both seats
are full, wait for them to expire. Stop the server with Ctrl-C. Restarting
starts a fresh game.

### Run several games on one host

Give each server its own port. For parallel tests, pass `--port 0` and read the
selected port from each server's `ready` line. Pass that number to its clients.
Use `--ticks N` to end a server after N ticks. Give concurrent builds their own
output paths, for example `make OUT=build/team2 multiplayer-build`.

To check twelve independent rooms at once on Linux, build once and run

```sh
make multiplayer-build
seq 1 12 | xargs -P 12 -n 1 sh -c 'exec build/multiplayer/arena demo'
```

Expect twelve reports, each with two clients, one reconnect and a matching
final board. A failed demo makes `xargs` exit with an error. This checks
isolation across matches. To measure capacity within a single match, test
your own game's tick rate, player count and snapshot sizes together.

## Playtest from another machine

Build the same revision on both machines. Start the server as above on the
remote host. On your laptop, replace `playtest` with an SSH destination you
already use for that host. Leave this [SSH forwarding session](https://man.openbsd.org/ssh.1)
open while you play.

```sh
ssh -N -o ExitOnForwardFailure=yes -L 127.0.0.1:17777:127.0.0.1:7777 playtest
```

In a second local terminal, connect to the laptop end of the tunnel.

```sh
build/multiplayer/arena client --host 127.0.0.1 --port 17777
```

If the connection fails, try a client on the server machine first. Check the
remote port against `ready`. If local port 17777 is busy, change it in both
laptop commands. Stop the tunnel with Ctrl-C when finished.

## Keep a Linux test server running

On a systemd host, build Arena as an ordinary user. Stop any foreground server
using the same port. Install the executable and [service template](../deploy/alpine-arena@.service)
from the repository root.

```sh
sudo install -D -m 0755 build/multiplayer/arena /usr/local/libexec/alpine/arena
sudo install -D -m 0644 deploy/alpine-arena@.service /etc/systemd/system/alpine-arena@.service
sudo systemctl daemon-reload
sudo systemctl enable --now alpine-arena@7777.service
sudo journalctl -u alpine-arena@7777.service -n 20 --no-pager
```

The instance number is the port. Use a different unprivileged port for a
second match. Each instance runs as a [temporary service user](https://man7.org/linux/man-pages/man5/systemd.exec.5.html)
and [restarts on failure](https://man7.org/linux/man-pages/man5/systemd.service.5.html).
Check the new `ready` line and join with a client before inviting anyone.

To update, finish the match, keep a copy of the previous binary, install
the new one and restart each instance. To stop an instance and keep it off
after reboot, run

```sh
sudo systemctl disable --now alpine-arena@7777.service
```
