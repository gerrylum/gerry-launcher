#!/usr/bin/env bash
# Lets the Assistant use the tools of the device that asks, such as the launcher's timers. For aipi-lite-selfhost with Claude as its LLM.
#   timers.sh        installs it: replaces claude_llm.py, tries it, sets "Intent: function_call", restarts the voice server
#   timers.sh undo   puts back what was there before
# FOLDER is where compose.yaml is, normally ~/aipi-lite-selfhost/server. SOURCE is where the new claude_llm.py comes from.
set -euo pipefail

FOLDER=${FOLDER:-$HOME/aipi-lite-selfhost/server}
SOURCE=${SOURCE:-https://raw.githubusercontent.com/gerrylum/gerry-launcher/main/server/claude_llm.py}
KEPT=before-timers

stop() { echo "$*" >&2; exit 1; }
inside() { "${DOCKER[@]}" compose exec -T xiaozhi-server python - "$@"; } # runs Python from stdin in the voice server
put() { "${SUDO[@]}" tee "$2" >/dev/null <"$1"; }                         # writes into the same file, which is what the container has mounted

settings() { # sets which Intent is used, and leaves the rest of data/.config.yaml as it is, comments too
    inside "$1" <<'P'
import copy, io, sys
from ruamel.yaml import YAML
path, want = "data/.config.yaml", sys.argv[1]
y = YAML()
y.preserve_quotes, y.width = True, 100000
with open(path, encoding="utf-8") as f:
    old = f.read()
c = y.load(old)
expected = copy.deepcopy(YAML(typ="safe").load(old))
def change(d):
    d.setdefault("selected_module", {})["Intent"] = want
    if want == "function_call":
        d.setdefault("Intent", {})["function_call"] = {"type": "function_call", "functions": []}
change(c); change(expected)
out = io.StringIO()
y.dump(c, out)
new = out.getvalue()
if YAML(typ="safe").load(new) != expected:
    sys.exit("The settings would not survive the change, so nothing was changed.")
if new != old:
    with open(path, "w", encoding="utf-8") as f:
        f.write(new)
P
}

try_it() { # one real question to Claude with a pretend timer, about a tenth of a cent
    inside <<'P'
import json, sys
from loguru import logger
from config.config_loader import load_config
from core.providers.llm.claude.claude import LLMProvider
logger.remove()
logger.add(sys.stderr, level="ERROR", format="{message}")
c = load_config()
llm = LLMProvider(c["LLM"][c["selected_module"]["LLM"]])
number = {"type": "integer", "minimum": 0}
tools = [{"type": "function", "function": {"name": "self_timer_start", "description": "Starts a countdown timer on the person's device.",
    "parameters": {"type": "object", "properties": {"hours": number, "minutes": number, "seconds": number, "name": {"type": "string"}}, "required": []}}}]
talk = [{"role": "system", "content": c.get("prompt") or "You are a voice assistant."}, {"role": "user", "content": "Set a 10 minute pasta timer."}]
call = None
for text, calls in llm.response_with_functions("test", talk, functions=tools):
    call = calls[0] if calls else call
if not call:
    sys.exit("Claude did not start the timer.")
args = json.loads(call.function.arguments)
if sum(int(args.get(k) or 0) * s for k, s in (("hours", 3600), ("minutes", 60), ("seconds", 1))) != 600:
    sys.exit(f"Claude started the wrong timer: {args}")
talk += [{"role": "assistant", "tool_calls": [{"id": call.id, "type": "function", "index": 0, "function": {"name": call.function.name, "arguments": call.function.arguments}}]},
         {"role": "tool", "tool_call_id": call.id, "content": "Started: Pasta, 10 min left."}]
said = "".join(t or "" for t, _ in llm.response_with_functions("test", talk, functions=tools))
if not said.strip() or "trouble reaching" in said or "I lost Claude" in said:
    sys.exit(f"Claude did not take the timer's answer: {said}")
print("Claude says:", said.strip())
P
}

main() {
    cd "$FOLDER" 2>/dev/null || stop "There is no folder $FOLDER. Say where compose.yaml is, like this: FOLDER=/path/to/server"
    [ -f claude_llm.py ] && [ -f data/.config.yaml ] || stop "$FOLDER has no claude_llm.py or no data/.config.yaml, so this is not the voice server I know."
    DOCKER=(docker) SUDO=(env)
    docker info >/dev/null 2>&1 || DOCKER=(sudo docker)
    [ -w claude_llm.py ] && [ -w . ] || SUDO=(sudo)
    echo 'print("ok")' | inside >/dev/null || stop "The voice server is not running. Start it first: sudo docker compose up -d"
    if [ "${1:-}" = undo ]; then
        [ -f "claude_llm.py.$KEPT" ] || stop "There is nothing to undo."
        settings nointent
        put "claude_llm.py.$KEPT" claude_llm.py
        "${SUDO[@]}" rm "claude_llm.py.$KEPT"
    else
        new=$(mktemp) before=$(mktemp)
        trap 'rm -f "$new" "$before"' EXIT
        curl -fsSL "$SOURCE" -o "$new" </dev/null
        grep -q response_with_functions "$new" || stop "The download went wrong, nothing was changed."
        cat claude_llm.py >"$before"
        [ -f "claude_llm.py.$KEPT" ] || "${SUDO[@]}" cp claude_llm.py "claude_llm.py.$KEPT"
        put "$new" claude_llm.py
        echo "Trying it with one question..."
        try_it && settings function_call || { put "$before" claude_llm.py; stop "It did not work, so the old version is back and nothing was restarted."; }
    fi
    "${DOCKER[@]}" compose restart xiaozhi-server </dev/null
    echo "Done. The voice server needs up to a minute before it answers again."
}
main "$@"
