"""Generate region operator hrun A/B audit programs."""
import csv
from pathlib import Path
from gen_operator_pilot import document, IMAGE

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "hdev" / "operators"

FEATURE_OUTPUTS = {
    "area_center": 3, "area_holes": 1, "circularity": 1, "compactness": 1,
    "connect_and_holes": 2, "contlength": 1, "convexity": 1,
    "diameter_region": 5, "eccentricity": 3, "elliptic_axis": 3,
    "euler_number": 1, "inner_circle": 3, "inner_rectangle1": 4,
    "moments_region_2nd": 5, "moments_region_2nd_invar": 3,
    "moments_region_2nd_rel_invar": 2, "moments_region_3rd": 4,
    "moments_region_3rd_invar": 4, "moments_region_central": 4,
    "moments_region_central_invar": 4, "orientation_region": 1,
    "rectangularity": 1, "roundness": 4, "smallest_circle": 3,
    "smallest_rectangle1": 4, "smallest_rectangle2": 5,
    "get_region_points": 2, "get_region_runs": 3,
}


def outputs(count):
    return ", ".join(f"Value{i}" for i in range(count))


def main():
    with (ROOT / "build/acceptance/operators/manifest.tsv").open(encoding="utf-8", newline="") as stream:
        rows = list(csv.DictReader(stream, delimiter="\t"))
    generated = 0
    pending = []
    for row in rows:
        if row["batch"] != "05-region":
            continue
        name = row["name"]
        setup = ["gen_rectangle1 (Region, 0, 0, 9, 19)",
                 "gen_rectangle1 (Other, 2, 2, 3, 3)",
                 "gen_rectangle1 (Struct, 0, 0, 1, 1)",
                 "gen_empty_region (EmptyRegion)"]
        call = None
        if name in {"union2", "intersection", "difference", "closing", "opening",
                    "top_hat", "bottom_hat"}:
            call = f"{name} (Region, Struct, Result)"
        elif name in {"union1", "complement", "fill_up", "connection"}:
            input_name = "Region"
            if name in {"union1", "connection"}:
                setup += ["gen_rectangle1 (Disconnected, 12, 12, 13, 13)",
                          "concat_obj (Region, Disconnected, Components)"]
                input_name = "Components"
            call = f"{name} ({input_name}, Result)"
            if name == "complement":
                call += "\n    area_center (Result, Value0, Value1, Value2)"
        elif name == "move_region":
            call = "move_region (Region, Result, 1, 2)"
        elif name == "clip_region":
            call = "clip_region (Region, Result, 0, 0, 5, 5)"
        elif name == "sort_region":
            setup += ["gen_rectangle1 (Disconnected, 12, 12, 13, 13)",
                      "concat_obj (Region, Disconnected, Components)"]
            call = "sort_region (Components, Result, 'character', 'true', 'row')"
        elif name == "boundary":
            call = "boundary (Region, Result, 'inner')"
        elif name in {"dilation_circle", "erosion_circle", "opening_circle", "closing_circle"}:
            call = f"{name} (Region, Result, 1.5)"
        elif name in {"dilation_rectangle1", "erosion_rectangle1", "opening_rectangle1", "closing_rectangle1"}:
            call = f"{name} (Region, Result, 3, 3)"
        elif name in {"dilation1", "erosion1", "minkowski_add1", "minkowski_sub1"}:
            call = f"{name} (Region, Struct, Result, 1)"
        elif name in {"dilation2", "erosion2", "minkowski_add2", "minkowski_sub2"}:
            call = f"{name} (Region, Struct, Result, 0, 0, 1)"
        elif name == "hit_or_miss":
            call = "hit_or_miss (Region, Struct, Other, Result, 0, 0)"
        elif name == "gen_empty_region":
            call = "gen_empty_region (Result)"
        elif name == "gen_region_points":
            call = "gen_region_points (Result, [0,1,2], [3,4,5])"
        elif name == "gen_region_runs":
            call = "gen_region_runs (Result, [0,1], [0,2], [1,3])"
        elif name == "gen_region_line":
            call = "gen_region_line (Result, 0, 0, 5, 5)"
        elif name == "gen_region_polygon_filled":
            call = "gen_region_polygon_filled (Result, [0,0,5,5], [0,5,5,0])"
        elif name == "test_region_point":
            call = "test_region_point (Region, 1, 1, Value0)"
        elif name in FEATURE_OUTPUTS:
            call = f"{name} (Region, {outputs(FEATURE_OUTPUTS[name])})"
        elif name in {"threshold", "binary_threshold", "dyn_threshold", "gray_features",
                      "select_gray", "min_max_gray", "intensity", "gray_histo_range",
                      "gray_histo", "moments_gray_plane", "elliptic_axis_gray",
                      "area_center_gray"}:
            setup = [f"read_image (FullImage, '{IMAGE}')",
                     "crop_rectangle1 (FullImage, ColorImage, 0, 0, 15, 15)",
                     "access_channel (ColorImage, Image, 1)",
                     "gen_rectangle1 (Region, 0, 0, 7, 7)",
                     "gen_rectangle1 (Struct, 0, 0, 1, 1)"]
            if name == "threshold":
                call = "threshold (Image, Result, 0, 255)"
            elif name == "binary_threshold":
                call = "binary_threshold (Image, Result, 'max_separability', 'light', Value0)"
            elif name == "dyn_threshold":
                call = "dyn_threshold (Image, Image, Result, 5, 'light')"
            elif name == "gray_features":
                call = "gray_features (Region, Image, 'area', Value0)"
            elif name == "select_gray":
                call = "select_gray (Region, Image, Result, 'area', 'and', 1, 10000)"
            elif name == "min_max_gray":
                call = "min_max_gray (Region, Image, 0, Value0, Value1, Value2)"
            elif name == "intensity":
                call = "intensity (Region, Image, Value0, Value1)"
            elif name == "gray_histo_range":
                call = "gray_histo_range (Region, Image, 0, 255, 1, Value0, Value1)"
            elif name == "gray_histo":
                call = "gray_histo (Region, Image, Value0, Value1)"
            elif name == "moments_gray_plane":
                call = "moments_gray_plane (Region, Image, Value0, Value1, Value2, Value3, Value4)"
            elif name == "elliptic_axis_gray":
                call = "elliptic_axis_gray (Region, Image, Value0, Value1, Value2)"
            elif name == "area_center_gray":
                call = "area_center_gray (Region, Image, Value0, Value1, Value2)"
        if call is None:
            pending.append(name)
            continue
        text = document(setup, call, 1000, "1 = 1")
        (OUT / f"{name}.hdev").write_text(text, encoding="utf-8")
        generated += 1
    print(f"RESULT: OK ({generated} region fixtures, {len(pending)} pending: {','.join(pending)})")


if __name__ == "__main__":
    main()
