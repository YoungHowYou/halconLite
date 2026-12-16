"""Generate image/filter and file operator hrun A/B audit programs."""
import csv
from pathlib import Path
from gen_operator_pilot import document, IMAGE

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "hdev" / "operators"


def main():
    with (ROOT / "build/acceptance/operators/manifest.tsv").open(encoding="utf-8", newline="") as stream:
        rows = list(csv.DictReader(stream, delimiter="\t"))
    generated = 0
    pending = []
    for row in rows:
        if row["batch"] != "08-image-file":
            continue
        name = row["name"]
        setup = [f"read_image (FullImage, '{IMAGE}')",
                 "crop_rectangle1 (FullImage, Image, 0, 0, 15, 15)",
                 "copy_image (Image, Other)",
                 "hom_mat2d_identity (HomMat)"]
        iterations = 1000
        call = None
        if name == "read_image":
            call = f"read_image (Result, '{IMAGE}')"
            iterations = 10
        elif name == "write_image":
            call = "write_image (Image, 'png', 0, 'audit.png')"
            iterations = 20
        elif name == "convert_image_type":
            call = "convert_image_type (Image, Result, 'byte')"
        elif name == "affine_trans_image":
            call = "affine_trans_image (Image, Result, HomMat, 'bilinear', 'false')"
        elif name == "affine_trans_image_size":
            call = "affine_trans_image_size (Image, Result, HomMat, 'bilinear', 16, 16)"
        elif name == "emphasize":
            call = "emphasize (Image, Result, 3, 3, 1.0)"
        elif name == "mean_image":
            call = "mean_image (Image, Result, 3, 3)"
        elif name == "median_image":
            call = "median_image (Image, Result, 'circle', 1, 'mirrored')"
        elif name == "rotate_image":
            call = "rotate_image (Image, Result, 0.2, 'constant')"
        elif name == "scale_image":
            call = "scale_image (Image, Result, 2, 1)"
        elif name == "sobel_amp":
            call = "sobel_amp (Image, Result, 'sum_abs', 3)"
        elif name == "sub_image":
            call = "sub_image (Image, Other, Result, 1, 0)"
        elif name == "zoom_image_factor":
            call = "zoom_image_factor (Image, Result, 0.5, 0.5, 'constant')"
        elif name == "zoom_image_size":
            call = "zoom_image_size (Image, Result, 8, 8, 'constant')"
        elif name == "open_file":
            call = "open_file ('audit.txt', 'output', File)\n    close_file (File)"
        elif name == "close_file":
            call = "open_file ('audit.txt', 'output', File)\n    close_file (File)"
        elif name == "flush_buffer":
            setup = ["open_window (0, 0, 64, 64, 'black', 'buffer', '', Window)"]
            call = "flush_buffer (Window)"
        elif name == "fnew_line":
            setup = ["open_file ('audit.txt', 'output', File)"]
            call = "fnew_line (File)"
        elif name == "fwrite_string":
            setup = ["open_file ('audit.txt', 'output', File)"]
            call = "fwrite_string (File, 'abc')"
        elif name in {"fread_char", "fread_line", "fread_string"}:
            setup = ["open_file ('audit.txt', 'output', File)",
                     "fwrite_string (File, 'abc')", "close_file (File)",
                     "open_file ('audit.txt', 'input', File)"]
            if name == "fread_char":
                call = "close_file (File)\n    open_file ('audit.txt', 'input', File)\n    fread_char (File, Value0)"
            elif name == "fread_line":
                call = "close_file (File)\n    open_file ('audit.txt', 'input', File)\n    fread_line (File, Value0, Value1)"
            else:
                call = "close_file (File)\n    open_file ('audit.txt', 'input', File)\n    fread_string (File, Value0, Value1)"
        elif name == "file_exists":
            setup = ["open_file ('audit.txt', 'output', File)", "close_file (File)"]
            call = "file_exists ('audit.txt', Value0)"
        elif name == "list_files":
            call = "list_files ('.', 'files', Value0)"
        elif name == "copy_file":
            setup = ["open_file ('source.txt', 'output', File)", "close_file (File)"]
            call = "copy_file ('source.txt', 'destination.txt')"
        elif name == "delete_file":
            call = "open_file ('delete.txt', 'output', File)\n    close_file (File)\n    delete_file ('delete.txt')"
        elif name == "make_dir":
            call = "make_dir ('audit-directory')\n    remove_dir ('audit-directory')"
        elif name == "remove_dir":
            call = "make_dir ('audit-directory')\n    remove_dir ('audit-directory')"
        if call is None:
            pending.append(name)
            continue
        (OUT / f"{name}.hdev").write_text(document(setup, call, iterations, "1 = 1"), encoding="utf-8")
        generated += 1
    print(f"RESULT: OK ({generated} image/file fixtures, {len(pending)} pending: {','.join(pending)})")


if __name__ == "__main__":
    main()
