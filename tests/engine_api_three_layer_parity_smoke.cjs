"use strict";
// CTest invokes the audit explicitly; importing its reusable helpers alone
// must never turn this release gate into a successful no-op.
const assert = require("node:assert/strict");
const {audit} = require("../tools/dev/audit_engine_api_contracts.cjs");
const report = audit();
assert.deepEqual(report.errors, [], "SDK contract errors:\n" + report.errors.join("\n"));
assert.deepEqual(report.warnings, [], "SDK declaration warnings:\n" + report.warnings.join("\n"));
console.log("PASS SDK three-layer contracts: " +
    report.metrics.nativeReferencesStaticallyMatched + " source-matched routes, " +
    report.metrics.nativeReferencesOptional + " guarded optional extensions");
