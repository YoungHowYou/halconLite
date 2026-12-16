"""Generate specialized operator hrun A/B audit programs."""
import csv
from pathlib import Path
from gen_operator_pilot import document, IMAGE

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "hdev" / "operators"


def main():
    with (ROOT / "build/acceptance/operators/manifest.tsv").open(encoding="utf-8", newline="") as stream:
        rows = list(csv.DictReader(stream, delimiter="\t"))
    generated = 0
    for row in rows:
        if row["batch"] != "10-specialized":
            continue
        name = row["name"]
        setup = []
        cleanup = ""
        iterations = 1000
        if name == "create_metrology_model":
            call = "create_metrology_model (Model)\n    clear_metrology_model (Model)"
        elif name == "set_metrology_model_image_size":
            setup = ["create_metrology_model (Model)"]
            call = "set_metrology_model_image_size (Model, 256, 256)"
            cleanup = "clear_metrology_model (Model)"
        elif name == "add_metrology_object_circle_measure":
            setup = ["create_metrology_model (Model)", "set_metrology_model_image_size (Model, 256, 256)"]
            call = "clear_metrology_model (Model)\n    create_metrology_model (Model)\n    set_metrology_model_image_size (Model, 256, 256)\n    add_metrology_object_circle_measure (Model, 100, 100, 20, 10, 10, 1, 10, [], [], Index)"
            cleanup = "clear_metrology_model (Model)"
        elif name == "apply_metrology_model":
            setup = ["gen_image_const (Gray, 'byte', 256, 256)", "gen_circle (CircleRegion, 100, 100, 20)", "overpaint_region (Gray, CircleRegion, 255, 'fill')", "create_metrology_model (Model)", "set_metrology_model_image_size (Model, 256, 256)", "add_metrology_object_circle_measure (Model, 100, 100, 20, 10, 10, 1, 10, [], [], Index)"]
            call = "apply_metrology_model (Gray, Model)"
            cleanup = "clear_metrology_model (Model)"
            iterations = 20
        elif name == "get_metrology_object_result":
            setup = ["gen_image_const (Gray, 'byte', 256, 256)", "gen_circle (CircleRegion, 100, 100, 20)", "overpaint_region (Gray, CircleRegion, 255, 'fill')", "create_metrology_model (Model)", "set_metrology_model_image_size (Model, 256, 256)", "add_metrology_object_circle_measure (Model, 100, 100, 20, 10, 10, 1, 10, [], [], Index)", "apply_metrology_model (Gray, Model)"]
            call = "get_metrology_object_result (Model, 0, 0, 'result_type', 'all_param', Value0)"
            cleanup = "clear_metrology_model (Model)"
        elif name == "get_metrology_object_measures":
            setup = ["create_metrology_model (Model)", "set_metrology_model_image_size (Model, 256, 256)", "add_metrology_object_circle_measure (Model, 100, 100, 20, 10, 10, 1, 10, [], [], Index)"]
            call = "get_metrology_object_measures (Contours, Model, 0, 'all', Rows, Columns)"
            cleanup = "clear_metrology_model (Model)"
        elif name == "clear_metrology_model":
            call = "create_metrology_model (Model)\n    clear_metrology_model (Model)"
        elif name == "open_framegrabber":
            call = f"open_framegrabber ('File', 1, 1, 0, 0, 0, 0, 'default', -1, 'default', -1, 'default', '{IMAGE}', 'default', -1, -1, Handle)\n    close_framegrabber (Handle)"
            iterations = 10
        elif name == "grab_image":
            setup = [f"open_framegrabber ('File', 1, 1, 0, 0, 0, 0, 'default', -1, 'default', -1, 'default', '{IMAGE}', 'default', -1, -1, Handle)"]
            call = "grab_image (Result, Handle)"
            cleanup = "close_framegrabber (Handle)"
            iterations = 10
        elif name == "close_framegrabber":
            call = f"open_framegrabber ('File', 1, 1, 0, 0, 0, 0, 'default', -1, 'default', -1, 'default', '{IMAGE}', 'default', -1, -1, Handle)\n    close_framegrabber (Handle)"
            iterations = 10
        else:
            continue
        (OUT / f"{name}.hdev").write_text(document(setup, call, iterations, "1 = 1", cleanup), encoding="utf-8")
        generated += 1
    print(f"RESULT: OK ({generated} specialized fixtures)")


if __name__ == "__main__":
    main()
