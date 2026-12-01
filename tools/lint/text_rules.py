#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Repository text rules (perinkpheral-os CLAUDE.md, Conventions): no en or em dash, and no
Russian words in code comments. Russian lives in string literals and in the files the
hook excludes (*.ru.*, ru.json): their own typography is theirs."""

import io
import re
import sys
import tokenize

EN_DASH, EM_DASH = chr(0x2013), chr(0x2014)
DASH = re.compile(f"[{EN_DASH}{EM_DASH}]")
# A single letter names a glyph in font code; two in a row are Russian text.
RUSSIAN_WORD = re.compile(f"[{chr(0x0400)}-{chr(0x04FF)}]{{2}}")
C_LIKE = re.compile(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|`[^`]*`', re.S)
C_LIKE_FILES = (".c", ".h", ".kt", ".kts", ".js", ".cjs", ".mjs", ".ts", ".tsx")


def line_of(text, offset):
    return text.count("\n", 0, offset) + 1


def comments(path, text):
    """(line, text) of every comment of a source file; none for other files."""
    if path.endswith(C_LIKE_FILES):
        for match in C_LIKE.finditer(text):
            if match.group(0).startswith(("/*", "//")):
                yield line_of(text, match.start()), match.group(0)
    elif path.endswith(".py"):
        try:
            for token in tokenize.generate_tokens(io.StringIO(text).readline):
                if token.type == tokenize.COMMENT:
                    yield token.start[0], token.string
        except (tokenize.TokenError, SyntaxError):
            return


def main(paths):
    failures = 0
    for path in paths:
        try:
            with open(path, encoding="utf-8") as file:
                text = file.read()
        except (UnicodeDecodeError, FileNotFoundError):
            continue
        for match in DASH.finditer(text):
            print(f"{path}:{line_of(text, match.start())}: en or em dash; use a plain hyphen")
            failures += 1
        for line, comment in comments(path, text):
            if RUSSIAN_WORD.search(comment):
                print(f"{path}:{line}: Russian in a comment")
                failures += 1
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
