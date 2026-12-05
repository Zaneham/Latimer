#!/usr/bin/env python3
"""Stage curated kernel samples into web/dist/samples/ and emit samples.json.

Reads every curated sample from tests/kernels/, copies the raw artefact into
web/dist/samples/, and writes deterministic JSON metadata (exact byte length,
SHA-256 digest, 64-bit FNV-1a digest, guest ISA, category group, and summary)
for the zero-framework Latimer web workbench.
"""

from __future__ import annotations

import hashlib
import json
import pathlib
import shutil
import sys
from typing import TypedDict


class SampleSpec(TypedDict):
    """Static definition of a curated sample kernel."""

    file: str
    guest: str
    group: str
    binary: bool
    title: str
    description: str


class SampleEntry(SampleSpec):
    """Serialized JSON metadata entry written into samples.json."""

    id: str
    url: str
    size: int
    sha256: str
    fnv1a64: str


SAMPLES: tuple[SampleSpec, ...] = (
    {
        "file": "tri_vadd.ptx",
        "guest": "ptx",
        "group": "Cross-vendor vector add trio",
        "binary": False,
        "title": "tri_vadd.ptx (NVIDIA PTX)",
        "description": "Vector addition in published PTX text; matches .cubin and .hsaco FNV-1a digest.",
    },
    {
        "file": "tri_vadd.cubin",
        "guest": "sass",
        "group": "Cross-vendor vector add trio",
        "binary": True,
        "title": "tri_vadd.cubin (NVIDIA SASS ELF)",
        "description": "Compiled NVIDIA SASS ELF64 cubin of vector_add producing the identical digest.",
    },
    {
        "file": "tri_vadd.hsaco",
        "guest": "gcn",
        "group": "Cross-vendor vector add trio",
        "binary": True,
        "title": "tri_vadd.hsaco (AMDGCN ELF)",
        "description": "Compiled AMDGCN ELF64 code object of vector_add producing the identical digest.",
    },
    {
        "file": "tri_vadd_942.hsaco",
        "guest": "gcn",
        "group": "Cross-vendor vector add trio",
        "binary": True,
        "title": "tri_vadd_942.hsaco (CDNA3 gfx942)",
        "description": "CDNA3 gfx942 AMDGCN vector_add code object.",
    },
    {
        "file": "tri_sgemm.ptx",
        "guest": "ptx",
        "group": "Matrix & wave workloads",
        "binary": False,
        "title": "tri_sgemm.ptx (PTX SGEMM)",
        "description": "Dense single-precision matrix multiplication kernel in PTX.",
    },
    {
        "file": "tile_sgemm_942.hsaco",
        "guest": "gcn",
        "group": "Matrix & wave workloads",
        "binary": True,
        "title": "tile_sgemm_942.hsaco (LDS tiled SGEMM, gfx942)",
        "description": "Shared-memory (LDS) tiled SGEMM with work-group barriers for gfx942.",
    },
    {
        "file": "tile_sgemm_1100.hsaco",
        "guest": "gcn",
        "group": "Matrix & wave workloads",
        "binary": True,
        "title": "tile_sgemm_1100.hsaco (LDS tiled SGEMM, gfx1100)",
        "description": "RDNA3 gfx1100 wave32 LDS-tiled SGEMM kernel.",
    },
    {
        "file": "tile_sgemm_1200.hsaco",
        "guest": "gcn",
        "group": "Matrix & wave workloads",
        "binary": True,
        "title": "tile_sgemm_1200.hsaco (LDS tiled SGEMM, gfx1200)",
        "description": "RDNA4 gfx1200 LDS-tiled SGEMM kernel.",
    },
    {
        "file": "mfma_90a.hsaco",
        "guest": "gcn",
        "group": "Matrix & wave workloads",
        "binary": True,
        "title": "mfma_90a.hsaco (CDNA2 MFMA matrix core)",
        "description": "Wave-wide matrix fused multiply-add (v_mfma) workload for gfx90a.",
    },
    {
        "file": "mfma_942.hsaco",
        "guest": "gcn",
        "group": "Matrix & wave workloads",
        "binary": True,
        "title": "mfma_942.hsaco (CDNA3 MFMA matrix core)",
        "description": "Wave-wide matrix fused multiply-add workload for gfx942.",
    },
    {
        "file": "dpp_942.hsaco",
        "guest": "gcn",
        "group": "Matrix & wave workloads",
        "binary": True,
        "title": "dpp_942.hsaco (AMDGCN DPP lane permute, gfx942)",
        "description": "Data-parallel primitive (DPP) cross-lane permute kernel on gfx942.",
    },
    {
        "file": "dpp_1100.hsaco",
        "guest": "gcn",
        "group": "Matrix & wave workloads",
        "binary": True,
        "title": "dpp_1100.hsaco (AMDGCN DPP8/DPP16, gfx1100)",
        "description": "RDNA3 DPP cross-lane shuffle and row permute kernel on gfx1100.",
    },
    {
        "file": "w64_lane.hsaco",
        "guest": "gcn",
        "group": "Matrix & wave workloads",
        "binary": True,
        "title": "w64_lane.hsaco (Wave64 ballot & lane ops)",
        "description": "Wave64 ballot, lane mask, and cross-lane reduction kernel.",
    },
    {
        "file": "ggml_ct1d.ptx",
        "guest": "ptx",
        "group": "Matrix & wave workloads",
        "binary": False,
        "title": "ggml_ct1d.ptx (ggml 1D convolution transpose)",
        "description": "Real-world ggml 1D transposed convolution kernel in PTX.",
    },
    {
        "file": "cmp64.ptx",
        "guest": "ptx",
        "group": "Matrix & wave workloads",
        "binary": False,
        "title": "cmp64.ptx (64-bit predicate comparisons, PTX)",
        "description": "64-bit integer comparisons and predicated select operations in PTX.",
    },
    {
        "file": "cmp64.cubin",
        "guest": "sass",
        "group": "Matrix & wave workloads",
        "binary": True,
        "title": "cmp64.cubin (64-bit predicate comparisons, SASS)",
        "description": "Compiled SASS cubin counterpart to cmp64.ptx.",
    },
    {
        "file": "dev_two.ptx",
        "guest": "ptx",
        "group": "Matrix & wave workloads",
        "binary": False,
        "title": "dev_two.ptx (Multi-function device call, PTX)",
        "description": "PTX module exercising device helper function calls alongside an entrypoint.",
    },
    {
        "file": "dev_two.cubin",
        "guest": "sass",
        "group": "Matrix & wave workloads",
        "binary": True,
        "title": "dev_two.cubin (Multi-kernel SASS cubin)",
        "description": "SASS cubin container holding multiple symbols/entrypoints.",
    },
)


