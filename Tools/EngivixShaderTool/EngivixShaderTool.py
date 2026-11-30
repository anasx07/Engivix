#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
=============================================================================
Engivix Game Engine - Shader Header Generator & Embedder Tool
=============================================================================
File: EngivixShaderTool.py
Description:
    Command-line interface (CLI) for the Engivix build-time shader processing
    pipeline. Scans engine HLSL/HLSLI shaders and outputs C++ embeddable
    headers for NVRHI graphics pipelines.
=============================================================================
"""

from __future__ import annotations

import sys
import argparse
from pathlib import Path

# Add current directory to path for relative imports when executed directly
tool_dir = Path(__file__).resolve().parent
if str(tool_dir) not in sys.path:
    sys.path.insert(0, str(tool_dir))

from ShaderEmbedder import ShaderEmbedder

__version__ = "1.1.0"
__tool_name__ = "EngivixShaderTool"


def parse_arguments(argv=None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        prog=__tool_name__,
        description="Engivix Build-Time HLSL Shader Header Generator & Embedder",
        formatter_class=argparse.ArgumentDefaultsHelpFormatter,
    )
    parser.add_argument(
        "--input-dir", "-i",
        type=str,
        default="EngineContent/Shaders/NVRHI",
        help="Root directory containing source .hlsl and .hlsli shader files",
    )
    parser.add_argument(
        "--output-dir", "-o",
        type=str,
        default="build/generated/shaders",
        help="Destination directory where .inc files and EmbeddedShaders.h will be written",
    )
    parser.add_argument(
        "--namespace", "-n",
        type=str,
        default="Engivix::EmbeddedShaders",
        help="Target C++ namespace enclosing the constexpr shader arrays",
    )
    parser.add_argument(
        "--force", "-f",
        action="store_true",
        help="Force regeneration and overwrite of all generated files regardless of dirty state",
    )
    parser.add_argument(
        "--verbose", "-v",
        action="store_true",
        help="Enable detailed diagnostic output during processing",
    )
    parser.add_argument(
        "--version",
        action="version",
        version=f"{__tool_name__} v{__version__}",
    )
    return parser.parse_args(argv)


def main(argv=None) -> int:
    args = parse_arguments(argv)

    input_path = Path(args.input_dir).resolve()
    output_path = Path(args.output_dir).resolve()

    if not input_path.exists():
        print(f"[{__tool_name__}] [ERROR] Input directory not found: '{input_path}'", file=sys.stderr)
        return 1

    embedder = ShaderEmbedder(
        input_dir=input_path,
        output_dir=output_path,
        namespace=args.namespace,
        verbose=args.verbose,
        force=args.force,
    )

    total, written, errors = embedder.execute()

    if errors > 0:
        print(f"[{__tool_name__}] [ERROR] Completed with {errors} error(s).", file=sys.stderr)
        return 1

    print(f"[{__tool_name__}] Processed {total} shaders. {written} file(s) generated/updated in '{output_path}'.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
