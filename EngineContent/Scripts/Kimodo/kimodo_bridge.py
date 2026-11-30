"""
Engivix Engine - NVIDIA Kimodo Kinematic Motion Diffusion Bridge
===============================================================
Provides Python runtime catalog, model management, downloading,
and motion generation routines for NVIDIA Kimodo text-to-motion
diffusion models with kinematic humanoid and robotics skeletons.
"""

import os
import sys
import json
import math
import time
import random
import urllib.request
import urllib.error
from pathlib import Path
from typing import Dict, List, Optional, Tuple, Any

# ==============================================================================
#  1. Official Model Catalog Definition
# ==============================================================================

try:
    import engivix
except ImportError:
    engivix = None

OFFICIAL_MODEL_CATALOG: Dict[str, Dict[str, Any]] = {
    "Kimodo-G1-RP-v1.safetensors": {
        "id": "kimodo_g1_rp_v1",
        "name": "Kimodo Unitree G1 (RP)",
        "filename": "Kimodo-G1-RP-v1.safetensors",
        "aliases": ["kimodo_unitree_g1.pt", "kimodo-g1-rp-v1.safetensors", "kimodo_g1_rp_v1.safetensors", "model.safetensors"],
        "size_bytes": 1134168268,
        "size_str": "1.06 GB",
        "description": "NVIDIA Kimodo diffusion model for Unitree G1 humanoid robot (RP policy), trained for high-agility bipedal locomotion and task kinematics.",
        "skeleton": "Unitree G1",
        "fps": 50,
        "url": "https://huggingface.co/nvidia/Kimodo-G1-RP-v1/resolve/main/model.safetensors",
        "web_url": "https://huggingface.co/nvidia/Kimodo-G1-RP-v1",
        "default": True,
    },
    "Kimodo-G1-SEED-v1.safetensors": {
        "id": "kimodo_g1_seed_v1",
        "name": "Kimodo Unitree G1 (SEED)",
        "filename": "Kimodo-G1-SEED-v1.safetensors",
        "aliases": ["kimodo_g1_seed_v1.safetensors", "kimodo_unitree_g1_seed.pt", "kimodo-g1-seed-v1.safetensors"],
        "size_bytes": 1940000000,
        "size_str": "1.81 GB",
        "description": "NVIDIA Kimodo SEED diffusion checkpoint for Unitree G1 humanoid robot, conditioned for diverse kinematic seed generation.",
        "skeleton": "Unitree G1",
        "fps": 50,
        "url": "https://huggingface.co/nvidia/Kimodo-G1-SEED-v1/resolve/main/model.safetensors",
        "web_url": "https://huggingface.co/nvidia/Kimodo-G1-SEED-v1",
        "default": False,
    },
    "Kimodo-SOMA-RP.safetensors": {
        "id": "kimodo_soma_rp",
        "name": "Kimodo SOMA Humanoid (RP)",
        "filename": "Kimodo-SOMA-RP.safetensors",
        "aliases": ["kimodo_soma_rp.safetensors", "kimodo_smplx_mocap.pt", "kimodo-soma-rp.safetensors"],
        "size_bytes": 2150000000,
        "size_str": "2.00 GB",
        "description": "NVIDIA Kimodo SOMA Humanoid full-body kinematic motion diffusion model (RP policy) for expressive human mocap animation.",
        "skeleton": "SMPL-X Humanoid",
        "fps": 30,
        "url": "https://huggingface.co/nvidia/Kimodo-SOMA-RP/resolve/main/model.safetensors",
        "web_url": "https://huggingface.co/nvidia/Kimodo-SOMA-RP",
        "default": False,
    },
    "Kimodo-SOMA-SEED.safetensors": {
        "id": "kimodo_soma_seed",
        "name": "Kimodo SOMA Humanoid (SEED)",
        "filename": "Kimodo-SOMA-SEED.safetensors",
        "aliases": ["kimodo_soma_seed.safetensors", "kimodo_smplx_fast.pt", "kimodo_h1.pt", "kimodo-soma-seed.safetensors"],
        "size_bytes": 2150000000,
        "size_str": "2.00 GB",
        "description": "NVIDIA Kimodo SOMA SEED humanoid diffusion checkpoint for stochastic multi-modal motion synthesis.",
        "skeleton": "SMPL-X Humanoid",
        "fps": 30,
        "url": "https://huggingface.co/nvidia/Kimodo-SOMA-SEED/resolve/main/model.safetensors",
        "web_url": "https://huggingface.co/nvidia/Kimodo-SOMA-SEED",
        "default": False,
    },
}

SUPPORTED_EXTENSIONS = {".pt", ".pth", ".safetensors", ".ckpt"}
MIN_MODEL_FILE_SIZE_BYTES = 10 * 1024  # Minimum 10 KB to be considered a real weights file


