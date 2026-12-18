#!/usr/bin/env python3
"""Run iz-test.exe against a suite of interpreter tests and generate an HTML report.

Compatible with Python 3.4+.
"""

import os
import sys
import time
import struct
import subprocess

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
IZ_TEST_EXE = os.path.join(SCRIPT_DIR, "iz-test.exe")
TOLERANCE = 1e-4
TIMEOUT_SECONDS = 5

# ---------------------------------------------------------------------------
# Test definitions
# ---------------------------------------------------------------------------

ERROR_TESTS = [
    {
        "name": "missing endif",
        "source": "if 1\n  dim a = 1\n",
        "args": ["-r"],
        "contains": ["COMPILE", "SYNTAX", "unclosed block"],
    },
    {
        "name": "stray endif",
        "source": "endif\n",
        "args": ["-r"],
        "contains": ["SEMANTIC", "endif without matching if"],
    },
    {
        "name": "elseif after else",
        "source": "if 1\nelse\nelseif 1\nendif\n",
        "args": ["-r"],
        "contains": ["SEMANTIC", "after else"],
    },
    {
        "name": "missing endwhile",
        "source": "while 1\n  stop\n",
        "args": ["-r"],
        "contains": ["SYNTAX", "unclosed block"],
    },
    {
        "name": "for missing to",
        "source": "dim i = 0\nfor i = 0 10\nnext i\n",
        "args": ["-r"],
        "contains": ["COMPILE", "SYNTAX"],
    },
    {
        "name": "next variable mismatch",
        "source": "dim i = 0\nfor i = 0 to 10\nnext j\n",
        "args": ["-r"],
        "contains": ["SEMANTIC", "next variable does not match for"],
    },
    {
        "name": "break outside loop",
        "source": "break\n",
        "args": ["-r"],
        "contains": ["SEMANTIC", "break outside loop"],
    },
    {
        "name": "return outside sub",
        "source": "return\n",
        "args": ["-r"],
        "contains": ["SEMANTIC", "return outside sub"],
    },
    {
        "name": "nested sub",
        "source": "sub a()\n  sub b()\n  endsub\nendsub\n",
        "args": ["-r"],
        "contains": ["SEMANTIC", "nested sub"],
    },
    {
        "name": "duplicate global",
        "source": "dim a = 1\ndim a = 2\n",
        "args": ["-r"],
        "contains": ["SEMANTIC", "duplicate name"],
    },
    {
        "name": "global local duplicate",
        "source": "dim a = 1\nsub f(x)\n  dim a = 2\nendsub\n",
        "args": ["-r"],
        "contains": ["SEMANTIC", "duplicate name"],
    },
    {
        "name": "duplicate local across subs",
        "source": "sub a()\n  dim t = 1\nendsub\nsub b()\n  dim t = 2\nendsub\n",
        "args": ["-r"],
        "contains": ["SEMANTIC", "duplicate name"],
    },
    {
        "name": "variable array duplicate",
        "source": "dim arr = 1\narray arr(2)\n",
        "args": ["-r"],
        "contains": ["SEMANTIC", "duplicate name"],
    },
    {
        "name": "undefined variable",
        "source": "dim a = x + 1\n",
        "args": ["-r"],
        "contains": ["SEMANTIC", "undefined variable"],
    },
    {
        "name": "use before declaration",
        "source": "dim a = x + 1\ndim x = 2\n",
        "args": ["-r"],
        "contains": ["SEMANTIC", "variable used before declaration"],
    },
    {
        "name": "undefined array",
        "source": "set arr(0) = 1\n",
        "args": ["-r"],
        "contains": ["SEMANTIC", "undefined array"],
    },
    {
        "name": "array in expression",
        "source": "array arr(2)\ndim x = arr(0)\n",
        "args": ["-r"],
        "contains": ["SEMANTIC", "array access must use get/set"],
    },
    {
        "name": "undefined function",
        "source": "dim x = foo(2)\n",
        "args": ["-r"],
        "contains": ["SEMANTIC", "FUNCTION_UNDEFINED"],
    },
    {
        "name": "function param mismatch",
        "source": "dim x = sin(1, 2)\n",
        "args": ["-r"],
        "contains": ["SEMANTIC", "FUNCTION_PARAM_MISMATCH"],
    },
    {
        "name": "gosub arg mismatch",
        "source": "sub foo(a)\nendsub\ngosub foo()\n",
        "args": ["-r"],
        "contains": ["SEMANTIC", "wrong number of arguments"],
    },
    {
        "name": "malformed expression",
        "source": "dim a = 1+\n",
        "args": ["-r"],
        "contains": ["COMPILE", "SYNTAX", "syntax error in expression"],
    },
    {
        "name": "point arg count",
        "source": "point 1, 2\n",
        "args": ["-r"],
        "contains": ["COMPILE", "SYNTAX", "wrong number of arguments"],
    },
    {
        "name": "stop extra token",
        "source": "stop 1\n",
        "args": ["-r"],
        "contains": ["COMPILE", "SYNTAX"],
    },
    {
        "name": "local not accessible",
        "source": "sub a()\n  dim secret = 1\nendsub\nsub b()\n  dim x = secret\nendsub\n",
        "args": ["-r"],
        "contains": ["SEMANTIC", "local variable not accessible"],
    },
    {
        "name": "runtime division by zero",
        "source": "dim a = 1\ndim b = 0\ndim c = a / b\n",
        "args": ["-r"],
        "contains": ["RUNTIME", "DIVISION_BY_ZERO"],
    },
    {
        "name": "runtime domain error",
        "source": "dim a = sqr(-1)\n",
        "args": ["-r"],
        "contains": ["RUNTIME", "DOMAIN_ERROR"],
    },
    {
        "name": "array size zero",
        "source": "array arr(0)\n",
        "args": ["-r"],
        "contains": ["RUNTIME", "ARRAY_SIZE_ERROR"],
    },
    {
        "name": "array size negative",
        "source": "array arr(-2)\n",
        "args": ["-r"],
        "contains": ["RUNTIME", "ARRAY_SIZE_ERROR"],
    },
    {
        "name": "array index out of range",
        "source": "array arr(2)\nset arr(2) = 1\n",
        "args": ["-r"],
        "contains": ["RUNTIME", "ARRAY_INDEX_ERROR"],
    },
    {
        "name": "array index negative",
        "source": "array arr(2)\nset arr(-1) = 1\n",
        "args": ["-r"],
        "contains": ["RUNTIME", "ARRAY_INDEX_ERROR"],
    },
    {
        "name": "array not initialized",
        "source": "if 0\n  array arr(2)\nendif\nset arr(0) = 1\n",
        "args": ["-r"],
        "contains": ["RUNTIME", "ARRAY_NOT_INITIALIZED"],
    },
    {
        "name": "array already defined",
        "source": "dim i = 0\nfor i = 1 to 2\n  array arr(2)\nnext i\n",
        "args": ["-r"],
        "contains": ["RUNTIME", "ARRAY_ALREADY_DEFINED"],
    },
]

