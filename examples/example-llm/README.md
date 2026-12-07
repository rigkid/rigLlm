# example-llm

Self-test for **rigLlm**. It starts an in-process fake OpenAI-compatible server and checks the
client, streaming, the tool loop (including Allow and Deny), the ECS tools, and the `rig.llm.*`
codecs. No model and no engine are needed. The window closes by itself; the process exits non-zero
when a check fails.

```bash
cmake -S packs/rigLlm/examples/example-llm -B packs/rigLlm/examples/example-llm/build
cmake --build packs/rigLlm/examples/example-llm/build --target example-llm
```