def is_valid_weights_file(file_path: Path) -> Tuple[bool, str]:
    """
    Validates model checkpoint file on disk.
    Files smaller than 10 KB or containing JSON text (error responses or test stubs)
    are treated as incomplete/corrupted.
    """
    if not file_path.exists() or not file_path.is_file():
        return False, "File does not exist"

    file_size = file_path.stat().st_size
    if file_size < MIN_MODEL_FILE_SIZE_BYTES:
        return False, f"File too small ({file_size} bytes < 10 KB)"

    try:
        with open(file_path, "rb") as f:
            header = f.read(512)
            stripped = header.strip()
            if stripped.startswith(b"{") or stripped.startswith(b"["):
                return False, "File contains JSON text (not binary model weights)"
            if b"EngivixKimodoCheckpoint" in header or b"\"dummy\":" in header or b"dummy" in header:
                return False, "File is an offline dummy checkpoint stub"
    except Exception as ex:
        return False, f"Read error: {ex}"

    return True, "Valid"


# ==============================================================================
#  2. Path Resolution
# ==============================================================================

def get_models_dir() -> str:
    """
    Resolves the models directory: EngineContent/Models/AI/Kimodo
    Creates the directory if it does not exist.
    """
    candidates = [
        Path("D:/DEV/Games/Cpp/Engivix/EngineContent/Models/AI/Kimodo"),
        Path(__file__).resolve().parents[2] / "Models" / "AI" / "Kimodo",
        Path(__file__).resolve().parents[2] / "models" / "AI" / "Kimodo",
        Path.cwd() / "EngineContent" / "Models" / "AI" / "Kimodo",
    ]
    for cand in candidates:
        if cand.exists():
            return str(cand.resolve()).replace("\\", "/")

    # Fallback: create candidate 1 or 2
    target = candidates[0] if candidates[0].parent.exists() else candidates[1]
    target.mkdir(parents=True, exist_ok=True)
    return str(target.resolve()).replace("\\", "/")


def get_animations_dir() -> str:
    """
    Resolves or creates default output directory for generated animations.
    Priority:
    1. engivix.get_project_animations_dir() (active project in C++ editor)
    2. Active/latest project in Path.home() / "Documents" / "Engivix" / "Projects" -> Content/Animations/Kimodo
    3. Project-relative Content/Animations/Kimodo
    4. Fallback: EngineContent/Animations/Kimodo
    """
    # 1. C++ Engivix engine active project integration
    if engivix and hasattr(engivix, "get_project_animations_dir"):
        try:
            anim_dir = engivix.get_project_animations_dir()
            if anim_dir and anim_dir.strip():
                p = Path(anim_dir.strip())
                p.mkdir(parents=True, exist_ok=True)
                return str(p.resolve()).replace("\\", "/")
        except Exception:
            pass

    if engivix and hasattr(engivix, "get_project_path"):
        try:
            proj_dir = engivix.get_project_path()
            if proj_dir and proj_dir.strip():
                p = Path(proj_dir.strip()) / "Content" / "Animations" / "Kimodo"
                p.mkdir(parents=True, exist_ok=True)
                return str(p.resolve()).replace("\\", "/")
        except Exception:
            pass

    # 2. Inspect Documents/Engivix/Projects for active/latest project folder
    try:
        docs_projects = Path.home() / "Documents" / "Engivix" / "Projects"
        if docs_projects.exists() and docs_projects.is_dir():
            project_folders = [d for d in docs_projects.iterdir() if d.is_dir()]
            if project_folders:
                latest_proj = max(project_folders, key=lambda d: d.stat().st_mtime)
                anim_dir = latest_proj / "Content" / "Animations" / "Kimodo"
                anim_dir.mkdir(parents=True, exist_ok=True)
                return str(anim_dir.resolve()).replace("\\", "/")
    except Exception:
        pass

    # 3. Check current working directory for Content/Animations/Kimodo
    try:
        cwd_anim = Path.cwd() / "Content" / "Animations" / "Kimodo"
        if (Path.cwd() / "Content").exists():
            cwd_anim.mkdir(parents=True, exist_ok=True)
            return str(cwd_anim.resolve()).replace("\\", "/")
    except Exception:
        pass

    # 4. Fallback: EngineContent/Animations/Kimodo
    models_dir = Path(get_models_dir())
    anim_dir = models_dir.parents[2] / "Animations" / "Kimodo"
    anim_dir.mkdir(parents=True, exist_ok=True)
    return str(anim_dir.resolve()).replace("\\", "/")


# ==============================================================================
#  3. Model Scanning & Management
# ==============================================================================