RUN_TESTS = [
    {
        "name": "literal arithmetic",
        "source": "dim a = 1 + 2 * 3\n",
        "vars": {"a": 7.0},
    },
    {
        "name": "ez functions and log base",
        "source": "dim a = sin(0)\ndim b = log(2, 8)\ndim c = exp(0)\n",
        "vars": {"a": 0.0, "b": 3.0, "c": 1.0},
    },
    {
        "name": "ez sum and prd",
        "source": "dim k = 0\ndim s = sum(k, 1, 4, k)\ndim p = prd(k, 1, 4, k)\n",
        "vars": {"s": 10.0, "p": 24.0},
    },
    {
        "name": "ez integral",
        "source": "dim k = 0\ndim s = int(k, 0, 1, k * k)\n",
        "vars": {"s": 0.3333333},
        "tol": 1e-3,
    },
    {
        "name": "ez derivative",
        "source": "dim k = 0\ndim d = dif(k, 2, k * k)\n",
        "vars": {"d": 4.0},
        "tol": 1e-2,
    },
    {
        "name": "comments and blank lines",
        "source": "# comment\n\n  dim a = 5   # trailing comment\n",
        "vars": {"a": 5.0},
    },
    {
        "name": "uninitialized global stays zero",
        "source": "dim a\nif 0\n  dim b = 7\nendif\n",
        "vars": {"a": 0.0, "b": 0.0},
    },
    {
        "name": "dim inside loop reinitializes",
        "source": "dim i = 0\ndim last = 0\nfor i = 1 to 3\n  dim t = i * 2\n  last = t\nnext i\n",
        "vars": {"i": 4.0, "last": 6.0, "t": 6.0},
    },
    {
        "name": "multiple dim with function comma",
        "source": "dim a = log(2, 8), b = 3, c\n",
        "vars": {"a": 3.0, "b": 3.0, "c": 0.0},
    },
    {
        "name": "if elseif else",
        "source": "dim x = 2\ndim r = 0\nif x = 1\n  r = 10\nelseif x = 2\n  r = 20\nelse\n  r = 30\nendif\n",
        "vars": {"r": 20.0},
    },
    {
        "name": "nested if truthiness",
        "source": "dim x = 0\ndim r = 0\nif -1\n  if 0\n    r = 1\n  else\n    r = 2\n  endif\nelse\n  r = 3\nendif\n",
        "vars": {"r": 2.0},
    },
    {
        "name": "while sum",
        "source": "dim i = 0\ndim s = 0\nwhile i < 10\n  i = i + 1\n  s = s + i\nendwhile\n",
        "vars": {"i": 10.0, "s": 55.0},
    },
    {
        "name": "while break",
        "source": "dim i = 0\ndim s = 0\nwhile i < 10\n  i = i + 1\n  if i = 5\n    break\n  endif\n  s = s + i\nendwhile\n",
        "vars": {"i": 5.0, "s": 10.0},
    },
    {
        "name": "for default step",
        "source": "dim i = 0\ndim s = 0\nfor i = 1 to 5\n  s = s + i\nnext i\n",
        "vars": {"i": 6.0, "s": 15.0},
    },
    {
        "name": "for negative step",
        "source": "dim i = 0\ndim s = 0\nfor i = 5 to 1 step -2\n  s = s + i\nnext i\n",
        "vars": {"i": -1.0, "s": 9.0},
    },
    {
        "name": "for empty range",
        "source": "dim i = 0\ndim s = 0\nfor i = 5 to 1\n  s = s + i\nnext i\n",
        "vars": {"i": 5.0, "s": 0.0},
    },
    {
        "name": "nested for with break",
        "source": "dim s = 0\ndim i = 0\ndim j = 0\nfor i = 1 to 3\n  for j = 1 to 5\n    if j = 3\n      break\n    endif\n    s = s + 1\n  next j\n  s = s + 10\nnext i\n",
        "vars": {"i": 4.0, "j": 3.0, "s": 36.0},
    },
    {
        "name": "break in while inside for",
        "source": "dim s = 0\ndim i = 0\ndim j = 0\nfor i = 1 to 3\n  j = 0\n  while j < 10\n    j = j + 1\n    if j = 2\n      break\n    endif\n  endwhile\n  s = s + i\nnext i\n",
        "vars": {"i": 4.0, "j": 2.0, "s": 6.0},
    },
    {
        "name": "break in for inside while",
        "source": "dim i = 0\ndim s = 0\ndim k = 0\nwhile k < 2\n  k = k + 1\n  for i = 1 to 5\n    if i = 2\n      break\n    endif\n    s = s + 1\n  next i\nendwhile\n",
        "vars": {"k": 2.0, "i": 2.0, "s": 2.0},
    },
    {
        "name": "stop inside loop",
        "source": "dim s = 0\ndim i = 0\nfor i = 1 to 10\n  s = s + i\n  if i = 3\n    stop\n  endif\nnext i\n",
        "vars": {"s": 6.0, "i": 3.0},
        "halt": "stop",
    },
    {
        "name": "stop inside sub",
        "source": "dim a = 0\nsub f()\n  a = 1\n  stop\n  a = 2\nendsub\ngosub f()\na = 3\n",
        "vars": {"a": 1.0},
        "halt": "stop",
    },
    {
        "name": "sub before main and global update",
        "source": "dim g = 0\nsub inc()\n  g = g + 1\nendsub\ngosub inc()\ngosub inc()\n",
        "vars": {"g": 2.0},
    },
    {
        "name": "multiple sub parameters",
        "source": "dim r = 0\nsub add(a, b)\n  dim c = a + b\n  r = r + c\nendsub\ngosub add(2, 3)\ngosub add(4, 5)\n",
        "vars": {"r": 14.0},
    },
    {
        "name": "parameter passed by value",
        "source": "dim a = 5\nsub f(x)\n  x = 99\nendsub\ngosub f(a)\n",
        "vars": {"a": 5.0},
    },
    {
        "name": "forward gosub and return",
        "source": "dim out = 0\nsub s(a)\n  if a > 0\n    out = 1\n    return\n  endif\n  out = 2\nendsub\ngosub s(0)\n",
        "vars": {"out": 2.0},
    },
    {
        "name": "recursion factorial",
        "source": "dim res = 1\nsub fact(k)\n  if k <= 1\n    res = 1\n    return\n  endif\n  gosub fact(k - 1)\n  res = res * k\nendsub\ngosub fact(5)\n",
        "vars": {"res": 120.0},
    },
    {
        "name": "recursion local isolation",
        "source": "dim r = 0\nsub f(n)\n  dim local = n * 10\n  if n > 1\n    gosub f(n - 1)\n  endif\n  r = r + local\nendsub\ngosub f(3)\n",
        "vars": {"r": 60.0},
    },
    {
        "name": "return inside loop cleans loop stack",
        "source": "dim s = 0\ndim k = 0\nsub foo(n)\n  dim i = 0\n  for i = 1 to 10\n    if i = n\n      return\n    endif\n  next i\nendsub\nfor k = 1 to 3\n  gosub foo(k)\n  s = s + k\nnext k\n",
        "vars": {"s": 6.0, "k": 4.0},
    },
    {
        "name": "local cleared on call",
        "source": "dim total = 0\nsub foo(flag)\n  dim t\n  if flag = 0\n    t = 5\n  endif\n  total = total + t\nendsub\ngosub foo(0)\ngosub foo(1)\n",
        "vars": {"total": 5.0},
    },
    {
        "name": "array allocate set get",
        "source": "array arr(4)\ndim i = 0\nfor i = 0 to 3\n  set arr(i) = i * i\nnext i\ndim x = 0\nget x = arr(2)\n",
        "vars": {"i": 4.0, "x": 4.0},
        "arrays": {"arr": [0.0, 1.0, 4.0, 9.0]},
    },
    {
        "name": "array size and index truncation",
        "source": "array arr(3.9)\nset arr(1.8) = 7\ndim x = 0\nget x = arr(1)\n",
        "vars": {"x": 7.0},
        "arrays": {"arr": [0.0, 7.0, 0.0]},
    },
    {
        "name": "array global in sub",
        "source": "array arr(3)\ndim out = 0\nsub setv(si, v)\n  set arr(si) = v\nendsub\nsub getv(gi)\n  get out = arr(gi)\nendsub\ngosub setv(1, 9)\ngosub getv(1)\n",
        "vars": {"out": 9.0},
        "arrays": {"arr": [0.0, 9.0, 0.0]},
    },
    {
        "name": "empty program",
        "source": "# only a comment\n\n",
        "vars": {},
    },
]

