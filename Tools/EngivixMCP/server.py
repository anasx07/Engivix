#!/usr/bin/env python3
"""
EngivixMCP - Zero-dependency stdio MCP (Model Context Protocol) server for Engivix.
Wraps EngivixProjectTool.exe to let AI assistants inspect schemas/assets, scaffold
Zero-C++ Lua projects, validate assets, run headless playtests, and package standalone games.
"""

import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple


REPO_ROOT = Path(__file__).resolve().parent.parent.parent


def find_project_tool() -> str:
    env_override = os.environ.get("ENGIVIX_TOOL_PATH", "").strip()
    if env_override and Path(env_override).is_file():
        return env_override

    candidates = [
        REPO_ROOT / "build-ninja" / "bin" / "EngivixProjectTool.exe",
        REPO_ROOT / "build-ninja-debug" / "bin" / "EngivixProjectTool.exe",
        REPO_ROOT / "build" / "bin" / "Debug" / "EngivixProjectTool.exe",
        REPO_ROOT / "build" / "bin" / "Release" / "EngivixProjectTool.exe",
        REPO_ROOT / "build" / "bin" / "Debug" / "EngivixProjectTool",
        REPO_ROOT / "build" / "bin" / "Release" / "EngivixProjectTool",
    ]
    for c in candidates:
        if c.is_file():
            return str(c)
    raise FileNotFoundError(
        "EngivixProjectTool executable not found. Build target 'EngivixProjectTool' or set ENGIVIX_TOOL_PATH."
    )


def run_tool_json(args: List[str]) -> Tuple[int, Any, str]:
    exe = find_project_tool()
    fd, tmp_path = tempfile.mkstemp(prefix="engivix_mcp_", suffix=".json")
    os.close(fd)
    try:
        proc = subprocess.run(
            [exe, *args, "--out", tmp_path],
            cwd=str(REPO_ROOT),
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
        )
        payload: Any = {}
        p = Path(tmp_path)
        if p.is_file() and p.stat().st_size > 0:
            payload = json.loads(p.read_text(encoding="utf-8", errors="replace"))
        return proc.returncode, payload, proc.stderr
    finally:
        try:
            os.remove(tmp_path)
        except OSError:
            pass


