---
name: engivix-blueprint-graph
description: Author and validate Content/Blueprints/*.exbp assets using Engivix's Blueprint JSON format and GraphNodeRegistry node type IDs.
---

# Engivix Blueprints (`.exbp`)

## Top-Level `.exbp` JSON Schema
Blueprints in `Content/Blueprints/<Name>.exbp` store metadata, attached visual/physics components, and the execution `Graph`:
```json
{
  "Handle": 4755786693399475550,
  "Name": "BP_MyActor",
  "blueprint_version": 2,
  "parent_path": "",
  "components": [
    {
      "id": 1001,
      "parent_id": 0,
      "type": 0,
      "name": "BodyMesh",
      "asset_path": "EngineContent/models/Cylinder.glb",
      "material_path": "EngineContent/materials/Default.exmat",
      "pos": [0.0, 0.7, 0.0],
      "rot": [0.0, 0.0, 0.0],
      "scale": [0.7, 1.1, 0.7]
    }
  ],
  "Graph": {
    "nodes": [],
    "links": []
  }
}
```
- Always use `"EngineContent/..."` or `"Content/..."` paths inside `asset_path` and `material_path` so asset stripping and `.pak` loading resolve properly.

## Core Registered Node Types (`GraphNodeRegistry`)
- **Events**: `event_begin_play`, `event_tick`, `custom_event`, `call_custom_event`, `bind_event`, `unbind_event`, `call_event_dispatcher`
- **Flow Control**: `branch`, `sequence`, `for_loop`, `for_loop_with_break`, `while_loop`, `while_loop_with_break`, `do_once`, `do_n`, `flip_flop`, `gate`, `multi_gate`, `retriggerable_delay`
- **Variables & Functions**: `get_var`, `set_var`, `get_local_var`, `set_local_var`, `function_entry`, `function_return`, `function_call`
- **Entity**: `entity_get_location`, `entity_set_location`, `entity_get_rotation`, `entity_set_rotation`, `entity_spawn`, `entity_destroy`, `entity_get_component`
- **Utilities / Debug**: `print_string`, `is_valid`, `is_valid_pure`, `select`
- **Logic & Math**: `logical_and`, `logical_or`, `logical_not`, `math_equal`, `math_not_equal`, `math_greater`, `math_less`, `math_greater_equal`, `math_less_equal`, `math_add`, `math_subtract`, `math_multiply`, `math_divide`, `math_clamp`, `math_lerp`, `make_vector`, `break_vector`, `vector_length`, `vector_distance`, `vector_normalize`, `math_dot_product`, `math_cross_product`
- **Arrays & Strings**: `array_add`, `array_remove`, `array_get`, `array_set`, `array_length`, `array_contains`, `array_clear`, `array_foreach`, `string_append`, `string_format`, `string_to_string`

## Validation
Run `EngivixProjectTool.exe validate --project <Project.exproj>` after editing any `.exbp` to verify JSON integrity, unique node/pin IDs, and asset paths.