CANVAS_TESTS = [
    {
        "name": "clr produces blank canvas",
        "source": "point 1, 1, 1\nclr\n",
        "size": "4x3",
        "canvas": ["....", "....", "...."],
    },
    {
        "name": "point floor and clear color",
        "source": "point 2.9, 1.1, 1\n",
        "size": "4x2",
        "canvas": ["....", "..#."],
    },
    {
        "name": "point color nonzero sets and zero clears",
        "source": "point 0, 0, 1\npoint 0, 0, 2\npoint 1, 0, 1\npoint 1, 0, 0\n",
        "size": "3x1",
        "canvas": ["#.."],
    },
    {
        "name": "point clipping",
        "source": "point -1, 0, 1\npoint 4, 0, 1\npoint 0, -1, 1\npoint 0, 2, 1\npoint 1, 1, 1\n",
        "size": "4x2",
        "canvas": ["....", ".#.."],
    },
    {
        "name": "horizontal line",
        "source": "line 0, 1, 3, 1, 1\n",
        "size": "4x3",
        "canvas": ["....", "####", "...."],
    },
    {
        "name": "vertical line",
        "source": "line 2, 0, 2, 2, 1\n",
        "size": "4x3",
        "canvas": ["..#.", "..#.", "..#."],
    },
    {
        "name": "diagonal line",
        "source": "line 0, 0, 4, 4, 1\n",
        "size": "5x5",
        "canvas": ["#....", ".#...", "..#..", "...#.", "....#"],
    },
    {
        "name": "line clipping",
        "source": "line -2, 1, 5, 1, 1\n",
        "size": "4x2",
        "canvas": ["....", "####"],
    },
    {
        "name": "line color zero erases",
        "source": "line 0, 0, 3, 0, 1\nline 1, 0, 2, 0, 0\n",
        "size": "4x1",
        "canvas": ["#..#"],
    },
    {
        "name": "loop points with negative step",
        "source": "dim i = 0\nfor i = 5 to 1 step -2\n  point i, 0, 1\nnext i\n",
        "size": "8x1",
        "canvas": [".#.#.#.."],
    },
    {
        "name": "array-driven drawing",
        "source": "array xs(3)\nset xs(0) = 1\nset xs(1) = 3\nset xs(2) = 5\ndim i = 0\ndim x = 0\nfor i = 0 to 2\n  get x = xs(i)\n  point x, 1, 1\nnext i\n",
        "size": "7x2",
        "canvas": [".......", ".#.#.#."],
    },
]

