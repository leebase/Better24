#!/usr/bin/env python3
"""
Independent Cross-Language Parity & Completeness Gate for Better24 Phase 0.
Must be run with `python3 -B` (or PYTHONDONTWRITEBYTECODE=1) so no __pycache__ is created.
"""

from __future__ import annotations

import itertools
import json
import os
import subprocess
import sys
import time
from collections import Counter
from fractions import Fraction
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parent.parent
TS_CLI = ["node", str(ROOT / "packages/engine/bin/parity-cli.mjs")]
SWIFT_CLI = [str(ROOT / "apple/Better24Engine/.build/release/Better24ParityCLI")]
C_CLI_BIN = ROOT / "build/b24_parity_cli"
C_CLI = [str(C_CLI_BIN)]

M = (1 << 63) - 1  # 9223372036854775807
U64_MASK = (1 << 64) - 1
U64_MOD = 1 << 64


# ---------------------------------------------------------------------------
# Independent Python Reference Helpers (never shared with TS or Swift)
# ---------------------------------------------------------------------------

def py_splitmix64_next(state: int) -> tuple[int, int]:
    state = (state + 0x9E3779B97F4A7C15) & U64_MASK
    z = state
    z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & U64_MASK
    z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & U64_MASK
    z = z ^ (z >> 31)
    return state, z


def py_splitmix64_draws(seed: int, count: int) -> list[str]:
    s = seed
    out = []
    for _ in range(count):
        s, z = py_splitmix64_next(s)
        out.append(str(z))
    return out


def py_splitmix64_next_below(seed: int, bounds: list[int]) -> list[str]:
    s = seed
    out = []
    for n in bounds:
        threshold = (U64_MOD - n) % n
        while True:
            s, r = py_splitmix64_next(s)
            if r >= threshold:
                out.append(str(r % n))
                break
    return out


def py_parse_expr_fraction(expr: str) -> tuple[Any, list[int]]:
    """Independent strict recursive-descent parser using Python Fraction."""
    tokens: list[tuple[str, str]] = []
    i = 0
    while i < len(expr):
        ch = expr[i]
        if ch == " ":
            i += 1
        elif "0" <= ch <= "9":
            j = i
            while j < len(expr) and "0" <= expr[j] <= "9":
                j += 1
            tok = expr[i:j]
            assert not (len(tok) > 1 and tok[0] == "0"), f"Leading zero in {expr}"
            tokens.append(("INT", tok))
            i = j
        elif ch in ("(", ")"):
            tokens.append((ch, ch))
            i += 1
        elif ch in ("+", "-", "*", "/", "−", "×", "÷"):
            op_map = {"+": "add", "-": "sub", "−": "sub", "*": "mul", "×": "mul", "/": "div", "÷": "div"}
            tokens.append(("OP", op_map[ch]))
            i += 1
        else:
            raise AssertionError(f"Unexpected char {ch!r} in {expr!r}")

    pos = 0
    leaves: list[int] = []

    def parse_expr() -> Any:
        nonlocal pos
        left = parse_term()
        while pos < len(tokens) and tokens[pos][0] == "OP" and tokens[pos][1] in ("add", "sub"):
            op = tokens[pos][1]
            pos += 1
            right = parse_term()
            left = ("bin", op, left, right)
        return left

    def parse_term() -> Any:
        nonlocal pos
        left = parse_factor()
        while pos < len(tokens) and tokens[pos][0] == "OP" and tokens[pos][1] in ("mul", "div"):
            op = tokens[pos][1]
            pos += 1
            right = parse_factor()
            left = ("bin", op, left, right)
        return left

    def parse_factor() -> Any:
        nonlocal pos
        assert pos < len(tokens), f"Unexpected EOF in {expr}"
        kind, val = tokens[pos]
        if kind == "INT":
            pos += 1
            iv = int(val)
            leaves.append(iv)
            return ("leaf", iv)
        if kind == "(":
            pos += 1
            inner = parse_expr()
            assert pos < len(tokens) and tokens[pos][0] == ")", f"Missing ) in {expr}"
            pos += 1
            return inner
        raise AssertionError(f"Bad token {tokens[pos]} in {expr}")

    ast = parse_expr()
    assert pos == len(tokens), f"Trailing tokens in {expr}"
    return ast, leaves


def py_eval_ast_fraction(ast: Any) -> Fraction:
    if ast[0] == "leaf":
        return Fraction(ast[1], 1)
    _, op, l, r = ast
    lv = py_eval_ast_fraction(l)
    rv = py_eval_ast_fraction(r)
    if op == "add":
        return lv + rv
    if op == "sub":
        return lv - rv
    if op == "mul":
        return lv * rv
    assert rv != 0, "Zero division in evaluated AST"
    return lv / rv


def py_format_ast(ast: Any) -> str:
    if ast[0] == "leaf":
        return str(ast[1])
    _, op, l, r = ast
    prec = lambda n: 3 if n[0] == "leaf" else (1 if n[1] in ("add", "sub") else 2)
    p = 1 if op in ("add", "sub") else 2
    ls = py_format_ast(l)
    if prec(l) < p:
        ls = f"({ls})"
    rs = py_format_ast(r)
    if r[0] == "bin" and prec(r) <= p:
        rs = f"({rs})"
    sym = {"add": " + ", "sub": " - ", "mul": " * ", "div": " / "}[op]
    return f"{ls}{sym}{rs}"


def py_canonical_key(ast: Any) -> str:
    def collect_add(n: Any, pol: int, out: list[tuple[Any, int]]) -> None:
        if n[0] == "bin" and n[1] in ("add", "sub"):
            collect_add(n[2], pol, out)
            collect_add(n[3], pol if n[1] == "add" else -pol, out)
        else:
            out.append((n, pol))

    def collect_mul(n: Any, pol: int, out: list[tuple[Any, int]]) -> None:
        if n[0] == "bin" and n[1] in ("mul", "div"):
            collect_mul(n[2], pol, out)
            collect_mul(n[3], pol if n[1] == "mul" else -pol, out)
        else:
            out.append((n, pol))

    def norm(n: Any) -> tuple[Fraction, int, str]:
        if n[0] == "leaf":
            v = Fraction(n[1], 1)
            s = 1 if v > 0 else (-1 if v < 0 else 0)
            return v, s, f"L({n[1]})"
        v = py_eval_ast_fraction(n)
        op = n[1]
        if op in ("add", "sub"):
            boundary: list[tuple[Any, int]] = []
            collect_add(n, 1, boundary)
            pos_t, neg_t, pos_z, pos_nz, neg_nz = [], [], [], [], []
            for ch, pol in boundary:
                _, cs, ck = norm(ch)
                if cs == 0:
                    pos_t.append(ck)
                    pos_z.append(ck)
                elif pol * cs == 1:
                    pos_t.append(ck)
                    pos_nz.append(ck)
                else:
                    neg_t.append(ck)
                    neg_nz.append(ck)
            fmt_s = lambda p, q: f"S([{','.join(p)}]|[{','.join(q)}])"
            if v > 0:
                return v, 1, fmt_s(sorted(pos_t), sorted(neg_t))
            if v < 0:
                return v, -1, fmt_s(sorted(neg_t), sorted(pos_t))
            k1 = fmt_s(sorted(pos_z + pos_nz), sorted(neg_nz))
            k2 = fmt_s(sorted(pos_z + neg_nz), sorted(pos_nz))
            return v, 0, min(k1, k2)
        else:
            boundary = []
            collect_mul(n, 1, boundary)
            num_f, den_f = [], []
            neg_c = 0
            has_zero_num = False
            for ch, pol in boundary:
                _, cs, ck = norm(ch)
                if pol == 1:
                    num_f.append(ck)
                    if cs == 0:
                        has_zero_num = True
                else:
                    den_f.append(ck)
                if cs == -1:
                    neg_c += 1
            key = f"P([{','.join(sorted(num_f))}]|[{','.join(sorted(den_f))}])"
            s = 0 if has_zero_num else (1 if neg_c % 2 == 0 else -1)
            return v, s, key

    _, sign, key = norm(ast)
    prefix = "+" if sign == 1 else ("-" if sign == -1 else "0")
    return f"{prefix}:{key}"