TOOLS: List[Dict[str, Any]] = [
    {
        "name": "inspect_project_schema",
        "description": "Dump all reflected Engivix ECS components, Lua gameplay API signatures, starter templates, and coordinate rules.",
        "inputSchema": {
            "type": "object",
            "properties": {},
            "additionalProperties": False,
        },
    },
    {
        "name": "list_built_in_assets",
        "description": "List ready-to-use EngineContent templates, primitive meshes, sound paths, and material assets.",
        "inputSchema": {
            "type": "object",
            "properties": {},
            "additionalProperties": False,
        },
    },
    {
        "name": "create_project",
        "description": "Create a new portable Zero-C++ Lua game project from an Engivix template (Empty, Endless Runner, First Person, Third Person).",
        "inputSchema": {
            "type": "object",
            "properties": {
                "name": {"type": "string", "description": "Project name (e.g. AlienRunner)"},
                "parent_dir": {"type": "string", "description": "Parent directory where the project folder will be created"},
                "template": {"type": "string", "description": "Template name (default: Empty)", "default": "Empty"},
            },
            "required": ["name", "parent_dir"],
            "additionalProperties": False,
        },
    },
    {
        "name": "inspect_anim",
        "description": "Inspect one .exanim file or a directory of .exanim files and return a compact AI-friendly JSON summary (duration, fps, channels, keyframe counts, notifies, DDC cooked binary cache status) without dumping thousands of keyframes.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "anim_path": {"type": "string", "description": "Path to a .exanim file or a directory containing .exanim files"},
                "include_bones": {"type": "boolean", "description": "If true, include the list of bone/channel names", "default": False},
            },
            "required": ["anim_path"],
            "additionalProperties": False,
        },
    },
    {
        "name": "organize_outliner",
        "description": "Organize a level's Outliner entities into UE5-style nested FolderPath groups (Environment/Walls, Characters/Hero, Weapons, etc.) or clear all folders.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "project_path": {"type": "string", "description": "Path to <Project>.exproj"},
                "level_path": {"type": "string", "description": "Optional relative or absolute .exlvl path (defaults to StartupLevel)"},
                "clear": {"type": "boolean", "description": "If true, clear all Outliner folders back to root", "default": False},
            },
            "required": ["project_path"],
            "additionalProperties": False,
        },
    },
    {
        "name": "validate_project",
        "description": "Validate .exproj JSON, Lua script syntax, .exbp blueprints, and .exlvl entity/component references.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "project_path": {"type": "string", "description": "Path to <Project>.exproj"},
            },
            "required": ["project_path"],
            "additionalProperties": False,
        },
    },
    {
        "name": "run_playtest",
        "description": "Run a deterministic headless simulation of the project with scripted keyboard/mouse inputs and return entity positions, HUD messages, and runtime errors.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "project_path": {"type": "string", "description": "Path to <Project>.exproj"},
                "frames": {"type": "integer", "description": "Number of 60Hz frames to simulate", "default": 60},
                "level": {"type": "string", "description": "Optional relative .exlvl override"},
                "inputs": {
                    "type": "string",
                    "description": "Semicolon-separated input script, e.g. 'Key:W:0-30;MouseMove:20,0:5-8;MouseButton:Left:10-12'",
                },
            },
            "required": ["project_path"],
            "additionalProperties": False,
        },
    },
    {
        "name": "package_game",
        "description": "Validate and package an Engivix game project into a standalone runnable Windows distribution folder with its .exe, DLLs, shaders, EngineContent, Content, and Scripts.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "project_path": {"type": "string", "description": "Path to <Project>.exproj"},
                "output_dir": {"type": "string", "description": "Destination folder (defaults to <ProjectDir>/Build/<Name>)"},
            },
            "required": ["project_path"],
            "additionalProperties": False,
        },
    },
    {
        "name": "add_entity",
        "description": "Schema-safe C++ entity creation inside a .exlvl scene (UUIDs and RelationshipComponent links handled by SceneSerializer).",
        "inputSchema": {
            "type": "object",
            "properties": {
                "project_path": {"type": "string"},
                "level": {"type": "string"},
                "tag": {"type": "string"},
                "parent": {"type": "string"},
                "pos": {"type": "string", "description": "x,y,z"},
                "rot": {"type": "string", "description": "rx,ry,rz in degrees"},
                "scale": {"type": "string", "description": "sx,sy,sz"},
                "mesh": {"type": "string"},
                "material": {"type": "string"},
                "collider": {"type": "string", "description": "box[:trigger][:friction=F][:restitution=R]"},
                "light": {"type": "string", "description": "point|spot|directional[:color=r,g,b][:intensity=I][:range=R][:falloff=F][:inner=A][:outer=B]"},
            },
            "required": ["project_path", "tag"],
            "additionalProperties": False,
        },
    },
    {
        "name": "set_component",
        "description": "Update Transform, Mesh, Material, Collider, or Light on an existing entity inside a .exlvl scene.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "project_path": {"type": "string"},
                "level": {"type": "string"},
                "entity": {"type": "string", "description": "Entity tag or UUID"},
                "tag": {"type": "string"},
                "pos": {"type": "string"},
                "rot": {"type": "string"},
                "scale": {"type": "string"},
                "mesh": {"type": "string"},
                "material": {"type": "string"},
                "collider": {"type": "string"},
                "light": {"type": "string"},
            },
            "required": ["project_path", "entity"],
            "additionalProperties": False,
        },
    },
    {
        "name": "delete_entity",
        "description": "Safely delete an entity by tag or UUID using Scene::DestroyEntity (preserves RelationshipComponent links).",
        "inputSchema": {
            "type": "object",
            "properties": {
                "project_path": {"type": "string"},
                "level": {"type": "string"},
                "entity": {"type": "string"},
            },
            "required": ["project_path", "entity"],
            "additionalProperties": False,
        },
    },
    {
        "name": "set_parent",
        "description": "Reparent an entity under a parent tag/UUID (or 'none' to unparent) via Scene::ParentEntity/UnparentEntity.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "project_path": {"type": "string"},
                "level": {"type": "string"},
                "entity": {"type": "string"},
                "parent": {"type": "string"},
            },
            "required": ["project_path", "entity", "parent"],
            "additionalProperties": False,
        },
    },
    {
        "name": "array_spawn",
        "description": "Batch-spawn N entities along a line (start + step * i) inside a .exlvl scene in one call.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "project_path": {"type": "string"},
                "level": {"type": "string"},
                "tag": {"type": "string"},
                "pos": {"type": "string"},
                "step": {"type": "string"},
                "count": {"type": "integer"},
                "rot": {"type": "string"},
                "scale": {"type": "string"},
                "mesh": {"type": "string"},
                "material": {"type": "string"},
                "collider": {"type": "string"},
                "light": {"type": "string"},
                "parent": {"type": "string"},
            },
            "required": ["project_path", "tag", "pos", "step", "count"],
            "additionalProperties": False,
        },
    },
    {
        "name": "create_material",
        "description": "Create a schema-valid .exmat PBR material asset.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "project_path": {"type": "string"},
                "name": {"type": "string"},
                "output_path": {"type": "string"},
                "albedo": {"type": "string", "description": "r,g,b[,a]"},
                "emissive": {"type": "string", "description": "r,g,b"},
                "metallic": {"type": "number"},
                "roughness": {"type": "number"},
                "opacity": {"type": "number"},
                "blend": {"type": "string", "description": "opaque|masked|translucent|additive"},
                "two_sided": {"type": "boolean"},
                "world_uv": {"type": "number"},
            },
            "required": ["project_path", "name"],
            "additionalProperties": False,
        },
    },
    {
        "name": "generate_pbr_texture",
        "description": "Synthesize seamless tileable AAA procedural PBR texture maps (Albedo, Sobel Normal, Roughness, AO, optional Metallic/ORM) and optionally wire them into a ready-to-use .exmat material.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "project_path": {"type": "string"},
                "preset": {"type": "string", "description": "sand|stone|cobblestone|asphalt|wood|metal|brick|concrete|grass|marble"},
                "name": {"type": "string", "description": "Texture filename prefix (e.g. T_Arena_Stone)"},
                "size": {"type": "integer", "description": "256|512|1024|2048 (default 1024)"},
                "seed": {"type": "integer"},
                "tiles": {"type": "integer", "description": "Pattern tile repeat (>= 1)"},
                "tint": {"type": "string", "description": "Optional r,g,b tint multiplier"},
                "normal_strength": {"type": "number"},
                "roughness_scale": {"type": "number"},
                "wetness": {"type": "number", "description": "0.0..1.0 puddle wetness"},
                "orm": {"type": "boolean", "description": "Also output packed ORM PNG"},
                "tex_out": {"type": "string", "description": "Output directory (default Content/Textures)"},
                "create_material": {"type": "string", "description": "Optional .exmat name to auto-wire all maps"},
                "mat_out": {"type": "string"},
                "world_uv": {"type": "number"},
            },
            "required": ["project_path", "preset", "name"],
            "additionalProperties": False,
        },
    },
]


