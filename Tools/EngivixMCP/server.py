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
