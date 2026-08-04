#!/usr/bin/env python3
"""Quick sanity check for carcols siren parsing logic."""
import re
import sys

def read(p):
    with open(p, "rb") as f:
        return f.read().decode("utf-8", errors="replace")

def find_tag_insensitive(hay, tag, frm=0):
    tl = len(tag)
    for i in range(frm, len(hay) - tl + 1):
        ok = True
        for j in range(tl):
            a, b = hay[i + j], tag[j]
            if a.isalpha() and b.isalpha():
                if a.lower() != b.lower():
                    ok = False
                    break
            elif a != b:
                ok = False
                break
        if ok:
            return i
    return -1

def tag_matches(content, pos, tag):
    if content[pos] != "<":
        return False
    for i, ch in enumerate(tag):
        if content[pos + 1 + i].lower() != ch.lower():
            return False
    after = content[pos + 1 + len(tag)]
    return after in "> / \t\r\n"

def find_open_tag(content, tag, frm=0, to=None):
    if to is None:
        to = len(content)
    pos = frm
    needle = "<" + tag
    while pos < to:
        f = find_tag_insensitive(content, needle, pos)
        if f < 0 or f >= to:
            return -1
        if tag_matches(content, f, tag):
            return f
        pos = f + 1
    return -1

def find_closing(content, tag, open_start, exact_open=True):
    open_needle = "<" + tag
    close_needle = "</" + tag + ">"
    pos = content.find(">", open_start)
    if pos < 0:
        return -1
    pos += 1
    depth = 1
    while pos < len(content):
        no = find_tag_insensitive(content, open_needle, pos)
        nc = find_tag_insensitive(content, close_needle, pos)
        if nc < 0:
            return -1
        if no >= 0 and no < nc and (not exact_open or tag_matches(content, no, tag)):
            depth += 1
            pos = no + len(open_needle)
            continue
        depth -= 1
        pos = nc + len(close_needle)
        if depth == 0:
            return pos
    return -1

def find_nested(content, so, sc):
    for pos in range(so + 1, sc - 7):
        if content.startswith("<sirens", pos) and content[pos + 7] in "> \t":
            return pos
    return -1

def analyze(path):
    print("===", path)
    content = read(path)
    so = find_open_tag(content, "Sirens")
    print("Sirens open:", so)
    if so < 0:
        return
    sc = find_closing(content, "Sirens", so, exact_open=False)
    print("Sirens close:", sc)
    nested = find_nested(content, so, sc)
    print("nested <sirens>:", nested)
    ls = nested if nested >= 0 else so
    le = find_closing(content, "sirens", nested) if nested >= 0 else sc
    print("list bounds:", ls, le)
    pos = ls
    count = 0
    while pos < le:
        io = find_tag_insensitive(content, "<Item", pos)
        if io < 0 or io >= le:
            break
        ic = find_closing(content, "Item", io, exact_open=False)
        if ic < 0 or ic > le:
            print("  item", count + 1, "bad close", io, ic)
            break
        count += 1
        if count == 1:
            block = content[io:ic]
            m = re.search(r"<flashiness>.*?<delta value=\"([^\"]+)\"", block, re.S)
            print("  siren1 flashiness delta:", m.group(1) if m else "MISSING")
        pos = ic
    print("siren count:", count)

if __name__ == "__main__":
    paths = sys.argv[1:] or [
        r"C:\Users\Travis\Desktop\TestCar\2021 Dodge Durango\police car stuff\carcols.meta",
        r"C:\Users\Travis\Desktop\TestCar\2021 Dodge Durango\data\carcols.meta",
    ]
    for p in paths:
        try:
            analyze(p)
        except Exception as e:
            print("ERR:", e)