def handle_tool_call(name: str, arguments: Dict[str, Any]) -> Dict[str, Any]:
    try:
        if name == "inspect_project_schema":
            rc, payload, err = run_tool_json(["dump-schema"])
            is_err = rc != 0
        elif name == "list_built_in_assets":
            rc, schema, err = run_tool_json(["dump-schema"])
            payload = {
                "templates": schema.get("templates", []),
                "builtInAssets": schema.get("builtInAssets", {}),
            }
            is_err = rc != 0
        elif name == "create_project":
            args = [
                "create",
                "--name",
                str(arguments["name"]),
                "--dir",
                str(arguments["parent_dir"]),
                "--template",
                str(arguments.get("template", "Empty")),
            ]
            rc, payload, err = run_tool_json(args)
            is_err = rc != 0
        elif name == "inspect_anim":
            args = ["inspect-anim", "--anim", str(arguments["anim_path"])]
            if arguments.get("include_bones"):
                args.append("--bones")
            rc, payload, err = run_tool_json(args)
            is_err = rc != 0
        elif name == "organize_outliner":
            args = ["organize-outliner", "--project", str(arguments["project_path"])]
            if arguments.get("level_path"):
                args.extend(["--level", str(arguments["level_path"])])
            if arguments.get("clear"):
                args.append("--clear")
            rc, payload, err = run_tool_json(args)
            is_err = rc != 0
        elif name == "validate_project":
            rc, payload, err = run_tool_json(["validate", "--project", str(arguments["project_path"])])
            is_err = False  # Return structured validation report in content cleanly
        elif name == "run_playtest":
            args = [
                "playtest",
                "--project",
                str(arguments["project_path"]),
                "--frames",
                str(int(arguments.get("frames", 60))),
            ]
            if arguments.get("level"):
                args.extend(["--level", str(arguments["level"])])
            if arguments.get("inputs"):
                args.extend(["--inputs", str(arguments["inputs"])])
            rc, payload, err = run_tool_json(args)
            is_err = False
        elif name == "package_game":
            args = ["package", "--project", str(arguments["project_path"])]
            if arguments.get("output_dir"):
                args.extend(["--out-dir", str(arguments["output_dir"])])
            rc, payload, err = run_tool_json(args)
            is_err = rc != 0
        elif name in ("add_entity", "set_component", "delete_entity", "set_parent", "array_spawn"):
            cmd_map = {
                "add_entity": "add-entity",
                "set_component": "set-component",
                "delete_entity": "delete-entity",
                "set_parent": "set-parent",
                "array_spawn": "array-spawn",
            }
            args = [cmd_map[name], "--project", str(arguments["project_path"])]
            for key, flag in [
                ("level", "--level"), ("tag", "--tag"), ("entity", "--entity"), ("parent", "--parent"),
                ("pos", "--pos"), ("rot", "--rot"), ("scale", "--scale"), ("step", "--step"),
                ("count", "--count"), ("mesh", "--mesh"), ("material", "--material"),
                ("collider", "--collider"), ("light", "--light"),
            ]:
                if key in arguments and arguments[key] is not None:
                    args.extend([flag, str(arguments[key])])
            rc, payload, err = run_tool_json(args)
            is_err = rc != 0
        elif name == "create_material":
            args = ["create-material", "--project", str(arguments["project_path"]), "--name", str(arguments["name"])]
            for key, flag in [
                ("output_path", "--mat-out"), ("albedo", "--albedo"), ("emissive", "--emissive"),
                ("metallic", "--metallic"), ("roughness", "--roughness"), ("opacity", "--opacity"),
                ("blend", "--blend"), ("world_uv", "--world-uv"),
            ]:
                if key in arguments and arguments[key] is not None:
                    args.extend([flag, str(arguments[key])])
            if arguments.get("two_sided"):
                args.append("--two-sided")
            rc, payload, err = run_tool_json(args)
            is_err = rc != 0
        elif name == "generate_pbr_texture":
            args = [
                "generate-pbr-texture",
                "--project", str(arguments["project_path"]),
                "--preset", str(arguments["preset"]),
                "--name", str(arguments["name"]),
            ]
            for key, flag in [
                ("size", "--size"), ("seed", "--seed"), ("tiles", "--tiles"),
                ("tint", "--tint"), ("normal_strength", "--normal-strength"),
                ("roughness_scale", "--roughness-scale"), ("wetness", "--wetness"),
                ("tex_out", "--tex-out"), ("create_material", "--create-material"),
                ("mat_out", "--mat-out"), ("world_uv", "--world-uv"),
            ]:
                if key in arguments and arguments[key] is not None:
                    args.extend([flag, str(arguments[key])])
            if arguments.get("orm"):
                args.append("--orm")
            rc, payload, err = run_tool_json(args)
            is_err = rc != 0
        else:
            return {
                "isError": True,
                "content": [{"type": "text", "text": f"Unknown tool: {name}"}],
            }

        if is_err and isinstance(payload, dict) and not payload:
            payload = {"error": err.strip() or f"Command exited with code {rc}"}
        return {
            "isError": is_err,
            "content": [{"type": "text", "text": json.dumps(payload, indent=2)}],
        }
    except Exception as exc:
        return {
            "isError": True,
            "content": [{"type": "text", "text": json.dumps({"error": str(exc)})}],
        }