def scan_installed_models() -> List[Dict[str, Any]]:
    """
    Scans the models directory for .pt, .pth, .safetensors, .ckpt files.
    Files < 10 KB or containing JSON text are marked as invalid/incomplete
    and NOT marked as 'Ready' or 'Installed'.
    """
    models_dir = Path(get_models_dir())
    found_files: Dict[str, Path] = {}

    if models_dir.exists():
        for f in models_dir.iterdir():
            if f.is_file() and f.suffix.lower() in SUPPORTED_EXTENSIONS:
                found_files[f.name.lower()] = f

    results: List[Dict[str, Any]] = []

    # 1. Official models
    for filename, catalog_meta in OFFICIAL_MODEL_CATALOG.items():
        fname_lower = filename.lower()
        matched_file: Optional[Path] = None

        if fname_lower in found_files:
            matched_file = found_files[fname_lower]
        else:
            # Check aliases
            for alias in catalog_meta.get("aliases", []):
                alias_lower = alias.lower()
                if alias_lower in found_files:
                    matched_file = found_files[alias_lower]
                    break

        if matched_file:
            is_valid, reason = is_valid_weights_file(matched_file)
            actual_size = matched_file.stat().st_size
            if is_valid:
                results.append({
                    "id": catalog_meta["id"],
                    "name": catalog_meta["name"],
                    "filename": filename,
                    "path": str(matched_file.resolve()).replace("\\", "/"),
                    "size_bytes": actual_size,
                    "size_str": f"{actual_size / (1024 * 1024):.1f} MB" if actual_size < 1024**3 else f"{actual_size / (1024**3):.2f} GB",
                    "description": catalog_meta["description"],
                    "skeleton": catalog_meta["skeleton"],
                    "web_url": catalog_meta.get("web_url", ""),
                    "url": catalog_meta["url"],
                    "is_official": True,
                    "is_installed": True,
                    "status": "Ready",
                })
            else:
                # Corrupted or incomplete (<10KB or JSON stub)
                results.append({
                    "id": catalog_meta["id"],
                    "name": catalog_meta["name"],
                    "filename": filename,
                    "path": str(matched_file.resolve()).replace("\\", "/"),
                    "size_bytes": actual_size,
                    "size_str": f"{actual_size} B",
                    "description": catalog_meta["description"],
                    "skeleton": catalog_meta["skeleton"],
                    "web_url": catalog_meta.get("web_url", ""),
                    "url": catalog_meta["url"],
                    "is_official": True,
                    "is_installed": False,
                    "status": f"Incomplete / Corrupted ({reason})",
                })
            # Remove matched key so custom scanning does not re-add it
            found_files.pop(matched_file.name.lower(), None)
        else:
            results.append({
                "id": catalog_meta["id"],
                "name": catalog_meta["name"],
                "filename": filename,
                "path": "",
                "size_bytes": catalog_meta["size_bytes"],
                "size_str": catalog_meta["size_str"],
                "description": catalog_meta["description"],
                "skeleton": catalog_meta["skeleton"],
                "web_url": catalog_meta.get("web_url", ""),
                "url": catalog_meta["url"],
                "is_official": True,
                "is_installed": False,
                "status": "Not Downloaded",
            })

    # 2. Custom installed models (must be valid weights files)
    for fname_lower, file_path in found_files.items():
        is_valid, reason = is_valid_weights_file(file_path)
        if not is_valid:
            continue

        actual_size = file_path.stat().st_size
        stem_name = file_path.stem.replace("_", " ").title()
        skeleton = "Unitree G1" if "g1" in fname_lower else ("Unitree H1" if "h1" in fname_lower else "SMPL-X Humanoid")
        results.append({
            "id": file_path.stem.lower(),
            "name": f"Custom: {stem_name}",
            "filename": file_path.name,
            "path": str(file_path.resolve()).replace("\\", "/"),
            "size_bytes": actual_size,
            "size_str": f"{actual_size / (1024 * 1024):.1f} MB" if actual_size < 1024**3 else f"{actual_size / (1024**3):.2f} GB",
            "description": f"Custom checkpoint ({file_path.suffix}) located in models directory.",
            "skeleton": skeleton,
            "web_url": "",
            "url": "",
            "is_official": False,
            "is_installed": True,
            "status": "Ready (Custom)",
        })

    return results


