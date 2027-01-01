"""Estimate channel budgets from request grouping and service cadence."""
from __future__ import annotations

import tomllib
from dataclasses import dataclass
from pathlib import Path

import signals as S

PLANNING_REQ_PER_S = 15.0   # conservative; revise from Phase 0 evidence
PLANNING_VALUES_PER_S = PLANNING_REQ_PER_S * S.MAX_BATCH

# Tier -> (rate in Hz, how many signals ride in one batch at that tier).
ACTIVE_HZ = 10.0


@dataclass
class Preset:
    name: str
    label: str
    description: str
    signal_names: list[str]

    def methods(self, sigs: dict[str, S.Signal]) -> list[S.Method]:
        return [sigs[n].method for n in self.signal_names]

    def batches(self, sigs: dict[str, S.Signal]) -> list[list[str]]:
        """Split into request batches. A batch cannot mix obd01 and uds22, so a
        preset that spans both costs two requests -- and its two halves are NOT
        simultaneous with each other. `fuel_delivery` is the case that matters:
        rail actual is standard PID 23, rail target is UDS 293B, and showing
        them together is worth the split."""
        return S.batch_names(self.signal_names, sigs)

    def simultaneous(self, sigs: dict[str, S.Signal]) -> bool:
        return len(self.batches(sigs)) == 1


def load_presets(path: Path | None = None) -> dict[str, Preset]:
    path = path or (S.SIGNAL_DIR / "presets.toml")
    doc = tomllib.loads(path.read_text(encoding="utf-8"))
    out = {}
    for raw in doc["preset"]:
        p = Preset(raw["name"], raw["label"], raw.get("description", ""),
                   list(raw["signals"]))
        if p.name in out:
            raise ValueError(f"duplicate preset {p.name}")
        out[p.name] = p
    return out


def validate_presets(presets: dict[str, Preset],
                     sigs: dict[str, S.Signal]) -> list[str]:
    problems = []
    for p in presets.values():
        if len(p.signal_names) != S.MAX_BATCH:
            problems.append(
                f"preset {p.name}: {len(p.signal_names)} signals, must be "
                f"{S.MAX_BATCH} -- a preset is one request")
        if len(set(p.signal_names)) != len(p.signal_names):
            problems.append(f"preset {p.name}: repeats a signal")
        for n in p.signal_names:
            sig = sigs.get(n)
            if sig is None:
                problems.append(f"preset {p.name}: unknown signal {n}")
            elif not sig.gauge_ok:
                problems.append(
                    f"preset {p.name}: {n} is not gauge-eligible -- "
                    f"{sig.blocked_because}")
    return problems


# Rate ladder for the batches that are NOT the active preset, in priority
# order. Anything past the end of the ladder repeats its last value. A fixed
# ladder is deliberate: a scheduler clever enough to reallocate is a scheduler
# clever enough to starve a channel, which is what the old focus mode did to
# calculated load for 53-137 s per drive.
LADDER = (3.0, 1.0, 0.33)

# Priority order for placing non-active signals. The Lab's tiers describe how
# fast a signal CAN usefully be read; here they order who gets the leftovers.
PRIORITY = {"FAST": 0, "MEDIUM": 1, "SLOW": 2, "BACKGROUND": 3}


@dataclass
class Batch:
    names: list[str]
    hz: float
    tier: str

    @property
    def req_per_s(self) -> float:
        return self.hz

    @property
    def values_per_s(self) -> float:
        return self.hz * len(self.names)


