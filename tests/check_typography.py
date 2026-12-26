#!/usr/bin/env python3
"""Enforce repository typography rules across code, tests, docs, and workflows."""

import glob
import re
import sys

ALLOWED_STRING_TOKENS = {
    "SZ",
    "XXXXXX",
    "CM950012345678-UG",
}

def strip_c_code_outside_strings_and_comments(text: str):
    """Yield (kind, line_no, content) for string literals and comments in C source."""
    i = 0
    n = len(text)
    line = 1
    while i < n:
        c = text[i]
        if c == "\n":
            line += 1
            i += 1
            continue
        if c == "/" and i + 1 < n and text[i + 1] == "/":
            start = line
            i += 2
            buf = []
            while i < n and text[i] != "\n":
                buf.append(text[i])
                i += 1
            yield ("comment", start, "".join(buf))
            continue
        if c == "/" and i + 1 < n and text[i + 1] == "*":
            start = line
            i += 2
            buf = []
            while i + 1 < n and not (text[i] == "*" and text[i + 1] == "/"):
                if text[i] == "\n":
                    line += 1
                buf.append(text[i])
                i += 1
            i += 2
            yield ("comment", start, "".join(buf))
            continue
        if c == '"':
            start = line
            i += 1
            buf = []
            while i < n and text[i] != '"':
                if text[i] == "\\" and i + 1 < n:
                    buf.append(text[i])
                    buf.append(text[i + 1])
                    if text[i + 1] == "\n":
                        line += 1
                    i += 2
                    continue
                if text[i] == "\n":
                    line += 1
                buf.append(text[i])
                i += 1
            i += 1
            yield ("string", start, "".join(buf))
            continue
        if c == "'":
            i += 1
            while i < n and text[i] != "'":
                if text[i] == "\\" and i + 1 < n:
                    i += 2
                    continue
                i += 1
            i += 1
            continue
        i += 1

def check_text_fragment(errors, path, line_no, txt, check_amp=True, is_string=False):
    if any(ord(ch) > 127 for ch in txt):
        errors.append(f"{path}:{line_no}: non-ascii character found")
    if "\u2013" in txt or "\u2014" in txt:
        errors.append(f"{path}:{line_no}: em or en dash found")
    if check_amp and "&" in txt:
        errors.append(f"{path}:{line_no}: ampersand found in prose: {txt.strip()}")
    # Strip percent format tokens before checking all-caps words in C strings
    cleaned = re.sub(r"%[-+0 #]*\d*(?:\.\d+)?[a-zA-Z%]", " ", txt) if is_string else txt
    cleaned = cleaned.replace("CM950012345678-UG", " ")
    for word in re.findall(r"\b[A-Z]{2,}\b", cleaned):
        if word not in ALLOWED_STRING_TOKENS:
            errors.append(f"{path}:{line_no}: all-caps word '{word}' in: {txt.strip()}")

def main() -> int:
    errors = []
    c_files = sorted(glob.glob("src/*.[ch]") + glob.glob("tests/*.c"))
    doc_files = sorted(["README.md"] + glob.glob(".github/workflows/*.yml"))

    for path in c_files:
        with open(path, "r", encoding="utf-8") as f:
            text = f.read()
        for ln, raw in enumerate(text.splitlines(), 1):
            if any(ord(ch) > 127 for ch in raw):
                errors.append(f"{path}:{ln}: non-ascii character found")
        for kind, ln, content in strip_c_code_outside_strings_and_comments(text):
            check_text_fragment(errors, path, ln, content, check_amp=True, is_string=(kind == "string"))

    for path in doc_files:
        with open(path, "r", encoding="utf-8") as f:
            lines = f.read().splitlines()
        in_code = False
        for ln, line in enumerate(lines, 1):
            if line.strip().startswith("```"):
                in_code = not in_code
                continue
            if any(ord(ch) > 127 for ch in line):
                errors.append(f"{path}:{ln}: non-ascii character found")
            if in_code:
                continue
            # Ignore inline backtick code spans and markdown link targets when checking prose
            prose = re.sub(r"`[^`]*`", "", line)
            prose = re.sub(r"\]\([^)]*\)", "]", prose)
            check_text_fragment(errors, path, ln, prose, check_amp=True, is_string=False)

    if errors:
        print("Typography check failed:", file=sys.stderr)
        for err in errors:
            print(" -", err, file=sys.stderr)
        return 1

    print("Typography check passed")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