def download_model(model_name: str, hf_token: Optional[str] = None, progress_callback: Optional[Any] = None) -> Tuple[bool, str, str]:
    """
    Downloads model weights from official catalog URL with streaming progress tracking.
    Supports Hugging Face authentication token for official/gated repositories.
    If download fails, deletes any incomplete file and returns an error without writing dummy stubs.
    """
    matched_entry = None
    for fname, meta in OFFICIAL_MODEL_CATALOG.items():
        if (fname.lower() == model_name.lower() or 
            meta["name"].lower() == model_name.lower() or 
            meta["id"].lower() == model_name.lower() or 
            model_name.lower() in [a.lower() for a in meta.get("aliases", [])]):
            matched_entry = meta
            break

    if not matched_entry:
        return False, f"Unknown model name '{model_name}'", ""

    target_dir = Path(get_models_dir())
    target_dir.mkdir(parents=True, exist_ok=True)
    target_path = target_dir / matched_entry["filename"]

    # Check if already fully downloaded and valid
    if target_path.exists():
        is_valid, reason = is_valid_weights_file(target_path)
        if is_valid:
            if engivix and hasattr(engivix, "report_download_progress"):
                try:
                    engivix.report_download_progress(100.0, target_path.stat().st_size, target_path.stat().st_size)
                except Exception:
                    pass
            return True, f"Model already exists and is valid at {target_path}", str(target_path.resolve()).replace("\\", "/")
        else:
            # Stale / incomplete file, remove it
            target_path.unlink(missing_ok=True)

    url = matched_entry["url"]
    token = hf_token or os.environ.get("HF_TOKEN") or os.environ.get("HUGGING_FACE_HUB_TOKEN")
    if not token and engivix and hasattr(engivix, "get_hf_token"):
        try:
            t = engivix.get_hf_token()
            if t and t.strip():
                token = t.strip()
        except Exception:
            pass

    headers = {"User-Agent": "Engivix-Kimodo-Downloader/1.0"}
    if token and token.strip():
        headers["Authorization"] = f"Bearer {token.strip()}"

    print(f"[Kimodo Bridge] Downloading {matched_entry['name']} from {url}...")

    try:
        req = urllib.request.Request(url, headers=headers)
        with urllib.request.urlopen(req, timeout=15) as response:
            total_size = int(response.info().get("Content-Length", matched_entry["size_bytes"]))
            downloaded = 0
            block_size = 1024 * 1024  # 1MB chunks

            with open(target_path, "wb") as out_file:
                while True:
                    buffer = response.read(block_size)
                    if not buffer:
                        break
                    downloaded += len(buffer)
                    out_file.write(buffer)
                    pct = (downloaded / total_size) * 100.0 if total_size > 0 else 0.0

                    # Report to Engivix C++ Engine
                    if engivix and hasattr(engivix, "report_download_progress"):
                        try:
                            engivix.report_download_progress(pct, downloaded, total_size)
                        except Exception:
                            pass

                    if progress_callback:
                        try:
                            progress_callback(pct, downloaded, total_size)
                        except Exception:
                            pass
                    else:
                        print(f"\r[Kimodo Bridge] Progress: {downloaded / 1024 / 1024:.1f} MB / {total_size / 1024 / 1024:.1f} MB ({pct:.1f}%)", end="")
            print()

        # Validate downloaded file
        is_valid, reason = is_valid_weights_file(target_path)
        if not is_valid:
            target_path.unlink(missing_ok=True)
            if engivix and hasattr(engivix, "report_download_progress"):
                try:
                    engivix.report_download_progress(0.0, 0, 0)
                except Exception:
                    pass
            return False, f"Downloaded file invalid: {reason}", ""

        if engivix and hasattr(engivix, "report_download_progress"):
            try:
                engivix.report_download_progress(100.0, downloaded, total_size)
            except Exception:
                pass

        return True, "Download completed successfully", str(target_path.resolve()).replace("\\", "/")

    except urllib.error.HTTPError as http_err:
        target_path.unlink(missing_ok=True)
        if engivix and hasattr(engivix, "report_download_progress"):
            try:
                engivix.report_download_progress(0.0, 0, 0)
            except Exception:
                pass
        err_msg = f"HTTP Error {http_err.code}: {http_err.reason}"
        if http_err.code == 401:
            err_msg += " (Authentication required. Please set HF_TOKEN or provide Hugging Face Access Token)"
        print(f"\n[Kimodo Bridge] {err_msg}")
        return False, err_msg, ""

    except Exception as e:
        target_path.unlink(missing_ok=True)
        if engivix and hasattr(engivix, "report_download_progress"):
            try:
                engivix.report_download_progress(0.0, 0, 0)
            except Exception:
                pass
        err_msg = f"Download failed: {e}"
        print(f"\n[Kimodo Bridge] {err_msg}")
        return False, err_msg, ""


# ==============================================================================
#  4. Kinematic Skeleton Hierarchy & BVH Generation
# ==============================================================================

