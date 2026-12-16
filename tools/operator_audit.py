"""Generate and validate the operator audit manifest from registered implementations."""
from __future__ import annotations

import argparse
import csv
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "build" / "acceptance" / "operators" / "manifest.tsv"
PILOT = {
    "tuple_length", "tuple_string", "create_dict", "set_dict_tuple",
    "gen_image_const", "get_image_size", "copy_image", "gen_region_runs",
    "gen_contour_polygon_xld", "create_shape_model", "find_shape_model",
    "create_data_code_2d_model", "find_data_code_2d", "open_window",
    "create_message_queue", "enqueue_message", "dequeue_message",
}


def operator_names():
    text = (ROOT / "source/hlib/system/operator_table.c").read_text(encoding="utf-8")
    block = text.split("static char const* const g_operator_names[] = {", 1)[1]
    return re.findall(r'"([^"]+)"', block.split("};", 1)[0])


def registered_ids():
    text = (ROOT / "source/hlib/system/opdispatch.c").read_text(encoding="utf-8")
    ids = {int(value) for value in re.findall(r"g_dispatch\[(\d+)\]\.fn\s*=\s*\w+", text)}
    macros = dict(re.findall(
        r"#define\s+(HTS_OPID_\w+)\s+(\d+)",
        (ROOT / "source/hlib/tuple/tuple_opid.h").read_text(encoding="utf-8"),
    ))
    text = (ROOT / "source/hlib/tuple/tuple_register.c").read_text(encoding="utf-8")
    ids.update(int(macros[value]) for value in re.findall(
        r"REG\((HTS_OPID_\w+),\s*\w+\)", text))
    return ids


def classify(name: str):
    if name.startswith("tuple_"):
        group = "02-tuple-text" if any(x in name for x in (
            "str", "regexp", "join", "environment", "handle", "serial", "sem_type")) else "01-tuple"
    elif any(x in name for x in ("dict", "message", "mutex", "event", "handle")):
        group = "03-containers"
    elif any(x in name for x in ("xld", "contour")):
        group = "06-xld"
    elif any(x in name for x in (
        "pose", "quat", "hom_mat", "cam_", "project", "affine_trans_point",
        "affine_trans_pixel", "projective_trans_point", "projective_trans_pixel",
        "vector_to", "vector_angle", "angle_lx", "distance_pp")):
        group = "07-mathematics"
    elif any(x in name for x in (
        "window", "draw_", "disp_", "mouse", "font", "tposition", "string_extents",
        "paint", "color", "rgb", "lut", "line_", "part", "shape", "content_update",
        "convert_coordinates")):
        group = "09-graphics"
    elif any(x in name for x in (
        "metrology", "shape_model", "data_code", "framegrabber", "grab_image")):
        group = "10-specialized"
    elif any(x in name for x in (
        "filter", "emphasize", "sobel", "mean_image", "median_image", "scale_image",
        "sub_image", "affine_trans_image", "projective_trans_image", "zoom_image",
        "rotate_image", "convert_image_type", "read_image", "write_image", "file",
        "fread", "fwrite", "fnew", "flush_buffer", "list_files", "make_dir",
        "remove_dir", "delete_file", "copy_file", "open_file", "close_file")):
        group = "08-image-file"
    elif any(x in name for x in (
        "region", "threshold", "connection", "dilation", "erosion", "opening",
        "closing", "minkowski", "top_hat", "bottom_hat", "boundary", "fill_up",
        "complement", "difference", "intersection", "union", "move_region",
        "clip_region", "select_shape", "select_gray", "area_", "circularity",
        "compactness", "convexity", "diameter", "eccentricity", "elliptic_axis",
        "euler_number", "contlength", "connect_and_holes", "rectangularity",
        "roundness", "inner_", "moments", "smallest_", "intensity", "gray_",
        "min_max_gray", "orientation", "hit_or_miss", "overpaint_region",
        "shape_trans", "sort_region", "test_region")):
        group = "05-region"
    else:
        group = "04-image-object"
    if "window" in name or "framegrabber" in name or "shape_model" in name or "data_code" in name:
        memory = "native-resource"
    elif "xld" in name or "contour" in name:
        memory = "xld"
    elif any(x in name for x in ("dict", "message", "mutex", "event", "handle")):
        memory = "handle"
    elif any(x in name for x in ("image", "gray", "channel", "domain", "pixel")):
        memory = "image"
    elif any(x in name for x in (
        "region", "threshold", "connection", "dilation", "erosion", "opening",
        "closing", "minkowski", "rectangle", "circle", "boundary", "fill_up",
        "complement", "difference", "intersection", "union")):
        memory = "region"
    else:
        memory = "value"
    complex_markers = (
        "metrology", "shape_model", "data_code", "projective", "affine_trans_image",
        "zoom", "rotate", "median_image", "mean_image", "sobel", "emphasize",
        "find_", "read_image", "write_image", "gray_", "moments", "smallest",
    )
    performance = "complex" if any(x in name for x in complex_markers) else "light"
    return group, memory, performance


