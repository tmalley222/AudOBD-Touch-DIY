"""The audobd signal database: load, validate, decode.

This module is the single source of truth. The firmware tables, the phone app's
catalogue and every analysis read from here, so a decode or a label exists in
exactly one place. `293B` meaning "charge-pressure target" in one tree and "rail
pressure target" in another is the bug this design exists to prevent.

Decode expressions are small arithmetic over bytes A..J, evaluated through an
AST whitelist. Never `eval`.
"""
from __future__ import annotations

import ast
import operator
import tomllib
from dataclasses import dataclass, field
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SIGNAL_DIR = ROOT / "signals"

# Tier -> nominal rate. The scheduler spends its budget in these buckets; see
# PLAN.md section 4. ACTIVE is not a tier in the DB -- it is whichever preset is
# on screen, promoted at runtime.
TIER_HZ = {"FAST": 10.0, "MEDIUM": 3.0, "SLOW": 1.0, "BACKGROUND": 0.33}

# ---------------------------------------------------------------- expressions

_BINOPS = {
    ast.Add: operator.add,
    ast.Sub: operator.sub,
    ast.Mult: operator.mul,
    ast.Div: operator.truediv,
    ast.FloorDiv: operator.floordiv,
    ast.Mod: operator.mod,
    ast.BitAnd: operator.and_,
    ast.BitOr: operator.or_,
    ast.BitXor: operator.xor,
    ast.LShift: operator.lshift,
    ast.RShift: operator.rshift,
}
_UNARYOPS = {ast.UAdd: operator.pos, ast.USub: operator.neg, ast.Invert: operator.invert}
_CMPOPS = {
    ast.Eq: operator.eq, ast.NotEq: operator.ne,
    ast.Lt: operator.lt, ast.LtE: operator.le,
    ast.Gt: operator.gt, ast.GtE: operator.ge,
}

BYTE_NAMES = "ABCDEFGHIJ"


class DecodeError(ValueError):
    pass


def _eval(node, env):
    if isinstance(node, ast.Expression):
        return _eval(node.body, env)
    if isinstance(node, ast.Constant):
        if isinstance(node.value, (int, float)):
            return node.value
        raise DecodeError(f"non-numeric constant {node.value!r}")
    if isinstance(node, ast.Name):
        if node.id not in env:
            raise DecodeError(f"unknown name {node.id!r}")
        return env[node.id]
    if isinstance(node, ast.BinOp):
        op = _BINOPS.get(type(node.op))
        if op is None:
            raise DecodeError(f"operator {type(node.op).__name__} not allowed")
        return op(_eval(node.left, env), _eval(node.right, env))
    if isinstance(node, ast.UnaryOp):
        op = _UNARYOPS.get(type(node.op))
        if op is None:
            raise DecodeError(f"unary {type(node.op).__name__} not allowed")
        return op(_eval(node.operand, env))
    if isinstance(node, ast.Compare):
        left = _eval(node.left, env)
        for op_node, right_node in zip(node.ops, node.comparators):
            op = _CMPOPS.get(type(op_node))
            if op is None:
                raise DecodeError(f"comparison {type(op_node).__name__} not allowed")
            right = _eval(right_node, env)
            if not op(left, right):
                return False
            left = right
        return True
    if isinstance(node, ast.BoolOp):
        values = [_eval(v, env) for v in node.values]
        return all(values) if isinstance(node.op, ast.And) else any(values)
    raise DecodeError(f"{type(node).__name__} not allowed in a decode expression")


def compile_expr(text: str):
    """Parse a decode expression once. Raises DecodeError on anything unsafe."""
    try:
        tree = ast.parse(text, mode="eval")
    except SyntaxError as exc:
        raise DecodeError(f"{text!r}: {exc}") from exc
    # Walk once now so a bad expression fails at load, not mid-drive.
    for node in ast.walk(tree):
        if isinstance(node, (ast.Call, ast.Attribute, ast.Subscript,
                             ast.Lambda, ast.Dict, ast.List, ast.Set,
                             ast.Starred, ast.IfExp, ast.NamedExpr)):
            raise DecodeError(f"{text!r}: {type(node).__name__} not allowed")
    return tree


