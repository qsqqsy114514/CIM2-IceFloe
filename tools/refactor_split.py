# -*- coding: utf-8 -*-
"""把巨型单文件服务端/客户端机械拆分为多文件模块化源码（AI 友好）。

用法：
    python tools/refactor_split.py <config.json>

设计原则：
1. 保留所有作者署名/版权声明头，复制到每个新生成的 .cpp/.h；
2. 顶层 struct/class/enum 提取到 <app>_app.h；
3. 文件作用域 static 符号若被其它编译单元引用，自动去 static 并在
   <app>_app.h 生成 extern / 函数原型；
4. 各功能分区按原注释边界拆成独立 .cpp，模块职责一眼可见；
5. 生成结果需要 mingw-w64 编译验证，少量复杂声明由编译错误驱动微调。

本脚本是一次性迁移工具，留档便于后续追溯拆分来源。
"""
from __future__ import annotations

import json
import os
import re
import sys
from collections import defaultdict

IDENT = r'[A-Za-z_]\w*'
TYPE = r'[A-Za-z_][\w:<>,\s\*&]*'


def strip_comments_and_strings(text: str) -> str:
    """替换为等长空格（保留换行），用于深度计算和符号匹配。"""
    out = list(text)
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        if c == '/' and i + 1 < n and text[i + 1] == '/':
            j = text.find('\n', i)
            if j < 0: j = n
            for k in range(i, j): out[k] = ' '
            i = j
        elif c == '/' and i + 1 < n and text[i + 1] == '*':
            j = text.find('*/', i + 2)
            j = n if j < 0 else j + 2
            for k in range(i, j):
                if out[k] != '\n': out[k] = ' '
            i = j
        elif c in ('"', "'"):
            q = c
            j = i + 1
            while j < n:
                if text[j] == '\\': j += 2; continue
                if text[j] == q: j += 1; break
                if text[j] == '\n': break
                j += 1
            for k in range(i, j):
                if out[k] != '\n': out[k] = ' '
            i = j
        else:
            i += 1
    return ''.join(out)


def line_depths(clean: str) -> list[int]:
    """返回每一行开始处的大括号深度。"""
    depths = []
    d = 0
    for line in clean.splitlines():
        depths.append(d)
        d += line.count('{') - line.count('}')
        if d < 0: d = 0
    return depths


def find_section_bounds(lines: list[str], markers: list[str]) -> list[int]:
    bounds = []
    for m in markers:
        hit = [i for i, l in enumerate(lines) if m in (l + '\n')]
        if len(hit) != 1:
            raise RuntimeError(f'分区标记不唯一或缺失: {m!r} -> {hit}')
        bounds.append(hit[0])
    bounds = sorted(set(bounds))
    return bounds + [len(lines)]


def extract_license_header(lines: list[str]) -> list[str]:
    """提取文件头部作者署名/版权声明块。"""
    end = 0
    for i, l in enumerate(lines[:60]):
        if l.startswith('// ====') or l.startswith('// ------'):
            end = i
            break
    # 取到第一个非注释行之前
    j = 0
    while j < len(lines) and (lines[j].startswith('//') or not lines[j].strip()):
        j += 1
    return lines[:max(j, end)]


def collect_common_lines(header_lines: list[str]) -> list[str]:
    """收集全文件的 include / define / pragma / using，保证各拆分页宏与声明一致。"""
    out = []
    seen = set()
    for l in header_lines:
        s = l.strip()
        if (s.startswith('#include') or s.startswith('#pragma') or
                s.startswith('#define') or s.startswith('using namespace')):
            # 跳过 #pragma comment(lib)（MSVC 专用，MinGW 忽略）
            if s.startswith('#pragma comment'):
                continue
            if s not in seen:
                seen.add(s)
                out.append(l)
    return out


def infer_array_len(init: str) -> int:
    """从 '{ ... }' 初始化列表推断顶层元素个数。"""
    p = init.find('{')
    if p < 0: return 0
    d, count, any_item = 0, 0, False
    for ch in init[p:]:
        if ch == '{':
            d += 1
            continue
        if ch == '}':
            d -= 1
            if d == 0: break
            continue
        if d == 1:
            if not ch.isspace():
                any_item = True
            if ch == ',':
                count += 1
    if not any_item: return 0
    return count + 1


