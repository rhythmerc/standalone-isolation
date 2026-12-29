#!/usr/bin/env python3
"""Regenerates spirv/*.h (SPIR-V as C arrays) from the GLSL here (glslangValidator, spirv-opt). The outputs are
committed, so that builds need no shader tools."""
import pathlib, subprocess, tempfile

HERE = pathlib.Path(__file__).resolve().parent
SHADERS = [("level_vert", "level.vert", []), ("level_vert_multiview", "level.vert", ["MULTIVIEW"]),
           ("level_vert_skinned", "level.vert", ["SKINNED"]), ("level_vert_skinned_multiview", "level.vert", ["SKINNED", "MULTIVIEW"]),
           ("level_frag", "level.frag", []), ("level_frag_multiview", "level.frag", ["MULTIVIEW"]),
           ("level_frag_cutout", "level.frag", ["CUTOUT"]), ("level_frag_cutout_multiview", "level.frag", ["CUTOUT", "MULTIVIEW"]),
           ("level_frag_whole", "level.frag", ["WHOLE"]), ("level_frag_whole_multiview", "level.frag", ["WHOLE", "MULTIVIEW"]),
           ("level_frag_whole_cutout", "level.frag", ["WHOLE", "CUTOUT"]), ("level_frag_whole_cutout_multiview", "level.frag", ["WHOLE", "CUTOUT", "MULTIVIEW"]),
           ("temporal_vert", "temporal.vert", []), ("temporal_vert_multiview", "temporal.vert", ["MULTIVIEW"]), ("temporal_frag", "temporal.frag", []), ("temporal_frag_history", "temporal.frag", ["HISTORY_ALONE"]), ("temporal_upscale_frag", "temporal.frag", ["UPSCALE"]), ("temporal_frag_added", "temporal.frag", ["ADDED"]), ("temporal_upscale_frag_added", "temporal.frag", ["UPSCALE", "ADDED"]), ("temporal_upscale_frag_history", "temporal.frag", ["UPSCALE", "HISTORY_ALONE"]), ("temporal_upscale_frag_corners", "temporal.frag", ["UPSCALE", "CORNERS"]), ("temporal_upscale_frag_corners_added", "temporal.frag", ["UPSCALE", "CORNERS", "ADDED"]), ("temporal_upscale_frag_corners_history", "temporal.frag", ["UPSCALE", "CORNERS", "HISTORY_ALONE"]), ("temporal_sharpen_frag", "temporal_sharpen.frag", []), ("temporal_motion_frag", "temporal_motion.frag", []), ("contact_frag", "contact.frag", []), ("meter_frag", "meter.frag", []), ("lenses_vert", "lenses.vert", []), ("lenses_vert_multiview", "lenses.vert", ["MULTIVIEW"]), ("nothing_frag", "nothing.frag", []),
           ("particles_vert", "particles.vert", []), ("particles_vert_multiview", "particles.vert", ["MULTIVIEW"]), ("particles_vert_laid", "particles.vert", ["LAID"]), ("particles_vert_laid_multiview", "particles.vert", ["LAID", "MULTIVIEW"]), ("particles_frag_small", "particles.frag", ["SMALL"]), ("particles_vert_round", "particles.vert", ["ROUND"]), ("particles_vert_round_multiview", "particles.vert", ["ROUND", "MULTIVIEW"]), ("particles_vert_round_laid", "particles.vert", ["ROUND", "LAID"]), ("particles_vert_round_laid_multiview", "particles.vert", ["ROUND", "LAID", "MULTIVIEW"]),
           ("particles_frag_round_small", "particles.frag", ["ROUND", "SMALL"]), ("particles_frag_small_first", "particles.frag", ["SMALL", "FIRST"]), ("particles_frag_round_small_first", "particles.frag", ["ROUND", "SMALL", "FIRST"]), ("particles_frag_small_reads", "particles.frag", ["SMALL", "READS"]), ("particles_frag_round_small_reads", "particles.frag", ["ROUND", "SMALL", "READS"]), ("particles_frag_round_over", "particles.frag", ["ROUND", "OVER"]), ("particles_frag", "particles.frag", []), ("particles_frag_over", "particles.frag", ["OVER"]), ("particles_under_frag", "particles_under.frag", []), ("particles_under_frag_depth", "particles_under.frag", ["DEPTH"]), ("particles_under_frag_lay", "particles_under.frag", ["LAY"]), ("particles_under_frag_depths", "particles_under.frag", ["DEPTHS"]),
           ("visor_vert", "visor.vert", []), ("visor_vert_multiview", "visor.vert", ["MULTIVIEW"]), ("visor_frag", "visor.frag", []), ("visor_frag_over", "visor.frag", ["OVER"]),
           ("landing_vert", "landing.vert", []), ("landing_vert_multiview", "landing.vert", ["MULTIVIEW"]), ("landing_frag", "landing.frag", []), ("landing_frag_over", "landing.frag", ["OVER"]),
           ("ghost_vert", "ghost.vert", []), ("ghost_vert_multiview", "ghost.vert", ["MULTIVIEW"]), ("ghost_frag", "ghost.frag", []), ("ghost_frag_over", "ghost.frag", ["OVER"]),
           ("stash_vert", "stash.vert", []), ("stash_vert_multiview", "stash.vert", ["MULTIVIEW"]), ("stash_frag", "stash.frag", []), ("stash_frag_over", "stash.frag", ["OVER"]),
           ("label_vert", "label.vert", []), ("label_vert_multiview", "label.vert", ["MULTIVIEW"]), ("label_frag", "label.frag", []),
           ("air_vert", "air.vert", []), ("air_vert_multiview", "air.vert", ["MULTIVIEW"]), ("air_frag", "air.frag", []),
           ("planet_vert", "planet.vert", []), ("planet_vert_multiview", "planet.vert", ["MULTIVIEW"]), ("planet_frag", "planet.frag", []),
           ("fog_vert", "fog.vert", []), ("fog_vert_multiview", "fog.vert", ["MULTIVIEW"]), ("fog_frag", "fog.frag", []), ("shaft_vert", "shaft.vert", []), ("shaft_vert_multiview", "shaft.vert", ["MULTIVIEW"]), ("shaft_frag", "shaft.frag", []),
           ("movers_vert", "movers.vert", []), ("movers_vert_multiview", "movers.vert", ["MULTIVIEW"]), ("movers_vert_skinned", "movers.vert", ["SKINNED"]),
           ("movers_vert_skinned_multiview", "movers.vert", ["SKINNED", "MULTIVIEW"]), ("movers_frag", "movers.frag", []),
           ("shadow_vert", "shadow.vert", []), ("shadow_vert_skinned", "shadow.vert", ["SKINNED"]), ("shadow_frag", "shadow.frag", []), ("shadow_frag_cutout", "shadow.frag", ["CUTOUT"]),
           ("bounce_patches_comp", "bounce_patches.comp", []), ("bounce_clusters_comp", "bounce_clusters.comp", []), ("bounce_texels_comp", "bounce_texels.comp", []), ("bounce_things_comp", "bounce_things.comp", [])]

with tempfile.TemporaryDirectory() as tmp:
    for name, source, defines in SHADERS:
        raw, opt = pathlib.Path(tmp) / f"{name}.spv", pathlib.Path(tmp) / f"{name}.opt.spv"
        subprocess.run(["glslangValidator", "-V", "--quiet", "--target-env", "vulkan1.1", *[f"-D{d}" for d in defines], "-o", str(raw), str(HERE / source)], check=True)
        subprocess.run(["spirv-opt", "-O", str(raw), "-o", str(opt)], check=True)
        data = opt.read_bytes()
        rows = ",\n    ".join(", ".join(f"0x{b:02x}" for b in data[i:i + 16]) for i in range(0, len(data), 16))
        (HERE / "spirv" / f"{name}.h").write_text(
            f"// Generated by compile_shaders.py from {source} {' '.join(defines)}. Do not edit.\n#pragma once\n\n"
            f"namespace iso::shaders {{\n\nalignas(4) inline constexpr unsigned char {name}_spv[] = {{\n    {rows}}};\n\n}}\n")
        print(name, len(data), "bytes")