def eval_expr(tree, data: bytes) -> float:
    env = {BYTE_NAMES[i]: data[i] for i in range(min(len(data), len(BYTE_NAMES)))}
    return _eval(tree, env)


# -------------------------------------------------------------------- objects


@dataclass
class Method:
    id: str
    type: str              # "obd01" | "uds22"
    width: int             # payload width of the WHOLE PID/DID, in bytes
    decode: str
    key: str               # PID ("0C") or DID ("202A")
    tx: int = 0x7E0
    rx: int = 0x7E8
    offset: int = 0
    valid_if: str | None = None
    session: str | None = None
    preferred: bool = False
    status: str | None = None
    evidence: list[str] = field(default_factory=list)
    _decode_tree: object = None
    _valid_tree: object = None

    def __post_init__(self):
        self._decode_tree = compile_expr(self.decode)
        self._valid_tree = compile_expr(self.valid_if) if self.valid_if else None

    @property
    def echo_bytes(self) -> int:
        """Bytes the reply spends echoing this method's identifier back."""
        return 1 if self.type == "obd01" else 2

    def is_valid(self, pid_data: bytes) -> bool:
        """valid_if is evaluated on the WHOLE PID's bytes, before offset."""
        if self._valid_tree is None:
            return True
        return bool(eval_expr(self._valid_tree, pid_data))

    def decode_value(self, pid_data: bytes) -> float:
        """pid_data is the full payload for the PID; offset is applied here."""
        return eval_expr(self._decode_tree, pid_data[self.offset:])


@dataclass
class Signal:
    name: str
    label: str
    short: str
    unit: str
    category: str
    decode_status: str
    identity_status: str
    supported: bool
    tier: str
    methods: list[Method]
    capture: bool = False
    family: str = "context"
    raw_group: str = ""
    raw_part: int = 0
    raw_parts: int = 1
    kind: str = ""
    meaning: str = ""
    provenance: str = ""
    notes: str = ""
    decode_evidence: str = ""
    identity_evidence: str = ""
    unsupported_evidence: str = ""
    redundant_with: str = ""
    range: tuple[float, float] | None = None
    # Usable, but not one of the readings the gauges always keep a trace of:
    # the trace runs only while the reading is on a screen.
    extra: bool = False
    # How fast it is read while it is on a screen. Empty: the same as `tier`.
    screen: str = ""
    # How a value is SHOWN, never how it is recorded: recordings keep the
    # decoded ECU value. See [signal.display] in the TOML files.
    display: dict = field(default_factory=dict)

    @property
    def method(self) -> Method:
        for m in self.methods:
            if m.preferred:
                return m
        return self.methods[0]

    @property
    def gauge_ok(self) -> bool:
        """May this signal occupy a gauge slot or a preset?

        All three must pass. This is the rule that keeps 20A1 off the OIL gauge
        and keeps a modelled catalyst temperature off a catless car's screen.
        LIKELY means the evidence points one way without settling it: usable,
        and marked as likely everywhere it is picked or shown.
        """
        return (self.decode_status == "CONFIRMED"
                and self.identity_status in ("CONFIRMED", "LIKELY")
                and self.supported
                and not self.redundant_with)

    @property
    def likely(self) -> bool:
        return self.gauge_ok and self.identity_status == "LIKELY"

    @property
    def blocked_because(self) -> str:
        if not self.supported:
            return "the car does not answer it"
        if self.redundant_with:
            return f"duplicates {self.redundant_with}"
        if self.decode_status != "CONFIRMED":
            return "the decode is not confirmed"
        if self.identity_status not in ("CONFIRMED", "LIKELY"):
            return "what it physically is has not been established"
        return ""

    @property
    def display_name(self) -> str:
        """Diagnostics shows the raw identifier, never a claim. A candidate
        called OIL is how this project shipped a reading 20 F off the dash."""
        return self.label if self.gauge_ok else self.method.key


