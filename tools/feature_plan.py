"""Validate the version 1 feature contract and generate a header-only World."""

import json
import re
from pathlib import Path


class Conflict(ValueError):
    pass


def require(condition, message):
    if not condition:
        raise Conflict(message)


def load(path):
    def unique(items):
        data = {}
        for key, value in items:
            require(key not in data, f"{path}: duplicate key {key!r}")
            data[key] = value
        return data

    try:
        return json.loads(path.read_text(encoding="utf-8"), object_pairs_hook=unique)
    except json.JSONDecodeError as exc:
        raise Conflict(f"{path}: {exc}") from exc


def fields(data, required, where, optional=()):
    require(isinstance(data, dict), f"{where}: expected an object")
    missing = set(required) - data.keys()
    extra = data.keys() - set(required) - set(optional)
    require(not missing and not extra,
            f"{where}: missing {sorted(missing)}, unknown {sorted(extra)}")


# Names become C++ members, C symbols, and CMake target components.
RESERVED = set("""alignas alignof and and_eq asm auto bitand bitor bool break case catch
char char8_t char16_t char32_t class compl concept const consteval constexpr constinit
continue co_await co_return co_yield decltype default delete do double else enum explicit
export extern false float for friend goto if inline int long mutable namespace new noexcept
not not_eq nullptr operator or or_eq private protected public register requires return
short signed sizeof static struct switch template this thread_local throw true try typedef
typeid typename union unsigned using virtual void volatile wchar_t while xor xor_eq
tick main""".split())


def identifier(value, where):
    require(isinstance(value, str) and re.fullmatch(r"[a-z][a-z0-9]*(_[a-z0-9]+)*", value)
            and value not in RESERVED, f"{where}: invalid identifier {value!r}")
    return value


def names(items, where):
    require(isinstance(items, list), f"{where}: expected an array")
    for item in items:
        identifier(item, where)
    require(len(set(items)) == len(items), f"{where}: duplicate names")
    return items