META_TESTS = [
    {
        "name": "header counts and layout",
        "source": "dim a = 1\ndim b = 2\ndim c = 3\narray arr1(2)\narray arr2(3)\nsub foo(x, y)\n  dim u = 1\n  dim v = 2\nendsub\nsub bar(z)\n  dim w = 3\nendsub\n",
        "args": ["--header", "-"],
        "contains": [
            "header_size=64",
            "num_global=3",
            "num_max_local=4",
            "array_count=2",
            "sub_count=2",
            "iz_offset=64",
        ],
    },
    {
        "name": "listing control instructions",
        "source": "dim i = 0\nwhile i < 2\n  i = i + 1\nendwhile\nfor i = 1 to 3\n  if i = 2\n    break\n  endif\nnext i\nsub f(a)\n  stop\nendsub\ngosub f(1)\n",
        "args": ["-l", "-"],
        "contains": [
            "--- IZ",
            "JZ",
            "JMP",
            "FOR_INIT",
            "FOR_TEST",
            "FOR_NEXT",
            "BREAK",
            "SUB_ENTER",
            "GOSUB",
            "STOP",
            "RET",
            "--- EZ",
        ],
    },
    {
        "name": "listing break pop counts",
        "source": "dim i = 0\nwhile i < 1\n  break\nendwhile\nfor i = 1 to 3\n  break\nnext i\n",
        "args": ["-l", "-"],
        "contains": ["BREAK", "param=0", "param=1"],
    },
]