def _method(raw: dict) -> Method:
    key = raw.get("pid") or raw.get("did")
    if not key:
        raise ValueError(f"method {raw.get('id')} has neither pid nor did")
    return Method(
        id=raw["id"], type=raw["type"], width=raw["width"], decode=raw["decode"],
        key=key, tx=int(raw.get("tx", "7E0"), 16),
        rx=int(raw.get("rx", "7E8"), 16),
        offset=raw.get("offset", 0), valid_if=raw.get("valid_if"),
        session=raw.get("session"), preferred=raw.get("preferred", False),
        status=raw.get("status"), evidence=list(raw.get("evidence", [])),
    )


def load(directory: Path | None = None) -> dict[str, Signal]:
    directory = directory or SIGNAL_DIR
    out: dict[str, Signal] = {}
    for path in sorted(directory.glob("*.toml")):
        doc = tomllib.loads(path.read_text(encoding="utf-8"))
        for raw in doc.get("signal", []):
            rng = raw.get("range")
            sig = Signal(
                name=raw["name"], label=raw["label"],
                short=raw.get("short", ""), unit=raw.get("unit", ""),
                category=raw.get("category", ""),
                decode_status=raw["decode_status"],
                identity_status=raw["identity_status"],
                supported=raw.get("supported", True),
                tier=raw.get("tier", "SLOW"),
                methods=[_method(m) for m in raw["method"]],
                capture=raw.get("capture", raw.get("supported", True)),
                family=raw.get("family", {"thermal": "thermal", "fueling": "fuel",
                                          "combustion": "timing", "transmission": "transmission"}
                               .get(raw.get("category", ""), "context")),
                raw_group=raw.get("raw_group", ""),
                raw_part=raw.get("raw_part", 0),
                raw_parts=raw.get("raw_parts", 1),
                kind=raw.get("kind", ""), meaning=raw.get("meaning", ""),
                provenance=raw.get("provenance", ""), notes=raw.get("notes", ""),
                decode_evidence=raw.get("decode_evidence", ""),
                identity_evidence=raw.get("identity_evidence", ""),
                unsupported_evidence=raw.get("unsupported_evidence", ""),
                redundant_with=raw.get("redundant_with", ""),
                range=(rng[0], rng[1]) if rng else None,
                extra=raw.get("extra", False), screen=raw.get("screen", ""),
                display=dict(raw.get("display", {})),
            )
            if sig.name in out:
                raise ValueError(f"duplicate signal {sig.name}")
            out[sig.name] = sig
    if not out:
        raise ValueError(f"no signals found in {directory}")
    return out


def validate(signals: dict[str, Signal]) -> list[str]:
    """Problems that should fail a build rather than surface on a gauge."""
    problems = []
    seen_method_ids: dict[str, str] = {}
    for sig in signals.values():
        if sig.decode_status not in ("CONFIRMED", "CANDIDATE", "UNKNOWN"):
            problems.append(f"{sig.name}: bad decode_status {sig.decode_status!r}")
        if sig.identity_status not in ("CONFIRMED", "LIKELY", "CANDIDATE", "UNKNOWN"):
            problems.append(f"{sig.name}: bad identity_status {sig.identity_status!r}")
        if sig.tier not in TIER_HZ:
            problems.append(f"{sig.name}: unknown tier {sig.tier!r}")
        if sig.screen and sig.screen not in TIER_HZ:
            problems.append(f"{sig.name}: unknown screen tier {sig.screen!r}")
        if sig.family not in ("context", "timing", "fuel", "thermal", "transmission", "misc"):
            problems.append(f"{sig.name}: unknown family {sig.family!r}")
        if not (0 <= sig.raw_part < sig.raw_parts):
            problems.append(f"{sig.name}: invalid raw chunk index")
        if not sig.methods:
            problems.append(f"{sig.name}: no methods")
        if sum(1 for m in sig.methods if m.preferred) > 1:
            problems.append(f"{sig.name}: more than one preferred method")
        for m in sig.methods:
            if m.id in seen_method_ids and seen_method_ids[m.id] != sig.name:
                # Shared PIDs are fine (PID 34 carries lambda AND current), but
                # the METHOD id must be unique or codegen collides.
                problems.append(
                    f"method id {m.id} used by both {seen_method_ids[m.id]} and {sig.name}")
            seen_method_ids[m.id] = sig.name
            if m.offset + 1 > m.width:
                problems.append(f"{sig.name}/{m.id}: offset {m.offset} beyond width {m.width}")
            if m.type not in ("obd01", "uds22"):
                problems.append(f"{sig.name}/{m.id}: unknown service {m.type}")
            if not (0 <= m.tx <= 0x7FF and 0 <= m.rx <= 0x7FF):
                problems.append(f"{sig.name}/{m.id}: invalid CAN address")
        # A signal the gauge may show must say where its identity came from.
        if sig.gauge_ok and not (sig.provenance or sig.identity_evidence):
            problems.append(f"{sig.name}: gauge-eligible with no provenance")
        if sig.likely and len(sig.display.get("short") or sig.short) > 9:
            problems.append(f"{sig.name}: a likely reading needs room for its ? in the short label")
        problems += _display_problems(sig, signals)
        if sig.redundant_with and sig.redundant_with not in {
                m.id for s in signals.values() for m in s.methods}:
            problems.append(f"{sig.name}: redundant_with {sig.redundant_with} does not exist")
    return problems


