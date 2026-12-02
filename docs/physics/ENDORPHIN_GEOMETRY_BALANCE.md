# Endorphin geometry and balance

Optional geometry ABI 0x50524501 preserves legacy ragdoll part/pose ABI.
Profiles opt into bind-space fitting with "fit 1". Existing authored segment
indices, masses and muscle parameters remain authoritative. For missing
profiles only, a deterministic fallback selects meaningful skeleton edges,
connects to nearest selected ancestors and distributes a configurable mass
budget by estimated capsule volume. No bone names are used. The fallback
does not infer recovery animations or humanoid semantic roles.

Capsule centers are offset along selected outgoing segments. Length and
orientation are inferred from bind geometry; bend plane comes from
incoming/outgoing edges with a deterministic local fallback. Jolt decorated
shapes retain the joint-origin transform while providing shape-derived COM
and inertia. Joint constraints are anchored at the child joint. Current
fit is a geometric proxy, not mesh-volume or anatomical calibration.

Balance: mass-weighted COM and velocity, near-surface downward probes
excluding self and old Pawn, average support point velocity, horizontal
convex hull padded by 5 cm, LIPM capture point. Probe distance +/-8 cm.
Gain is smoothly modulated; outside the support hull a correction of at
most 0.12 rad is submitted to one supported joint motor. No extra root
force or kinematic pose overwrite. Current model assumes vertical gravity
of 9.81 m/s^2 and near-horizontal support; it is not yet a full standing,
stepping or contact-force controller. Contact manifold, per-contact force,
support friction, calibrated collision volumes, joint-axis/limit calibration,
compensating steps and universal get-up remain open.

Native tests: shifted COM, unchanged bone origin, mass budget,
arbitrarily renamed skeleton, support hull, capture point, moving support
and bounded direction correction. Final Vulkan Player QA: 17 bodies, 71
bones, 168 active frames, total mass 65.4 kg, 2 near-support probes at
entry, stability margin 0.035 m, normal exit. Visual acceptance and
sustained dynamic standing not established.
