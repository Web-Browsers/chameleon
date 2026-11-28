#!/usr/bin/env python3
# Usage: python3 strip_comments.py FILE... [--write]
import sys, os, re
from pygments.lexers import (get_lexer_for_filename, BashLexer, PythonLexer,
                             MakefileLexer, CppLexer, YamlLexer, HtmlLexer)
from pygments.token import Comment

KEEP = re.compile(
    r'(copyright|spdx|mozilla public license|@ts-(ignore|expect-error|nocheck)|'
    r'eslint|prettier-ignore|sourcemappingurl|shellcheck|noqa|type:\s*ignore|'
    r'clang-format|nolint|///\s*<reference|<!--\[if)', re.I)

def lexer_for(path):
    base = os.path.basename(path)
    opts = dict(stripnl=False, ensurenl=False)
    if base == 'Makefile': return MakefileLexer(**opts), True
    if base.startswith('mozconfig') or base in ('git-pull-keepmtime', 'jsshell'):
        return BashLexer(**opts), False
    if base == 'em_config': return PythonLexer(**opts), False
    if base.endswith(('.h', '.hpp')): return CppLexer(**opts), False
    if base.endswith(('.yml', '.yaml')): return YamlLexer(**opts), False
    if base.endswith('.html'): return HtmlLexer(**opts), False
    return get_lexer_for_filename(path, **opts), False

def strip(path, write=False):
    src = open(path, encoding='utf-8', newline='').read()
    lex, is_make = lexer_for(path)
    keep = bytearray(b'\x01') * len(src)
    inc = bytearray(len(src))
    for pos, tt, val in lex.get_tokens_unprocessed(src):
        if tt not in Comment:
            continue
        inc[pos:pos+len(val)] = b'\x01' * len(val)
        if tt in (Comment.Hashbang, Comment.Preproc, Comment.PreprocFile) or KEEP.search(val):
            continue
        for i in range(pos, pos+len(val)):
            if src[i] != '\n':
                keep[i] = 0
    out, pos = [], 0
    for line in src.splitlines(keepends=True):
        seg = ''.join(src[i] if keep[i] else ('\n' if src[i] == '\n' else ' ')
                      for i in range(pos, pos + len(line)))
        if is_make and line.startswith('\t'):
            # recipes are shell code: never strip inside them
            seg = ('\n' if line.endswith('\n') else '') if re.match(r'^\t[@+\-]*#', line) else line
        had_comment = any(inc[pos:pos+len(line)])
        has_code = any(not c.isspace() for c in seg)
        if not (had_comment and not has_code):
            out.append(seg.rstrip(' \t\r\n') + ('\n' if line.endswith('\n') else ''))
        pos += len(line)
    res = ''.join(out)
    if write:
        open(path, 'w', encoding='utf-8', newline='').write(res)
    return res

if __name__ == '__main__':
    args = [a for a in sys.argv[1:] if a != '--write']
    for f in args:
        strip(f, '--write' in sys.argv)