DISPLAY_TRANSFORMS = ("", "gauge_pressure", "span", "enum", "duration")
DISPLAY_KEYS = {"label", "short", "transform", "reference", "zero", "full",
                "states", "gauge_states", "decimals", "pressure", "why",
                "scale", "centre"}


def _display_problems(sig: Signal, signals: dict[str, Signal]) -> list[str]:
    d, out = sig.display, []
    for k in d:
        if k not in DISPLAY_KEYS:
            out.append(f"{sig.name}: unknown display key {k!r}")
    t = d.get("transform", "")
    if t not in DISPLAY_TRANSFORMS:
        out.append(f"{sig.name}: unknown display transform {t!r}")
    if t == "gauge_pressure":
        ref = signals.get(d.get("reference", ""))
        if not ref or ref.unit != sig.unit:
            out.append(f"{sig.name}: gauge_pressure needs a reference in {sig.unit}")
    if t == "span" and not (float(d.get("full", 0)) > float(d.get("zero", 0))):
        out.append(f"{sig.name}: span needs full > zero")
    if t == "enum" and not d.get("states"):
        out.append(f"{sig.name}: enum display needs states")
    if d.get("pressure") not in (None, "high"):
        out.append(f"{sig.name}: pressure class must be 'high'")
    if t in ("span", "gauge_pressure") and sig.unit not in ("%", "kPa"):
        out.append(f"{sig.name}: {t} on unit {sig.unit}")
    if t == "enum" and set(d.get("gauge_states", {})) != set(d["states"]):
        out.append(f"{sig.name}: gauge_states must cover the same values as states")
    if t == "enum" and any(len(v) > 7 for v in d.get("gauge_states", {}).values()):
        out.append(f"{sig.name}: a gauge state over 7 characters will not fit a tile")
    if len(d.get("short", "")) > 10:
        out.append(f"{sig.name}: display short label over 10 characters")
    # A gauge style draws against this fixed scale, in display-base units
    # (after span/gauge_pressure, before metric/US). Auto-scaling from recent
    # history made a needle mean something different every few seconds.
    scale = d.get("scale")
    if scale is not None:
        if (not isinstance(scale, list) or len(scale) != 2
                or not all(isinstance(v, (int, float)) for v in scale)
                or not scale[1] > scale[0]):
            out.append(f"{sig.name}: display scale must be [low, high] with high > low")
        elif "centre" in d and not scale[0] <= float(d["centre"]) <= scale[1]:
            out.append(f"{sig.name}: display centre outside its scale")
    elif "centre" in d:
        out.append(f"{sig.name}: display centre needs a scale")
    if sig.gauge_ok and t != "enum" and scale is None:
        out.append(f"{sig.name}: gauge signal needs a display scale for gauge styles")
    return out


def gauge_eligible(signals: dict[str, Signal]) -> dict[str, Signal]:
    return {n: s for n, s in signals.items() if s.gauge_ok}


# ------------------------------------------------------------ request framing