# ---------------------------------------------------------------------------
# Runner helpers
# ---------------------------------------------------------------------------


def html_escape(text):
    if text is None:
        return ""
    return (str(text)
            .replace("&", "&amp;")
            .replace("<", "&lt;")
            .replace(">", "&gt;")
            .replace('"', "&quot;")
            .replace("'", "&#39;"))


def run_iz(source, args):
    cmd = [IZ_TEST_EXE] + list(args)
    try:
        proc = subprocess.Popen(
            cmd,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            universal_newlines=True,
            shell=False
        )
        try:
            stdout, stderr = proc.communicate(input=source,
                                              timeout=TIMEOUT_SECONDS)
        except subprocess.TimeoutExpired:
            proc.kill()
            stdout, stderr = proc.communicate()
            return -999, stdout.rstrip("\n\r") + "\nTIMEOUT", stderr
        output = stdout.rstrip("\n\r")
        if stderr:
            output += ("\n" if output else "") + stderr.rstrip("\n\r")
        return proc.returncode, output, stderr
    except OSError as e:
        return -1, "Failed to launch: " + str(e), ""


def parse_run_output(output):
    result = {
        "vars": {},
        "arrays": {},
        "canvas": None,
        "halt": None,
        "globals": {},
    }
    lines = output.splitlines()
    i = 0
    while i < len(lines):
        line = lines[i]
        if line.startswith("HALT "):
            result["halt"] = line.split(" ", 1)[1].strip()
        elif line.startswith("VAR "):
            body = line[4:]
            name, sep, value = body.partition(" = ")
            if sep:
                try:
                    result["vars"][name.strip()] = float(value.strip())
                except ValueError:
                    pass
        elif line.startswith("GLOBAL "):
            body = line[7:]
            idx, sep, value = body.partition(" = ")
            if sep:
                try:
                    result["globals"][int(idx.strip())] = float(value.strip())
                except ValueError:
                    pass
        elif line.startswith("ARRAY "):
            body = line[6:]
            name, sep, rhs = body.partition(" =")
            if sep:
                rhs = rhs.strip()
                if rhs == "unallocated":
                    result["arrays"][name.strip()] = None
                else:
                    try:
                        result["arrays"][name.strip()] = [
                            float(x) for x in rhs.split()
                        ]
                    except ValueError:
                        result["arrays"][name.strip()] = []
        elif line.startswith("CANVAS "):
            rows = []
            j = i + 1
            while j < len(lines):
                row = lines[j].strip()
                if row and all(c in ".#" for c in row):
                    rows.append(row)
                    j += 1
                else:
                    break
            result["canvas"] = rows
            i = j - 1
        i += 1
    return result


def compare_var(expected, actual, tolerance):
    if actual is None:
        return False
    return abs(actual - expected) <= tolerance * max(1.0, abs(expected))


def check_run_case(case):
    args = list(case.get("args", []))
    if not case.get("auto_args", True):
        rc, output, stderr = run_iz(case["source"], args)
        if "expect_rc" in case and rc != case["expect_rc"]:
            return False, "rc={} expected {} output={!r}".format(
                rc, case["expect_rc"], output)
        return True, output

    auto = ["-r"]
    for name in case.get("vars", {}):
        auto.extend(["--var", name])
    for name in case.get("arrays", {}):
        auto.extend(["--array", name])
    if "canvas" in case:
        auto.append("--canvas")
    if "size" in case:
        auto.extend(["-s", case["size"]])
    auto.extend(args)

    rc, output, stderr = run_iz(case["source"], auto)
    if rc != 0:
        return False, "rc={} output={!r}".format(rc, output)
    parsed = parse_run_output(output)
    tolerance = case.get("tol", TOLERANCE)

    for name, expected in case.get("vars", {}).items():
        actual = parsed["vars"].get(name)
        if not compare_var(expected, actual, tolerance):
            return False, "var {} expected {} actual {} output={!r}".format(
                name, expected, actual, output)

    for name, expected in case.get("arrays", {}).items():
        actual = parsed["arrays"].get(name)
        if actual is None or len(actual) != len(expected):
            return False, "array {} expected {} actual {} output={!r}".format(
                name, expected, actual, output)
        for a, e in zip(actual, expected):
            if not compare_var(e, a, tolerance):
                return False, "array {} expected {} actual {} output={!r}".format(
                    name, expected, actual, output)

    if "canvas" in case:
        actual_canvas = parsed["canvas"]
        if actual_canvas != case["canvas"]:
            return False, "canvas expected {!r} actual {!r} output={!r}".format(
                case["canvas"], actual_canvas, output)

    if "halt" in case and parsed["halt"] != case["halt"]:
        return False, "halt expected {} actual {} output={!r}".format(
            case["halt"], parsed["halt"], output)

    return True, output


