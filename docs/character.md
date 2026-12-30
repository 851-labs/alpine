# Characters on terrain and translating platforms

Link `Alpine::Core` and include `<alpine/character.hpp>`. Use metres, seconds, +Y up and a fixed tick. The engine owns no platform clock or global state.

```cpp
alpine::Terrain scene;
scene.solids.push_back({{-4,-1,-2},{0,0,2},1});
scene.ground.emplace_back(alpine::Vec3{0,0,-2}, alpine::Vec3{6,3,-2},
                          alpine::Vec3{6,3,2}, 2);
scene.ground.emplace_back(alpine::Vec3{0,0,-2}, alpine::Vec3{0,0,2},
                          alpine::Vec3{6,3,2}, 3);
scene.platforms.push_back({{{6,2.6,-2},{10,3,2},4}, {0,.01,0}});
alpine::Character actor{{{-1,.9,0},{},.3,.6}};
alpine::WalkInput drive{{4,0,0},0};
auto motion = alpine::walk(scene,actor,drive,1./60);
```

## Tick contract

- Each `Platform` contains the box at the **start** of this command and its displacement over this command. Compute positions from recorded tick numbers or include platform state in the host snapshot. Use unique collider IDs and consistent list order. Update every character against the same frame, then advance the platforms once.
- Supply a desired horizontal velocity relative to the ground and a positive jump speed on the takeoff edge. The host owns acceleration, input buffering and jump policy. While airborne, horizontal input adds to the inherited horizontal velocity. Do not pre-apply platform displacement.
- Read `actor.grounded()`, `actor.support.id` and `actor.support.normal` after the step. Support is a final downward probe. `motion.contacts` reports blocking sweeps during the tick and may be empty for a supported rider. Keep the whole character, including inherited motion, in prediction snapshots.
- If `motion.exhausted` is true, the six-contact budget ran out. The character was left unchanged. Reject the platform tick, choose an alternate pose or apply a host crush policy before advancing the world. A nonpositive time step does nothing.
- `sweep_terrain` uses travel displacement, a start fraction and a span of the tick. Use `begin=1, span=0` for a query against final platform poses. The contact fraction is local to this query. `SurfaceHit::displacement` always refers to a whole tick.
- `WalkSettings` sets downward gravity, minimum walkable normal Y in (0,1], downhill snap distance and a collision layer mask. Use a snap distance large enough for descent in one fixed step and smaller than intentional drops.

## Geometry and limits

Ground triangles are finite upward-facing patches. The lower cap sweeps against faces, edges and vertices. Either winding works. Reconstruct a triangle when its vertices change. Use nondegenerate triangles with nonzero horizontal area. Supply boxes for walls, ceilings and ramp undersides. Platforms are axis-aligned boxes that translate linearly within one tick. Split rotations and nonlinear motion into a different host collision model. Geometry lists are scanned linearly. Cull large worlds to a conservatively bounded, stably ordered set of candidates.

The [executable crossing](../tests/character.cpp) walks up a two-triangle slope, boards a translating lift, jumps at command 282 and lands on shore. The predicted character misses the jump. At command 335, `History::correct` replaces the old command and resimulates the platform timeline. The test compares position, velocity, inherited velocity and support ID through tick 355. Run `make core` without Blood, a display or game assets.
