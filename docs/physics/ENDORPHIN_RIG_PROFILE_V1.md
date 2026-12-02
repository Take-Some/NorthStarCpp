# Endorphin indexed rig profile v1

The runtime never interprets bone names. Authoring defines a profile for an
arbitrary parent-first skeleton and a selected connected subtree of segments.
Place the UTF-8 profile alongside the drawable in VFS as <model>.ydd.endorphin.
Project mounts may override shared profiles without changing the engine.
The optional camera and recovery roles address physical segment ordinals,
not skeletal joint indices.

## Format

    NorthStarEndorphin 1
    topology 71 17746568062368725894
    roles 0 3 4
    basis 0 0 -1 -1 0 0
    body 2 4294967295 .15 .09 11
    body 4 0 .125 .06 5

This is a syntax excerpt, not a complete character profile.
Topology signature: FNV-1a 64, little-endian u32 joint count followed by
each parent index (root = 0xffffffff). A change of joint name does not
change the signature. Index/order/hierarchy changes require recooking.
Body fields: joint index, parent segment index, capsule radius (m),
capsule half cylinder length (m), mass (kg). Root parent = 4294967295.
Roles: support segment, orientation segment, camera segment. Use
4294967295 for absent roles. Support and orientation must be supplied
together. Basis: forward XYZ, right XYZ, orthonormal in rig space.
Optional recovery records: recovery <0 front|1 back|2 left|3 right> <VFS YCD@clip>.
Profiles without recovery clips retain physics authority and cannot claim a
successful get-up. All clips must be authored for the actual skeleton.
The current provider ABI supports 2 through 32 segments. It currently uses
a shared swing/twist constraint policy and joint-centered capsules.
Per-joint limits, offset collider frames, active muscle motors, automatic
rig inference, and full procedural balance are not implemented by v1.

## Validation

Endorphin rejects duplicate joints, invalid parent links, mismatched topology,
out-of-range masses/dimensions and invalid role indices. No fallback to Abby
or to a hardcoded humanoid. Five verified female humanoid variants have 17
segments with total authored mass 65.4 kg. The generic native smoke tests
exercise renamed joints and a different hierarchy. Vulkan Player test
confirmed 17 bodies, 71 skinned bones and 168 active frames.