@dataclass
class Allocation:
    """What the scheduler intends to ask for, and what it costs."""
    active: str
    batches: list[Batch]
    budget_req_per_s: float

    @property
    def req_per_s(self) -> float:
        return sum(b.req_per_s for b in self.batches)

    @property
    def values_per_s(self) -> float:
        return sum(b.values_per_s for b in self.batches)

    @property
    def headroom(self) -> float:
        return self.budget_req_per_s - self.req_per_s

    @property
    def over(self) -> bool:
        return self.req_per_s > self.budget_req_per_s + 1e-9

    def rate_of(self, name: str) -> float:
        for b in self.batches:
            if name in b.names:
                return b.hz
        return 0.0

    def meter(self) -> str:
        return (f"{self.values_per_s:.0f} of "
                f"{self.budget_req_per_s * S.MAX_BATCH:.0f} values/s allocated "
                f"({self.req_per_s:.1f} of {self.budget_req_per_s:.1f} req/s)")


def plan(active: str, presets: dict[str, Preset], sigs: dict[str, S.Signal],
         budget: float = PLANNING_REQ_PER_S) -> Allocation:
    """Allocate the link.

    The active preset's batches poll at ACTIVE_HZ. Everything else eligible is
    ordered by priority, packed six to a batch, and given rates off a fixed
    ladder. A batch costs one request per poll whatever it carries, which is
    why six-wide batching is worth so much.
    """
    eligible = S.gauge_eligible(sigs)
    preset = presets[active]
    active_names = set(preset.signal_names)

    # A batch earns rate in proportion to how well it fills a request. A
    # one-value batch costing a six-value batch's budget is the link being
    # wasted, and this makes that impossible: the ACTIVE slot always costs
    # exactly ACTIVE_HZ req/s whether the preset splits across modes or not.
    # It is also physically right in the case that motivated it --
    # rail_pressure_target is a SETPOINT, and a setpoint does not need reading
    # as fast as the actual it commands.
    batches = [Batch(list(names), ACTIVE_HZ * len(names) / S.MAX_BATCH, "ACTIVE")
               for names in preset.batches(sigs)]

    # Extras are read by the automatic batches and when they are on a screen.
    rest = sorted((n for n in eligible if n not in active_names and not eligible[n].extra),
                  key=lambda n: (PRIORITY.get(eligible[n].tier, 9), n))
    index = 0
    for chunk in S.batch_names(rest, sigs):
        hz = LADDER[min(index, len(LADDER) - 1)]
        batches.append(Batch(chunk, hz, eligible[chunk[0]].tier))
        index += 1
    active_cost = sum(b.hz for b in batches if b.tier == "ACTIVE")
    background = [b for b in batches if b.tier != "ACTIVE"]
    background_cost = sum(b.hz for b in background)
    if background_cost > budget - active_cost and background_cost > 0:
        factor = max(0.0, budget - active_cost) / background_cost
        for b in background:
            b.hz *= factor
    return Allocation(active, batches, budget)


def report(active: str = "pull") -> str:
    sigs = S.load()
    presets = load_presets()
    preset = presets[active]
    alloc = plan(active, presets, sigs)
    lines = [f"active preset: {active}  ({preset.label})",
             alloc.meter(), ""]
    if not preset.simultaneous(sigs):
        lines.append("NOTE: this preset spans obd01 and uds22, so it costs two "
                     "requests and its halves are not simultaneous.")
        lines.append("")
    for b in alloc.batches:
        methods = [sigs[n].method for n in b.names]
        lines.append(
            f"{b.tier:<10} {b.hz:>5.2f} Hz  {len(b.names)} signals  "
            f"{S.reply_frames(methods)} frame(s)  {S.request_text(methods)}")
        for n in b.names:
            lines.append(f"             {n}")
    lines.append("")
    lines.append(f"headroom {alloc.headroom:+.2f} req/s")
    if alloc.over:
        lines.append(f"OVER BUDGET by {-alloc.headroom:.2f} req/s")
    return "\n".join(lines)


if __name__ == "__main__":
    sigs = S.load()
    presets = load_presets()
    problems = S.validate(sigs) + validate_presets(presets, sigs)
    for p in problems:
        print("PROBLEM:", p)
    print(report())
    raise SystemExit(1 if problems else 0)
