"""Generate noninteractive graphics/window hrun A/B audit programs."""
import csv
from pathlib import Path
from gen_operator_pilot import document, IMAGE

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "hdev" / "operators"
PENDING = {"clear_shape_model", "create_scaled_shape_model", "create_shape_model",
           "find_scaled_shape_model", "find_shape_model", "set_content_update_callback",
           "get_line_approx", "set_line_approx", "get_window_pointer3",
           "draw_point", "draw_line", "draw_rectangle1"}


def main():
    with (ROOT / "build/acceptance/operators/manifest.tsv").open(encoding="utf-8", newline="") as stream:
        rows = list(csv.DictReader(stream, delimiter="\t"))
    generated = 0
    pending = []
    for row in rows:
        if row["batch"] != "09-graphics":
            continue
        name = row["name"]
        if name in PENDING:
            pending.append(name)
            continue
        setup = ["open_window (0, 0, 64, 64, 'black', 'buffer', '', Window)",
                 f"read_image (FullImage, '{IMAGE}')",
                 "crop_rectangle1 (FullImage, Image, 0, 0, 15, 15)",
                 "gen_rectangle1 (Region, 0, 0, 9, 19)",
                 "gen_contour_polygon_xld (Contour, [0,0,10,10,0], [0,20,20,0,0])",
                 "hom_mat2d_identity (HomMat)", "FontName := 'Arial-Normal-12'"]
        call = None
        iterations = 1000
        cleanup = ""
        if name in {"draw_point", "draw_line", "draw_rectangle1"}:
            setup = ["global tuple Window", "open_window (0, 0, 64, 64, 'black', 'buffer', '', Window)",
                     "par_start<EventThread> : draw_events ()"]
            iterations = 10
            cleanup = "par_join (EventThread)\nclose_window (Window)"
            if name == "draw_point":
                call = "draw_point (Window, Row, Column)"
            elif name == "draw_line":
                call = "draw_line (Window, Row1, Column1, Row2, Column2)"
            else:
                call = "draw_rectangle1 (Window, Row1, Column1, Row2, Column2)"
        elif name == "open_window":
            call = "open_window (0, 0, 64, 64, 'black', 'buffer', '', NewWindow)\n    close_window (NewWindow)"
        elif name == "clear_window":
            call = "clear_window (Window)"
        elif name == "close_window":
            call = "open_window (0, 0, 64, 64, 'black', 'buffer', '', NewWindow)\n    close_window (NewWindow)"
        elif name in {"convert_coordinates_image_to_window", "convert_coordinates_window_to_image"}:
            call = f"{name} (Window, 1, 2, Value0, Value1)"
        elif name == "crop_part":
            call = "crop_part (Image, Result, 0, 0, 8, 8)"
        elif name.startswith("disp_"):
            if name in {"disp_image", "disp_obj"}:
                call = f"{name} (Image, Window)"
            elif name == "disp_region":
                call = "disp_region (Region, Window)"
            elif name == "disp_line":
                call = "disp_line (Window, 0, 0, 10, 10)"
            elif name == "disp_rectangle1":
                call = "disp_rectangle1 (Window, 0, 0, 10, 10)"
            elif name == "disp_circle":
                call = "disp_circle (Window, 5, 5, 3)"
            elif name == "disp_cross":
                call = "disp_cross (Window, 5, 5, 6, 0.5)"
            elif name == "disp_arrow":
                call = "disp_arrow (Window, 0, 0, 10, 10, 1)"
            elif name == "disp_text":
                call = "disp_text (Window, 'hello', 'window', 0, 0, 'red', [], [])\n    dump_window_image (Dump, Window)\n    get_grayval (Dump, 0, 0, Pixel)"
        elif name == "dump_window_image":
            call = "dump_window_image (Result, Window)"
        elif name == "get_font":
            call = "get_font (Window, Value0)"
        elif name == "get_font_extents":
            call = "get_font_extents (Window, Value0, Value1, Value2, Value3)"
        elif name == "get_string_extents":
            call = "get_string_extents (Window, 'hello', Value0, Value1, Value2, Value3)"
        elif name in {"get_line_approx", "get_line_style", "get_line_width", "get_lut", "get_paint", "get_shape"}:
            call = f"{name} (Window, Value0)"
        elif name == "get_part":
            call = "get_part (Window, Value0, Value1, Value2, Value3)"
        elif name == "get_rgb":
            call = "get_rgb (Window, Value0, Value1, Value2)"
        elif name == "get_tposition":
            call = "get_tposition (Window, Value0, Value1)"
        elif name == "get_window_attr":
            call = "get_window_attr ('window_title', Value0)"
        elif name == "get_window_extents":
            call = "get_window_extents (Window, Value0, Value1, Value2, Value3)"
        elif name == "get_window_param":
            call = "get_window_param (Window, 'background_color', Value0)"
        elif name == "get_window_pointer3":
            call = "get_window_pointer3 (Window, Value0, Value1, Value2, Value3, Value4)"
        elif name == "get_window_type":
            call = "get_window_type (Window, Value0)"
        elif name in {"overpaint_region"}:
            call = "overpaint_region (Image, Region, [255,255,255], 'fill')"
        elif name == "query_color":
            call = "query_color (Window, Value0)"
        elif name == "query_font":
            call = "query_font (Window, Value0)"
        elif name == "query_lut":
            call = "query_lut (Window, Value0)"
        elif name == "query_shape":
            call = "query_shape (Value0)"
        elif name == "query_window_type":
            call = "query_window_type (Value0)"
        elif name == "rgb1_to_gray":
            call = "rgb1_to_gray (Image, Result)"
        elif name == "select_shape":
            call = "select_shape (Region, Result, 'area', 'and', 1, 10000)"
        elif name == "select_shape_std":
            call = "select_shape_std (Region, Result, 'max_area', 100)"
        elif name == "set_color":
            call = "set_color (Window, 'red')\n    get_rgb (Window, Value0, Value1, Value2)"
        elif name == "set_colored":
            call = "set_colored (Window, 3)"
        elif name == "set_font":
            call = "set_font (Window, FontName)\n    get_font (Window, Value0)"
        elif name == "set_line_approx":
            call = "set_line_approx (Window, 1)\n    get_line_approx (Window, Value0)"
        elif name == "set_line_style":
            call = "set_line_style (Window, [5,2])\n    get_line_style (Window, Value0)"
        elif name == "set_line_width":
            call = "set_line_width (Window, 2)\n    get_line_width (Window, Value0)"
        elif name == "set_lut":
            call = "set_lut (Window, 'default')\n    get_lut (Window, Value0)"
        elif name == "set_paint":
            call = "set_paint (Window, 'default')\n    get_paint (Window, Value0)"
        elif name == "set_part":
            call = "set_part (Window, 0, 0, 15, 15)\n    get_part (Window, Value0, Value1, Value2, Value3)"
        elif name == "set_rgb":
            call = "set_rgb (Window, 255, 0, 0)\n    get_rgb (Window, Value0, Value1, Value2)"
        elif name == "set_shape":
            call = "set_shape (Window, 'original')\n    get_shape (Window, Value0)"
        elif name == "set_tposition":
            call = "set_tposition (Window, 1, 2)\n    get_tposition (Window, Value0, Value1)"
        elif name == "set_window_attr":
            call = "set_window_attr ('window_title', 'audit')"
        elif name == "set_window_extents":
            call = "set_window_extents (Window, 0, 0, 64, 64)"
        elif name == "set_window_param":
            call = "set_window_param (Window, 'background_color', '#000000')\n    get_window_param (Window, 'background_color', Value0)"
        elif name == "set_window_type":
            call = "set_window_type ('WIN32-Window')\n    get_window_type (Window, Value0)"
        elif name == "shape_trans":
            call = "shape_trans (Region, Result, 'convex')"
        if call is None:
            pending.append(name)
            continue
        text = document(setup, call, iterations, "1 = 1", cleanup)
        if name in {"draw_point", "draw_line", "draw_rectangle1"}:
            worker = ['<procedure name="draw_events"><interface/><body>',
                      '<l>global tuple Window</l>',
                      '<l>for EventIndex := 0 to 999 by 1</l>',
                      '<l>    wait_seconds (0.001)</l>',
                      '<l>    send_mouse_down_event (Window, 5, 6, 1, Processed)</l>']
            if name != "draw_point":
                worker.append('<l>    send_mouse_drag_event (Window, 10, 12, 1, Dragged)</l>')
                worker.append('<l>    send_mouse_up_event (Window, 10, 12, 1, Released)</l>')
            else:
                worker.append('<l>    send_mouse_up_event (Window, 5, 6, 1, Released)</l>')
            worker += ['<l>endfor</l>', '</body></procedure>\n']
            text = text.replace('<docu id="main">', '\n'.join(worker) + '<docu id="main">')
        (OUT / f"{name}.hdev").write_text(text, encoding="utf-8")
        generated += 1
    print(f"RESULT: OK ({generated} graphics fixtures, {len(pending)} pending: {','.join(pending)})")


if __name__ == "__main__":
    main()