def py_rank_tuple(sol: dict[str, Any]) -> tuple[int, bool, bool, bool, bytes]:
    return (
        sol["complexityScore"],
        sol["hasFraction"],
        sol["hasNegative"],
        sol["usesDiv"],
        sol["expr"].encode("utf-8"),
    )


def py_format_rational(f: Fraction) -> dict[str, str]:
    return {"num": str(f.numerator), "den": str(f.denominator)}


def py_format_rational_disp(f: Fraction) -> str:
    return str(f.numerator) if f.denominator == 1 else f"{f.numerator}/{f.denominator}"


def py_find_first_leaf_pair(ast: Any) -> tuple[Fraction, str, Fraction, Fraction] | None:
    if ast[0] == "leaf":
        return None
    _, op, l, r = ast
    res = py_find_first_leaf_pair(l)
    if res is not None:
        return res
    res = py_find_first_leaf_pair(r)
    if res is not None:
        return res
    if l[0] == "leaf" and r[0] == "leaf":
        lv = Fraction(l[1], 1)
        rv = Fraction(r[1], 1)
        if op == "add":
            val = lv + rv
        elif op == "sub":
            val = lv - rv
        elif op == "mul":
            val = lv * rv
        else:
            val = lv / rv
        return lv, op, rv, val
    return None


def py_expected_hints(solvable: bool, pref_summary: dict[str, Any] | None, pref_ast: Any, distinct_cnt: int) -> list[dict[str, Any]]:
    if not solvable or pref_summary is None or pref_ast is None:
        return [
            {
                "solvable": False,
                "tier": t,
                "kind": "unsolvable",
                "message": "No solution exists for this hand.",
            }
            for t in (1, 2, 3)
        ]
    op_labels = {
        "add": ("+", "addition (+)"),
        "sub": ("−", "subtraction (−)"),
        "mul": ("×", "multiplication (×)"),
        "div": ("÷", "division (÷)"),
    }
    root_op = pref_ast[1]
    h1 = {
        "solvable": True,
        "tier": 1,
        "kind": "last_step_op",
        "op": root_op,
        "message": f"Final step uses {op_labels[root_op][1]}",
    }
    pair = py_find_first_leaf_pair(pref_ast)
    assert pair is not None
    lv, fop, rv, rval = pair
    h2 = {
        "solvable": True,
        "tier": 2,
        "kind": "first_step",
        "left": py_format_rational(lv),
        "op": fop,
        "right": py_format_rational(rv),
        "result": py_format_rational(rval),
        "message": f"Try combining {py_format_rational_disp(lv)} {op_labels[fop][0]} {py_format_rational_disp(rv)} = {py_format_rational_disp(rval)}",
    }
    noun = "solution" if distinct_cnt == 1 else "solutions"
    h3 = {
        "solvable": True,
        "tier": 3,
        "kind": "full_solution",
        "expr": pref_summary["expr"],
        "distinctSolutionCount": distinct_cnt,
        "message": f"{pref_summary['expr']} = 24 ({distinct_cnt} distinct {noun})",
    }
    return [h1, h2, h3]


def py_independent_solve_hand(hand: list[int]) -> dict[str, Any]:
    """Independent recursive tree enumeration over 4-element tuple in Python."""
    # Each state element: (val: Fraction, has_frac, has_neg, uses_div, add_mul_only, score, is_bin, ast)
    items = [
        (Fraction(x, 1), False, False, False, True, 0, False, ("leaf", x))
        for x in hand
    ]

    by_key: dict[str, tuple[dict[str, Any], Any]] = {}
    best_overall: tuple[dict[str, Any], Any] | None = None
    best_add_mul: tuple[dict[str, Any], Any] | None = None
    best_no_frac: tuple[dict[str, Any], Any] | None = None
    any_sol = False
    req_frac = True
    req_neg = True
    add_mul_ok = False
    min_score = 10**9

    def dfs(pool: list[Any]) -> None:
        nonlocal any_sol, req_frac, req_neg, add_mul_ok, min_score
        nonlocal best_overall, best_add_mul, best_no_frac
        if len(pool) == 1:
            val, hf, hn, ud, amo, sc, _, ast = pool[0]
            if val == 24:
                any_sol = True
                if not hf:
                    req_frac = False
                if not hn:
                    req_neg = False
                if amo:
                    add_mul_ok = True
                if sc < min_score:
                    min_score = sc
                ckey = py_canonical_key(ast)
                summary = {
                    "canonicalKey": ckey,
                    "expr": py_format_ast(ast),
                    "complexityScore": sc,
                    "hasFraction": hf,
                    "hasNegative": hn,
                    "usesDiv": ud,
                    "addMulOnly": amo,
                }
                rk = py_rank_tuple(summary)
                prev = by_key.get(ckey)
                if prev is None or rk < py_rank_tuple(prev[0]):
                    by_key[ckey] = (summary, ast)
                if best_overall is None or rk < py_rank_tuple(best_overall[0]):
                    best_overall = (summary, ast)
                if amo and (best_add_mul is None or rk < py_rank_tuple(best_add_mul[0])):
                    best_add_mul = (summary, ast)
                if not hf and (best_no_frac is None or rk < py_rank_tuple(best_no_frac[0])):
                    best_no_frac = (summary, ast)
            return

        n = len(pool)
        for i in range(n):
            for j in range(n):
                if i == j:
                    continue
                lv, lhf, lhn, lud, lamo, lsc, _, last = pool[i]
                rv, rhf, rhn, rud, ramo, rsc, rbin, rast = pool[j]
                rest = [pool[k] for k in range(n) if k != i and k != j]
                for op in ("add", "sub", "mul", "div"):
                    if op == "div" and rv == 0:
                        continue
                    if op == "add":
                        nv = lv + rv
                        sc_op = 1
                    elif op == "mul":
                        nv = lv * rv
                        sc_op = 1
                    elif op == "sub":
                        nv = lv - rv
                        sc_op = 2 + (4 if nv < 0 else 0)
                    else:
                        nv = lv / rv
                        sc_op = 3 + (6 if nv.denominator > 1 else 0)
                    nest = 2 if (op in ("sub", "div") and rbin) else 0
                    nxt = (
                        nv,
                        lhf or rhf or nv.denominator > 1,
                        lhn or rhn or nv < 0,
                        lud or rud or op == "div",
                        lamo and ramo and op in ("add", "mul"),
                        lsc + rsc + sc_op + nest,
                        True,
                        ("bin", op, last, rast),
                    )
                    dfs(rest + [nxt])

    dfs(items)
    if not any_sol or best_overall is None:
        return {
            "solvable": False,
            "distinctSolutionCount": 0,
            "requiresFraction": None,
            "requiresNegative": None,
            "addMulOnlySolvable": False,
            "minComplexityScore": None,
            "difficultyDots": None,
            "preferredSolution": None,
            "solutions": [],
            "_preferredAst": None,
            "_easyMedium": None,
            "_hints": py_expected_hints(False, None, None, 0),
        }

    solutions = [
        v[0] for _, v in sorted(by_key.items(), key=lambda kv: kv[0].encode("utf-8"))
    ]
    cnt = len(solutions)
    if req_frac or req_neg or (cnt == 1 and min_score >= 7) or min_score >= 9:
        dots = 3
    elif add_mul_ok or (cnt >= 5 and min_score <= 5):
        dots = 1
    else:
        dots = 2
    pref_sum, pref_ast = best_overall
    easy_med = best_add_mul or best_no_frac or best_overall
    return {
        "solvable": True,
        "distinctSolutionCount": cnt,
        "requiresFraction": req_frac,
        "requiresNegative": req_neg,
        "addMulOnlySolvable": add_mul_ok,
        "minComplexityScore": min_score,
        "difficultyDots": dots,
        "preferredSolution": pref_sum,
        "solutions": solutions,
        "_preferredAst": pref_ast,
        "_easyMedium": easy_med,
        "_hints": py_expected_hints(True, pref_sum, pref_ast, cnt),
    }


