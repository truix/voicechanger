# Publish checklist
Generated 2026-08-23 from a full-drive audit.

## Verdict

**public**

The virtual audio driver integration is the part worth pointing at, not the voice effects.

## Do these before pushing

- [ ] models/ is roughly 1 GB of ONNX weights. Exclude it and add a fetch script.
- [ ] driver/virtual-audio-driver is a clone of someone else's repo. Make it a submodule with attribution.

## Always, before the first push

- [ ] `git status` and read every path it lists. Do not `git add .` blind.
- [ ] `git log -p | grep -iE "api[_-]?key|secret|password|BEGIN .*PRIVATE KEY"` if history already exists.
- [ ] Confirm `.env.example` has placeholder values only.
- [ ] Confirm the README says what the project does in its first two lines.
