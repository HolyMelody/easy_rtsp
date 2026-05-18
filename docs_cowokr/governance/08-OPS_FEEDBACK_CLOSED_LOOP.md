# Ops Feedback Closed Loop

## Purpose
Turn every incident/fix into reusable execution intelligence so the next agent run is faster and safer.

## Scope
This applies to:
- agent tool calls
- environment judgment (dev/staging/prod-like)
- risk decisions and rollbacks
- post-fix prevention rules

## Mandatory Records Per Task
For every non-trivial task, append one entry in:
- `docs_cowokr/changelog/LESSONS_LEARNED.md`

Entry must include:
1. Symptom
2. Root cause
3. Fix applied
4. New guardrail (script/policy/checklist)
5. Verification evidence
6. Agent tool-call notes
7. Environment judgment
8. Production risk decision
9. Reuse instruction for next run
10. Related commit(s)
11. Document compaction action (if long docs were affected)

## Agent Tool-Call Logging (Required)
Record high-impact tool actions:
- Git history rewrite / force-push
- hook bypass (`--no-verify`)
- large filesystem operations
- build system regeneration
- dependency changes

Minimum log fields:
- action
- reason
- risk
- fallback/rollback
- result

## Environment Judgment (Required)
Agent must classify run context before risky actions:
- `DEV_LOCAL`
- `PROD_LIKE_REPO` (main branch + shared remote)
- `PROD_ENV` (real runtime systems, if applicable)

If not `DEV_LOCAL`, high-risk actions require explicit risk note in task output and lesson entry.

## Production Risk Decision Matrix
1. Low risk: normal commit/push.
2. Medium risk: isolate by small commit + verification proof.
3. High risk: backup branch + explicit rollback plan + post-action validation.

## Agent Tiering And Containment
1. Tier 0 agents:
- read-only inspection only
- may summarize, classify, and propose
- may not edit files

2. Tier 1 agents:
- bounded edits inside a single agreed write scope
- may touch implementation files and task docs only
- may not edit governance, hook, or migration policy files unless explicitly assigned

3. Tier 2 agents:
- cross-file or cross-module changes
- may update docs, manifests, and related checks
- must run full verification before handoff

4. Tier 3 agents:
- high-risk operations such as history rewrite, repo migration, or force-push
- must have explicit human approval and a rollback plan

5. Containment rules:
- any agent that fails a gate must stop, report, and not keep editing around the failure
- any agent that changes workflow rules must also update the corresponding governance docs and lesson entry
- any agent that cannot explain its change in a single-scope summary must be downgraded to read-only for the next run

## Closure Definition (Extended DoD)
Task is not closed unless:
1. Functional DoD passes (`ACCEPTANCE_GATE.md`).
2. Lessons entry is written.
3. New prevention rule is mapped to at least one artifact:
- hook
- script
- policy
- checklist
4. UI evidence, when needed, is requested from the user and stored in `artifacts/ui/current/` or `artifacts/ui/baseline/`; agents do not need to auto-generate screenshots.
5. If documentation context grew significantly, compaction/split decision is recorded.

## Reuse Protocol For Next Agent
Before coding, next agent must read:
1. `LESSONS_LEARNED.md`
2. `TASK_NAVIGATION.md`
3. `ACCEPTANCE_GATE.md`
4. `DOC_POLICY.md`

Then state:
- which prior failure patterns are relevant
- which guardrails will be enforced in this run
- which snapshot should be kept short if the scope changes