def py_shuffle_in_place(items: list[Any], seed: int) -> list[Any]:
    s = seed
    for i in range(len(items) - 1, 0, -1):
        n = i + 1
        threshold = (U64_MOD - n) % n
        while True:
            s, r = py_splitmix64_next(s)
            if r >= threshold:
                j = r % n
                break
        items[i], items[j] = items[j], items[i]
    return items


def py_deal_classic(all_495_items: list[dict[str, Any]], seed: int, diff_filter: str | int, limit: int | None) -> dict[str, Any]:
    filtered = [
        item["analysis"]
        for item in all_495_items
        if item["analysis"]["solvable"] and (diff_filter == "all" or item["analysis"]["difficultyDots"] == diff_filter)
    ]
    if not filtered:
        return {"hands": [], "exhausted": True}
    shuffled = list(filtered)
    py_shuffle_in_place(shuffled, seed)
    cnt = len(shuffled) if limit is None else min(limit, len(shuffled))
    hands = []
    rots = [0, 90, 180, 270]
    for i in range(cnt):
        a = shuffled[i]
        h = a["hand"]
        slots = [{"value": h[k], "redHighlight": h[k] in (6, 9), "rotationDeg": rots[k]} for k in range(4)]
        hands.append({"hand": h, "handKey": a["handKey"], "slots": slots, "analysis": a})
    return {"hands": hands, "exhausted": cnt >= len(shuffled)}


def py_deal_playing_cards(deck_type: str, seed: int, guaranteed_solvable: bool, limit: int | None) -> dict[str, Any]:
    max_rank = 10 if deck_type == "playing_cards_a10" else 13
    deck = [
        {"id": f"{rank}_{suit}", "rank": rank, "suit": suit}
        for rank in range(1, max_rank + 1)
        for suit in ("spades", "hearts", "diamonds", "clubs")
    ]
    py_shuffle_in_place(deck, seed)
    total_blocks = len(deck) // 4
    hands = []
    block = 0
    while block < total_blocks:
        if limit is not None and len(hands) >= limit:
            break
        base = block * 4
        block += 1
        cards = deck[base : base + 4]
        hand = [c["rank"] for c in cards]
        solved = py_independent_solve_hand(hand)
        if guaranteed_solvable and not solved["solvable"]:
            continue
        hands.append({"cards": cards, "hand": hand})
    return {"hands": hands, "exhausted": block >= total_blocks}


def py_simulate_bot(seed: int, hand: list[int], skill: str, solved_cache: dict[tuple[int, ...], dict[str, Any]]) -> dict[str, Any]:
    key = tuple(hand)
    if key not in solved_cache:
        solved_cache[key] = py_independent_solve_hand(hand)
    solved = solved_cache[key]
    if not solved["solvable"]:
        return {
            "willSolve": False,
            "claimTimeMs": 0,
            "solveDurationMs": 0,
            "chosenSolution": None,
            "executionSteps": [],
        }
    table = {
        ("easy", 1): (85, 85, 7000, 13000, 2500, 4500),
        ("easy", 2): (60, 60, 10000, 18000, 3500, 6000),
        ("easy", 3): (30, 15, 14000, 24000, 4500, 7500),
        ("medium", 1): (95, 95, 4500, 8500, 1800, 3200),
        ("medium", 2): (80, 80, 6500, 12500, 2400, 4200),
        ("medium", 3): (55, 35, 9500, 16500, 3200, 5500),
        ("hard", 1): (99, 99, 2800, 5200, 1200, 2200),
        ("hard", 2): (92, 92, 4000, 7500, 1600, 2800),
        ("hard", 3): (80, 70, 5500, 10500, 2200, 3800),
        ("master", 1): (100, 100, 1600, 3000, 800, 1400),
        ("master", 2): (98, 98, 2200, 4200, 1000, 1800),
        ("master", 3): (95, 92, 3000, 5800, 1400, 2400),
    }
    base_pct, frac_pct, cmin, cmax, smin, smax = table[(skill, solved["difficultyDots"])]
    eff_pct = frac_pct if solved["requiresFraction"] else base_pct

    s = seed
    def next_below(n: int) -> int:
        nonlocal s
        thresh = (U64_MOD - n) % n
        while True:
            s, r = py_splitmix64_next(s)
            if r >= thresh:
                return r % n

    roll = next_below(100)
    if roll >= eff_pct:
        return {
            "willSolve": False,
            "claimTimeMs": 0,
            "solveDurationMs": 0,
            "chosenSolution": None,
            "executionSteps": [],
        }
    claim_ms = cmin + next_below(cmax - cmin + 1)
    solve_ms = smin + next_below(smax - smin + 1)
    if skill in ("easy", "medium"):
        chosen_sol, chosen_ast = solved["_easyMedium"]
    else:
        chosen_sol, chosen_ast = solved["preferredSolution"], solved["_preferredAst"]

    used = [False, False, False, False]
    steps = []
    next_id = 4

    def visit(node: Any) -> int:
        nonlocal next_id
        if node[0] == "leaf":
            for idx_i in range(4):
                if not used[idx_i] and hand[idx_i] == node[1]:
                    used[idx_i] = True
                    return idx_i
            raise AssertionError("Leaf mismatch")
        lid = visit(node[2])
        rid = visit(node[3])
        steps.append({"leftTileId": lid, "op": node[1], "rightTileId": rid})
        nid = next_id
        next_id += 1
        return nid

    visit(chosen_ast)
    return {
        "willSolve": True,
        "claimTimeMs": claim_ms,
        "solveDurationMs": solve_ms,
        "chosenSolution": chosen_sol,
        "executionSteps": steps,
    }


def verify_solution_soundness(hand: list[int], sol: dict[str, Any]) -> None:
    ast, leaves = py_parse_expr_fraction(sol["expr"])
    assert sorted(leaves) == sorted(hand), f"Wrong leaves {leaves} for {hand} in {sol['expr']}"
    val = py_eval_ast_fraction(ast)
    assert val == 24, f"Expr {sol['expr']} evaluated to {val} != 24"
    assert py_format_ast(ast) == sol["expr"], f"Round-trip format mismatch: {py_format_ast(ast)} != {sol['expr']}"
    assert py_canonical_key(ast) == sol["canonicalKey"], f"Canonical key mismatch for {sol['expr']}"


# ---------------------------------------------------------------------------
# Manifest Construction (All 9 Test Vector Categories)
# ---------------------------------------------------------------------------