def check_error_case(case):
    rc, output, stderr = run_iz(case["source"], case.get("args", ["-r"]))
    if rc == 0:
        return False, "unexpected success output={!r}".format(output)
    for needle in case.get("contains", []):
        if needle not in output:
            return False, "missing {!r} in output={!r}".format(needle, output)
    return True, output


def check_meta_case(case):
    rc, output, stderr = run_iz(case["source"], case["args"])
    if rc != 0:
        return False, "rc={} output={!r}".format(rc, output)
    for needle in case.get("contains", []):
        if needle not in output:
            return False, "missing {!r} in output={!r}".format(needle, output)
    return True, output


def temp_path(name):
    return os.path.join(SCRIPT_DIR, "test-{}-{}.izb".format(os.getpid(), name))


def remove_quiet(path):
    try:
        if os.path.exists(path):
            os.remove(path)
    except OSError:
        pass


def check_binary_header(case):
    path = temp_path("header")
    remove_quiet(path)
    rc, output, stderr = run_iz(case["source"], ["-o", path, "-"])
    if rc != 0:
        remove_quiet(path)
        return False, "compile failed {!r}".format(output)
    try:
        with open(path, "rb") as f:
            data = f.read()
        magic = data[:8]
        if magic != b"IZBIN100":
            return False, "magic={!r}".format(magic)
        fields = struct.unpack("<14I", data[8:64])
        (header_size, flags, iz_offset, iz_count, ez_offset, ez_count,
         entry_pc, num_global, num_max_local, array_count, ez_stack_size,
         sub_count, checksum, reserved) = fields
        checks = [
            ("header_size", header_size, 64),
            ("iz_offset", iz_offset, 64),
            ("ez_offset", ez_offset, iz_offset + iz_count * 16),
            ("file_size", len(data), ez_offset + ez_count * 16),
            ("num_global", num_global, case["num_global"]),
            ("num_max_local", num_max_local, case["num_max_local"]),
            ("array_count", array_count, case["array_count"]),
            ("sub_count", sub_count, case["sub_count"]),
        ]
        for label, actual, expected in checks:
            if actual != expected:
                return False, "{}={} expected {}".format(label, actual, expected)
        if ez_stack_size <= 0:
            return False, "ez_stack_size={}".format(ez_stack_size)
        return True, "header ok: " + ", ".join(
            "{}={}".format(k, v) for k, v in case["expect_fields"].items()
        )
    except Exception as e:
        return False, "header check error: " + str(e)
    finally:
        remove_quiet(path)


BINARY_META_CASE = {
    "name": "binary header layout",
    "source": "dim a = 1\ndim b = 2\ndim c = 3\narray arr1(2)\narray arr2(3)\nsub foo(x, y)\n  dim u = 1\n  dim v = 2\nendsub\nsub bar(z)\n  dim w = 3\nendsub\n",
    "num_global": 3,
    "num_max_local": 4,
    "array_count": 2,
    "sub_count": 2,
    "expect_fields": {"iz_offset": 64, "num_global": 3, "num_max_local": 4},
}


def check_binary_roundtrip():
    source = ("array arr(3)\n"
              "set arr(0) = 4\n"
              "set arr(1) = 5\n"
              "set arr(2) = 6\n"
              "dim i = 0\n"
              "dim s = 0\n"
              "for i = 1 to 4\n"
              "  s = s + i\n"
              "next i\n"
              "dim v = 0\n"
              "get v = arr(1)\n"
              "s = s + v\n"
              "sub draw(n)\n"
              "  point n, 0, 1\n"
              "endsub\n"
              "gosub draw(5)\n")
    path = temp_path("roundtrip")
    remove_quiet(path)
    rc1, direct, _ = run_iz(source, ["-r", "--globals", "--canvas", "-s", "8x2", "-"])
    rc2, save_out, _ = run_iz(source, ["-o", path, "-"])
    if rc1 != 0 or rc2 != 0:
        remove_quiet(path)
        return False, "compile/run failed direct={!r} save={!r}".format(direct, save_out)
    rc3, loaded, _ = run_iz("", ["-i", path, "-r", "--globals", "--canvas",
                                 "-s", "8x2", "-"])
    remove_quiet(path)
    if rc3 != 0:
        return False, "load/run failed {!r}".format(loaded)
    # Compare only runtime output lines (HALT/GLOBAL/CANVAS), ignoring error style.
    if direct != loaded:
        return False, "direct={!r} loaded={!r}".format(direct, loaded)
    if "GLOBAL 1 = 15" not in loaded:
        return False, "unexpected globals output={!r}".format(loaded)
    if ".....#.." not in loaded:
        return False, "missing drawn pixel output={!r}".format(loaded)
    return True, loaded


