# DessCab

The [repository guide](../AGENTS.md) covers real-time constraints. Start with [the cabinet model](README.md) and [integration](INTEGRATION.md). Change the generator and its checks together. Use original synthesis. Keep reference IRs and listening takes outside this tree.

`tools/build/cabinet.sh` at the repository root regenerates the bank and verifies its digests. Confirm that home reproduces each unmodified IR, that mic motion is continuous, that the graph matches rendered audio and that the bank gain is applied once. Check in both DessAmp and the independent cabinet target for changes to shared headers.