def build_manifest() -> tuple[list[dict[str, Any]], dict[str, list[int]]]:
    cmds: list[dict[str, Any]] = []
    tags: dict[str, list[int]] = {}

    def add(tag: str, cmd: dict[str, Any]) -> int:
        idx = len(cmds)
        cmds.append(cmd)
        tags.setdefault(tag, []).append(idx)
        return idx

    # 1. All 495 Classic hands + ALL solutions + 3 hint tiers
    add("all_495", {"cmd": "solve_all_495", "withHints": True})

    # 2. 100+ dealt Playing-Card hands (50+ a10, 50+ ak) + Classic deck filters
    for seed in ["0", "1", "42", "999", "18446744073709551615"]:
        add("decks_a10_false", {"cmd": "deal_playing_cards", "deckType": "playing_cards_a10", "seed": seed, "guaranteedSolvable": False, "limit": None})
        add("decks_a10_true", {"cmd": "deal_playing_cards", "deckType": "playing_cards_a10", "seed": seed, "guaranteedSolvable": True, "limit": None})
        add("decks_ak_false", {"cmd": "deal_playing_cards", "deckType": "playing_cards_ak", "seed": seed, "guaranteedSolvable": False, "limit": None})
        add("decks_ak_true", {"cmd": "deal_playing_cards", "deckType": "playing_cards_ak", "seed": seed, "guaranteedSolvable": True, "limit": None})
    add("decks_classic_all", {"cmd": "deal_classic", "seed": "42", "difficultyFilter": "all", "limit": 10})
    add("decks_classic_1", {"cmd": "deal_classic", "seed": "42", "difficultyFilter": 1, "limit": 10})
    add("decks_classic_2", {"cmd": "deal_classic", "seed": "42", "difficultyFilter": 2, "limit": 10})
    add("decks_classic_3", {"cmd": "deal_classic", "seed": "42", "difficultyFilter": 3, "limit": None})
    add("decks_classic_0", {"cmd": "deal_classic", "seed": "42", "difficultyFilter": 3, "limit": 0})

    # 3. Rational overflow & boundary vectors
    rational_ops = [
        ({"num": str(M), "den": "2"}, "add", {"num": str(M), "den": "2"}),
        ({"num": str(M), "den": "1"}, "add", {"num": "1", "den": "1"}),
        ({"num": str(-M), "den": "1"}, "sub", {"num": "1", "den": "1"}),
        ({"num": "1", "den": "1"}, "div", {"num": "0", "den": "1"}),
        ({"num": str(M), "den": "1"}, "mul", {"num": "2", "den": "1"}),
        ({"num": str(M), "den": "1"}, "div", {"num": "1", "den": "2"}),
        ({"num": str(M - 1), "den": "1"}, "add", {"num": "1", "den": "1"}),
        ({"num": "1", "den": str(M)}, "add", {"num": "1", "den": str(M - 1)}),
        ({"num": "8", "den": "3"}, "add", {"num": "-8", "den": "3"}),
    ]
    for a, op, b in rational_ops:
        add("rational_op", {"cmd": "rational_op", "a": a, "op": op, "b": b})

    rational_norms = [
        ("0", "5"),
        ("4", "-6"),
        (str(-M - 1), "1"),
        ("1", str(-M - 1)),
        ("0", "0"),
        ("99999999999999999999999999999999999999999", "1"),
        (str(1 << 129), str(1 << 67)),
        (str(1 << 129), "0"),
        (str(M * 2), "2"),
        ("+5", "0"),
    ]
    for num, den in rational_norms:
        add("rational_norm", {"cmd": "rational_norm", "num": num, "den": den})

    # 4. Canonical normalization edge cases
    canon_exprs = [
        "(7 - 3) * (8 - 2)",
        "(3 - 7) * (2 - 8)",
        "(7 - 3) * (2 - 8)",
        "4 / (2 / (3 - 3))",
        "8 * (3 / 2) * 2",
        "8 / (3 - 8 / 3)",
        "(3 - 3) + (4 - 4)",
        "((3 - 3) + 5) - 5",
        "(5 - 5) - (3 - 3)",
        "(3 - 3) * (4 - 8)",
        "(8 - 4) * (3 - 3)",
        "(10 - 2) * (12 / 4)",
        "(2 - 10) * (12 / 4)",
        "((3 - 3) * 4 + 2) - 8",
        "8 - ((3 - 3) * 4 + 2)",
    ]
    for expr in canon_exprs:
        add("canonical_ast", {"cmd": "canonical_ast", "expr": expr})

    # 5. Pinned Reducer sequences
    add("reducer_solve_undo_reset", {
        "cmd": "reducer_sequence",
        "hand": [3, 3, 8, 8],
        "actions": [
            {"type": "undo"},
            {"type": "step", "left": 2, "op": "div", "right": 0},
            {"type": "step", "left": 1, "op": "sub", "right": 4},
            {"type": "step", "left": 3, "op": "div", "right": 5},
            {"type": "step", "left": 6, "op": "add", "right": 6},
            {"type": "step", "left": 6, "op": "pow", "right": 6},
            {"type": "undo"},
            {"type": "step", "left": 0, "op": "add", "right": 0},
            {"type": "step", "left": 0, "op": "add", "right": 99},
            {"type": "step", "left": 3, "op": "div", "right": 5},
            {"type": "reset"},
        ],
    })
    add("reducer_dead_end_and_div0", {
        "cmd": "reducer_sequence",
        "hand": [3, 3, 4, 2],
        "actions": [
            {"type": "step", "left": 0, "op": "sub", "right": 1},
            {"type": "step", "left": 3, "op": "div", "right": 4},
            {"type": "step", "left": 2, "op": "div", "right": 4},
            {"type": "step", "left": 2, "op": "add", "right": 4},
        ],
    })

    # 6. Pinned Parser vectors (45+ cases)
    parser_cases: list[tuple[list[int], str]] = [
        ([3, 3, 8, 8], "8 / (3 - 8 / 3)"),
        ([3, 3, 8, 8], "8 ÷ (3 − 8 ÷ 3)"),
        ([1, 2, 3, 4], "1 × 2 × 3 × 4"),
        ([1, 2, 3, 4], "1 + 2 + 3 + 4"),
        ([8, 3, 2, 2], "8 * (3 / 2) * 2"),
        ([24, 1, 1, 1], "24 * 1 * 1 * 1"),
        ([1, 2, 3, 25], "1 + 2 + 3 + 25"),
        ([1, 2, 3, 25], " " * 130),
        ([1, 2, 3, 25], ""),
        ([1, 2, 3, 4], " " * 129),
        ([1, 2, 3, 4], "1 + 2 + 3 + 4" + " " * 115),  # exactly 128 bytes
        ([1, 2, 3, 4], "1 + 2 + 3 + 4" + " " * 116),  # 129 bytes -> INPUT_TOO_LONG
        ([1, 2, 3, 4], "−" * 43),                     # 129 UTF-8 bytes -> INPUT_TOO_LONG
        ([1, 2, 3, 4], "−" * 42),                     # 126 UTF-8 bytes -> SYNTAX_ERROR
        ([1, 2, 3, 4], ""),
        ([1, 2, 3, 4], "    "),
        ([1, 2, 3, 4], "\t"),
        ([1, 2, 3, 4], "1+2+3+4\n"),
        ([1, 2, 3, 4], "1 2 + 3 + 4"),
        ([1, 2, 3, 8], "08 + 1 + 2 + 3"),
        ([1, 2, 3, 4], "00 + 1 + 2 + 3"),
        ([1, 2, 3, 4], "-1 + 2 + 3 + 4"),
        ([1, 2, 3, 4], "+1 + 2 + 3 + 4"),
        ([1, 2, 3, 4], "(1 + 2 + 3 + 4"),
        ([1, 2, 3, 4], "1 + 2) + 3 + 4"),
        ([1, 2, 3, 4], "() + 1 + 2 + 3"),
        ([1, 2, 3, 4], "1 + + 2 + 3 + 4"),
        ([1, 2, 3, 4], "1^2 + 3 + 4"),
        ([1, 2, 3, 4], "1.0 + 2 + 3 + 4"),
        ([1, 2, 3, 4], "1 + 2 + 3 + 4 )"),
        ([1, 2, 3, 4], "99999999999999999999999 + 1 + 2 + 3"),
        ([1, 2, 3, 4], "0 + 1 + 2 + 3"),
        ([1, 2, 3, 4], "1 + 2 + 3"),
        ([1, 2, 3, 4], "1 + 2 + 3 + 4 + 5"),
        ([1, 2, 3, 4], "1 + 2 + 3 + 5"),
        ([3, 3, 4, 2], "4 / (2 / (3 - 3))"),
        ([3, 3, 4, 2], "(4 / (3 - 3)) + 2"),
        ([1, 5, 5, 5], "5 * (5 - 1 / 5)"),
        ([1, 3, 4, 6], "6 / (1 - 3 / 4)"),
        ([4, 4, 7, 7], "(4 - 4 / 7) * 7"),
        ([2, 3, 5, 12], "12 / (5 - 3) * 2 + 2 - 2"),  # WRONG_NUMBERS
        ([7, 3, 8, 2], "(7 - 3) * (8 - 2)"),
        ([7, 3, 8, 2], "(3 - 7) * (2 - 8)"),
        ([7, 3, 8, 2], "(7 - 3) * (2 - 8)"),
    ]
    for hand, inp in parser_cases:
        add("verify_expr", {"cmd": "verify_expr", "hand": hand, "input": inp})

    # 7. Pinned SplitMix64 raw draws, strict seed parsing (N2) & nextBelow (N3)
    for seed in ["0", "1", "42", "18446744073709551615"]:
        add("splitmix_draws", {"cmd": "splitmix_draws", "seed": seed, "count": 64})
    for bad_seed in ["", "+5", "-0", "0x10", " 42 ", "01", "18446744073709551616"]:
        add("splitmix_bad_seed", {"cmd": "splitmix_draws", "seed": bad_seed, "count": 1})
    add("splitmix_next_below", {
        "cmd": "splitmix_next_below",
        "seed": "42",
        "bounds": ["1", "2", "3", "7", "100", "1000000007", "9223372036854775809", "18446744073709551615"],
    })
    for bnd in ["0", "1", "18446744073709551615", "18446744073709551616"]:
        add("splitmix_next_below_bounds", {"cmd": "splitmix_next_below", "seed": "42", "bounds": [bnd]})

    # 8. Pinned Bot decision vectors (60 cases: 4 skills * 5 hands * 3 seeds)
    bot_hands = [
        [1, 2, 3, 4],  # 1-dot
        [2, 3, 4, 5],  # 2-dot
        [1, 2, 7, 7],  # 3-dot non-fraction or check
        [3, 3, 8, 8],  # 3-dot requiresFraction
        [1, 1, 1, 1],  # unsolvable
    ]
    for skill in ["easy", "medium", "hard", "master"]:
        for h in bot_hands:
            for seed in ["0", "17", "999999"]:
                add("bot_decision", {"cmd": "bot_decision", "seed": seed, "hand": h, "skillLevel": skill})

    # 9. Pinned Telemetry vectors (12 cases)
    add("telemetry_valid_mixed", {
        "cmd": "telemetry_summarize",
        "records": [
            # classic dot 1: hand 1,2,3,4 (5 solves @ 800 = easier vs 1000 baseline -> 5*800=4000 <= 4*1000=4000 inclusive!)
            *[{"handKey": "1,2,3,4", "deckType": "classic_1_9", "mathDots": 1, "solveMs": 800, "hintsUsed": 0, "solved": True} for _ in range(5)],
            # hand 2,2,2,3 (5 solves @ 1250 = harder vs 1000? Wait baseline will be pooled!)
            *[{"handKey": "2,2,2,3", "deckType": "classic_1_9", "mathDots": 1, "solveMs": 1250, "hintsUsed": 1, "solved": True} for _ in range(5)],
            # hand 1,1,1,8 (< 5 solves -> insufficient_data)
            {"handKey": "1,1,1,8", "deckType": "classic_1_9", "mathDots": 1, "solveMs": 1000, "hintsUsed": 0, "solved": True},
            {"handKey": "1,1,1,8", "deckType": "classic_1_9", "mathDots": 1, "solveMs": 1001, "hintsUsed": 0, "solved": True},
            {"handKey": "1,1,1,8", "deckType": "classic_1_9", "mathDots": 1, "solveMs": 9999, "hintsUsed": 2, "solved": False},
        ],
    })
    # Exact inclusive 4/5 and 5/4 drift boundary test
    add("telemetry_drift_boundaries", {
        "cmd": "telemetry_summarize",
        "records": [
            # pooled median = 1000 (16 solves: 5@800, 6@1000, 5@1250 -> sorted[7]=1000, sorted[8]=1000 -> 1000)
            *[{"handKey": "1,1,2,3", "deckType": "playing_cards_a10", "mathDots": 2, "solveMs": 800, "hintsUsed": 0, "solved": True} for _ in range(5)],
            *[{"handKey": "1,2,3,5", "deckType": "playing_cards_a10", "mathDots": 2, "solveMs": 1000, "hintsUsed": 0, "solved": True} for _ in range(6)],
            *[{"handKey": "1,2,4,9", "deckType": "playing_cards_a10", "mathDots": 2, "solveMs": 1250, "hintsUsed": 0, "solved": True} for _ in range(5)],
            # null median group
            {"handKey": "3,3,8,8", "deckType": "playing_cards_ak", "mathDots": 3, "solveMs": 5000, "hintsUsed": 3, "solved": False},
        ],
    })
    # Even floor-average median check: (100 + 101) // 2 == 100
    add("telemetry_floor_median", {
        "cmd": "telemetry_summarize",
        "records": [
            {"handKey": "1,2,3,4", "deckType": "classic_1_9", "mathDots": 1, "solveMs": 100, "hintsUsed": 0, "solved": True},
            {"handKey": "1,2,3,4", "deckType": "classic_1_9", "mathDots": 1, "solveMs": 101, "hintsUsed": 0, "solved": True},
        ],
    })
    # Max safe solveMs boundary (N4)
    add("telemetry_max_solve_ms", {
        "cmd": "telemetry_summarize",
        "records": [
            {"handKey": "1,2,3,4", "deckType": "classic_1_9", "mathDots": 1, "solveMs": 9007199254740991, "hintsUsed": 0, "solved": True},
        ],
    })
    # Invalid telemetry records
    invalid_records = [
        [{"handKey": "8,3,3,8", "deckType": "classic_1_9", "mathDots": 3, "solveMs": 100, "hintsUsed": 0, "solved": True}],
        [{"handKey": "03,3,8,8", "deckType": "classic_1_9", "mathDots": 3, "solveMs": 100, "hintsUsed": 0, "solved": True}],
        [{"handKey": "1,2,3,25", "deckType": "classic_1_9", "mathDots": 3, "solveMs": 100, "hintsUsed": 0, "solved": True}],
        [{"handKey": "1,2,3,4\u0000zz", "deckType": "classic_1_9", "mathDots": 1, "solveMs": 100, "hintsUsed": 0, "solved": True}],
        [{"handKey": "1,2,3,4", "deckType": "invalid_deck", "mathDots": 1, "solveMs": 100, "hintsUsed": 0, "solved": True}],
        [{"handKey": "1,2,3,4", "deckType": "classic_1_9\u0000zz", "mathDots": 1, "solveMs": 100, "hintsUsed": 0, "solved": True}],
        [{"handKey": "1,2,3,4", "deckType": "classic_1_9", "mathDots": 4, "solveMs": 100, "hintsUsed": 0, "solved": True}],
        [{"handKey": "1,2,3,4", "deckType": "classic_1_9", "mathDots": 1, "solveMs": 0, "hintsUsed": 0, "solved": True}],
        [{"handKey": "1,2,3,4", "deckType": "classic_1_9", "mathDots": 1, "solveMs": -5, "hintsUsed": 0, "solved": True}],
        [{"handKey": "1,2,3,4", "deckType": "classic_1_9", "mathDots": 1, "solveMs": 9007199254740992, "hintsUsed": 0, "solved": True}],
        [{"handKey": "1,2,3,4", "deckType": "classic_1_9", "mathDots": 1, "solveMs": 100, "hintsUsed": 4, "solved": True}],
        [{"handKey": "1,2,3,4", "deckType": "classic_1_9", "mathDots": 1, "solveMs": 100, "hintsUsed": -1, "solved": True}],
    ]
    for recs in invalid_records:
        add("telemetry_invalid", {"cmd": "telemetry_summarize", "records": recs})

    # 10. Embedded NUL (\u0000) rejection regression vectors across TS, Swift 6, and C11 (B1)
    add("nul_seed", {"cmd": "deal_classic", "seed": "42\u0000junk", "difficultyFilter": "all", "limit": 1})
    add("nul_seed", {"cmd": "splitmix_draws", "seed": "42\u0000junk", "count": 1})
    add("nul_seed", {"cmd": "bot_decision", "seed": "42\u0000junk", "hand": [1, 2, 3, 4], "skillLevel": "medium"})
    add("nul_rational", {"cmd": "rational_norm", "num": "5\u0000x", "den": "1"})
    add("nul_rational", {"cmd": "rational_op", "a": {"num": "5\u0000x", "den": "1"}, "op": "add", "b": {"num": "1", "den": "1"}})
    add("nul_op_reducer", {
        "cmd": "reducer_sequence",
        "hand": [1, 2, 3, 4],
        "actions": [{"type": "step", "left": 0, "op": "add\u0000zz", "right": 1}],
    })
    add("nul_verify_expr", {"cmd": "verify_expr", "hand": [1, 2, 3, 4], "input": "1+2+3+4\u0000x"})
    add("nul_misc_arg", {"cmd": "solve_hand\u0000zz", "hand": [1, 2, 3, 4]})
    add("nul_misc_arg", {"cmd": "bot_decision", "seed": "42", "hand": [1, 2, 3, 4], "skillLevel": "medium\u0000zz"})
    add("nul_misc_arg", {"cmd": "deal_playing_cards", "deckType": "playing_cards_a10\u0000zz", "seed": "42", "guaranteedSolvable": True, "limit": 1})

    return cmds, tags


