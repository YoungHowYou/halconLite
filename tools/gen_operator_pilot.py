"""Generate the representative hrun audit programs."""
from pathlib import Path
from xml.sax.saxutils import escape

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "hdev" / "operators"
IMAGE = "C:/Users/haoyu.yang/Desktop/BottomMultiChannelImage.png"


def document(setup, call, iterations, check, cleanup="", warmups=3):
    lines = setup + [f"for Warmup := 0 to {warmups - 1} by 1", f"    {call}", "endfor"]
    lines += [
        "open_file ('warmup.marker', 'output', MarkerFile)",
        "fwrite_string (MarkerFile, 'warmup complete')",
        "close_file (MarkerFile)",
        "count_seconds (AuditStart)",
        f"for AuditIndex := 0 to {iterations - 1} by 1",
        f"    {call}",
        "endfor",
        "count_seconds (AuditEnd)",
        "Elapsed := AuditEnd - AuditStart",
        f"AuditIterations := {iterations}",
        f"if ({check})",
        "    AuditStatus := 'PASS'",
        "else",
        "    AuditStatus := 'FAIL'",
        "endif",
    ]
    if cleanup:
        lines.append(cleanup)
    lines.append("wait_seconds (0.05)")
    body = "\n".join(f"<l>{escape(part)}</l>" for line in lines
                     for part in line.split("\n"))
    return ("<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
            "<hdevelop file_version=\"1.2\" halcon_version=\"24.11.3.0\">\n"
            "<procedure name=\"main\"><interface/><body>\n" + body +
            "\n</body></procedure>\n<docu id=\"main\"><parameters/></docu></hdevelop>\n")


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    scripts = {}
    scripts["tuple_length"] = document([], "tuple_length ([1,2,3], Value)", 20000, "Value = 3")
    scripts["tuple_string"] = document([], "tuple_string (123.456, '.2f', Value)", 10000,
                                        "Value = '123.46'")
    scripts["create_dict"] = document([], "create_dict (Dict)\n    clear_handle (Dict)",
                                      2000, "1 = 1")
    scripts["set_dict_tuple"] = document(
        ["create_dict (Dict)"], "set_dict_tuple (Dict, 'key', 7)\n    get_dict_tuple (Dict, 'key', Value)",
        2000, "Value = 7", "clear_handle (Dict)")
    scripts["create_message_queue"] = document([], "create_message_queue (Queue)\n    clear_message_queue (Queue)",
                                                2000, "1 = 1")
    queue_setup = ["create_message_queue (Queue)", "create_message (Message)"]
    queue_call = "set_message_tuple (Message, 'value', 1)\n    enqueue_message (Queue, Message, 'timeout', 'infinite')\n    dequeue_message (Queue, 'timeout', 'infinite', Received)\n    get_message_tuple (Received, 'value', Value)\n    clear_message (Received)"
    queue_cleanup = "clear_message (Message)\nclear_message_queue (Queue)"
    scripts["enqueue_message"] = document(queue_setup, queue_call, 1000, "Value = 1", queue_cleanup)
    scripts["dequeue_message"] = document(queue_setup, queue_call, 1000, "Value = 1", queue_cleanup)
    scripts["gen_image_const"] = document([], "gen_image_const (Image, 'byte', 1, 1)", 1000, "1 = 1")
    scripts["get_image_size"] = document([f"read_image (Image, '{IMAGE}')"],
                                          "get_image_size (Image, Width, Height)", 1000,
                                          "Width = 6464 and Height = 4852")
    scripts["copy_image"] = document(
        [f"read_image (FullImage, '{IMAGE}')",
         "crop_rectangle1 (FullImage, Image, 100, 100, 355, 355)",
         "set_grayval (Image, 0, 0, 0)"],
        "copy_image (Image, Copy)\n    set_grayval (Copy, 0, 0, 7)\n    get_grayval (Image, 0, 0, OriginalGray)",
        1000, "OriginalGray = [0,0,0]")
    scripts["gen_region_runs"] = document([], "gen_region_runs (Region, 0, 0, 0)", 5000, "1 = 1")
    scripts["gen_contour_polygon_xld"] = document(
        [], "gen_contour_polygon_xld (Contour, [0,0,10], [0,10,10])\n    get_contour_xld (Contour, Rows, Columns)",
        2000, "|Rows| = 3 and |Columns| = 3")
    match_setup = [
        f"read_image (FullImage, '{IMAGE}')",
        "crop_rectangle1 (FullImage, SearchImage, 2800, 700, 4000, 1700)",
        "crop_rectangle1 (SearchImage, TemplateImage, 400, 400, 655, 655)",
    ]
    create = "create_shape_model (TemplateImage, 'auto', 0, 0, 'auto', 'auto', 'use_polarity', 'auto', 'auto', Model)"
    scripts["create_shape_model"] = document(match_setup, create + "\n    clear_shape_model (Model)", 3, "1 = 1")
    scripts["find_shape_model"] = document(
        match_setup + [create], "find_shape_model (SearchImage, Model, 0, 0, 0.5, 1, 0, 'least_squares', 0, 0.9, Row, Column, Angle, Score)",
        3, "|Score| = 1", "clear_shape_model (Model)")
    scripts["clear_shape_model"] = document(match_setup, create + "\n    clear_shape_model (Model)", 3, "1 = 1")
    create_scaled = "create_scaled_shape_model (TemplateImage, 'auto', 0, 0, 'auto', 1.0, 1.0, 'auto', 'auto', 'use_polarity', 'auto', 'auto', Model)"
    scripts["create_scaled_shape_model"] = document(match_setup, create_scaled + "\n    clear_shape_model (Model)", 3, "1 = 1")
    scripts["find_scaled_shape_model"] = document(
        match_setup + [create_scaled], "find_scaled_shape_model (SearchImage, Model, 0, 0, 1.0, 1.0, 0.5, 1, 0, 'least_squares', 0, 0.9, Row, Column, Angle, Scale, Score)",
        3, "|Score| = 1", "clear_shape_model (Model)")
    code_setup = [
        f"read_image (FullImage, '{IMAGE}')",
        "crop_rectangle1 (FullImage, CodeImage, 3200, 1100, 3500, 1400)",
        "decompose3 (CodeImage, RedImage, GreenImage, BlueImage)",
        "create_data_code_2d_model ('Data Matrix ECC 200', 'default_parameters', 'standard_recognition', Model)",
    ]
    scripts["create_data_code_2d_model"] = document(
        code_setup[:-1], "create_data_code_2d_model ('Data Matrix ECC 200', 'default_parameters', 'standard_recognition', Model)\n    clear_handle (Model)",
        100, "1 = 1")
    scripts["find_data_code_2d"] = document(
        code_setup, "find_data_code_2d (BlueImage, Model, [], [], Symbol, Result, Decoded)\n    count_obj (Symbol, SymbolCount)",
        3, "|Decoded| > 0 and Result = 1 and SymbolCount = 1",
        "clear_handle (Model)\nclear_obj (RedImage)\nclear_obj (GreenImage)")
    scripts["open_window"] = document([], "open_window (0, 0, 64, 64, 'black', 'buffer', '', Window)\n    close_window (Window)",
                                      20, "1 = 1")
    for name, text in scripts.items():
        (OUT / f"{name}.hdev").write_text(text, encoding="utf-8")
    print(f"RESULT: OK ({len(scripts)} pilot programs) {OUT}")


if __name__ == "__main__":
    main()