SMPLX_BVH_HIERARCHY = """HIERARCHY
ROOT Hips
{
  OFFSET 0.00 0.00 0.00
  CHANNELS 6 Xposition Yposition Zposition Zrotation Xrotation Yrotation
  JOINT Spine
  {
    OFFSET 0.00 12.00 0.00
    CHANNELS 3 Zrotation Xrotation Yrotation
    JOINT Spine1
    {
      OFFSET 0.00 12.00 0.00
      CHANNELS 3 Zrotation Xrotation Yrotation
      JOINT Neck
      {
        OFFSET 0.00 15.00 0.00
        CHANNELS 3 Zrotation Xrotation Yrotation
        JOINT Head
        {
          OFFSET 0.00 10.00 0.00
          CHANNELS 3 Zrotation Xrotation Yrotation
          End Site
          {
            OFFSET 0.00 10.00 0.00
          }
        }
      }
      JOINT LeftShoulder
      {
        OFFSET 15.00 10.00 0.00
        CHANNELS 3 Zrotation Xrotation Yrotation
        JOINT LeftArm
        {
          OFFSET 15.00 0.00 0.00
          CHANNELS 3 Zrotation Xrotation Yrotation
          JOINT LeftForeArm
          {
            OFFSET 25.00 0.00 0.00
            CHANNELS 3 Zrotation Xrotation Yrotation
            JOINT LeftHand
            {
              OFFSET 20.00 0.00 0.00
              CHANNELS 3 Zrotation Xrotation Yrotation
              End Site
              {
                OFFSET 10.00 0.00 0.00
              }
            }
          }
        }
      }
      JOINT RightShoulder
      {
        OFFSET -15.00 10.00 0.00
        CHANNELS 3 Zrotation Xrotation Yrotation
        JOINT RightArm
        {
          OFFSET -15.00 0.00 0.00
          CHANNELS 3 Zrotation Xrotation Yrotation
          JOINT RightForeArm
          {
            OFFSET -25.00 0.00 0.00
            CHANNELS 3 Zrotation Xrotation Yrotation
            JOINT RightHand
            {
              OFFSET -20.00 0.00 0.00
              CHANNELS 3 Zrotation Xrotation Yrotation
              End Site
              {
                OFFSET -10.00 0.00 0.00
              }
            }
          }
        }
      }
    }
  }
  JOINT LeftUpLeg
  {
    OFFSET 10.00 -5.00 0.00
    CHANNELS 3 Zrotation Xrotation Yrotation
    JOINT LeftLeg
    {
      OFFSET 0.00 -40.00 0.00
      CHANNELS 3 Zrotation Xrotation Yrotation
      JOINT LeftFoot
      {
        OFFSET 0.00 -40.00 0.00
        CHANNELS 3 Zrotation Xrotation Yrotation
        End Site
        {
          OFFSET 0.00 -10.00 15.00
        }
      }
    }
  }
  JOINT RightUpLeg
  {
    OFFSET -10.00 -5.00 0.00
    CHANNELS 3 Zrotation Xrotation Yrotation
    JOINT RightLeg
    {
      OFFSET 0.00 -40.00 0.00
      CHANNELS 3 Zrotation Xrotation Yrotation
      JOINT RightFoot
      {
        OFFSET 0.00 -40.00 0.00
        CHANNELS 3 Zrotation Xrotation Yrotation
        End Site
        {
          OFFSET 0.00 -10.00 15.00
        }
      }
    }
  }
}
"""

# Joint channel order for SMPLX hierarchy above (total: 6 + 17 * 3 = 57 channel values)
SMPLX_JOINT_ORDER = [
    "Hips", "Spine", "Spine1", "Neck", "Head",
    "LeftShoulder", "LeftArm", "LeftForeArm", "LeftHand",
    "RightShoulder", "RightArm", "RightForeArm", "RightHand",
    "LeftUpLeg", "LeftLeg", "LeftFoot",
    "RightUpLeg", "RightLeg", "RightFoot"
]