def check_binary_corrupt(kind):
    source = "dim a = 1\n" if kind != "jump" else "if 1\n  dim a = 1\nendif\n"
    path = temp_path("corrupt-" + kind)
    remove_quiet(path)
    rc, output, _ = run_iz(source, ["-o", path, "-"])
    if rc != 0:
        remove_quiet(path)
        return False, "compile failed {!r}".format(output)
    try:
        with open(path, "rb") as f:
            data = bytearray(f.read())
        if kind == "magic":
            data[0] = ord("X")
        elif kind == "truncated":
            data = data[:20]
        elif kind == "opcode":
            data[64] = 250
        elif kind == "jump":
            # First IZ instruction is JZ; corrupt its jump target field.
            struct.pack_into("<I", data, 64 + 4, 99999)
        with open(path, "wb") as f:
            f.write(bytes(data))
        rc, output, _ = run_iz("", ["-i", path, "-r", "-"])
        if rc == 0:
            return False, "corrupt binary accepted output={!r}".format(output)
        if "LOAD" not in output:
            return False, "missing LOAD error output={!r}".format(output)
        return True, output.strip()
    except Exception as e:
        return False, "corrupt test error: " + str(e)
    finally:
        remove_quiet(path)


# ---------------------------------------------------------------------------
# HTML report
# ---------------------------------------------------------------------------

HTML_TEMPLATE = """<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>IZ Test Report</title>
<style>
body {{ font-family: 'Segoe UI', Tahoma, Geneva, Verdana, sans-serif; background: #1e1e2e; color: #cdd6f4; margin: 0; padding: 24px; }}
h1 {{ color: #cba6f7; border-bottom: 2px solid #45475a; padding-bottom: 8px; }}
h2 {{ color: #89b4fa; margin-top: 32px; }}
.summary {{ display: flex; gap: 24px; margin: 16px 0 24px 0; flex-wrap: wrap; }}
.summary-box {{ background: #313244; border-radius: 8px; padding: 16px 24px; text-align: center; min-width: 120px; }}
.summary-box .label {{ font-size: 13px; color: #a6adc8; text-transform: uppercase; }}
.summary-box .value {{ font-size: 28px; font-weight: bold; margin-top: 4px; }}
.summary-box.pass .value {{ color: #a6e3a1; }}
.summary-box.fail .value {{ color: #f38ba8; }}
.summary-box.total .value {{ color: #89b4fa; }}
table {{ width: 100%; border-collapse: collapse; margin-top: 12px; }}
th {{ background: #45475a; color: #cdd6f4; padding: 10px 14px; text-align: left; font-size: 14px; white-space: nowrap; }}
td {{ padding: 10px 14px; border-bottom: 1px solid #45475a; font-size: 14px; vertical-align: top; }}
tr:hover {{ background: #313244; }}
td.pass {{ color: #a6e3a1; font-weight: bold; }}
td.fail {{ color: #f38ba8; font-weight: bold; }}
pre.output {{ font-family: 'Cascadia Code', 'Fira Code', 'Consolas', monospace; font-size: 12px; color: #bac2de; max-width: 900px; overflow-x: auto; white-space: pre; margin: 0; line-height: 1.5; }}
.footer {{ margin-top: 24px; font-size: 12px; color: #585b70; }}
</style>
</head>
<body>
<h1>IZ Test Report</h1>
<div class="summary">
  <div class="summary-box total"><div class="label">Total</div><div class="value">{total}</div></div>
  <div class="summary-box pass"><div class="label">Passed</div><div class="value">{passed}</div></div>
  <div class="summary-box fail"><div class="label">Failed</div><div class="value">{failed}</div></div>
</div>
<h2>Compile / Runtime Error Tests</h2>
<table>
<tr><th>#</th><th>Name</th><th>Status</th><th>Expected</th><th>Output</th></tr>
{error_rows}
</table>
<h2>Language / Runtime Tests</h2>
<table>
<tr><th>#</th><th>Name</th><th>Status</th><th>Details</th><th>Output</th></tr>
{run_rows}
</table>
<h2>Canvas Tests</h2>
<table>
<tr><th>#</th><th>Name</th><th>Status</th><th>Details</th><th>Output</th></tr>
{canvas_rows}
</table>
<h2>Listing / Header Tests</h2>
<table>
<tr><th>#</th><th>Name</th><th>Status</th><th>Details</th><th>Output</th></tr>
{meta_rows}
</table>
<h2>Binary Tests</h2>
<table>
<tr><th>#</th><th>Name</th><th>Status</th><th>Details</th><th>Output</th></tr>
{binary_rows}
</table>
<div class="footer">Generated at {timestamp} &mdash; IZ Test Runner</div>
</body>
</html>
"""


def make_row(index, name, ok, expected, output):
    status_class = "pass" if ok else "fail"
    status_label = "PASS" if ok else "FAIL"
    return ("<tr><td>{}</td><td>{}</td><td class=\"{}\">{}</td>"
            "<td><pre class=\"output\">{}</pre></td>"
            "<td><pre class=\"output\">{}</pre></td></tr>").format(
        index, html_escape(name), status_class, status_label,
        html_escape(expected), html_escape(output))