def strip_default_args_from_stmt(stmt: str) -> str:
    """去掉函数定义参数列表里的默认实参（默认实参只保留在头文件中）。"""
    p = stmt.find('(')
    if p < 0: return stmt
    d, q = 0, -1
    for i in range(p, len(stmt)):
        if stmt[i] == '(': d += 1
        elif stmt[i] == ')':
            d -= 1
            if d == 0: q = i; break
    if q < 0: return stmt
    parts = split_decl_list(stmt[p + 1:q])
    cleaned = []
    for part in parts:
        ang = par = br = 0
        cut = -1
        for i, ch in enumerate(part):
            if ch == '<': ang += 1
            elif ch == '>': ang -= 1
            elif ch == '(': par += 1
            elif ch == ')': par -= 1
            elif ch == '{': br += 1
            elif ch == '}': br -= 1
            elif ch == '=' and ang <= 0 and par <= 0 and br <= 0:
                cut = i
                break
        cleaned.append(part[:cut].rstrip() if cut >= 0 else part)
    return stmt[:p + 1] + ', '.join(cleaned) + stmt[q:]


def split_decl_list(rest: str) -> list[str]:
    """按顶层逗号拆分一行声明中的多个声明符（忽略括号/花括号/模板内的逗号）。"""
    parts, buf = [], []
    par = br = ang = 0
    for ch in rest:
        if ch == '(': par += 1
        elif ch == ')': par -= 1
        elif ch == '{': br += 1
        elif ch == '}': br -= 1
        elif ch == '<': ang += 1
        elif ch == '>': ang -= 1
        if ch == ',' and par <= 0 and br <= 0 and ang <= 0:
            parts.append(''.join(buf))
            buf = []
        else:
            buf.append(ch)
    parts.append(''.join(buf))
    return [p for p in parts if p.strip()]


def parse_top_defs(lines: list[str], clean_lines: list[str], depths: list[int]):
    """返回 {name: (kind, decl_line, end_line, decl_text)}；kind in var/func/fwdecl。"""
    defs = {}
    n = len(lines)
    i = 0
    while i < n:
        if depths[i] != 0 or not clean_lines[i].lstrip().startswith('static '):
            i += 1
            continue
        start = i
        buf = clean_lines[i].lstrip()
        j = i
        while True:
            s = buf.strip()
            # 函数定义或前向声明：签名到此为止，不收集函数体
            if re.search(r'\)\s*(const)?\s*\{', s) or re.search(r'\)\s*;\s*$', s):
                break
            # 变量声明：大括号平衡且以分号结束
            if s.count('{') == s.count('}') and re.search(r';\s*$', s):
                break
            j += 1
            if j >= n or j - i > 80: break
            buf += '\n' + clean_lines[j]
        stmt = buf.strip()
        # 函数定义 / 前向声明
        m = re.match(r'^static\s+(' + TYPE + r'?)\s+(' + IDENT + r')\s*\(([^;{}]*)\)\s*(const)?\s*([{;])',
                     stmt, re.S)
        if m:
            ret, name, args, cv, tail = m.group(1).strip(), m.group(2), m.group(3).strip(), m.group(4) or '', m.group(5)
            kind = 'func' if tail == '{' else 'fwdecl'
            decl = f'{ret} {name}({args}){(" " + cv) if cv else ""};'
            defs.setdefault(name, []).append((kind, start, j, decl))
            i = j + 1
            continue
        # 变量定义（含数组 / 花括号初始化 / 一行多个声明符）
        m = re.match(r'^static\s+(' + TYPE + r'?)\s+(' + IDENT + r')\s*(\[[^\]]*\])?\s*(?=[=;{])',
                     stmt, re.S)
        if m:
            body = re.sub(r'^static\s+', '', stmt, count=1).strip()
            if body.endswith(';'):
                body = body[:-1].strip()
            chunks = split_decl_list(body)
            fm = re.match(r'^(.*?)\b(' + IDENT + r')\s*(\[[^\]]*\])?\s*(?=[=;{]|$)',
                          chunks[0], re.S)
            if not fm:
                i += 1
                continue
            base = fm.group(1).strip()
            stars = ''
            while base.endswith('*'):
                stars += '*'
                base = base[:-1].rstrip()
            entries = []
            first_arr = fm.group(3) or ''
            first_init = chunks[0][fm.end():]
            if first_arr in ('', '[]') and '=' in first_init:
                cnt = infer_array_len(first_init.split('=', 1)[1])
                if cnt: first_arr = f'[{cnt}]'
            entries.append((fm.group(2), f'extern {base} {stars}{fm.group(2)}{first_arr};'))
            for chunk in chunks[1:]:
                cm = re.match(r'^(\**)\s*(' + IDENT + r')\s*(\[[^\]]*\])?', chunk.strip(), re.S)
                if not cm:
                    continue
                arr = cm.group(3) or ''
                eq = chunk.find('=')
                if arr in ('', '[]') and eq >= 0:
                    cnt = infer_array_len(chunk[eq + 1:])
                    if cnt: arr = f'[{cnt}]'
                entries.append((cm.group(2), f'extern {base} {cm.group(1)}{cm.group(2)}{arr};'))
            for name, decl in entries:
                defs.setdefault(name, []).append(('var', start, j, decl))
            i = j + 1
            continue
        i += 1
    return defs