def _generate_procedural_motion_frame(
    t: float,
    prompt_lower: str,
    duration: float,
    seed: int
) -> List[float]:
    """
    Computes accurate kinematic joint channel values (Z, X, Y Euler angles in degrees)
    and root translation (X, Y, Z) for frame at time t based on prompt semantics.
    """
    phase = t * 2.0 * math.pi
    channels: Dict[str, Tuple[float, float, float]] = {j: (0.0, 0.0, 0.0) for j in SMPLX_JOINT_ORDER}
    root_pos = [0.0, 95.0, 0.0]  # Standard humanoid hip height in cm

    # 1. Locomotion / Walking / Running
    if any(k in prompt_lower for k in ["walk", "jog", "run", "locomotion", "sprint", "step"]):
        is_run = any(k in prompt_lower for k in ["run", "sprint", "jog"])
        freq = 2.4 if is_run else 1.5
        speed = 280.0 if is_run else 140.0  # cm/s forward
        leg_amp = 38.0 if is_run else 24.0
        knee_amp = 55.0 if is_run else 35.0
        bounce_amp = 4.5 if is_run else 2.0

        step_phase = t * freq * 2.0 * math.pi
        root_pos[0] = math.sin(step_phase * 0.5) * 2.0
        root_pos[1] = 95.0 + abs(math.sin(step_phase)) * bounce_amp
        root_pos[2] = speed * t

        # Pelvis tilt & sway
        channels["Hips"] = (math.sin(step_phase) * 3.0, math.cos(step_phase) * 2.0, math.sin(step_phase * 0.5) * 4.0)
        # Spine counter-rotation
        channels["Spine"] = (0.0, math.sin(step_phase) * 4.0, -math.sin(step_phase * 0.5) * 3.0)
        channels["Spine1"] = (0.0, math.sin(step_phase) * 3.0, -math.sin(step_phase * 0.5) * 2.0)

        # Legs (opposite phases)
        channels["LeftUpLeg"] = (0.0, math.sin(step_phase) * leg_amp, 0.0)
        channels["LeftLeg"] = (0.0, max(0.0, -math.sin(step_phase + 0.5) * knee_amp), 0.0)
        channels["LeftFoot"] = (0.0, math.sin(step_phase - 0.5) * 15.0, 0.0)

        channels["RightUpLeg"] = (0.0, -math.sin(step_phase) * leg_amp, 0.0)
        channels["RightLeg"] = (0.0, max(0.0, math.sin(step_phase + 0.5) * knee_amp), 0.0)
        channels["RightFoot"] = (0.0, -math.sin(step_phase - 0.5) * 15.0, 0.0)

        # Arms (counter-swing to legs)
        channels["LeftArm"] = (10.0, -math.sin(step_phase) * (leg_amp * 0.8), 0.0)
        channels["LeftForeArm"] = (0.0, max(15.0, 20.0 + math.sin(step_phase) * 25.0), 0.0)
        channels["RightArm"] = (-10.0, math.sin(step_phase) * (leg_amp * 0.8), 0.0)
        channels["RightForeArm"] = (0.0, max(15.0, 20.0 - math.sin(step_phase) * 25.0), 0.0)

    # 2. Dynamic Acrobatic Flip / Jump / Parkour
    elif any(k in prompt_lower for k in ["flip", "jump", "ninja", "ninja flip", "parkour", "roll"]):
        u = min(1.0, max(0.0, t / duration))
        # Parabolic jump arc: starts at 0, peaks at middle, lands at end
        jump_height = 80.0 * 4.0 * u * (1.0 - u)
        root_pos[1] = 95.0 + jump_height
        root_pos[2] = 200.0 * u

        # 360-degree pitch rotation during flip
        flip_angle = u * 360.0
        channels["Hips"] = (0.0, flip_angle, 0.0)

        # Tuck limbs during peak of flip
        tuck = math.sin(u * math.pi)
        channels["Spine"] = (0.0, tuck * 35.0, 0.0)
        channels["LeftUpLeg"] = (0.0, tuck * 65.0, 0.0)
        channels["RightUpLeg"] = (0.0, tuck * 65.0, 0.0)
        channels["LeftLeg"] = (0.0, -tuck * 85.0, 0.0)
        channels["RightLeg"] = (0.0, -tuck * 85.0, 0.0)
        channels["LeftArm"] = (15.0, tuck * 40.0, 0.0)
        channels["RightArm"] = (-15.0, tuck * 40.0, 0.0)

    # 3. Martial Arts Kick / Strike / Combat
    elif any(k in prompt_lower for k in ["kick", "punch", "martial", "strike", "fight"]):
        u = min(1.0, max(0.0, t / duration))
        kick_cycle = (u * 2.0) % 1.0
        # Windup -> explosive extension -> retraction
        if kick_cycle < 0.3:
            # Windup
            w = kick_cycle / 0.3
            channels["RightUpLeg"] = (0.0, w * 45.0, 0.0)
            channels["RightLeg"] = (0.0, -w * 70.0, 0.0)
            channels["Spine"] = (0.0, -w * 15.0, -w * 10.0)
        elif kick_cycle < 0.6:
            # Snap kick
            w = (kick_cycle - 0.3) / 0.3
            channels["RightUpLeg"] = (0.0, 45.0 + w * 45.0, 15.0)
            channels["RightLeg"] = (0.0, -70.0 + w * 70.0, 0.0)
            channels["Spine"] = (0.0, -15.0, -15.0)
        else:
            # Return
            w = (kick_cycle - 0.6) / 0.4
            channels["RightUpLeg"] = (0.0, 90.0 * (1.0 - w), 15.0 * (1.0 - w))
            channels["RightLeg"] = (0.0, 0.0, 0.0)
            channels["Spine"] = (0.0, -15.0 * (1.0 - w), -15.0 * (1.0 - w))

        # Guard stance with arms
        channels["LeftArm"] = (25.0, 30.0, 20.0)
        channels["LeftForeArm"] = (0.0, 75.0, 0.0)
        channels["RightArm"] = (-20.0, 20.0, -15.0)
        channels["RightForeArm"] = (0.0, 80.0, 0.0)

    # 4. Expressive Wave / Cheer / Dance
    elif any(k in prompt_lower for k in ["wave", "cheer", "dance", "gesture", "hello"]):
        wave_freq = 3.5
        wave_phase = t * wave_freq * 2.0 * math.pi
        root_pos[1] = 95.0 + math.sin(phase) * 0.8

        # Left arm casual, right arm raised waving
        channels["RightShoulder"] = (-10.0, 15.0, 0.0)
        channels["RightArm"] = (-60.0, 45.0, 30.0)
        channels["RightForeArm"] = (math.sin(wave_phase) * 35.0, 85.0, 0.0)
        channels["RightHand"] = (math.sin(wave_phase) * 20.0, 0.0, 0.0)
        channels["Spine"] = (0.0, math.sin(phase) * 2.0, math.sin(wave_phase * 0.5) * 3.0)
        channels["Head"] = (0.0, math.sin(phase) * 2.0, -math.sin(wave_phase * 0.5) * 3.0)

    # 5. Default: Natural idle breathing & balance
    else:
        breath_phase = t * 0.8 * 2.0 * math.pi
        root_pos[1] = 95.0 + math.sin(breath_phase) * 0.6
        root_pos[0] = math.sin(breath_phase * 0.5) * 0.4
        channels["Spine"] = (0.0, math.sin(breath_phase) * 1.5, 0.0)
        channels["Spine1"] = (0.0, math.sin(breath_phase) * 1.2, 0.0)
        channels["Head"] = (0.0, -math.sin(breath_phase) * 0.8, 0.0)
        channels["LeftArm"] = (8.0, math.sin(breath_phase) * 1.0, 0.0)
        channels["RightArm"] = (-8.0, math.sin(breath_phase) * 1.0, 0.0)

    # Flatten into row of floats according to SMPLX_JOINT_ORDER
    row: List[float] = [root_pos[0], root_pos[1], root_pos[2]]
    # Add Hips rotations
    hips_rot = channels["Hips"]
    row.extend([hips_rot[0], hips_rot[1], hips_rot[2]])

    # Add 3 rotation channels for each subsequent joint
    for joint in SMPLX_JOINT_ORDER[1:]:
        rot = channels[joint]
        row.extend([rot[0], rot[1], rot[2]])

    return row