def fnv1a_64(data: bytes) -> str:
    """Compute a 16-hex-character 64-bit FNV-1a digest over raw bytes.

    Args:
        data: Input byte sequence to hash.

    Returns:
        Lowercase 16-digit hexadecimal FNV-1a digest string.
    """
    h = 0xCBF29CE484222325
    for b in data:
        h ^= b
        h = (h * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return f"{h:016x}"


def build_samples(src_dir: pathlib.Path, out_dir: pathlib.Path) -> list[SampleEntry]:
    """Copy curated kernels from src_dir to out_dir and write samples.json.

    Args:
        src_dir: Directory containing source kernel artefacts (tests/kernels).
        out_dir: Destination directory for staged samples (web/dist/samples).

    Returns:
        Ordered list of serialized sample metadata entries.
    """
    out_dir.mkdir(parents=True, exist_ok=True)
    entries: list[SampleEntry] = []
    for spec in SAMPLES:
        src = src_dir / spec["file"]
        raw = src.read_bytes()
        dst = out_dir / spec["file"]
        shutil.copyfile(src, dst)
        entry: SampleEntry = {
            "id": spec["file"],
            "file": spec["file"],
            "url": f"./samples/{spec['file']}",
            "guest": spec["guest"],
            "group": spec["group"],
            "binary": spec["binary"],
            "title": spec["title"],
            "description": spec["description"],
            "size": len(raw),
            "sha256": hashlib.sha256(raw).hexdigest(),
            "fnv1a64": fnv1a_64(raw),
        }
        entries.append(entry)

    manifest = {
        "version": 1,
        "count": len(entries),
        "samples": entries,
    }
    (out_dir / "samples.json").write_text(
        json.dumps(manifest, indent=2) + "\n", encoding="utf-8"
    )
    return entries


def main(argv: list[str]) -> int:
    """CLI entrypoint staging samples into the target output directory.

    Args:
        argv: Command-line arguments ([script, optional_out_dir]).

    Returns:
        Process exit status code (0 on success).
    """
    repo_root = pathlib.Path(__file__).resolve().parent.parent
    src_dir = repo_root / "tests" / "kernels"
    out_dir = (
        pathlib.Path(argv[1])
        if len(argv) > 1
        else repo_root / "web" / "dist" / "samples"
    )
    entries = build_samples(src_dir, out_dir)
    print(f"mksamp: staged {len(entries)} kernels in {out_dir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