MAX_BATCH = 6  # proven ceiling: 6.00 values on all 16,411 requests (Mac, 09-20)
MAX_UDS_DIDS = 3  # verified on the new engine/TCU drive


def batch_names(names: list[str], sigs: dict[str, Signal]) -> list[list[str]]:
    """Keep each request on one route/service, with bounded output and DID count."""
    grouped: dict[tuple[int, int, str], list[str]] = {}
    for name in names:
        m = sigs[name].method
        grouped.setdefault((m.tx, m.rx, m.type), []).append(name)
    batches: list[list[str]] = []
    for (_, _, kind), group in grouped.items():
        # Keep all outputs from one response adjacent even if their catalogue
        # aliases were appended later to preserve stable numeric IDs.
        by_key: dict[str, list[str]] = {}
        for name in group:
            by_key.setdefault(sigs[name].method.key, []).append(name)
        chunk: list[str] = []
        keys: set[str] = set()
        for name in (n for siblings in by_key.values() for n in siblings):
            key = sigs[name].method.key
            if chunk and (len(chunk) == MAX_BATCH or
                          (kind == "uds22" and key not in keys and len(keys) == MAX_UDS_DIDS)):
                batches.append(chunk)
                chunk, keys = [], set()
            chunk.append(name)
            keys.add(key)
        if chunk:
            batches.append(chunk)
    return batches


def reply_payload_bytes(methods: list[Method]) -> int:
    """ISO-TP payload the ECU will return for a batch.

    One response-mode byte, then each identifier echoed back followed by its
    data. Distinct PIDs may share one request; distinct DIDs likewise.
    """
    _batch_key(methods)
    unique: dict[tuple[int, int, str, str], Method] = {}
    for m in methods:
        unique.setdefault((m.tx, m.rx, m.type, m.key), m)
    return 1 + sum(m.echo_bytes + m.width for m in unique.values())


def reply_frames(methods: list[Method]) -> int:
    """Exact CAN FRAME count for a batch's reply.

    This is the number that goes in `STPX ... R:<n>` or after an ELM request.
    The CX counts FRAMES, not messages: give it the wrong count and it returns
    the length header plus frame 0 and stops. `R:1` on an 11-byte reply
    truncates 100% of the time, which is the whole origin of the old firmware's
    "six-wide replies truncate" folklore and its fallback to 3 DIDs.

    ISO-TP: a single frame carries up to 7 payload bytes (1 PCI byte). A
    multi-frame reply puts 6 in the first frame (2 PCI bytes) and 7 in each
    consecutive frame.
    """
    payload = reply_payload_bytes(methods)
    if payload <= 7:
        return 1
    return 1 + -(-(payload - 6) // 7)


def _batch_key(methods: list[Method]) -> tuple[int, int, str]:
    if not methods:
        raise ValueError("empty request batch")
    routes = {(m.tx, m.rx, m.type) for m in methods}
    if len(routes) != 1:
        raise ValueError("a batch cannot mix modules or services")
    return next(iter(routes))


def request_text(methods: list[Method], header: str | None = None) -> str:
    """The wire request for a batch, with its exact frame count appended.

    mode 01 batches go out as a plain ELM request with the count as a trailing
    digit; mode 22 batches need STPX, because plain `22` caps at 3 identifiers
    (mode byte + 3x2 = one 7-byte CAN frame; 4 or more returns `?`).
    """
    tx, rx, kind = _batch_key(methods)
    if header is not None and int(header, 16) != tx:
        raise ValueError("request header differs from method module")
    unique: list[Method] = []
    seen = set()
    for m in methods:
        if m.key not in seen:
            seen.add(m.key)
            unique.append(m)
    n = reply_frames(methods)
    if kind == "obd01":
        return "01" + "".join(m.key for m in unique) + str(n)
    return f"STPX H:{tx:03X}, D:22{''.join(m.key for m in unique)}, R:{n}"


if __name__ == "__main__":
    sigs = load()
    problems = validate(sigs)
    ok = gauge_eligible(sigs)
    print(f"{len(sigs)} signals, {len(ok)} gauge-eligible")
    for p in problems:
        print("PROBLEM:", p)
    raise SystemExit(1 if problems else 0)