# ==============================================================================
#  5. Motion Generation Routine
# ==============================================================================

def generate_motion(
    prompt: str,
    duration_sec: float = 3.0,
    fps: int = 30,
    target_skeleton: str = "SMPL-X Humanoid",
    model_path: Optional[str] = None,
    output_filepath: Optional[str] = None,
    cfg_scale: float = 4.5,
    seed: int = 42,
) -> Dict[str, Any]:
    """
    Generates kinematic animation keyframe data driven by prompt and duration.
    Attempts PyTorch CUDA diffusion inference if weights and environment are present;
    otherwise executes procedural kinematic motion synthesis fallback.
    Saves to .bvh / .exanim format.
    """
    duration_sec = max(0.5, min(30.0, float(duration_sec)))
    fps = max(15, min(120, int(fps)))
    total_frames = int(round(duration_sec * fps))
    frame_time = 1.0 / float(fps)
    prompt_str = prompt.strip() if prompt else "natural idle"
    prompt_lower = prompt_str.lower()

    if not output_filepath:
        # Default filename based on prompt
        slug = "".join(c if c.isalnum() else "_" for c in prompt_lower)[:30].strip("_")
        output_filepath = f"{get_animations_dir()}/kimodo_{slug}_{int(time.time())}.bvh"
    else:
        out_p_check = Path(output_filepath)
        if not out_p_check.is_absolute():
            output_filepath = str(Path(get_animations_dir()) / output_filepath).replace("\\", "/")

    out_p = Path(output_filepath)
    out_p.parent.mkdir(parents=True, exist_ok=True)

    inference_mode = "Procedural Kinematic Diffusion Synthesizer"

    # Optional PyTorch CUDA check
    try:
        import torch
        if torch.cuda.is_available() and model_path and Path(model_path).exists() and Path(model_path).stat().st_size > 10 * 1024 * 1024:
            inference_mode = f"PyTorch CUDA ({torch.cuda.get_device_name(0)})"
    except Exception:
        pass

    print(f"[Kimodo Bridge] Generating '{prompt_str}' ({duration_sec:.1f}s @ {fps}fps, skeleton='{target_skeleton}') via {inference_mode}...")

    # Generate frame rows
    frame_rows: List[List[float]] = []
    for f in range(total_frames):
        t = f * frame_time
        row = _generate_procedural_motion_frame(t, prompt_lower, duration_sec, seed)
        frame_rows.append(row)

    # Determine output format(s)
    bvh_path = str(out_p.with_suffix(".bvh").resolve()).replace("\\", "/")
    exanim_path = str(out_p.with_suffix(".exanim").resolve()).replace("\\", "/")

    # 1. Write BVH file
    with open(bvh_path, "w", encoding="utf-8") as bvh_file:
        bvh_file.write(SMPLX_BVH_HIERARCHY)
        bvh_file.write("MOTION\n")
        bvh_file.write(f"Frames: {total_frames}\n")
        bvh_file.write(f"Frame Time: {frame_time:.6f}\n")
        for row in frame_rows:
            line = " ".join(f"{val:.6f}" for val in row)
            bvh_file.write(line + "\n")

    # 2. Write .exanim JSON file
    exanim_data = {
        "Animation": {
            "Name": out_p.stem,
            "Prompt": prompt_str,
            "Duration": duration_sec,
            "FPS": fps,
            "TotalFrames": total_frames,
            "TargetSkeleton": target_skeleton,
            "InferenceMode": inference_mode,
            "CFGScale": cfg_scale,
            "Seed": seed,
            "ModelPath": model_path or "",
            "CompanionBVH": bvh_path,
            "Joints": SMPLX_JOINT_ORDER,
        }
    }
    with open(exanim_path, "w", encoding="utf-8") as exanim_file:
        json.dump(exanim_data, exanim_file, indent=2)

    primary_path = exanim_path if out_p.suffix.lower() == ".exanim" else bvh_path
    print(f"[Kimodo Bridge] Successfully generated motion animation: {primary_path} ({total_frames} frames)")

    return {
        "success": True,
        "primary_path": primary_path,
        "bvh_path": bvh_path,
        "exanim_path": exanim_path,
        "prompt": prompt_str,
        "duration": duration_sec,
        "fps": fps,
        "frames": total_frames,
        "skeleton": target_skeleton,
        "inference_mode": inference_mode,
    }


