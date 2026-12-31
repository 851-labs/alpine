# Choosing a spawn on a fixed tick

Use [sim](simulation.md) to choose one site at a time. Assign each site a
unique, persistent `u64` ID independent of its position in the input list.
Zero is valid. The selector assumes IDs are unique.

```blood
priv fn priority(site:sim.SpawnSite) -> Option<i64> {
    if site.id==7 { return .None }
    .Some(0)
}

pub fn arrival() -> Option<sim.SpawnSite> {
    let sites=[sim.SpawnSite{id:8,x:0,y:0},sim.SpawnSite{id:2,x:3,y:4}]
    let occupied=[sim.SpawnDisc{x:0,y:0,radius:3}]
    sim.choose_spawn(sites,2,occupied,priority)
}
```

Use the same integer units for all centers (`i32` x and y) and radii
(`u16`). Site 8 is blocked. Site 2 wins because its distance from the
occupied center equals the sum of the radii. Only strict overlap blocks
a spawn. The test uses planar discs and ignores height and terrain.

The game supplies a deterministic, side-effect-free score function.
Return `.None` to veto a site or `.Some(score)` to rank it. The highest
signed score among clear, eligible sites wins, with ties going to the
lowest ID. The result is the whole site or `.None` if no site qualifies.
Selection leaves the inputs unchanged.

For simultaneous respawns, process actors in a stable order such as actor
ID. Add each successful placement to the occupied discs before the next
call. The game decides when to retry a failed placement.

Run `make sim-test` for the [courier fixture](../blood/sim/spawn_tests.blood).
At tick 0 two couriers take docks 4 and 0. The third waits until tick 1
when a resident leaves dock 9. Reversing the dock list gives the same
sequence. The fixture uses no random input.
