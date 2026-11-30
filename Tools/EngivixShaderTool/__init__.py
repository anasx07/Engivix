# -*- coding: utf-8 -*-
"""EngivixShaderTool Package"""

from .ShaderEmbedder import ShaderEmbedder, ShaderFileEntry
from .EngivixShaderTool import __version__, __tool_name__, main

__all__ = ["ShaderEmbedder", "ShaderFileEntry", "__version__", "__tool_name__", "main"]