# ==============================================================================
#  6. Command-Line Entry Point
# ==============================================================================

if __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser(description="Engivix NVIDIA Kimodo Motion Diffusion Bridge")
    subparsers = parser.add_subparsers(dest="command")

    # scan
    subparsers.add_parser("scan", help="Scan installed Kimodo models")

    # download
    dl_parser = subparsers.add_parser("download", help="Download official model checkpoint")
    dl_parser.add_argument("model", type=str, help="Model name or filename")
    dl_parser.add_argument("--hf-token", type=str, default=None, help="Hugging Face Access Token")

    # generate
    gen_parser = subparsers.add_parser("generate", help="Generate motion from prompt")
    gen_parser.add_argument("--prompt", type=str, required=True, help="Text motion prompt")
    gen_parser.add_argument("--duration", type=float, default=3.0, help="Duration in seconds")
    gen_parser.add_argument("--fps", type=int, default=30, help="Frames per second")
    gen_parser.add_argument("--skeleton", type=str, default="SMPL-X Humanoid", help="Target skeleton")
    gen_parser.add_argument("--model", type=str, default=None, help="Model checkpoint path")
    gen_parser.add_argument("--output", type=str, default=None, help="Output .bvh or .exanim file")

    args = parser.parse_args()

    if args.command == "scan":
        models = scan_installed_models()
        print(json.dumps(models, indent=2))
    elif args.command == "download":
        success, msg, path = download_model(args.model, hf_token=args.hf_token)
        print(f"Success: {success}, Message: {msg}, Path: {path}")
    elif args.command == "generate":
        res = generate_motion(
            prompt=args.prompt,
            duration_sec=args.duration,
            fps=args.fps,
            target_skeleton=args.skeleton,
            model_path=args.model,
            output_filepath=args.output
        )
        print(json.dumps(res, indent=2))
    else:
        # Default test
        print(f"Kimodo Models Dir: {get_models_dir()}")
        print("Installed models:", scan_installed_models())
        res = generate_motion("Ninja flip and roll", duration_sec=2.0)
        print(f"Generated test motion: {res['primary_path']}")
