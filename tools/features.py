#!/usr/bin/env python3
"""Alpine feature discovery, ABI checks and deterministic replay comparison."""

import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys

sys.dont_write_bytecode = True
from feature_plan import Plan, fields, load, require


def replay(plan, executable, ticks):
    run = subprocess.run([str(Path(executable).resolve())], stdout=subprocess.PIPE, check=True)
    lines = run.stdout.decode("utf-8").splitlines()
    require(lines and lines[0].split() == plan.columns, "trace header differs from the plan")
    require(len(lines) == ticks + 2, f"expected snapshots 0..{ticks}, got {len(lines)-1} rows")
    rows = []
    for tick, line in enumerate(lines[1:]):
        values = [int(token) for token in line.split()]
        require(len(values) == len(plan.columns) and values[0] == tick,
                f"malformed trace at tick {tick}")
        row = dict(zip(plan.columns, values))
        for total in plan.sums:
            expected = sum(row[key] for key, rule in plan.rules.items() if rule.get("sum") == total)
            require(row[total] == expected, f"tick {tick}: invalid total {total}")
        rows.append(row)
    return rows


def changes(rows, key):
    return [[tick, row[key]] for tick, row in enumerate(rows)
            if not tick or row[key] != rows[tick - 1][key]]


def compare(plan, first, second):
    for a, b in zip(first, second):
        for key in plan.columns:
            require(a[key] == b[key],
                    f"nondeterminism at tick {a['tick']} {key}: {a[key]} vs {b[key]}")


def verify(plan, args):
    require(plan.packages, "no features discovered")
    rows = replay(plan, args.executable, args.ticks)
    compare(plan, rows, replay(plan, args.executable, args.ticks))
    if args.snapshot:
        require(args.snapshot in plan.packages, f"unknown feature {args.snapshot}")
        snapshot = {key: changes(rows, key) for key in plan.rules
                    if plan.owners[key] == args.snapshot}
        print(json.dumps(snapshot, separators=(",", ":")))
        return 0

    problems = []
    for folder in plan.packages:
        expected = load(plan.root / folder / "expected.json")
        keys = [key for key in plan.rules if plan.owners[key] == folder]
        fields(expected, keys, f"{folder}/expected.json")
        for key in keys:
            baseline = expected[key]
            where = f"{folder}/expected.json {key}"
            require(isinstance(baseline, list) and baseline, f"{where}: expected change points")
            last = -1
            for pair in baseline:
                require(isinstance(pair, list) and len(pair) == 2 and
                        all(type(item) is int for item in pair) and last < pair[0] <= args.ticks,
                        f"{where}: expected increasing [tick, value] pairs")
                last = pair[0]
            require(baseline[0][0] == 0, f"{where}: missing tick zero")
            index = 0
            for tick, row in enumerate(rows):
                if index + 1 < len(baseline) and tick == baseline[index+1][0]:
                    index += 1
                wanted = baseline[index][1]
                if row[key] != wanted:
                    reads = {name: (row if name in plan.inputs else rows[max(0, tick-1)])[name]
                             for name in plan.rules[key]["reads"]}
                    problems.append(dict(feature=folder, owner=plan.packages[folder], output=key,
                                         tick=tick, expected=wanted, actual=row[key], reads=reads))
                    break

    problems.sort(key=lambda p: (p["tick"], p["output"]))
    digest = hashlib.sha256(json.dumps(rows, sort_keys=True, separators=(",", ":")).encode()).hexdigest()
    report = dict(ok=not problems, ticks=args.ticks, runs=2, sha256=digest,
                  packages=plan.packages, final=rows[-1], failures=problems)
    if args.json:
        print(json.dumps(report, sort_keys=True))
    else:
        for folder, owner in plan.packages.items():
            outputs = " ".join(f"{k}={rows[-1][k]}" for k in plan.rules if plan.owners[k] == folder)
            status = "FAIL" if any(p["feature"] == folder for p in problems) else "PASS"
            print(f"{status} {folder} ({owner})  {outputs}")
        for error in problems:
            print("  {feature}/expected.json {output} tick {tick} expected {expected}, "
                  "got {actual}, reads {reads}".format(**error))
        totals = " ".join(f"{k}={rows[-1][k]}" for k in plan.sums)
        print(f"2 identical runs x {args.ticks} ticks  {totals}  sha256={digest}")
    return int(bool(problems))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    subs = parser.add_subparsers(dest="command", required=True)
    new = subs.add_parser("new", help="scaffold a Blood counter for a positive host input")
    new.add_argument("name")
    new.add_argument("--owner", required=True)
    new.add_argument("--event", required=True)
    new.add_argument("--sum", required=True)
    check = subs.add_parser("check", help="validate and show all owners and reads")
    generate = subs.add_parser("generate", help="generate the CMake integration header")
    generate.add_argument("header", type=Path)
    abi = subs.add_parser("abi", help="check the compiled Blood interface")
    abi.add_argument("package")
    abi.add_argument("header")
    test = subs.add_parser("verify", help="run a trace executable twice and compare per-feature baselines")
    test.add_argument("executable")
    test.add_argument("--ticks", type=int, required=True)
    test.add_argument("--snapshot", help="print a candidate expected.json for one folder")
    for sub in [check, test]:
        sub.add_argument("--json", action="store_true")
    for sub in [check, generate, abi, test, new]:
        sub.add_argument("--root", required=True)
        sub.add_argument("--target", default="game")
    parser.set_defaults(json=False)
    args = parser.parse_args()
    try:
        plan = Plan(args.root, args.target)
        if args.command == "new":
            from feature_new import create
            create(plan, args.name, args.owner, args.event, args.sum)
            print(f"Created {args.name}. Rebuild, then review verify --snapshot {args.name}.")
        elif args.command == "generate":
            text = plan.header()
            if not args.header.exists() or args.header.read_text() != text:
                args.header.write_text(text, encoding="utf-8")
            print(";".join(plan.packages))
        elif args.command == "abi":
            plan.check_abi(args.package, args.header)
        elif args.command == "verify":
            require(args.ticks >= 0, "expected nonnegative tick count")
            return verify(plan, args)
        elif args.json:
            print(json.dumps(dict(ok=True, packages=plan.packages, writers=plan.owners,
                                  inputs=plan.inputs, sums=plan.sums, rules=plan.rules), sort_keys=True))
        else:
            for key, rule in plan.rules.items():
                print(f"{plan.describe(key)} <- {', '.join(rule['reads'])} "
                      f"via {rule['export']}" + (f" -> {rule['sum']}" if "sum" in rule else ""))
        return 0
    except (ValueError, OSError, subprocess.CalledProcessError) as error:
        if args.json:
            print(json.dumps(dict(ok=False, error=str(error))))
        else:
            print(f"Alpine {args.command} failed: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
