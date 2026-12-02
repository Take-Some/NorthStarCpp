# Endorphin solved contacts and load-aware coordination

The optional ragdoll contact ABI (0x50524301) returns positive normal impulses
from Jolt's discrete velocity constraint solver, per contact point, in N*s
per 120 Hz fixed tick. CMake builds a generated copy of the pinned Jolt
ContactConstraintManager.cpp with a read-only hook after StoreAppliedImpulses.
The vendor submodule and Jolt public C++ class ABI remain unchanged.

Contacts between segments of the same actor and sensors are excluded.
Contacts are bounded and sorted after the simulation barrier. The snapshot
represents the latest completed fixed tick; sleeping bodies and CCD-only
impulses are not covered by this path. Rebase/rollback invalidate snapshots.
The normal force is impulse / tick duration; normal Y component defines
vertical load. Tangential force is not exported yet. The combined friction
coefficient is metadata, not measured friction force. The suspended Pawn
remains a sensor.

Balance uses positive solved support points (normal Y >= 0.58), convex hull,
1 cm numerical tolerance, load-weighted support velocity, center of pressure
and per-segment vertical forces. No raycast-based support in Jolt geometry
observation. Forces propagate from terminal segments up the indexed hierarchy
to modulate joint motor torque budgets. No added root forces.

Optional "support_limb proximal intermediate terminal" records describe
three-segment chains. The planner selects a lighter loaded limb only if
another declared limb retains adequate load, bounds the target by measured
chain reach and rejects moves that do not improve capture-point distance.
It provides candidate telemetry only: terrain landing clearance, swing IK,
contact confirmation and dynamic execution are not implemented here.

Native test: 10 kg, 36 samples, measured 98.0346 N vs 98.1 N expected,
78.4277 N and 19.6069 N on 8 kg and 2 kg segments; center of pressure
x=-0.18 m. Coordination gains 0.952492 and 0.751246. Candidate travel
0.251967 m. Vulkan Player: 17 segments, 71 bones, 167 active frames, exit 0;
first measured support 268.124 N, step candidate limb 16, travel 0.157 m,
retained load share 0.904. Full stepping, sustained standing, protective
reflexes, mesh-volume fitting and procedural recovery remain unverified or
unimplemented. See out/qa/endorphin-contact.