def read_message() -> Optional[Tuple[Dict[str, Any], str]]:
    """Returns (parsed_json, framing_mode) where framing_mode is 'line' or 'cl'."""
    while True:
        line = sys.stdin.buffer.readline()
        if not line:
            return None
        stripped = line.strip()
        if not stripped:
            continue
        if stripped.startswith(b"{"):
            return json.loads(stripped.decode("utf-8")), "line"

        headers: Dict[str, str] = {}
        first = stripped.decode("ascii", errors="replace")
        if ":" in first:
            k, v = first.split(":", 1)
            headers[k.strip().lower()] = v.strip()
        while True:
            hdr_line = sys.stdin.buffer.readline()
            if not hdr_line or hdr_line in (b"\r\n", b"\n"):
                break
            hdr_text = hdr_line.decode("ascii", errors="replace").strip()
            if ":" in hdr_text:
                k, v = hdr_text.split(":", 1)
                headers[k.strip().lower()] = v.strip()
        length = int(headers.get("content-length", "0"))
        if length <= 0:
            continue
        body = sys.stdin.buffer.read(length)
        return json.loads(body.decode("utf-8")), "cl"


def write_message(msg: Dict[str, Any], framing_mode: str) -> None:
    encoded = json.dumps(msg, separators=(",", ":")).encode("utf-8")
    if framing_mode == "cl":
        header = f"Content-Length: {len(encoded)}\r\n\r\n".encode("ascii")
        sys.stdout.buffer.write(header + encoded)
    else:
        sys.stdout.buffer.write(encoded + b"\n")
    sys.stdout.buffer.flush()


