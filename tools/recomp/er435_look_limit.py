"""ER-435: prepares a tree's generated func_00119FE0 for the look limit option (PS2X_LOOK_LIMIT, patch 57).

The game limits looking up and down with two constants in the middle of that function: +1.0 loaded at 0x11AFF0 and
-1.0 at 0x11B014 (docs/input_design.md 3.6). This makes the generated C++ load er_free_look::g_lookLimitBits instead,
which is 1.0 unless the option is set. The generated files are not in git, so the build scripts run this before every
build; it changes nothing when the file is prepared already, or when the tree does not have patch 57.

    python er435_look_limit.py <tree> [--check | --undo]
"""
import os
import sys

NAME = os.path.join('ps2xRuntime', 'src', 'runner', 'func_00119FE0_0x119fe0.cpp')
HEADER = os.path.join('ps2xRuntime', 'include', 'runtime', 'er_free_look.h')
MARK = '// ER-435'
INCLUDE = '#include "ps2_stubs.h"\n'
TOP = (MARK + ': the look limit, tools/recomp/er435_look_limit.py\n'
       'namespace er_free_look { extern uint32_t g_lookLimitBits; extern bool g_lookLimitWired; }\n'
       'namespace { [[maybe_unused]] const bool er435_wired = (er_free_look::g_lookLimitWired = true); }\n')
EDITS = [
    ('    // 0x11aff0: 0x3c013f80  lui         $at, 0x3F80\n    ctx->pc = 0x11aff0u;\n',
     '    SET_GPR_S32(ctx, 1, (int32_t)((uint32_t)16256 << 16));\n',
     '    SET_GPR_S32(ctx, 1, (int32_t)er_free_look::g_lookLimitBits); ' + MARK + ': was +1.0\n'),
    ('    // 0x11b014: 0x3c01bf80  lui         $at, 0xBF80\n    ctx->pc = 0x11b014u;\n',
     '    SET_GPR_S32(ctx, 1, (int32_t)((uint32_t)49024 << 16));\n',
     '    SET_GPR_S32(ctx, 1, (int32_t)(er_free_look::g_lookLimitBits | 0x80000000u)); ' + MARK + ': was -1.0\n'),
]


def main():
    tree = sys.argv[1]
    mode = sys.argv[2] if len(sys.argv) > 2 else ''
    path = os.path.join(tree, NAME)
    with open(path, newline='') as f:
        raw = f.read()
    crlf = '\r\n' in raw
    text = raw.replace('\r\n', '\n')
    prepared = MARK in text
    header = os.path.join(tree, HEADER)
    has_patch = False
    if os.path.exists(header):
        with open(header) as f:
            has_patch = 'g_lookLimitBits' in f.read()
    if mode == '--check':
        print('er435: %s, patch 57 %s' % ('prepared' if prepared else 'as generated', 'in' if has_patch else 'not in'))
        return 0
    if mode == '--undo':
        if not prepared:
            return 0
        text = text.replace(TOP, '')
        for at, old, new in EDITS:
            text = text.replace(at + new, at + old)
        assert MARK not in text
    else:
        if prepared or not has_patch:
            return 0
        assert text.count(INCLUDE) == 1
        text = text.replace(INCLUDE, INCLUDE + TOP)
        for at, old, new in EDITS:
            if text.count(at + old) != 1:
                print('er435: the two loads are not where they should be in', path)
                return 1
            text = text.replace(at + old, at + new)
    with open(path, 'w', newline='') as f:
        f.write(text.replace('\n', '\r\n') if crlf else text)
    print('er435: %s %s' % (path, 'as generated again' if mode else 'prepared'))
    return 0


if __name__ == '__main__':
    sys.exit(main())
