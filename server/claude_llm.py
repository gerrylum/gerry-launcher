"""Claude for xiaozhi-esp32-server: speech in plain sentences, web search, and the tools of the device that asks (such as the launcher's timers).

It goes over core/providers/llm/claude/claude.py. The settings are under LLM in data/.config.yaml: type (claude), model_name,
api_key, and if wanted max_tokens, max_searches, location, timezone. Device tools also need "Intent: function_call"; see timers.sh."""
import json
import re
from collections import OrderedDict
from datetime import datetime
from types import SimpleNamespace
from zoneinfo import ZoneInfo

import httpx
from config.logger import setup_logging
from core.providers.llm.base import LLMProviderBase

TAG = __name__
logger = setup_logging()
API_URL = "https://api.anthropic.com/v1/messages"
SENTENCE = re.compile(r"[.!?:][\"')\]]*\s+(?=\S)")
CHECKING = "Let me check. "
TROUBLE = "Sorry, I had trouble reaching Claude."


def _ours(functions):
    """The device's own tools, as Claude wants them. The server's plugins are left out: they answer in Chinese."""
    tools = []
    for f in functions or []:
        f = f.get("function") or {}
        name = f.get("name") or ""
        if re.fullmatch(r"self_[A-Za-z0-9_-]{1,59}", name):
            schema = dict(f.get("parameters") or {})
            schema["type"] = "object"
            schema.setdefault("properties", {})
            tools.append({"name": name, "description": f.get("description") or name, "input_schema": schema})
    return tools


def _history(dialogue, tools):
    """The server's messages as Claude's. A tool call only counts together with its result."""
    names = {t["name"] for t in tools}
    said = [m for m in dialogue if m.get("role") != "system"]
    out = []
    for i, m in enumerate(said):
        if m.get("tool_calls"):
            call, after = m["tool_calls"][0], said[i + 1] if i + 1 < len(said) else {}
            name = call["function"]["name"]
            if name not in names or after.get("role") != "tool" or after.get("tool_call_id") != call["id"]:
                continue
            try:
                args = json.loads(call["function"].get("arguments") or "{}")
            except ValueError:
                continue
            out.append({"role": "assistant", "content": [{"type": "tool_use", "id": call["id"], "name": name, "input": args}]})
            out.append(_result(after))
        elif m.get("role") in ("user", "assistant") and m.get("content"):
            out.append({"role": m["role"], "content": m["content"]})
    while out and out[0]["role"] != "user":
        out.pop(0)
    return out


def _result(m):
    return {"role": "user", "content": [{"type": "tool_result", "tool_use_id": m["tool_call_id"], "content": m.get("content") or "Done."}]}


