#!/usr/bin/env python3
"""
export_nedo_weights.py
Converts an NVIDIA NeDO (zhojyu/nedo) PyTorch checkpoint (.pt / .pth) into
Engivix's compact binary .nedo weights format for NeDOClothSolver.

Usage:
    python Tools/export_nedo_weights.py --input model.pt --output cloth.nedo
    python Tools/export_nedo_weights.py --demo --output cloth_demo.nedo
"""

import argparse
import struct
import sys


MAGIC = b"NEDO"
VERSION = 1


def write_nedo_file(output_path: str, hidden_dim: int, num_layers: int, weights: list[float]) -> None:
    header = struct.pack("<4sIIII", MAGIC, VERSION, hidden_dim, num_layers, len(weights))
    payload = struct.pack(f"<{len(weights)}f", *weights)
    with open(output_path, "wb") as f:
        f.write(header)
        f.write(payload)
    print(f"[export_nedo_weights] Wrote {output_path} ({len(weights)} floats, {len(header) + len(payload)} bytes)")


def export_from_pytorch(input_path: str, output_path: str, hidden_dim: int, num_layers: int) -> None:
    try:
        import torch
    except ImportError:
        print("Error: PyTorch is required to convert .pt/.pth checkpoints (pip install torch).", file=sys.stderr)
        sys.exit(1)

    ckpt = torch.load(input_path, map_location="cpu", weights_only=False)
    state_dict = ckpt.get("state_dict", ckpt.get("model", ckpt)) if isinstance(ckpt, dict) else ckpt

    flat_weights: list[float] = []
    for name, tensor in state_dict.items():
        if hasattr(tensor, "detach"):
            t = tensor.detach().cpu().float().contiguous().view(-1)
            flat_weights.extend(t.tolist())

    if not flat_weights:
        print(f"Error: No float tensors found in checkpoint '{input_path}'.", file=sys.stderr)
        sys.exit(1)

    write_nedo_file(output_path, hidden_dim, num_layers, flat_weights)


def main() -> None:
    parser = argparse.ArgumentParser(description="Export NVIDIA NeDO checkpoints to Engivix .nedo format.")
    parser.add_argument("--input", "-i", type=str, help="Path to PyTorch .pt/.pth checkpoint")
    parser.add_argument("--output", "-o", type=str, required=True, help="Output .nedo file path")
    parser.add_argument("--hidden-dim", type=int, default=32, help="GNN hidden dimension (default: 32)")
    parser.add_argument("--layers", type=int, default=2, help="Number of message-passing layers (default: 2)")
    parser.add_argument("--demo", action="store_true", help="Generate a valid demo .nedo file without PyTorch")
    args = parser.parse_args()

    if args.demo:
        # Identity 3x3 preconditioner + mild inertial damping residual
        demo_weights = [
            1.0, 0.0, 0.0,
            0.0, 1.0, 0.0,
            0.0, 0.0, 1.0,
            0.1, 0.1, 0.1,
        ]
        write_nedo_file(args.output, args.hidden_dim, args.layers, demo_weights)
        return

    if not args.input:
        parser.error("--input is required unless --demo is specified.")

    export_from_pytorch(args.input, args.output, args.hidden_dim, args.layers)


if __name__ == "__main__":
    main()