class Plan:
    def __init__(self, root, target):
        self.root = Path(root).resolve()
        self.target = identifier(target, "target")
        contract = load(self.root / "contract.json")
        fields(contract, ["version", "inputs", "sums"], "contract.json")
        require(type(contract["version"]) is int and contract["version"] == 1,
                "contract.json: expected version 1")
        self.inputs = names(contract["inputs"], "contract.json inputs")
        self.sums = names(contract["sums"], "contract.json sums")
        self.owners = {}
        self.rules = {}
        self.packages = {}
        writers = {}
        exports = {}

        def claim(table, key, owner):
            previous = table.setdefault(key, owner)
            require(previous == owner, f"{key!r} claimed by both {previous} and {owner}")

        for key in self.inputs:
            claim(writers, key, "contract.json input")
        for key in self.sums:
            claim(writers, key, "contract.json sum")
        for folder in sorted(self.root.iterdir()):
            if not folder.is_dir() or folder.name.startswith("."):
                continue
            package = identifier(folder.name, "folder")
            path = f"{package}/feature.json"
            require((folder / "package.blood").is_file(), f"{package}: missing package.blood")
            spec = load(folder / "feature.json")
            fields(spec, ["owner", "outputs"], path)
            owner = identifier(spec["owner"], path + " owner")
            self.packages[package] = owner
            outputs = spec["outputs"]
            require(isinstance(outputs, dict) and outputs, f"{path}: expected outputs")
            for key, rule in sorted(outputs.items()):
                identifier(key, path)
                where = f"{path} ({owner}) output {key}"
                claim(writers, key, where)
                fields(rule, ["export", "reads"], where, ["sum", "initial"])
                symbol = identifier(rule["export"], where)
                claim(exports, symbol, where)
                names(rule["reads"], where + " reads")
                if "sum" in rule:
                    require(rule["sum"] in self.sums, f"{where}: unknown sum {rule['sum']!r}")
                initial = rule.get("initial", 0)
                require(type(initial) is int and -(2**31) <= initial < 2**31,
                        f"{where}: initial must be i32")
                self.rules[key] = rule
                self.owners[key] = package

        self.rules = dict(sorted(self.rules.items()))
        self.columns = ["tick", *self.inputs, *self.rules, *self.sums]
        for key, rule in self.rules.items():
            for source in rule["reads"]:
                require(source in self.rules or source in self.inputs,
                        f"{self.describe(key)} reads {source!r} without a provider. "
                        f"Declare an input or add the feature that writes it.")

    def describe(self, key):
        folder = self.owners[key]
        return f"{folder}/feature.json ({self.packages[folder]}) output {key}"

    def prefix(self, package):
        return f"{self.target}_{package}_rt"

    def check_abi(self, folder, header):
        # Validate the compiler's actual declarations, including argument order.
        # Cross-checking names catches swapped parameters with identical types.
        prefix = self.prefix(folder)
        text = Path(header).read_text(encoding="utf-8")
        api, separator, _ = text.partition("/* Embedding runtime:")
        require(separator, f"{folder}: unknown Blood header format")
        symbols = {}
        for line in api.splitlines():
            if line.startswith("extern ") and line != 'extern "C" {':
                match = re.search(r"\b(\w+)\(.*\);$", line)
                require(match, f"{folder}: unsupported export {line}")
                symbols[match[1]] = line
        for key, rule in self.rules.items():
            if self.owners[key] != folder:
                continue
            symbol = rule["export"]
            args = ", ".join("int32_t " + col for col in rule["reads"]) or "void"
            expected = f"extern int32_t {symbol}({args});"
            actual = symbols.pop(symbol, "<missing>")
            require(expected == actual, f"{self.describe(key)}: expected {expected} "
                    f"got {actual} in {prefix}.h")
        require(not symbols, f"{folder}: undeclared Blood exports {sorted(symbols)}")

    def header(self):
        lines = ["// Generated by Alpine. Edit the feature folders.",
                 "#pragma once", "#include <alpine/world.hpp>", "#include <ostream>",
                 "#include <stdexcept>", "#include <string>"]
        for package in self.packages:
            lines.append(f'#include "{self.prefix(package)}.h"')
        lines.append(f"namespace alpine::features::{self.target} {{")
        for label, keys, kind in [("Input", self.inputs, "int32_t"),
                                  ("Values", self.rules, "int32_t"),
                                  ("Totals", self.sums, "int64_t")]:
            lines.append(f"struct {label} {{")
            lines.extend(f"    std::{kind} {key} = 0;" for key in keys)
            lines.append("};")
        # Forward declarations allow two rules to read one another's previous value.
        lines.extend(f"struct System_{key};" for key in self.rules)
        for key, rule in self.rules.items():
            prefix = self.prefix(self.owners[key])
            args = ", ".join(f"input.{src}" if src in self.inputs
                             else f"before.template get<System_{src}>().value"
                             for src in rule["reads"])
            lines.extend([
                f"struct System_{key} {{",
                f"    std::int32_t value = {rule.get('initial', 0)};",
                "    template<class View>",
                f"    System_{key} next(const View& before, const Input& input) const {{",
                "        (void)before; (void)input;",
                f"        auto result = ::{rule['export']}({args});",
                f"        if (::{prefix}_last_trap_code())",
                f'            throw std::runtime_error("{self.describe(key)}: " +',
                f"                                     std::string(::{prefix}_last_trap_msg()));",
                "        return {result};", "    }", "};"])
        types = "".join(", System_" + col for col in self.rules)
        lines.extend([f"using World = ::alpine::World<Input{types}>;",
                      "inline Values values(const World& world) {",
                      "    (void)world;", "    Values result;"])
        for key in self.rules:
            lines.append(f"    result.{key} = world.get<System_{key}>().value;")
        lines.extend(["    return result;", "}", "inline Totals totals(const World& world) {",
                      "    (void)world;", "    Totals result;"])
        for key, rule in self.rules.items():
            if "sum" in rule:
                lines.append(f"    result.{rule['sum']} += world.get<System_{key}>().value;")
        lines.extend(["    return result;", "}",
                      "inline void trace(std::ostream& out, const World& world, const Input& input = {}) {",
                      '    if (!world.tick()) out << "' + " ".join(self.columns) + r'\n";',
                      "    (void)input;", "    out << world.tick();"])
        for obj, keys in [("input", self.inputs), ("values", self.rules), ("totals", self.sums)]:
            if keys and obj != "input":
                lines.append(f"    const auto {obj}_row = {obj}(world);")
                obj += "_row"
            lines.extend(f"    out << ' ' << {obj}.{key};" for key in keys)
        lines.extend([r"    out << '\n';", "}", "}", ""])
        return "\n".join(lines)
