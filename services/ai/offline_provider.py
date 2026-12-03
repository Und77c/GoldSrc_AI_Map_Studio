"""Built-in deterministic demo; stdin/stdout only, no AI model or network client."""
import json
import math
import sys
from decimal import Decimal, DecimalException, localcontext


def receive():
    line = sys.stdin.buffer.readline(65538)
    if len(line) > 65537 or not line.endswith(b"\n"):
        raise ValueError("invalid frame")
    return json.loads(line)


def send(frame):
    # ASCII wire format works with isolated Python on Windows console code pages.
    sys.stdout.write(json.dumps(frame, ensure_ascii=True, separators=(",", ":")) + "\n")
    sys.stdout.flush()


def main():
    initial = receive()
    seed = initial["seed"]
    sequence = 0

    def call(method, params):
        nonlocal sequence
        sequence += 1
        request = dict(seed, requestId="offline-" + str(sequence), method=method, params=params)
        send({"type": "tool", "request": request})
        reply = receive()
        if reply.get("requestId") != request["requestId"] or "error" in reply:
            raise ValueError("tool rejected")
        return reply["result"]

    ops = []
    delta = initial["deltaZ"]
    if not math.isfinite(delta) or abs(delta) > 1024 or delta == 0:
        raise ValueError("invalid delta")
    for entity_id in initial["entityIds"]:
        entity = call("entity.get", {"entityId": entity_id})
        origins = [p for p in entity["orderedPairs"] if p["key"] == "origin"]
        # Ambiguous duplicate origins are never silently resolved.
        if len(origins) != 1:
            raise ValueError("one origin required")
        pair = origins[0]
        tokens = pair["value"].split()
        if len(tokens) != 3 or any(len(v) > 64 for v in tokens):
            raise ValueError("invalid origin")
        with localcontext() as precision:
            precision.prec = 128
            coords = [Decimal(v) for v in tokens]
            if not all(v.is_finite() and abs(v) <= 1048576 and (v == 0 or v.adjusted() >= -32) for v in coords):
                raise ValueError("invalid origin")
            z = coords[2] + Decimal(str(delta))
            if abs(z) > 1048576:
                raise ValueError("invalid result")
            # Preserve X/Y spelling and avoid binary floating-point drift in Z.
            after = " ".join((tokens[0], tokens[1], format(z, "f")))
        ops.append({"op": "SetValue", "entityId": entity_id, "pairId": pair["pairId"],
                    "expected": pair["value"], "value": after})
    proposal = call("map.propose", {"baseRevision": seed["revision"],
                                    "reason": "Offline demo: shift selected origins vertically.", "ops": ops})
    send({"type": "done", "proposalId": proposal["proposalId"]})


if __name__ == "__main__":
    try:
        main()
    except (ValueError, KeyError, TypeError, OverflowError, EOFError, DecimalException):
        send({"type": "failed"})
        sys.exit(2)
