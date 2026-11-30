#!/usr/bin/env python3
"""
Engivix Header Tool (UHT)
=========================
Lightweight Python C++ header parser that scans for Engivix reflection macros:
  - ENG_CLASS(...)
  - ENG_STRUCT(...)
  - ENG_INTERFACE(...)
  - ENG_PROPERTY(...)
  - ENG_FUNCTION(...)
  - GENERATED_BODY()

Automatically generates:
  1. Per-class generated headers (<ClassName>.generated.h) with field descriptors and archive serialization.
  2. Unified reflection registry (EngivixReflection.generated.h) registering types, properties, and methods in ClassDB.
  3. Generic Details panel customization entries (DetailCustomizationRegistry.generated.h) for the editor.
"""

import os
import sys
import re
import json
import argparse
from pathlib import Path


def fnv1a_64(text: str) -> int:
    """Computes standard 64-bit FNV-1a hash of a string."""
    hash_val = 14695981039346656037
    for byte in text.encode("utf-8"):
        hash_val ^= byte
        hash_val = (hash_val * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return hash_val


def remove_comments(text: str) -> str:
    """Replaces comments with spaces to preserve character offsets."""
    def replacer(match):
        s = match.group(0)
        if s.startswith('/'):
            return re.sub(r'[^\r\n]', ' ', s)
        return s

    pattern = re.compile(
        r'//.*?$|/\*.*?\*/|\'(?:\\.|[^\\\'])*\'|"(?:\\.|[^\\"])*"',
        re.DOTALL | re.MULTILINE
    )
    return re.sub(pattern, replacer, text)


def parse_args_str(args_str: str):
    """Parses comma-separated key=val or flag arguments from a macro string."""
    args = {}
    flags = set()
    if not args_str.strip():
        return args, flags

    tokens = []
    curr = []
    in_quote = False
    quote_char = ''
    for char in args_str:
        if in_quote:
            curr.append(char)
            if char == quote_char:
                in_quote = False
        elif char in ('"', "'"):
            in_quote = True
            quote_char = char
            curr.append(char)
        elif char == ',':
            tokens.append(''.join(curr).strip())
            curr = []
        else:
            curr.append(char)
    if curr:
        tokens.append(''.join(curr).strip())

    for tok in tokens:
        if not tok:
            continue
        if '=' in tok:
            k, v = tok.split('=', 1)
            k = k.strip()
            v = v.strip().strip('"\'')
            # Normalize float representations: strip trailing 'f'/'F'
            if re.match(r'^-?[0-9]+(?:\.[0-9]*)?[fF]$', v):
                v = v[:-1]
            args[k] = v
        else:
            flags.add(tok.strip())
    return args, flags


def extract_class_body(text: str, start_pos: int):
    """Finds matching { and returns body and ending position."""
    brace_start = text.find('{', start_pos)
    if brace_start == -1:
        return None, start_pos
    depth = 1
    pos = brace_start + 1
    length = len(text)
    while pos < length and depth > 0:
        c = text[pos]
        if c == '{':
            depth += 1
        elif c == '}':
            depth -= 1
        pos += 1
    return text[brace_start + 1 : pos - 1], pos


class ReflectedProperty:
    def __init__(self, name: str, type_name: str, default_val: str = None, args: dict = None,
                 flags: set = None, member_name: str = None):
        self.name = name
        self.member_name = member_name or name
        self.type_name = type_name
        self.default_val = default_val
        self.args = args or {}
        self.flags = flags or set()


class ReflectedFunction:
    def __init__(self, name: str, return_type: str, params: list, is_const: bool = False, args: dict = None, flags: set = None):
        self.name = name
        self.return_type = return_type
        self.params = params  # list of (type, name)
        self.is_const = is_const
        self.args = args or {}
        self.flags = flags or set()


class ReflectedClass:
    def __init__(self, name: str, kind: str = 'struct', namespace: str = 'Engivix',
                 base_classes: list = None, header_path: str = None,
                 args: dict = None, flags: set = None):
        self.name = name
        self.kind = kind
        self.namespace = namespace
        self.base_classes = base_classes or []
        self.header_path = header_path
        self.args = args or {}
        self.flags = flags or set()
        self.properties = []
        self.functions = []
        self.has_generated_include = False
        self.has_generated_body = False
        self.is_component = False


def extract_balanced_block(text: str, open_pos: int, open_char: str = '(', close_char: str = ')'):
    """Returns the contents and ending position for a balanced delimiter block."""
    if open_pos < 0 or open_pos >= len(text) or text[open_pos] != open_char:
        return None, open_pos

    depth = 1
    pos = open_pos + 1
    quote = None
    escaped = False
    while pos < len(text) and depth > 0:
        char = text[pos]
        if quote:
            if escaped:
                escaped = False
            elif char == '\\':
                escaped = True
            elif char == quote:
                quote = None
        elif char in ('"', "'"):
            quote = char
        elif char == open_char:
            depth += 1
        elif char == close_char:
            depth -= 1
        pos += 1

    if depth != 0:
        return None, open_pos
    return text[open_pos + 1:pos - 1], pos


def split_top_level_args(text: str) -> list[str]:
    """Splits macro arguments without splitting nested calls or quoted strings."""
    args = []
    start = 0
    parens = brackets = braces = 0
    quote = None
    escaped = False
    for index, char in enumerate(text):
        if quote:
            if escaped:
                escaped = False
            elif char == '\\':
                escaped = True
            elif char == quote:
                quote = None
            continue
        if char in ('"', "'"):
            quote = char
        elif char == '(':
            parens += 1
        elif char == ')':
            parens -= 1
        elif char == '[':
            brackets += 1
        elif char == ']':
            brackets -= 1
        elif char == '{':
            braces += 1
        elif char == '}':
            braces -= 1
        elif char == ',' and parens == 0 and brackets == 0 and braces == 0:
            args.append(text[start:index].strip())
            start = index + 1
    tail = text[start:].strip()
    if tail:
        args.append(tail)
    return args


def parse_component_macros(clean_content: str, file_path: str) -> list[ReflectedClass]:
    """Extracts component metadata already declared through ENG_COMPONENT."""
    results = []
    for match in re.finditer(r'\bENG_COMPONENT\s*\(', clean_content):
        line_start = clean_content.rfind('\n', 0, match.start()) + 1
        if re.match(r'\s*#\s*define\b', clean_content[line_start:match.start()]):
            continue

        open_pos = clean_content.find('(', match.start())
        macro_body, end_pos = extract_balanced_block(clean_content, open_pos)
        if macro_body is None:
            continue
        args = split_top_level_args(macro_body)
        if len(args) < 2 or not re.fullmatch(r'[A-Za-z_]\w*', args[0]):
            continue

        type_name = args[0]
        prefix = clean_content[:match.start()]
        namespace_matches = list(re.finditer(r'namespace\s+([A-Za-z0-9_:]+)\s*\{', prefix))
        namespace = namespace_matches[-1].group(1) if namespace_matches else ''
        refl_class = ReflectedClass(
            name=type_name,
            kind='struct',
            namespace=namespace,
            header_path=file_path,
        )
        refl_class.is_component = True

        for field_arg in args[2:]:
            field_match = re.search(
                r'Reflect::MakeField\s*\(\s*"(?P<name>(?:\\.|[^"\\])*)"\s*,\s*&\s*'
                + re.escape(type_name) + r'::(?P<member>[A-Za-z_]\w*)\s*\)',
                field_arg,
            )
            if field_match:
                refl_class.properties.append(ReflectedProperty(
                    name=field_match.group('name'),
                    type_name='',
                    member_name=field_match.group('member'),
                ))

        results.append(refl_class)
    return results


def parse_header_file(file_path: str) -> list[ReflectedClass]:
    """Parses a C++ header file and extracts reflected classes, properties, and methods."""
    with open(file_path, 'r', encoding='utf-8', errors='ignore') as f:
        raw_content = f.read()

    # Fast skip if no reflection macro is found
    if not any(macro in raw_content for macro in ('ENG_CLASS', 'ENG_STRUCT', 'ENG_INTERFACE', 'ENG_COMPONENT')):
        return []

    clean_content = remove_comments(raw_content)

    class_pattern = re.compile(
        r'(ENG_CLASS|ENG_STRUCT|ENG_INTERFACE)\s*\((?P<macro_args>[^)]*)\)\s*'
        r'(?P<kind>class|struct)\s+(?:[A-Za-z0-9_]+_API\s+)?(?P<name>[A-Za-z0-9_]+)'
        r'(?:\s*:\s*(?P<bases>[^{]+))?\s*\{',
        re.MULTILINE
    )

    results = []

    for m in class_pattern.finditer(clean_content):
        macro_type = m.group(1)
        macro_args_str = m.group('macro_args')
        kind = m.group('kind')
        class_name = m.group('name')
        bases_str = m.group('bases')

        args, flags = parse_args_str(macro_args_str)
        bases = [b.strip() for b in bases_str.split(',')] if bases_str else []

        # Find enclosing namespace before match
        prefix = clean_content[:m.start()]
        ns_matches = list(re.finditer(r'namespace\s+([A-Za-z0-9_:]+)\s*\{', prefix))
        namespace = ns_matches[-1].group(1) if ns_matches else ''

        body, end_pos = extract_class_body(clean_content, m.end() - 1)
        if body is None:
            continue

        raw_body, _ = extract_class_body(raw_content, m.end() - 1)

        refl_class = ReflectedClass(
            name=class_name,
            kind=kind,
            namespace=namespace,
            base_classes=bases,
            header_path=file_path,
            args=args,
            flags=flags
        )

        refl_class.has_generated_include = f'{class_name}.generated.h' in (raw_body or body)
        refl_class.has_generated_body = 'GENERATED_BODY()' in (raw_body or body)

        # 1. Parse properties: ENG_PROPERTY(...) [qualifiers] type name [= default];
        prop_pattern = re.compile(
            r'ENG_PROPERTY\s*\((?P<args>[^)]*)\)\s*'
            r'(?P<decl>[^;]+);',
            re.MULTILINE
        )
        for pm in prop_pattern.finditer(body):
            p_args_str = pm.group('args')
            p_decl = pm.group('decl').strip()
            p_args, p_flags = parse_args_str(p_args_str)

            if '=' in p_decl:
                decl_part, def_val = p_decl.split('=', 1)
                decl_part = decl_part.strip()
                def_val = def_val.strip()
            else:
                decl_part = p_decl
                def_val = None

            parts = decl_part.split()
            prop_name = parts[-1]
            type_name = ' '.join(parts[:-1])

            refl_class.properties.append(ReflectedProperty(
                name=prop_name,
                type_name=type_name,
                default_val=def_val,
                args=p_args,
                flags=p_flags,
                member_name=prop_name,
            ))

        # 2. Parse functions: ENG_FUNCTION(...) return_type func_name(params) [const]
        func_pattern = re.compile(
            r'ENG_FUNCTION\s*\((?P<args>[^)]*)\)\s*'
            r'(?P<ret>[A-Za-z0-9_:<>\s*&]+?)\s+(?P<name>[A-Za-z0-9_]+)\s*\((?P<params>[^)]*)\)\s*(?P<const>const)?',
            re.MULTILINE
        )
        for fm in func_pattern.finditer(body):
            f_args_str = fm.group('args')
            f_ret = fm.group('ret').strip()
            f_name = fm.group('name').strip()
            f_params_str = fm.group('params').strip()
            is_const = bool(fm.group('const'))

            f_args, f_flags = parse_args_str(f_args_str)

            for qual in ('inline', 'virtual', 'static'):
                f_ret = re.sub(r'\b' + qual + r'\b', '', f_ret).strip()

            params = []
            if f_params_str:
                for param in f_params_str.split(','):
                    param = param.strip()
                    if param:
                        pparts = param.split()
                        pname = pparts[-1]
                        ptype = ' '.join(pparts[:-1])
                        params.append((ptype, pname))

            refl_class.functions.append(ReflectedFunction(
                name=f_name,
                return_type=f_ret,
                params=params,
                is_const=is_const,
                args=f_args,
                flags=f_flags
            ))

        results.append(refl_class)

    results.extend(parse_component_macros(clean_content, file_path))
    return results


def to_display_name(name: str) -> str:
    """Converts PascalCase identifier into spaced title words."""
    s = re.sub(r'([A-Z]+)([A-Z][a-z])', r'\1 \2', name)
    s = re.sub(r'([a-z\d])([A-Z])', r'\1 \2', s)
    return s


def write_file_if_changed(path: str, new_content: str, dry_run: bool = False) -> bool:
    """Writes new_content to path only if content differs from existing file."""
    if os.path.exists(path):
        try:
            with open(path, 'r', encoding='utf-8') as f:
                old_content = f.read()
            if old_content == new_content:
                return False
        except Exception:
            pass

    if dry_run:
        print(f"[EngivixUHT] [DRY RUN] Would write: {path}")
        return True

    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write(new_content)
    print(f"[EngivixUHT] Generated: {path}")
    return True


def generate_class_header(refl_class: ReflectedClass) -> str:
    """Generates the <ClassName>.generated.h file."""
    type_id = fnv1a_64(refl_class.name)
    version = refl_class.args.get("Version", "1")

    field_lines = []
    for p in refl_class.properties:
        line = f'            Engivix::Reflect::MakeField("{p.name}", &{refl_class.name}::{p.name})'
        if "Min" in p.args and "Max" in p.args:
            min_val = p.args["Min"]
            max_val = p.args["Max"]
            line += f'.Range({min_val}, {max_val})'
        if "ReadOnly" in p.flags or p.args.get("ReadOnly", "").lower() == "true":
            line += '.ReadOnly()'
        if "Advanced" in p.flags or p.args.get("Advanced", "").lower() == "true":
            line += '.Advanced()'
        field_lines.append(line)

    fields_tuple = ",\n".join(field_lines)

    lines = [
        f"// {refl_class.name}.generated.h - Generated by Engivix Header Tool (UHT)",
        "",
        "public:",
        f'    static constexpr const char* GetTypeName() {{ return "{refl_class.name}"; }}',
        f'    static constexpr uint64_t GetTypeID() {{ return 0x{type_id:016x}ULL; }}',
        f'    static constexpr uint32_t GetVersion() {{ return {version}; }}',
        '    static constexpr auto GetFields() {',
        '        return std::make_tuple(',
        fields_tuple,
        '        );',
        '    }',
        '',
        '    // Automatic Archive Serialization (UE-style)',
        '    void Serialize(Engivix::IArchive& ar) {',
        '        Engivix::Reflect::SerializeToArchive(*this, ar);',
        '    }',
    ]
    return "\n".join(lines) + "\n"


def get_include_path_for_header(header_path: str, project_root: str) -> str:
    """Determines canonical C++ #include path for a header."""
    norm_path = os.path.normpath(header_path).replace('\\', '/')
    # Look for /include/
    idx = norm_path.find('/include/')
    if idx != -1:
        return norm_path[idx + len('/include/'):]
    
    # Fallback: relative to src
    idx_src = norm_path.find('/src/')
    if idx_src != -1:
        return norm_path[idx_src + len('/src/'):]

    rel = os.path.relpath(header_path, project_root).replace('\\', '/')
    return rel


def generate_reflection_registry(classes: list[ReflectedClass], project_root: str) -> str:
    """Generates EngivixReflection.generated.h."""
    header_includes = set()
    for c in classes:
        inc = get_include_path_for_header(c.header_path, project_root)
        header_includes.add(inc)

    # Sort includes for deterministic output
    inc_lines = [f'#include "{inc}"' for inc in sorted(header_includes)]

    reg_lines = []
    for c in classes:
        full_name = f"{c.namespace}::{c.name}" if c.namespace else c.name
        type_id = fnv1a_64(c.name)

        # Class registration
        reg_lines.append(f'        Engivix::ClassDB::RegisterClass<{full_name}>("{c.name}", 0x{type_id:016x}ULL);')

        # Properties
        # ENG_COMPONENT already exposes its complete typed field tuple through GetFields().
        # Register those component types in ClassDB without forcing every field type through
        # ClassDB's narrower Variant property API (which does not support vectors/enums yet).
        if not c.is_component:
            for p in c.properties:
                reg_lines.append(f'        Engivix::ClassDB::RegisterProperty<{full_name}>("{c.name}", "{p.name}", &{full_name}::{p.name});')

        # Functions
        for f in c.functions:
            is_callable = "true" if ("Callable" in f.flags or f.args.get("Callable", "").lower() == "true") else "false"
            is_console = "true" if ("ConsoleCommand" in f.flags or f.args.get("ConsoleCommand", "").lower() == "true") else "false"
            is_pure = "true" if ("Pure" in f.flags or f.args.get("Pure", "").lower() == "true") else "false"
            category = f.args.get("Category", "")
            desc = f.args.get("Description", f.args.get("Tooltip", ""))

            reg_lines.append(
                f'        Engivix::ClassDB::RegisterMethod<{full_name}>("{c.name}", "{f.name}", &{full_name}::{f.name}, {is_callable}, {is_console}, {is_pure}, "{category}", "{desc}");'
            )

        # Component field tuples are the canonical metadata source and can cover types
        # beyond ClassDB's Variant property API.
        meta_registration = f'entt::meta<{full_name}>().type("{c.name}"_hs)'
        if c.is_component:
            for p in c.properties:
                meta_registration += f'.data<&{full_name}::{p.member_name}>("{p.name}"_hs)'
        reg_lines.append(f'        {meta_registration};')

    lines = [
        "// EngivixReflection.generated.h - Automatically generated by UHT",
        "// ==============================================================================",
        "#pragma once",
        "",
        '#include "Engivix/Reflect/ClassDB.h"',
        "#include <entt/entt.hpp>",
    ] + inc_lines + [
        "",
        "namespace Engivix {",
        "",
        "    inline void RegisterAllReflectedTypes() {",
        "        using namespace entt::literals;",
    ] + reg_lines + [
        "    }",
        "",
        "}",
    ]
    return "\n".join(lines) + "\n"


def generate_details_customization_registry(classes: list[ReflectedClass]) -> str:
    """Generates DetailCustomizationRegistry.generated.h."""
    # List of components that already have hand-crafted custom inspector widgets in DetailCustomizations.cpp
    manual_customizations = {
        "TransformComponent",
        "TagComponent",
        "MeshRendererComponent",
        "SpriteRendererComponent",
        "DirectionalLightComponent",
        "PointLightComponent",
        "CameraComponent",
        "Rigidbody2DComponent",
        "CapsuleColliderComponent",
        "BoxColliderComponent",
        "SphereColliderComponent",
        "RigidbodyComponent",
        "NativeScriptComponent",
        "SkySphereComponent",
        "ReflectionProbeComponent",
        "UIComponent",
        "BlueprintComponent",
        "AttributeSetComponent",
        "AudioSourceComponent",
    }

    reg_lines = []
    for c in classes:
        if c.name in manual_customizations:
            continue
        display_name = c.args.get("DisplayName", to_display_name(c.name))
        full_name = f"{c.namespace}::{c.name}" if c.namespace else c.name
        reg_lines.append(
            f'        RegisterCustomization<GenericReflectionCustomization<{full_name}>, {full_name}>("{display_name}");'
        )

    lines = [
        "// DetailCustomizationRegistry.generated.cpp - Automatically generated by UHT",
        "// ==============================================================================",
        "",
        "#ifdef WITH_EDITOR",
    ] + reg_lines + [
        "#endif",
    ]
    return "\n".join(lines) + "\n"


def generate_details_customization_includes(classes: list[ReflectedClass], project_root: str) -> str:
    """Generates the includes needed by DetailCustomizationRegistry.generated.h."""
    includes = sorted({get_include_path_for_header(c.header_path, project_root) for c in classes})
    lines = [
        "// DetailCustomizationIncludes.generated.h - Automatically generated by UHT",
        "// ==============================================================================",
        "#pragma once",
        "",
    ]
    lines.extend(f'#include "{include}"' for include in includes)
    return "\n".join(lines) + "\n"


def main():
    script_dir = os.path.dirname(os.path.abspath(__file__))
    parser = argparse.ArgumentParser(description="Engivix Header Tool (UHT)")
    parser.add_argument("--project-root", default=script_dir, help="Root directory of the project")
    parser.add_argument("--cache", default=None, help="Optional JSON stamp file to skip re-parsing unchanged headers")
    parser.add_argument("--force", action="store_true", help="Ignore stamp cache and force full scan")
    parser.add_argument("--verbose", action="store_true", help="Print verbose output")
    parser.add_argument("--dry-run", action="store_true", help="Do not write files to disk")
    args = parser.parse_args()

    project_root = os.path.abspath(args.project_root)
    src_dir = os.path.join(project_root, "src")

    if not os.path.exists(src_dir):
        # Fallback if invoked from inside src or subfolder
        parent = os.path.dirname(project_root)
        if os.path.exists(os.path.join(parent, "src")):
            project_root = parent
            src_dir = os.path.join(project_root, "src")

    ignored_dirs = {".git", "build", "out", "vendor", "ThirdParty", "cache", ".vs", "Testing", "Tests"}

    header_files = []
    current_stamps = {}
    for root, dirs, files in os.walk(src_dir):
        dirs[:] = [d for d in dirs if d not in ignored_dirs and not d.startswith(".")]
        for file in files:
            if file.endswith((".h", ".hpp", ".hxx")) and not file.endswith(".generated.h"):
                file_path = os.path.join(root, file)
                st = os.stat(file_path)
                rel_path = os.path.relpath(file_path, project_root).replace("\\", "/")
                header_files.append(file_path)
                current_stamps[rel_path] = [st.st_mtime_ns, st.st_size]

    script_stat = os.stat(os.path.abspath(__file__))
    script_stamp = [script_stat.st_mtime_ns, script_stat.st_size]

    if args.cache and not args.force and not args.dry_run and os.path.exists(args.cache):
        try:
            with open(args.cache, "r", encoding="utf-8") as cf:
                cached = json.load(cf)
            if (
                cached.get("script") == script_stamp
                and cached.get("headers") == current_stamps
                and all(os.path.exists(p) for p in cached.get("outputs", []))
            ):
                print(f"[EngivixUHT] Up-to-date ({len(header_files)} headers unchanged, cached).")
                return 0
        except Exception:
            pass

    print(f"[EngivixUHT] Scanning for reflected types in {src_dir}...")

    reflected_classes = []
    scanned_count = len(header_files)

    for file_path in header_files:
        classes = parse_header_file(file_path)
        if classes:
            reflected_classes.extend(classes)
            if args.verbose:
                for c in classes:
                    print(f"[EngivixUHT] Found {c.kind} {c.name} in {os.path.basename(file_path)}")

    print(f"[EngivixUHT] Scanned {scanned_count} headers. Found {len(reflected_classes)} reflected types.")

    # 1. Generate per-class headers
    changed_count = 0
    generated_outputs = []
    for c in reflected_classes:
        if c.is_component:
            continue
        header_dir = os.path.dirname(c.header_path)
        out_path = os.path.join(header_dir, f"{c.name}.generated.h")
        generated_outputs.append(out_path)
        content = generate_class_header(c)
        if write_file_if_changed(out_path, content, args.dry_run):
            changed_count += 1

    # 2. Generate unified reflection registry (EngivixReflection.generated.h)
    reflection_gen_path = os.path.join(
        project_root, "src", "Runtime", "Engine", "include", "Engivix", "Reflect", "EngivixReflection.generated.h"
    )
    generated_outputs.append(reflection_gen_path)
    registry_content = generate_reflection_registry(reflected_classes, project_root)
    if write_file_if_changed(reflection_gen_path, registry_content, args.dry_run):
        changed_count += 1

    # 3. Generate editor Details Panel registry (DetailCustomizationRegistry.generated.h)
    details_gen_path = os.path.join(
        project_root, "src", "Editor", "src", "Editor", "Panels", "DetailsPanel", "DetailCustomizationRegistry.generated.h"
    )
    generated_outputs.append(details_gen_path)
    details_content = generate_details_customization_registry(reflected_classes)
    if write_file_if_changed(details_gen_path, details_content, args.dry_run):
        changed_count += 1

    details_includes_path = os.path.join(
        project_root, "src", "Editor", "src", "Editor", "Panels", "DetailsPanel", "DetailCustomizationIncludes.generated.h"
    )
    generated_outputs.append(details_includes_path)
    details_includes_content = generate_details_customization_includes(reflected_classes, project_root)
    if write_file_if_changed(details_includes_path, details_includes_content, args.dry_run):
        changed_count += 1

    if args.cache and not args.dry_run:
        try:
            cache_dir = os.path.dirname(os.path.abspath(args.cache))
            if cache_dir:
                os.makedirs(cache_dir, exist_ok=True)
            with open(args.cache, "w", encoding="utf-8") as cf:
                json.dump(
                    {
                        "script": script_stamp,
                        "headers": current_stamps,
                        "outputs": generated_outputs,
                    },
                    cf,
                )
        except Exception:
            pass

    print(f"[EngivixUHT] Completed successfully. {changed_count} files written/updated.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
