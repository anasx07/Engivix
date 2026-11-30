# EngivixMCP — AI-Native Zero-C++ Game Creation MCP Server

Zero-dependency Python 3 stdio MCP server exposing Engivix's closed-loop authoring tools to Antigravity, Claude Code, Cursor, or any MCP host.

## Exposed Tools
- `inspect_project_schema`: Dumps all reflected `ENG_COMPONENT` fields, Lua API functions, coordinate rules (`+Y Up, -Z Forward`), starter templates, and built-in asset paths.
- `list_built_in_assets`: Lists available starter templates, primitives, sounds, and materials in `EngineContent`.
- `create_project`: Scaffolds a new portable Lua game project from a template (`Empty`, `Endless Runner`, `First Person`, `Third Person`).
- `validate_project`: Validates `.exproj` JSON, all `.lua` files (`luaL_loadfile`), `.exbp` blueprints, and `.exlvl` references.
- `run_playtest`: Runs headless 60Hz gameplay simulation with scripted inputs (`Key:D:5-10;Key:Space:15-18;MouseMove:20,0:4-7;MouseButton:Left:10-12`) and returns entity states, HUD messages, and Lua runtime errors.
- `package_game`: Validates and packages the project into a standalone `<ProjectName>.exe` Windows distribution folder.

## Example MCP Client Config
```json
{
  "mcpServers": {
    "engivix": {
      "command": "python",
      "args": ["Tools/EngivixMCP/server.py"],
      "env": {
        "ENGIVIX_TOOL_PATH": "build/bin/Debug/EngivixProjectTool.exe"
      }
    }
  }
}
```
