"""Synthetic Codex App Server, used only by the account transport tests."""
import json
import os
import sys


def send(**fields):
    print(json.dumps(fields), flush=True)


scenario = sys.argv[1]
assert sys.argv[2:5] == ["app-server", "--listen", "stdio://"]
assert "features.respect_system_proxy=true" in sys.argv
assert "OPENAI_API_KEY" not in os.environ
authenticated = scenario in ("chat", "logout", "abort", "models", "selected", "retry", "network-failure")
for line in sys.stdin:
    packet = json.loads(line)
    method = packet.get("method")
    params = packet.get("params", {})
    request = packet.get("id")
    if method == "initialize":
        assert params["capabilities"]["experimentalApi"]
        send(id=request, result={})
    elif method == "account/read":
        account = {"type": "chatgpt"} if authenticated else None
        send(id=request, result={"account": account})
    elif method == "account/login/start":
        assert params == {"type": "chatgpt"}
        url = "https://auth.openai.com.example.test" if scenario == "bad" else "https://auth.openai.com/authorize"
        send(id=request, result={"type": "chatgpt", "loginId": "mock", "authUrl": url})
        authenticated = True
        send(method="account/login/completed", params={"loginId": "mock", "success": True})
    elif method == "account/logout":
        send(id=request, result={})
    elif method == "model/list":
        assert scenario == "models" and not params["includeHidden"]
        a = {"model": "synthetic-a", "displayName": "Model A", "id": "internal-a"}
        b = {"model": "synthetic-b", "displayName": "Model B", "id": "internal-b"}
        if "cursor" not in params:
            send(id=request, result={"data": [a, {"model": "synthetic-hidden", "hidden": True}], "nextCursor": "page-2"})
        else:
            assert params["cursor"] == "page-2"
            send(id=request, result={"data": [a, b], "nextCursor": None})
    elif method == "thread/start":
        if scenario == "selected":
            assert params["model"] == "synthetic-b"
        else:
            assert "model" not in params
        assert authenticated and params["sandbox"] == "read-only"
        assert params["environments"] == [] and params["ephemeral"]
        assert params["modelProvider"] == "openai" and params["approvalPolicy"] == "never"
        send(id=request, result={"thread": {"id": "thread"}})
    elif method == "turn/start":
        assert params["threadId"] == "thread" and params["input"][0]["text"] == "synthetic question"
        variants = params["outputSchema"]["properties"]["proposal"]["anyOf"]
        shapes = next(v["properties"]["shape"]["enum"] for v in variants if "shape" in v["properties"])
        assert {"house", "arched_bridge"}.issubset(shapes)
        layout = next(v["properties"] for v in variants if "parts" in v["properties"])
        assert layout["parts"]["items"]["properties"]["shape"]["enum"] == shapes
        assert set(layout["points"]["items"]["properties"]["kind"]["enum"]) == {"info_player_start", "light"}
        send(id=request, result={"turn": {"id": "turn"}})
        if scenario == "abort":
            continue
        result = {"proposal": {"action": "explain", "reason": "Synthetic answer"}}
        envelope = {"threadId": "thread", "turnId": "turn"}
        if scenario in ("retry", "network-failure"):
            error = {"codexErrorInfo": {"responseStreamDisconnected": {"httpStatusCode": None}}}
            send(method="error", params={**envelope, "turnId": "old", "willRetry": False, "error": error})
            send(method="error", params={**envelope, "willRetry": True, "error": error})
            if scenario == "network-failure":
                send(method="turn/completed", params={"threadId": "thread", "turn": {
                    "id": "turn", "status": "failed", "error": error}})
                continue
        send(method="item/completed", params={**envelope, "item": {
            "type": "agentMessage", "phase": "final_answer", "text": json.dumps(result)}})
        send(method="turn/completed", params={"threadId": "thread", "turn": {"id": "turn", "status": "completed"}})
