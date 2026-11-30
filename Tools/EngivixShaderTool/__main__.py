#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Entry point for running EngivixShaderTool as a module:
    python -m Tools.EngivixShaderTool [args]
"""

import sys
from pathlib import Path

# Ensure package directory is on path
package_dir = Path(__file__).resolve().parent
if str(package_dir) not in sys.path:
    sys.path.insert(0, str(package_dir))

from EngivixShaderTool import main

if __name__ == "__main__":
    sys.exit(main())
