"""Generate XLD operator hrun A/B audit programs."""
import csv
from pathlib import Path
from gen_operator_pilot import document, IMAGE

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "hdev" / "operators"

FEATURE_OUTPUTS = {
    "area_center_points_xld": 3, "area_center_xld": 4, "circularity_xld": 1,
    "compactness_xld": 1, "convexity_xld": 1, "diameter_xld": 5,
    "eccentricity_points_xld": 1, "eccentricity_xld": 3,
    "elliptic_axis_points_xld": 3, "elliptic_axis_xld": 3,
    "height_width_ratio_xld": 3, "length_xld": 1, "moments_points_xld": 3,
    "moments_xld": 3, "orientation_points_xld": 1, "orientation_xld": 1,
    "rectangularity_xld": 1, "smallest_circle_xld": 3,
    "smallest_rectangle1_xld": 4, "smallest_rectangle2_xld": 5,
}


def outputs(count):
    return ", ".join(f"Value{i}" for i in range(count))


def main():
    with (ROOT / "build/acceptance/operators/manifest.tsv").open(encoding="utf-8", newline="") as stream:
        rows = list(csv.DictReader(stream, delimiter="\t"))
    generated = 0
    pending = []
    for row in rows:
        if row["batch"] != "06-xld":
            continue
        name = row["name"]
        setup = ["gen_contour_polygon_xld (Contour, [0,0,10,10,0], [0,20,20,0,0])",
                 "gen_rectangle1 (Region, 0, 0, 9, 19)",
                 "hom_mat2d_identity (HomMat)"]
        cleanup = ""
        if name in FEATURE_OUTPUTS:
            input_name = "Contour"
            if name == "moments_xld":
                setup += ["gen_contour_polygon_xld (Triangle, [0,0,5], [0,10,0])",
                          "concat_obj (Contour, Triangle, ContourInputs)"]
                input_name = "ContourInputs"
            call = f"{name} ({input_name}, {outputs(FEATURE_OUTPUTS[name])})"
        elif name == "crop_contours_xld":
            call = "crop_contours_xld (Contour, Result, 0, 0, 5, 5, 'true')"
        elif name == "gen_cross_contour_xld":
            call = "gen_cross_contour_xld (Result, 5, 5, 6, 0.5)"
        elif name == "gen_rectangle2_contour_xld":
            call = "gen_rectangle2_contour_xld (Result, 5, 5, 0.2, 8, 4)"
        elif name == "gen_circle_contour_xld":
            call = "gen_circle_contour_xld (Result, 5, 5, 3, 0, 6.28318530718, 'positive', 1)"
        elif name == "affine_trans_contour_xld":
            call = "affine_trans_contour_xld (Contour, Result, HomMat)"
        elif name == "close_contours_xld":
            call = "close_contours_xld (Contour, Result)"
        elif name == "get_contour_xld":
            call = "get_contour_xld (Contour, Value0, Value1)"
        elif name == "gen_contour_region_xld":
            call = "gen_contour_region_xld (Region, Result, 'border')\n    get_contour_xld (Result, Value0, Value1)"
        elif name == "gen_region_contour_xld":
            call = "gen_region_contour_xld (Contour, Result, 'filled')"
        elif name in {"disp_xld", "get_contour_style", "set_contour_style"}:
            setup = ["open_window (0, 0, 64, 64, 'black', 'buffer', '', Window)",
                     "gen_contour_polygon_xld (Contour, [0,0,10,10,0], [0,20,20,0,0])"]
            cleanup = "close_window (Window)"
            if name == "disp_xld":
                call = "disp_xld (Contour, Window)"
            elif name == "get_contour_style":
                call = "get_contour_style (Window, Value0)"
            else:
                call = "set_contour_style (Window, 'stroke')\n    get_contour_style (Window, Value0)"
        elif name == "get_shape_model_contours":
            setup = [f"read_image (FullImage, '{IMAGE}')",
                     "crop_rectangle1 (FullImage, SearchImage, 2800, 700, 4000, 1700)",
                     "crop_rectangle1 (SearchImage, TemplateImage, 400, 400, 655, 655)",
                     "create_shape_model (TemplateImage, 'auto', 0, 0, 'auto', 'auto', 'use_polarity', 'auto', 'auto', Model)"]
            call = "get_shape_model_contours (Result, Model, 1)\n    count_obj (Result, ContourCount)\n    select_obj (Result, FirstContour, 1)\n    get_contour_xld (FirstContour, Rows, Columns)\n    tuple_length (Rows, PointCount)"
            cleanup = "clear_shape_model (Model)"
        else:
            pending.append(name)
            continue
        text = document(setup, call, 1000, "1 = 1", cleanup)
        (OUT / f"{name}.hdev").write_text(text, encoding="utf-8")
        generated += 1
    print(f"RESULT: OK ({generated} XLD fixtures, {len(pending)} pending: {','.join(pending)})")


if __name__ == "__main__":
    main()