def extract_top_structs(lines: list[str], clean_lines: list[str], depths: list[int]):
    """提取顶层 struct/class/enum 定义块，返回 (text, ranges)。"""
    texts, ranges = [], []
    i, n = 0, len(lines)
    while i < n:
        if depths[i] != 0:
            i += 1
            continue
        m = re.match(r'^\s*(struct|class|enum(?:\s+class)?)\s+(' + IDENT + r')\b',
                     clean_lines[i])
        if not m:
            i += 1
            continue
        # 找到 '{' 开始和对应的 '};'
        j = i
        while j < n and '{' not in clean_lines[j] and ';' not in clean_lines[j]:
            j += 1
        if j >= n or '{' not in clean_lines[j]:
            i += 1
            continue
        d = 0
        k = j
        end = -1
        while k < n:
            d += clean_lines[k].count('{') - clean_lines[k].count('}')
            if d == 0 and (';' in clean_lines[k] or '}' in clean_lines[k]):
                end = k
                break
            k += 1
        if end < 0:
            i += 1
            continue
        texts.append('\n'.join(lines[i:end + 1]))
        ranges.append((i, end))
        i = end + 1
    return texts, ranges


def split_one(cfg: dict):
    src = cfg['source']
    out_dir = cfg['out_dir']
    app_header = cfg['app_header']
    os.makedirs(out_dir, exist_ok=True)

    raw = open(src, encoding='utf-8').read().replace('\r\n', '\n')
    lines = raw.splitlines()
    clean = strip_comments_and_strings(raw)
    clean_lines = clean.splitlines()
    depths = line_depths(clean)

    # 分区边界：第一个边界之前是 core 段
    starts = find_section_bounds(lines, cfg['markers'])
    cuts = [0] + starts
    seg_ranges = [(cuts[i], cuts[i + 1]) for i in range(len(cuts) - 1)]
    segments = [lines[a:b] for a, b in seg_ranges]

    license_header = extract_license_header(lines)
    license_text = '\n'.join(license_header).rstrip() + '\n\n'
    common = collect_common_lines(lines)

    # 顶层 struct/enum（全文件范围），移到 header
    struct_texts, struct_ranges = extract_top_structs(lines, clean_lines, depths)
    struct_line_set = set()
    for a, b in struct_ranges:
        struct_line_set.update(range(a, b + 1))

    defs = parse_top_defs(lines, clean_lines, depths)
    # 统计每个符号是否在定义段之外出现
    cross = defaultdict(list)
    for name, entries in defs.items():
        for kind, sl, el, decl in entries:
            seg_idx = next((k for k, (a, b) in enumerate(seg_ranges) if a <= sl < b), 0)
            others = '\n'.join('\n'.join(clean_lines[a:b])
                               for k, (a, b) in enumerate(seg_ranges) if k != seg_idx)
            if re.search(r'\b' + re.escape(name) + r'\b', others):
                cross[name].append((seg_idx, sl, el, kind, decl))
    cross_names = set(cross.keys())

    # 统计同名重复定义
    by_name = defaultdict(list)
    for name, entries in defs.items():
        for kind, sl, el, decl in entries:
            if kind != 'fwdecl':
                by_name[name].append(sl)
    dup_names = {k for k, v in by_name.items() if len(v) > 1}
    cross_names -= dup_names

    # 生成 header
    guard = 'CIM2_APP_H_' if 'cim' in app_header.lower() else (
        'ICEFLOE_APP_H_' if 'icefloe' in app_header.lower() else 'CLIENT_APP_H_')
    hdr = [license_text,
           f'#pragma once\n#ifndef {guard}\n#define {guard}\n\n',
           '#ifndef WIN32_LEAN_AND_MEAN\n#define WIN32_LEAN_AND_MEAN\n#endif\n',
           '#ifndef NOMINMAX\n#define NOMINMAX\n#endif\n',
           '#ifndef UNICODE\n#define UNICODE\n#endif\n',
           '#ifndef _UNICODE\n#define _UNICODE\n#endif\n',
           '#ifndef _WIN32_WINNT\n#define _WIN32_WINNT 0x0A00\n#endif\n',
           '\n// ---- 原文件公共 include / 宏 / using ----\n',
           '\n'.join(dict.fromkeys(common)) + '\n\n',
           '// ---- 跨编译单元共享的数据结构 ----\n',
           '\n\n'.join(struct_texts) + '\n\n',
           '// ---- 跨编译单元共享的全局变量与函数原型 ----\n']
    seen_decl = set()
    for name in sorted(cross_names):
        real = [e for e in cross[name] if e[3] != 'fwdecl']
        decl = (real or cross[name])[0][4]
        if decl not in seen_decl:
            hdr.append(decl)
            seen_decl.add(decl)
    hdr.append(f'\n#endif // {guard}\n')
    header_path = os.path.join(out_dir, app_header)
    open(header_path, 'w', encoding='utf-8', newline='\n').write('\n'.join(hdr))

    # 生成各分区 .cpp：修改行集合
    drop_lines = set(struct_line_set)
    remove_static_lines = set()
    for name in cross_names:
        for kind, sl, el, decl in defs[name]:
            if kind == 'fwdecl':
                # 前向声明已由 header 提供，删除原行
                for x in range(sl, el + 1): drop_lines.add(x)
            else:
                remove_static_lines.add(sl)

    # 跨编译单元函数的默认实参放在 header，定义处去掉，避免重复默认值
    stmt_overrides = {}
    drop_after_stmt = set()
    for name in cross_names:
        for kind, sl, el, decl in defs[name]:
            if kind != 'func':
                continue
            p = decl.find('(')
            q = decl.rfind(')')
            if p >= 0 and q > p and '=' in decl[p + 1:q]:
                orig = '\n'.join(lines[sl:el + 1])
                if orig.lstrip().startswith('static '):
                    orig = orig.replace('static ', '', 1)
                new = strip_default_args_from_stmt(orig)
                if new != orig:
                    stmt_overrides[sl] = new
                    for x in range(sl + 1, el + 1):
                        drop_after_stmt.add(x)

    for idx, (a, b) in enumerate(seg_ranges):
        fname = cfg['files'][idx]
        body = []
        for ln in range(a, b):
            if ln in drop_lines or ln in drop_after_stmt:
                continue
            if lines[ln].strip().startswith('#pragma comment'):
                continue
            if ln in stmt_overrides:
                body.append(stmt_overrides[ln])
                continue
            text = lines[ln]
            if ln in remove_static_lines and text.lstrip().startswith('static '):
                text = text.replace('static ', '', 1)
            body.append(text)
        # s01 保留原始 include 等；其它段用 header
        prefix = license_text
        if idx > 0:
            prefix += f'#include "{app_header}"\n\n'
        else:
            prefix += f'#include "{app_header}"\n\n'
        path = os.path.join(out_dir, fname)
        open(path, 'w', encoding='utf-8', newline='\n').write(prefix + '\n'.join(body).rstrip() + '\n')

    print(f'[{os.path.basename(src)}] -> {len(seg_ranges)} files, '
          f'{len(struct_texts)} structs, {len(cross_names)} shared symbols, '
          f'{len(dup_names)} skipped duplicates')


def main():
    cfg_path = sys.argv[1]
    cfgs = json.load(open(cfg_path, encoding='utf-8'))
    for c in cfgs:
        split_one(c)


if __name__ == '__main__':
    main()
