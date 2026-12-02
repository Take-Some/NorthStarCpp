# Endorphin whole-body coordination

Experimental physical stepping: no direct body transform writes or external root
stabilizer. Use a common desired pelvis displacement for stance and swing IK,
bounded capture-point feedback and fixed entry joint orientation references.
During stabilization the desired capture point is projected into the interval
between measured loaded stance and landing contact centroids. This is a
two-region approximation, not a full whole-body optimal-control solver.

Jolt step ABI v2 (0x50525302) adds actor-local explicit angular stiffness
(Nm/rad) and damping (Nm s/rad). Frequency-mode springs depend on local
effective inertia; the new mode derives stiffness from the authored torque
budget. The normal torque caps are unchanged. The Player restores normal
frequency mode when the experimental step finishes or aborts.

Unchanged seven-body fixture, 120 Hz: 89 ticks, lift 96.8693 mm, travel
117.957 mm, real contact release, new normal impulse 1.08104 Ns,
stable 100 ms, minimum retained stance load 83.3745 N, body drop
14.7006 mm, final terminal error 7.05541 mm. Added all-body no-teleport,
finite-pose, root-drop and final-position assertions. Disturbance test
applies actual 80 Ns vertical impulse; abort with ten unsupported ticks
and no confirmed landing. CTest 3/3, ten repetitions each (30/30).

Vulkan Player on 17-body/71-joint 65.4 kg character: candidate 146 mm,
terminal excursion 84 mm, no confirmed touchdown, aborted; servo
restored, 168 active frames, normal exit. Full character acceptance FAIL.
Keep NORTHSTARCPP_ENDORPHIN_EXPERIMENTAL_STEP=1 opt-in. Native fixture
success is not sustained standing or continuous locomotion.

Reports: out/qa/endorphin-coordination/report.json, physical_final.log,
disturbance.log, ctest_repeat.log, runtime.log.
