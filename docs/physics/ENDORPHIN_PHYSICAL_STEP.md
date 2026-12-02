# Endorphin physical step execution (experimental)

The step controller uses static terrain site queries, self-excluding terminal
sphere clearance, measured Jolt normal impulse telemetry, support-chain
load checks, two-link motor IK for swing and stance, and an explicit
WeightShift / Swing / Stabilize / Complete / Aborted state machine.
It never sets dynamic body positions. Static landing surfaces only.
The elevated sphere sweep is an approximate clearance test, not a complete
swept articulated collision validation.

Enable in Player with NORTHSTARCPP_ENDORPHIN_EXPERIMENTAL_STEP=1.
Disabled by default: strict physical acceptance fails.

Run:
    ctest --test-dir out/build -R "^northstarcpp_endorphin_(ragdoll|physical_step)$" --output-on-failure

The seven-body fixture uses 120 Hz Jolt steps, real motor torques and
measured contacts; no injected root stabilizer or synthetic contact data.
The explicit candidate isolates execution from prediction. It must lift
more than 25 mm, travel more than 40 mm, release contact, land on the
validated body and stabilize. Latest result: lift 4.166 mm, travel 29.114 mm,
no release or new landing impulse, aborted at tick 70. Regression passes;
physical-step acceptance fails (CTest exit 8). Player experimental run on
17 bodies / 71 bones executes a candidate and correctly aborts without
verified new touchdown. Normal exit is not proof of physical locomotion.

See out/qa/endorphin-step/report.json, physical_step4.log, ctest.log,
runtime.log and final_build.log. Next work is closed-loop stance authority
and physical swing tracking before promoting this feature to default.
