"""Stage `interface`: lexical rules for code inside Evolve blocks (see background/RULES.md).

The cost model counts one operation per LD / ST. These rules make sure no memory is touched in
any other way inside the kernels, and that no state survives between calls.
Usage: python3 interface.py PROGRAM RESULT_JSON
"""
import json
import re
import sys

KERNEL_BLOCKS = {"choose_v", "use_base_case", "base_case", "sort_sample", "name_sample",
                 "sort_class", "merge", "helpers"}
BOUND_BLOCKS = {"bound_sort_sample", "bound_name_sample", "bound_sort_class", "bound_merge"}

ALLOWED_CALLS = {"LD", "ST", "sa_alloc", "sa_free", "ridx", "rpos", "sizeof",
                 "choose_v", "use_base_case", "base_case", "sort_sample", "name_sample",
                 "sort_class", "merge_classes", "dcv"}
KEYWORDS = {"if", "for", "while", "switch", "return", "do", "else", "case", "default", "break",
            "continue", "goto", "sizeof", "const", "int", "char", "short", "signed", "unsigned",
            "void", "inline", "struct", "enum", "typedef", "static", "_Bool", "int32_t", "uint32_t",
            "int16_t", "uint16_t", "int8_t", "uint8_t", "restrict", "_Alignof"}
FORBIDDEN_WORDS = {
    "union": "type punning is not allowed",
    "extern": "no external state",
    "volatile": "not needed",
    "_Thread_local": "no state between calls",
    "asm": "no inline assembly", "__asm__": "no inline assembly", "__asm": "no inline assembly",
    "int64_t": "elements are at most 32 bits wide", "uint64_t": "elements are at most 32 bits wide",
    "long": "elements are at most 32 bits wide", "__int128": "elements are at most 32 bits wide",
    "float": "no floating point in kernels", "double": "no floating point in kernels",
    "size_t": "use int32_t", "ptrdiff_t": "use int32_t", "intptr_t": "no pointer/integer casts",
    "uintptr_t": "no pointer/integer casts", "COUNT_OPS": "do not touch the instrumentation",
    "OPS_NOW": "do not touch the instrumentation", "sa_stats": "do not touch the instrumentation",
}
TYPES = {"const", "int", "char", "short", "signed", "unsigned", "_Bool", "int32_t", "uint32_t",
         "int16_t", "uint16_t", "int8_t", "uint8_t", "struct", "enum", "dc_t"}
UNARY_BEFORE = set("([,=;{}+-*/%&|^!~<>?:") | {"return", "case", "==", "!=", "<=", ">=", "&&", "||",
                                                 "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=",
                                                 "<<", ">>", "<<=", ">>=", "else", "do"}

TOKEN = re.compile(r"[A-Za-z_]\w*|\d[\w.]*|->|\+\+|--|<<=|>>=|<<|>>|<=|>=|==|!=|&&|\|\||[-+*/%&|^]=|\S")


def strip(code: str) -> str:
    code = re.sub(r"/\*.*?\*/", " ", code, flags=re.S)
    code = re.sub(r"//[^\n]*", " ", code)
    code = re.sub(r'"(?:\\.|[^"\\])*"', '""', code)
    code = re.sub(r"'(?:\\.|[^'\\])*'", "0", code)
    return code


def blocks(src: str):
    for m in re.finditer(r"EVOLVE-BLOCK-START (\S+)[^\n]*\n(.*?)\n[^\n]*EVOLVE-BLOCK-END", src, re.S):
        yield m.group(1), m.group(2)


def helper_names(code: str) -> set:
    names, depth = set(), 0
    toks = TOKEN.findall(strip(code))
    for k, t in enumerate(toks):
        if t == "{":
            depth += 1
        elif t == "}":
            depth -= 1
        elif depth == 0 and t == "(" and k and re.match(r"[A-Za-z_]\w*$", toks[k - 1]):
            names.add(toks[k - 1])
    return names