def main() -> int:
    while True:
        item = read_message()
        if item is None:
            break
        req, framing = item
        req_id = req.get("id")
        method = req.get("method", "")
        params = req.get("params") or {}

        if method == "initialize":
            result = {
                "protocolVersion": params.get("protocolVersion", "2024-11-05"),
                "capabilities": {"tools": {}},
                "serverInfo": {"name": "engivix-mcp", "version": "1.0.0"},
            }
            write_message({"jsonrpc": "2.0", "id": req_id, "result": result}, framing)
        elif method == "notifications/initialized" or method.startswith("notifications/"):
            continue
        elif method == "ping":
            write_message({"jsonrpc": "2.0", "id": req_id, "result": {}}, framing)
        elif method == "tools/list":
            write_message({"jsonrpc": "2.0", "id": req_id, "result": {"tools": TOOLS}}, framing)
        elif method == "tools/call":
            tool_name = params.get("name", "")
            tool_args = params.get("arguments") or {}
            res = handle_tool_call(tool_name, tool_args)
            write_message({"jsonrpc": "2.0", "id": req_id, "result": res}, framing)
        elif req_id is not None:
            write_message(
                {
                    "jsonrpc": "2.0",
                    "id": req_id,
                    "error": {"code": -32601, "message": f"Method not found: {method}"},
                },
                framing,
            )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
