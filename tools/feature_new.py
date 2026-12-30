"""Scaffold a standalone counter rule without editing any shared file."""

import json
import tempfile
from pathlib import Path
from feature_plan import identifier, require


def create(plan, name, owner, event, total):
    identifier(name, "feature")
    identifier(owner, "owner")
    require(event in plan.inputs, f"choose an input from {plan.inputs}")
    require(total in plan.sums, f"choose a sum from {plan.sums}")
    require(name not in plan.columns and name not in plan.packages, f"{name} already claimed")
    symbol = f"{plan.target}_{name}"
    require(all(rule["export"] != symbol for rule in plan.rules.values()),
            f"export {symbol} already claimed")
    spec = {"owner": owner, "outputs": {
        name: {"export": symbol, "reads": [name, event], "sum": total}
    }}
    # Publish a complete folder in one rename. Other agents inspecting the
    # root while this command writes never see a half-created package.
    with tempfile.TemporaryDirectory(dir=plan.root, prefix=".new-") as tmp:
        folder = Path(tmp) / name
        folder.mkdir()
        write_files(folder, name, event, symbol, spec)
        folder.rename(plan.root / name)


def write_files(folder, name, event, symbol, spec):
    (folder / "package.blood").write_text(f'''Package {{
    name: "{name}"
    version: "0.1.0"
    entry: "{name}.main"
    ffi: Ffi {{ symbols: ["{symbol}"] }}
}}
''', encoding="utf-8")
    (folder / "rules.blood").write_text(f'''namespace {name}
pub fn main() {{}}

@export("{symbol}")
pub fn advance({name}:i32, {event}:i32) -> i32 {{
    if {event} > 0 {{ {name} + 1 }} else {{ {name} }}
}}

test "count positive events" {{
    assert advance(2,1) == 3
    assert advance(2,0) == 2
}}
''', encoding="utf-8")
    (folder / "feature.json").write_text(json.dumps(spec, indent=2) + "\n", encoding="utf-8")