def run_cli(cmd: list[str], manifest_text: str) -> tuple[list[str], float]:
    t0 = time.perf_counter()
    proc = subprocess.run(
        cmd,
        input=manifest_text.encode("utf-8"),
        capture_output=True,
        check=False,
    )
    elapsed = time.perf_counter() - t0
    if proc.returncode != 0:
        raise RuntimeError(
            f"CLI {cmd} failed with exit {proc.returncode}:\n{proc.stderr.decode('utf-8', errors='replace')}"
        )
    stdout = proc.stdout.decode("utf-8")
    assert stdout.endswith("\n"), f"CLI {cmd} output missing trailing newline"
    lines = stdout[:-1].split("\n")
    return lines, elapsed


def main() -> int:
    # Ensure Swift release binary is built cleanly
    build = subprocess.run(
        ["swift", "build", "-c", "release", "--package-path", str(ROOT / "apple/Better24Engine")],
        capture_output=True,
        text=True,
        check=False,
    )
    if build.returncode != 0:
        print(build.stdout)
        print(build.stderr, file=sys.stderr)
        return 1
    if "warning:" in build.stdout or "warning:" in build.stderr:
        print("Swift release build produced compiler warnings!", file=sys.stderr)
        print(build.stdout)
        print(build.stderr, file=sys.stderr)
        return 1

    # Ensure host-native C11 parity binary is built cleanly (zero SDL or Zig prerequisite)
    C_CLI_BIN.parent.mkdir(parents=True, exist_ok=True)
    cc_cmd = [
        os.environ.get("CC", "cc"),
        "-std=c11",
        "-O2",
        "-Wall",
        "-Wextra",
        "-Werror",
        str(ROOT / "linux/src/b24_engine.c"),
        str(ROOT / "linux/src/b24_parity_cli.c"),
        "-o",
        str(C_CLI_BIN),
    ]
    c_build = subprocess.run(cc_cmd, capture_output=True, text=True, check=False)
    if c_build.returncode != 0:
        print(c_build.stdout)
        print(c_build.stderr, file=sys.stderr)
        return 1
    if "warning:" in c_build.stdout or "warning:" in c_build.stderr:
        print("C11 parity CLI build produced compiler warnings!", file=sys.stderr)
        print(c_build.stdout)
        print(c_build.stderr, file=sys.stderr)
        return 1

    cmds, tags = build_manifest()
    manifest_text = "\n".join(json.dumps(c, ensure_ascii=False) for c in cmds) + "\n"

    ts_lines, ts_time = run_cli(TS_CLI, manifest_text)
    swift_lines, swift_time = run_cli(SWIFT_CLI, manifest_text)
    c_lines, c_time = run_cli(C_CLI, manifest_text)

    if len(ts_lines) != len(cmds) or len(swift_lines) != len(cmds) or len(c_lines) != len(cmds):
        print(
            f"Line count mismatch: expected {len(cmds)}, TS={len(ts_lines)}, Swift={len(swift_lines)}, C11={len(c_lines)}",
            file=sys.stderr,
        )
        return 1

    # 1. Assert 0-diff byte-for-byte canonical JSON parity across ALL THREE CLIs
    diffs = 0
    for idx, (ts_line, sw_line, c_line) in enumerate(zip(ts_lines, swift_lines, c_lines)):
        if ts_line != sw_line or ts_line != c_line:
            diffs += 1
            print(f"DIFF at vector {idx} ({cmds[idx].get('cmd')}):", file=sys.stderr)
            print(f"  TS   : {ts_line[:300]}", file=sys.stderr)
            print(f"  Swift: {sw_line[:300]}", file=sys.stderr)
            print(f"  C11  : {c_line[:300]}", file=sys.stderr)
            if diffs >= 5:
                break
    assert diffs == 0, f"Found {diffs} 3-way parity diffs across TS, Swift, and C11!"

    parsed = [json.loads(line) for line in ts_lines]

    # 2. Independent Python verification of all 495 Classic hands + every solution + hints
    all_495 = parsed[tags["all_495"][0]]
    assert all_495["count"] == 495
    items_495 = all_495["items"]
    assert len(items_495) == 495

    solvable_count = 0
    unsolvable_count = 0
    dots_counter: Counter[int | None] = Counter()
    total_canonical_solutions_495 = 0

    for item in items_495:
        a = item["analysis"]
        hand = a["hand"]
        py_expected = py_independent_solve_hand(hand)
        for field in (
            "solvable",
            "distinctSolutionCount",
            "requiresFraction",
            "requiresNegative",
            "addMulOnlySolvable",
            "minComplexityScore",
            "difficultyDots",
        ):
            assert a[field] == py_expected[field], (
                f"Hand {hand} mismatch on {field}: engine={a[field]} vs python={py_expected[field]}"
            )

        if a["solvable"]:
            solvable_count += 1
            assert len(a["solutions"]) == a["distinctSolutionCount"]
            assert a["solutions"] == py_expected["solutions"], f"Solutions mismatch on {hand}"
            assert a["preferredSolution"] == py_expected["preferredSolution"], f"Preferred mismatch on {hand}"
            total_canonical_solutions_495 += len(a["solutions"])
            for sol in a["solutions"]:
                verify_solution_soundness(hand, sol)
            verify_solution_soundness(hand, a["preferredSolution"])
        else:
            unsolvable_count += 1
            assert a["solutions"] == []

        dots_counter[a["difficultyDots"]] += 1

        # Verify hints structure (N5: exact tiers 1, 2, 3 match Python oracle)
        hints = item["hints"]
        assert len(hints) == 3
        assert hints == py_expected["_hints"], f"Hints mismatch on {hand}: {hints} vs {py_expected['_hints']}"

    assert solvable_count == 404, f"Expected 404 solvable, got {solvable_count}"
    assert unsolvable_count == 91, f"Expected 91 unsolvable, got {unsolvable_count}"

    # 3. Independent soundness, exact shuffled deal & zero-extra-RNG-draw verification (N5)
    a10_hands_checked = 0
    ak_hands_checked = 0
    for idx_false, idx_true in zip(tags["decks_a10_false"], tags["decks_a10_true"]):
        seed_val = int(cmds[idx_false]["seed"])
        res_f = parsed[idx_false]["result"]
        res_t = parsed[idx_true]["result"]
        assert res_f["exhausted"] is True and res_t["exhausted"] is True
        py_f = py_deal_playing_cards("playing_cards_a10", seed_val, False, None)
        py_t = py_deal_playing_cards("playing_cards_a10", seed_val, True, None)
        assert [{"cards": h["cards"], "hand": h["hand"]} for h in res_f["hands"]] == py_f["hands"]
        assert [{"cards": h["cards"], "hand": h["hand"]} for h in res_t["hands"]] == py_t["hands"]
        # Zero extra RNG draws check: guaranteedSolvable=True must be exact filter of guaranteedSolvable=False
        assert res_t["hands"] == [h for h in res_f["hands"] if h["analysis"]["solvable"]]
        for dealt in res_f["hands"] + res_t["hands"]:
            a10_hands_checked += 1
            a = dealt["analysis"]
            assert [c["rank"] for c in dealt["cards"]] == dealt["hand"]
            for sol in a["solutions"]:
                verify_solution_soundness(dealt["hand"], sol)

    for idx_false, idx_true in zip(tags["decks_ak_false"], tags["decks_ak_true"]):
        seed_val = int(cmds[idx_false]["seed"])
        res_f = parsed[idx_false]["result"]
        res_t = parsed[idx_true]["result"]
        assert res_f["exhausted"] is True and res_t["exhausted"] is True
        py_f = py_deal_playing_cards("playing_cards_ak", seed_val, False, None)
        py_t = py_deal_playing_cards("playing_cards_ak", seed_val, True, None)
        assert [{"cards": h["cards"], "hand": h["hand"]} for h in res_f["hands"]] == py_f["hands"]
        assert [{"cards": h["cards"], "hand": h["hand"]} for h in res_t["hands"]] == py_t["hands"]
        assert res_t["hands"] == [h for h in res_f["hands"] if h["analysis"]["solvable"]]
        for dealt in res_f["hands"] + res_t["hands"]:
            ak_hands_checked += 1
            a = dealt["analysis"]
            assert [c["rank"] for c in dealt["cards"]] == dealt["hand"]
            for sol in a["solutions"]:
                verify_solution_soundness(dealt["hand"], sol)

    assert a10_hands_checked >= 50 and ak_hands_checked >= 50

    # Verify exact classic deck shuffled deals & presentation metadata
    for tag_name in ("decks_classic_all", "decks_classic_1", "decks_classic_2", "decks_classic_3", "decks_classic_0"):
        idx_c = tags[tag_name][0]
        cmd_c = cmds[idx_c]
        py_c = py_deal_classic(items_495, int(cmd_c["seed"]), cmd_c["difficultyFilter"], cmd_c["limit"])
        assert parsed[idx_c]["result"] == py_c, f"Classic deal mismatch for {tag_name}"

    c3 = parsed[tags["decks_classic_3"][0]]["result"]
    assert c3["exhausted"] is True
    assert len(c3["hands"]) == dots_counter[3]
    for h in c3["hands"]:
        for slot_i, slot in enumerate(h["slots"]):
            assert slot["rotationDeg"] == [0, 90, 180, 270][slot_i]
            assert slot["redHighlight"] == (slot["value"] in (6, 9))
    c1 = parsed[tags["decks_classic_1"][0]]["result"]
    assert len(c1["hands"]) == 10 and c1["exhausted"] is False
    c0 = parsed[tags["decks_classic_0"][0]]["result"]
    assert c0["hands"] == [] and c0["exhausted"] is False

    # 4. Pinned Rational results
    r_ops = [parsed[i] for i in tags["rational_op"]]
    assert r_ops[0] == {"ok": True, "result": {"num": str(M), "den": "1"}}
    assert r_ops[1] == {"ok": False, "error": "OVERFLOW"}
    assert r_ops[2] == {"ok": False, "error": "OVERFLOW"}
    assert r_ops[3] == {"ok": False, "error": "DIV_BY_ZERO"}
    assert r_ops[4] == {"ok": False, "error": "OVERFLOW"}
    assert r_ops[5] == {"ok": False, "error": "OVERFLOW"}
    assert r_ops[6] == {"ok": True, "result": {"num": str(M), "den": "1"}}
    assert r_ops[7] == {"ok": False, "error": "OVERFLOW"}
    assert r_ops[8] == {"ok": True, "result": {"num": "0", "den": "1"}}

    r_norms = [parsed[i] for i in tags["rational_norm"]]
    assert r_norms[0] == {"ok": True, "result": {"num": "0", "den": "1"}}
    assert r_norms[1] == {"ok": True, "result": {"num": "-2", "den": "3"}}
    assert r_norms[2] == {"ok": False, "error": "OVERFLOW"}
    assert r_norms[3] == {"ok": False, "error": "OVERFLOW"}
    assert r_norms[4] == {"ok": False, "error": "DIV_BY_ZERO"}
    assert r_norms[5] == {"ok": False, "error": "OVERFLOW"}
    assert r_norms[6] == {"ok": False, "error": "OVERFLOW"}
    assert r_norms[7] == {"ok": False, "error": "DIV_BY_ZERO"}
    assert r_norms[8] == {"ok": False, "error": "OVERFLOW"}
    assert r_norms[9] == {"ok": False, "error": "INVALID_ARGUMENT"}

    # 5. Pinned Canonical AST results
    c_asts = [parsed[i] for i in tags["canonical_ast"]]
    assert c_asts[0]["canonicalKey"] == "+:P([S([L(7)]|[L(3)]),S([L(8)]|[L(2)])]|[])"
    assert c_asts[0]["canonicalKey"] == c_asts[1]["canonicalKey"]
    assert c_asts[2]["canonicalKey"].startswith("-:")
    assert c_asts[3] == {"ok": False, "error": "DIV_BY_ZERO"}
    assert c_asts[4]["normalizedExpr"] == "8 * (3 / 2) * 2"
    assert c_asts[5]["normalizedExpr"] == "8 / (3 - 8 / 3)"
    assert c_asts[9]["canonicalKey"] == c_asts[10]["canonicalKey"]
    assert c_asts[13]["canonicalKey"] == "-:S([L(8)]|[L(2),P([L(4),S([L(3)]|[L(3)])]|[])])"
    assert c_asts[14]["canonicalKey"] == "+:S([L(8),P([L(4),S([L(3)]|[L(3)])]|[])]|[L(2)])"

    # 6. Pinned Reducer sequence assertions
    red1 = parsed[tags["reducer_solve_undo_reset"][0]]["steps"]
    assert red1[1]["state"]["revision"] == 0  # undo on empty does not increment revision
    assert red1[4]["state"]["status"] == "solved"
    assert red1[5] == {"ok": False, "error": "TERMINAL_STATE", "state": red1[4]["state"]}
    assert red1[6] == {"ok": False, "error": "INVALID_OP", "state": red1[4]["state"]}
    assert red1[7]["state"]["nextTileId"] == 6 and red1[7]["state"]["revision"] == 4
    assert red1[8]["error"] == "SAME_TILE" and red1[8]["state"] == red1[7]["state"]
    assert red1[9]["error"] == "UNKNOWN_TILE" and red1[9]["state"] == red1[7]["state"]
    assert red1[10]["state"]["status"] == "solved" and red1[10]["state"]["revision"] == 5
    assert red1[11]["state"]["revision"] == 6 and red1[11]["state"]["nextTileId"] == 4

    red2 = parsed[tags["reducer_dead_end_and_div0"][0]]["steps"]
    assert red2[2]["error"] == "DIV_BY_ZERO" and red2[2]["state"] == red2[1]["state"]
    assert red2[3]["error"] == "DIV_BY_ZERO" and red2[3]["state"] == red2[1]["state"]

    # 7. Pinned Parser assertions
    p_res = [parsed[i] for i in tags["verify_expr"]]
    expected_parser_codes = [
        ("OK", True), ("OK", True), ("OK", True), ("OK", False), ("OK", True), ("OK", True),
        ("ERR", "INVALID_HAND"), ("ERR", "INVALID_HAND"), ("ERR", "INVALID_HAND"),
        ("ERR", "INPUT_TOO_LONG"), ("ERR", "OK_FALSE"), ("ERR", "INPUT_TOO_LONG"),
        ("ERR", "INPUT_TOO_LONG"), ("ERR", "SYNTAX_ERROR"),
        ("ERR", "EMPTY_INPUT"), ("ERR", "EMPTY_INPUT"),
        ("ERR", "SYNTAX_ERROR"), ("ERR", "SYNTAX_ERROR"),
        ("ERR", "SYNTAX_ERROR"), ("ERR", "SYNTAX_ERROR"), ("ERR", "SYNTAX_ERROR"),
        ("ERR", "SYNTAX_ERROR"), ("ERR", "SYNTAX_ERROR"), ("ERR", "SYNTAX_ERROR"),
        ("ERR", "SYNTAX_ERROR"), ("ERR", "SYNTAX_ERROR"), ("ERR", "SYNTAX_ERROR"),
        ("ERR", "SYNTAX_ERROR"), ("ERR", "SYNTAX_ERROR"), ("ERR", "SYNTAX_ERROR"),
        ("ERR", "WRONG_NUMBERS"), ("ERR", "WRONG_NUMBERS"), ("ERR", "WRONG_NUMBERS"),
        ("ERR", "WRONG_NUMBERS"), ("ERR", "WRONG_NUMBERS"),
        ("ERR", "DIV_BY_ZERO"), ("ERR", "DIV_BY_ZERO"),
        ("OK", True), ("OK", True), ("OK", True), ("ERR", "WRONG_NUMBERS"),
        ("OK", True), ("OK", True), ("OK", False),
    ]
    assert len(p_res) == len(expected_parser_codes)
    for res, exp in zip(p_res, expected_parser_codes):
        if exp[0] == "OK":
            assert res["ok"] is True and res["equals24"] is exp[1], f"Parser mismatch: {res} vs {exp}"
        elif exp[1] == "OK_FALSE":
            assert res["ok"] is True and res["equals24"] is False
        else:
            assert res == {"ok": False, "error": exp[1]}, f"Parser mismatch: {res} vs {exp}"

    # 8. Independent SplitMix64 verification (N2, N3)
    for idx, seed in zip(tags["splitmix_draws"], [0, 1, 42, (1 << 64) - 1]):
        assert parsed[idx]["draws"] == py_splitmix64_draws(seed, 64)
    for idx in tags["splitmix_bad_seed"]:
        assert parsed[idx] == {"ok": False, "error": "INVALID_ARGUMENT"}
    assert parsed[tags["splitmix_next_below"][0]]["values"] == py_splitmix64_next_below(
        42, [1, 2, 3, 7, 100, 1000000007, 9223372036854775809, 18446744073709551615]
    )
    nb_bounds = [parsed[i] for i in tags["splitmix_next_below_bounds"]]
    assert nb_bounds[0] == {"ok": False, "error": "INVALID_ARGUMENT"}
    assert nb_bounds[1] == {"ok": True, "values": ["0"]}
    assert nb_bounds[2] == {"ok": True, "values": py_splitmix64_next_below(42, [(1 << 64) - 1])}
    assert nb_bounds[3] == {"ok": False, "error": "INVALID_ARGUMENT"}

    # 9. Bot decision independent oracle & replay verification (N5)
    bot_solved_cache: dict[tuple[int, ...], dict[str, Any]] = {}
    replay_cmds = []
    bot_vectors = [parsed[i]["decision"] for i in tags["bot_decision"]]
    bot_inputs = [cmds[i] for i in tags["bot_decision"]]
    for inp, dec in zip(bot_inputs, bot_vectors):
        py_dec = py_simulate_bot(int(inp["seed"]), inp["hand"], inp["skillLevel"], bot_solved_cache)
        assert dec == py_dec, f"Bot decision mismatch for {inp}: {dec} vs {py_dec}"
        if inp["hand"] == [1, 1, 1, 1]:
            assert dec == {
                "willSolve": False,
                "claimTimeMs": 0,
                "solveDurationMs": 0,
                "chosenSolution": None,
                "executionSteps": [],
            }
        elif dec["willSolve"]:
            assert len(dec["executionSteps"]) == 3
            replay_cmds.append({
                "cmd": "reducer_sequence",
                "hand": inp["hand"],
                "actions": [
                    {"type": "step", "left": s["leftTileId"], "op": s["op"], "right": s["rightTileId"]}
                    for s in dec["executionSteps"]
                ],
            })
    replay_manifest = "\n".join(json.dumps(c) for c in replay_cmds) + "\n"
    ts_replays, _ = run_cli(TS_CLI, replay_manifest)
    sw_replays, _ = run_cli(SWIFT_CLI, replay_manifest)
    c_replays, _ = run_cli(C_CLI, replay_manifest)
    assert len(ts_replays) == len(replay_cmds)
    assert ts_replays == sw_replays == c_replays, "Bot replay mismatch across TS, Swift, and C11!"
    for line in ts_replays:
        steps = json.loads(line)["steps"]
        assert steps[-1]["ok"] is True
        assert steps[-1]["state"]["status"] == "solved"
        assert steps[-1]["state"]["tiles"][0]["value"] == {"num": "24", "den": "1"}

    # 10. Independent Telemetry assertions
    t_mixed = parsed[tags["telemetry_valid_mixed"][0]]["summary"]
    # 12 solves: [800]*5, 1000, 1001, [1250]*5 -> floor((1000 + 1001) / 2) == 1000
    assert t_mixed["tiers"][0]["medianSolveMs"] == 1000
    assert t_mixed["tiers"][0]["solveRate"] == {"solved": 12, "attempts": 13}
    assert t_mixed["hands"][0]["drift"] == "insufficient_data"  # 1,1,1,8 (2 solves)
    assert t_mixed["hands"][1]["drift"] == "easier_than_math"   # 1,2,3,4 (800 vs 1000)
    assert t_mixed["hands"][2]["drift"] == "harder_than_math"   # 2,2,2,3 (1250 vs 1000)
    t_bounds = parsed[tags["telemetry_drift_boundaries"][0]]["summary"]
    assert t_bounds["tiers"][0]["medianSolveMs"] == 1000
    assert t_bounds["hands"][0]["drift"] == "easier_than_math"  # 5*800 <= 4*1000
    assert t_bounds["hands"][1]["drift"] == "matches"           # 1000 vs 1000
    assert t_bounds["hands"][2]["drift"] == "harder_than_math"  # 4*1250 >= 5*1000
    assert t_bounds["hands"][3]["drift"] == "insufficient_data"

    t_floor = parsed[tags["telemetry_floor_median"][0]]["summary"]
    assert t_floor["tiers"][0]["medianSolveMs"] == 100

    t_max = parsed[tags["telemetry_max_solve_ms"][0]]["summary"]
    assert t_max["tiers"][0]["medianSolveMs"] == 9007199254740991

    for idx in tags["telemetry_invalid"]:
        assert parsed[idx] == {"ok": False, "error": "INVALID_TELEMETRY_RECORD"}

    # 11. Embedded NUL (\u0000) rejection assertions (B1)
    for idx in tags["nul_seed"] + tags["nul_rational"] + tags["nul_misc_arg"]:
        assert parsed[idx] == {"ok": False, "error": "INVALID_ARGUMENT"}
    nul_red = parsed[tags["nul_op_reducer"][0]]["steps"]
    assert nul_red[1]["ok"] is False and nul_red[1]["error"] == "INVALID_OP"
    assert parsed[tags["nul_verify_expr"][0]] == {"ok": False, "error": "SYNTAX_ERROR"}

    print(
        json.dumps(
            {
                "status": "PASS",
                "totalVectors": len(cmds),
                "diffs": diffs,
                "classic495": {
                    "total": 495,
                    "solvable": solvable_count,
                    "unsolvable": unsolvable_count,
                    "dots": {
                        "1": dots_counter[1],
                        "2": dots_counter[2],
                        "3": dots_counter[3],
                        "unsolvable": dots_counter[None],
                    },
                    "totalCanonicalSolutions": total_canonical_solutions_495,
                },
                "playingCardsChecked": {
                    "a10": a10_hands_checked,
                    "ak": ak_hands_checked,
                },
                "botReplaysVerified": len(replay_cmds),
                "implementations": ["typescript", "swift6", "c11"],
                "timingsSec": {
                    "tsCli": round(ts_time, 4),
                    "swiftCli": round(swift_time, 4),
                    "c11Cli": round(c_time, 4),
                },
            },
            indent=2,
        )
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