def main():
    if not os.path.isfile(IZ_TEST_EXE):
        print("ERROR: iz-test.exe not found at {}".format(IZ_TEST_EXE))
        print("Build the project first, e.g.:  make iz-test")
        sys.exit(1)

    total = 0
    passed = 0
    failed = 0
    error_rows = []
    run_rows = []
    canvas_rows = []
    meta_rows = []
    binary_rows = []

    print("== Error tests ==")
    for idx, case in enumerate(ERROR_TESTS, start=1):
        ok, output = check_error_case(case)
        total += 1
        if ok:
            passed += 1
        else:
            failed += 1
        print("[E{:02d}] {}  {}  {}".format(
            idx, "PASS" if ok else "FAIL", case["name"],
            "" if ok else output.replace("\n", " | ")[:120]))
        error_rows.append(make_row(idx, case["name"], ok,
                                   " / ".join(case["contains"]), output))

    run_number = 0
    for case in RUN_TESTS:
        run_number += 1
        ok, output = check_run_case(case)
        total += 1
        if ok:
            passed += 1
        else:
            failed += 1
        print("[R{:02d}] {}  {}  {}".format(
            run_number, "PASS" if ok else "FAIL", case["name"],
            "" if ok else output.replace("\n", " | ")[:120]))
        expected = []
        for k, v in case.get("vars", {}).items():
            expected.append("{}={}".format(k, v))
        for k, v in case.get("arrays", {}).items():
            expected.append("{}={}".format(k, v))
        if "canvas" in case:
            expected.append("canvas=" + "|".join(case["canvas"]))
        run_rows.append(make_row(run_number, case["name"], ok,
                                 " ; ".join(expected), output))

    print("== Canvas tests ==")
    for idx, case in enumerate(CANVAS_TESTS, start=1):
        ok, output = check_run_case(case)
        total += 1
        if ok:
            passed += 1
        else:
            failed += 1
        print("[G{:02d}] {}  {}  {}".format(
            idx, "PASS" if ok else "FAIL", case["name"],
            "" if ok else output.replace("\n", " | ")[:120]))
        expected = "size={} canvas={}".format(case["size"],
                                              "|".join(case["canvas"]))
        canvas_rows.append(make_row(idx, case["name"], ok, expected, output))

    print("== Listing / header tests ==")
    for idx, case in enumerate(META_TESTS, start=1):
        ok, output = check_meta_case(case)
        total += 1
        if ok:
            passed += 1
        else:
            failed += 1
        print("[M{:02d}] {}  {}  {}".format(
            idx, "PASS" if ok else "FAIL", case["name"],
            "" if ok else output.replace("\n", " | ")[:120]))
        meta_rows.append(make_row(idx, case["name"], ok,
                                  " / ".join(case["contains"]), output))

    print("== Binary tests ==")
    binary_cases = [
        ("binary header layout",
         lambda: check_binary_header(BINARY_META_CASE),
         "header fields and layout"),
        ("binary roundtrip save/load",
         lambda: check_binary_roundtrip(),
         "loaded output == direct output"),
        ("reject bad magic",
         lambda: check_binary_corrupt("magic"),
         "LOAD error"),
        ("reject truncated file",
         lambda: check_binary_corrupt("truncated"),
         "LOAD error"),
        ("reject invalid iz opcode",
         lambda: check_binary_corrupt("opcode"),
         "LOAD error"),
        ("reject invalid jump target",
         lambda: check_binary_corrupt("jump"),
         "LOAD error"),
    ]
    for idx, (name, fn, expected) in enumerate(binary_cases, start=1):
        ok, output = fn()
        total += 1
        if ok:
            passed += 1
        else:
            failed += 1
        print("[B{:02d}] {}  {}  {}".format(
            idx, "PASS" if ok else "FAIL", name,
            "" if ok else output.replace("\n", " | ")[:120]))
        binary_rows.append(make_row(idx, name, ok, expected, output))

    timestamp = time.strftime("%Y-%m-%d %H:%M:%S")
    html = HTML_TEMPLATE.format(
        total=total, passed=passed, failed=failed,
        error_rows="\n".join(error_rows),
        run_rows="\n".join(run_rows),
        canvas_rows="\n".join(canvas_rows),
        meta_rows="\n".join(meta_rows),
        binary_rows="\n".join(binary_rows),
        timestamp=html_escape(timestamp),
    )
    report_path = os.path.join(SCRIPT_DIR, "report-iz.html")
    with open(report_path, "w", encoding="utf-8") as f:
        f.write(html)

    print("")
    print("Report written to: {}".format(report_path))
    print("Total: {}  Passed: {}  Failed: {}".format(total, passed, failed))
    if failed > 0:
        sys.exit(1)
    sys.exit(0)


if __name__ == "__main__":
    main()