def check_kernel(name: str, code: str, callable_names: set) -> list:
    errs = []
    if "#" in strip(code):
        errs.append("preprocessor lines (#) are not allowed")
    toks = TOKEN.findall(strip(code))
    depth = 0
    prev = None
    decl = False        # inside a declaration statement (int32_t *a = x, *b = y;)
    decl_paren = 0      # paren depth at which that declaration started
    paren = 0
    for k, t in enumerate(toks):
        if (prev is None or prev in (";", "{", "}") or (prev == "(" and k > 1 and toks[k - 2] == "for")) \
                and t in TYPES:
            decl, decl_paren = True, paren
        if t in ("[", "]"):
            errs.append("array subscripts [ ] are not allowed: use LD(a, i) / ST(a, i, x)")
        elif t in FORBIDDEN_WORDS:
            errs.append(f"'{t}' is not allowed: {FORBIDDEN_WORDS[t]}")
        elif t.startswith("__builtin") or t.startswith("sa_ops") or t.startswith("sa_cs") or t == "__typeof__":
            errs.append(f"'{t}' is not allowed")
        elif t == "*" and prev == "," and decl and paren == decl_paren:
            pass        # another declarator of the same declaration
        elif t == "*" and (prev is None or prev in UNARY_BEFORE):
            errs.append("unary * (dereference) is not allowed: use LD / ST")
        elif t == "*" and k + 1 < len(toks) and toks[k + 1] == ")":
            errs.append("pointer casts are not allowed")
        elif t == "void" and k + 1 < len(toks) and toks[k + 1] == "*":
            errs.append("void pointers are not allowed")
        elif t == "static" and depth > 0:
            errs.append("static variables are not allowed (no state between calls)")
        elif t == "static" and name != "helpers":
            errs.append("'static' is only allowed for helper functions in the helpers block")
        elif t == "(" and prev and re.match(r"[A-Za-z_]\w*$", prev) and prev not in KEYWORDS:
            if prev not in callable_names and not (name == "helpers" and depth == 0):
                errs.append(f"call to '{prev}' is not allowed (allowed: LD, ST, sa_alloc, sa_free, "
                            "ridx, rpos, kernels, helpers)")
        if t == "(":
            paren += 1
        elif t == ")":
            paren -= 1
        elif t == ";" and paren <= decl_paren:
            decl = False
        if t == "{":
            depth += 1
        elif t == "}":
            depth -= 1
        elif depth == 0 and name == "helpers":
            if t == "=":
                errs.append("file-scope variables are not allowed in helpers")
            if t == ";" and prev not in (")", "}"):
                errs.append("file-scope declarations other than functions are not allowed in helpers")
        prev = t
    return sorted(set(errs))


def check_bound(code: str) -> list:
    errs = []
    s = strip(code)
    if "#" in s:
        errs.append("preprocessor lines (#) are not allowed")
    toks = TOKEN.findall(s)
    prev = None
    for t in toks:
        if t in ("static", "extern", "asm", "__asm__", "sa_stats", "COUNT_OPS", "OPS_NOW") or t.startswith("sa_ops"):
            errs.append(f"'{t}' is not allowed in a bound function")
        if t == "(" and prev and re.match(r"[A-Za-z_]\w*$", prev) and prev not in KEYWORDS | {"double"}:
            errs.append(f"call to '{prev}' is not allowed in a bound function (plain arithmetic only)")
        prev = t
    return sorted(set(errs))


def main():
    src = open(sys.argv[1]).read()
    found = dict(blocks(src))
    errs = []
    missing = (KERNEL_BLOCKS | BOUND_BLOCKS) - set(found)
    if missing:
        errs.append(f"missing Evolve blocks: {sorted(missing)}")
    callable_names = ALLOWED_CALLS | helper_names(found.get("helpers", ""))
    for name, code in found.items():
        if name in KERNEL_BLOCKS:
            errs += [f"[{name}] {e}" for e in check_kernel(name, code, callable_names)]
        elif name in BOUND_BLOCKS:
            errs += [f"[{name}] {e}" for e in check_bound(code)]
        else:
            errs.append(f"unknown Evolve block {name}")
    json.dump({"passed": not errs, "feedback": "\n".join(errs) if errs else "interface rules ok"},
              open(sys.argv[2], "w"))


if __name__ == "__main__":
    main()