class LLMProvider(LLMProviderBase):
    def __init__(self, config):
        self.model = config.get("model_name")
        self.url = config.get("messages_url") or API_URL
        self.max_tokens = int(config.get("max_tokens") or 800)
        self.searches = int(config.get("max_searches", 3))
        self.location = config.get("location") or ""
        self.timezone = config.get("timezone") or "America/Chicago"
        self.waiting = OrderedDict()  # requests that wait for a tool's result, by the number of the call
        self.client = httpx.Client(
            timeout=httpx.Timeout(90, connect=10),
            headers={"x-api-key": str(config.get("api_key")),
                     "anthropic-version": "2023-06-01"},
        )

    def _system(self, dialogue, tools=()):
        parts = [m["content"] for m in dialogue if m.get("role") == "system" and m.get("content")]
        try:
            now = datetime.now(ZoneInfo(self.timezone))
        except Exception:
            now = datetime.utcnow()
        parts.append(f"It is now {now:%A, %B %d, %Y, %I:%M %p} ({self.timezone}).")
        if self.location:
            parts.append(f"The user is in {self.location}. Use this for weather and local questions.")
        parts.append("Your reply is read aloud: use plain sentences, with no markdown, lists, "
                     "links or emoji. Search the web when the answer may have changed recently, "
                     "such as weather, news, scores, prices or hours.")
        if tools:
            parts.append("The tools whose names start with self_ work on the user's own device. When the user asks for "
                         "something they can do, such as a timer, call the tool right away without saying anything first. "
                         "Then tell the user in one short sentence what happened. Only say that something was done "
                         "if the tool's result says so, and if it was not done, say why.")
        return "\n\n".join(parts)

    def _body(self, dialogue, max_tokens, tools=()):
        body = {"model": self.model, "stream": True, "max_tokens": max_tokens,
                "system": self._system(dialogue, tools), "messages": _history(dialogue, tools)}
        offered = list(tools)
        if self.searches > 0:
            offered.append({"type": "web_search_20250305", "name": "web_search", "max_uses": self.searches})
        if offered:
            body["tools"] = offered
        if tools:
            body["tool_choice"] = {"type": "auto", "disable_parallel_tool_use": True}  # the server runs one at a time
        return body

    def _stream(self, body, blocks, state):
        """One request. Yields the text, and leaves the whole answer in blocks and why it ended in state."""
        with self.client.stream("POST", self.url, json=body) as r:
            if r.status_code != 200:
                raise RuntimeError(f"HTTP {r.status_code}: {r.read().decode()[:400]}")
            for line in r.iter_lines():
                if not line.startswith("data:"):
                    continue
                ev = json.loads(line[5:])
                kind = ev.get("type")
                if kind == "error":
                    raise RuntimeError(str(ev.get("error")))
                if kind == "content_block_start":
                    block = dict(ev["content_block"])
                    blocks.append(block)
                    state["json"] = ""
                    if block["type"] == "server_tool_use":
                        logger.bind(tag=TAG).info("Claude is searching the web")
                        if not state["spoke"]:
                            state["spoke"] = True
                            yield CHECKING
                    elif block["type"] == "text" and block.get("text"):
                        state["spoke"] = True
                        yield block["text"]
                elif kind == "content_block_delta":
                    d, block = ev["delta"], blocks[-1]
                    if d["type"] == "text_delta":
                        block["text"] = block.get("text", "") + d["text"]
                        state["spoke"] = True
                        yield d["text"]
                    elif d["type"] == "input_json_delta":
                        state["json"] += d["partial_json"]
                    elif d["type"] == "citations_delta":
                        block["citations"] = (block.get("citations") or []) + [d["citation"]]
                    elif d["type"] == "thinking_delta":
                        block["thinking"] = block.get("thinking", "") + d["thinking"]
                    elif d["type"] == "signature_delta":
                        block["signature"] = d["signature"]
                elif kind == "content_block_stop":
                    if blocks and blocks[-1]["type"] in ("server_tool_use", "tool_use") and state["json"]:
                        try:
                            blocks[-1]["input"] = json.loads(state["json"])
                        except ValueError:
                            state["broken"] = True  # cut off
                elif kind == "message_delta":
                    state["stop"] = ev["delta"].get("stop_reason") or state["stop"]

    def _answer(self, body, state):
        """All requests of one answer. Leaves the last request in body and what came back in state."""
        for _ in range(3):
            state["blocks"] = blocks = []
            yield from self._stream(body, blocks, state)
            # an empty text is refused when it is sent back
            state["blocks"] = blocks = [b for b in blocks if b["type"] != "text" or b.get("text")]
            if state["stop"] != "pause_turn":
                break
            body["messages"] = body["messages"] + [{"role": "assistant", "content": blocks}]

    def response(self, session_id, dialogue, **kwargs):
        state = {"spoke": False, "json": "", "stop": None}
        try:
            yield from self._answer(self._body(dialogue, kwargs.get("max_tokens", self.max_tokens)), state)
        except Exception as e:
            logger.bind(tag=TAG).error(f"Claude request failed: {e}")
            yield TROUBLE

    def response_with_functions(self, session_id, dialogue, functions=None, **kwargs):
        """The same, but Claude may also use the device's tools. The server then runs the tool and asks again with the result."""
        last = dialogue[-1] if dialogue else {}
        done = last.get("content") if last.get("role") == "tool" else None
        body = self.waiting.pop(last.get("tool_call_id"), None) if done else None
        if body:  # goes on exactly where Claude stopped, with its thinking, as the API wants it
            body["messages"] = body["messages"] + [_result(last)]
        else:
            body = self._body(dialogue, max(self.max_tokens, 2048), _ours(functions))
        state = {"spoke": False, "json": "", "stop": None}
        held, hold, spoken = "", True, False  # the first sentence waits, because "I'll set that" before a tool call is not worth hearing
        try:
            for text in self._answer(body, state):
                if hold:
                    held += text
                    if text != CHECKING and not SENTENCE.search(held):
                        continue
                    text, held, hold = held, "", False
                spoken = True
                # the server takes a piece that is exactly the word "content" for something else
                for piece in ("con", "tent") if text == "content" else (text,):
                    yield piece, None
            call = next((b for b in state["blocks"] if b["type"] == "tool_use"), None)
            if call and state["stop"] == "tool_use" and not state.get("broken"):
                body["messages"] = body["messages"] + [{"role": "assistant", "content": state["blocks"]}]
                self.waiting[call["id"]] = body
                while len(self.waiting) > 20:
                    self.waiting.popitem(last=False)
                logger.bind(tag=TAG).info(f"Claude uses {call['name']}")
                yield None, [SimpleNamespace(index=0, id=call["id"], type="function", function=SimpleNamespace(
                    name=call["name"], arguments=json.dumps(call.get("input") or {}, ensure_ascii=False)))]
                return
            if held.strip():
                spoken = True
                yield held, None
            if call or not spoken:
                logger.bind(tag=TAG).warning(f"Claude stopped early: {state['stop']}")
                yield ("Sorry, I can't help with that." if state["stop"] == "refusal" else " Sorry, I didn't finish that. Please ask again."), None
        except Exception as e:
            logger.bind(tag=TAG).error(f"Claude request failed: {e}")
            yield (f"I lost Claude, but your device says: {done}" if done else TROUBLE), None
