# rigLlm

Local LLM trunk for RigKit hosts. It owns the pieces every engine shares and none of the engines:

- `llmComplete` - OpenAI-compatible loopback client (`/v1/chat/completions`, streaming, tool calls
  assembled from streamed fragments, JSON-schema constrained output through `LlmRequest::jsonSchema`).
- `LlmChat` - one agent conversation: streaming turns, the tool loop, confirm-gated tools (Allow or
  Deny), cancel. HTTP runs on one worker thread; tool bodies run on the main thread in `pollTools`.
- `llmCatalogModels` / `llmSetModelFavorite` - catalog view of a model folder (ids, labels, favorites) for store browsers; the same `.rigkit-catalog.json` as `llmScanModels`.
- `llmAddWorkspaceTools` - opt-in `read_text_file` / `write_text_file` under a workspace root you pass in (CodeBridge over rigAcp; writes wait for Allow).
- `llmAddEcsTools` - built-in tools over the live scene: `ecs_list_entities`, `ecs_inspect_entity`,
  and `ecs_set_property` (always waits for Allow). They read `PropertyReflection`, so every
  registered component is visible without per-type code.
- `ILlmBackend` registry - an engine is a backend registered with `rigLlm::addBackend(...)` from a
  leaf pack's `setup()`. The trunk picks the active one (pref, else the first ready, else the first
  that can start).
- `rig.llm.*` codecs (`llmModelToJson`, `llmModelFromJson`, `llmSessionToJson`, ...) and the JSON
  schemas to constrain a model reply to a `rig.llm.model`.

No Dear ImGui and no engine. Engines are leaves (**rigLlama**, **rigColibri**); the dock is
**rigLlmUi**. Data lives in **rigLlmComponent**. Architecture: [ai-lanes.md](../../docs/contract/ai-lanes.md).

## Usage

```cpp
packs->registerPack<rigkit::rigLlmComponent>();
packs->registerPack<rigkit::rigLlm>();
packs->registerPack<rigkit::rigLlama>();   // a leaf; registers its backend in setup()
packs->registerPack<rigkit::rigLlmUi>();   // optional dock
packs->initAll();
packs->setupAll();

auto llm = packs->getPack<rigkit::rigLlm>();
llm->chat().addTool(myTool);               // app tools: LlmToolDef, body runs on the main thread
if (auto* b = llm->activeBackend()) b->start("");   // empty = backend default model
// later, once b->status().ready:
llm->chat().sendUser("what is on the canvas?");
```

Preferences (`File > Preferences > rigLlm`): backend id (empty = automatic), last model,
temperature, top-p, max tokens.

## Honesty about what runs

`LlmBackendStatus` reports the requested backend and the one actually computing (`vulkan`, `cuda`,
`metal`, `cpu`, `unavailable`), the device, the loaded model, tokens per second, and an unavailable
reason. A backend with nothing behind it says so; it never pretends.

## Limits

- Loopback only. No cloud endpoint, no retries of a failed turn.
- One conversation (`rigLlm::chat()`); a second panel shows the same history.
- Tool calls need a model that emits OpenAI `tool_calls`; small models may ignore tools.
- Writes always wait for Allow.

## Pi / rebuild

Headless, no heavy dependencies; Windows links `ws2_32`. **Pi risk** lives in the leaves: the Pi 5
CPU runs 1B-3B Q4 models only, and Hailo does not accelerate GGUF.

## Example

`examples/example-llm` runs a self-test against an in-process fake server (no model needed):
`example-llm` exits non-zero when a check fails.