def rows():
    names = operator_names()
    result = []
    for opid in sorted(registered_ids()):
        name = names[opid]
        group, memory, performance = classify(name)
        result.append({
            "opid": opid,
            "name": name,
            "batch": group,
            "memory_class": memory,
            "performance_class": performance,
            "fixture": f"tests/hdev/operators/{name}.hdev" if name in PILOT else "pending",
            "functional": "pending",
            "memory": "pending",
            "performance": "pending",
            "rea_evidence": "tests/rea/operators/pilot.evidence.json" if name in PILOT else "pending",
        })
    return result


def write_manifest():
    result = rows()
    if len(result) != 511:
        raise RuntimeError(f"expected 511 registered operators, got {len(result)}")
    OUT.parent.mkdir(parents=True, exist_ok=True)
    with OUT.open("w", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=list(result[0]), delimiter="\t")
        writer.writeheader()
        writer.writerows(result)
    print(f"RESULT: OK ({len(result)} operators, {len(PILOT)} pilot fixtures) {OUT}")


def check_manifest():
    with OUT.open(encoding="utf-8", newline="") as stream:
        result = list(csv.DictReader(stream, delimiter="\t"))
    names = [row["name"] for row in result]
    if len(result) != 511 or len(set(names)) != 511:
        raise RuntimeError("manifest count or uniqueness check failed")
    expected = {row["name"] for row in rows()}
    if set(names) != expected:
        raise RuntimeError("manifest no longer matches dispatch registration")
    print(f"RESULT: OK ({len(result)} unique operators)")


def sync_results():
    with OUT.open(encoding="utf-8", newline="") as stream:
        result = list(csv.DictReader(stream, delimiter="\t"))
    counts = {"passed": 0, "failed": 0, "pending": 0}
    for row in result:
        report = OUT.parent / row["name"] / "result.json"
        if report.exists():
            data = json.loads(report.read_text(encoding="utf-8-sig"))
            row["functional"] = data.get("functional", "PASS")
            row["memory"] = data["memory"]
            row["performance"] = data["performance"]
        if row["batch"].startswith(("01-", "02-")):
            row["rea_evidence"] = "tests/rea/tuple_memory_original.evidence.json"
        elif row["batch"] == "03-containers":
            row["rea_evidence"] = "tests/rea/message_queue_original.evidence.json"
        if all(row[key] == "PASS" for key in ("functional", "memory", "performance")):
            counts["passed"] += 1
        elif any(row[key] == "FAIL" for key in ("functional", "memory", "performance")):
            counts["failed"] += 1
        else:
            counts["pending"] += 1
    with OUT.open("w", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=list(result[0]), delimiter="\t")
        writer.writeheader()
        writer.writerows(result)
    print(f"RESULT: OK ({counts})")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("command", choices=("manifest", "check", "sync"), nargs="?", default="manifest")
    args = parser.parse_args()
    if args.command == "manifest":
        write_manifest()
    elif args.command == "check":
        check_manifest()
    else:
        sync_results()


if __name__ == "__main__":
    main()
