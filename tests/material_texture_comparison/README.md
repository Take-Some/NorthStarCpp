# Material texture comparison regression

Run from the engine repository root with Python 3 and a C++17 `g++` toolchain:

```sh
python tests/material_texture_comparison/run_texture_comparison_tests.py --report texture-comparison-results.json
```

The runner reads the current production comparison helpers, `MaterialSource` types and the actual `stage_material_batches`, `set_rigid_instances` and `set_skinned_material_batches` bodies from this checkout. It executes those bodies against frozen v1 reference function fragments. The existing assertions cover mutable host pointers, unequal prior contents, separate addresses, dimensions and slots, late validation and allocation failure atomicity, bounded-cache overflow, identity exhaustion, disabled instrumentation and the three submission routes, including 600 deterministic differential frames. No assertion or workload was added during packaging.

`reference/` contains only the exact old functions and rigid material-key helpers used by the runner. `provenance.json` records their original source hashes and extracted function hashes. The support and case files are the existing CPU fixture; only source paths were adapted. No scratch directory or network access is required.

This is a CPU correctness regression. Vulkan handles, mesh residency and contact broad phase are deterministic test seams; production GPU execution is not emulated. The existing optional `--sanitize` flag enables ASan/UBSan and disables leak detection. The existing compiler format-warning exclusion covers a legacy QA printf and does not change executed behavior.

An isolated engine build remains a separate required integration gate. Quantitative performance acceptance is pending a controlled before/after FPS measurement with identical scene, camera, stationary Pawn, binary identities and profiling conditions. This regression does not predict live cache-hit frequency or establish an FPS improvement.
